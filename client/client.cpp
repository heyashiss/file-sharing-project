#include <iostream>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <algorithm>
#include <sstream>
#include <fstream>
#include <sys/stat.h>

using namespace std;

// --- Utility Functions (for control messages) ---

void send_data(int sock, const std::string& data) {
    std::string msg = data + "\n";
    if (send(sock, msg.c_str(), msg.length(), 0) == -1) {
        std::cerr << "CLIENT ERROR: Failed to send data." << std::endl;
    }
}

std::string read_line(int sock) {
    std::string line = "";
    char buffer[1];
    ssize_t bytes_received;

    while ((bytes_received = recv(sock, buffer, 1, 0)) > 0) {
        if (buffer[0] == '\n') {
            break;
        }
        line += buffer[0];
    }

    if (bytes_received <= 0 && line.empty()) {
        return "";
    }

    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }

    return line;
}

/**
 * @brief Sends a command and processes the server's single-line response.
 * @return true if the response was SUCCESS:, false otherwise.
 */
bool process_command_response(int sock, const std::string& command, std::string& response_body) {
    send_data(sock, command);
    std::string response_line = read_line(sock);

    if (response_line.empty()) {
        response_body = "Connection lost or empty response.";
        return false;
    }

    if (response_line.rfind("SUCCESS:", 0) == 0) {
        response_body = response_line.substr(8);
        if (!response_body.empty() && response_body[0] == ' ') response_body.erase(0, 1);
        return true;
    } else if (response_line.rfind("ERROR:", 0) == 0) {
        response_body = response_line.substr(6);
        if (!response_body.empty() && response_body[0] == ' ') response_body.erase(0, 1);
        return false;
    } else {
        response_body = "Unknown response format: " + response_line;
        return false;
    }
}

// --- File Transfer Logic ---

void handle_upload(int sock, const std::string& filename) {
    // 1. Open the local file and get its size
    std::ifstream file(filename, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        std::cerr << "ERROR: Local file '" << filename << "' not found or cannot be opened." << std::endl;
        return;
    }

    long long file_size = file.tellg();
    file.seekg(0, std::ios::beg); // Rewind to start

    // 2. Send UPLOAD command with size
    std::string command = "UPLOAD " + filename + " " + std::to_string(file_size);
    send_data(sock, command);

    // 3. Get server's readiness response
    std::string response_line = read_line(sock);
    if (response_line.empty() || response_line.rfind("SUCCESS: READY_FOR_TRANSFER", 0) != 0) {
        std::cerr << "SERVER ERROR: " << (response_line.empty() ? "Connection lost." : response_line) << std::endl;
        return;
    }

    std::cout << "Uploading " << file_size << " bytes..." << std::endl;

    // 4. Send the file data
    const int CHUNK_SIZE = 4096;
    char buffer[CHUNK_SIZE];
    long long sent_bytes = 0;

    while (sent_bytes < file_size) {
        file.read(buffer, CHUNK_SIZE);
        ssize_t bytes_to_send = file.gcount();
        if (bytes_to_send > 0) {
            ssize_t bytes_sent = send(sock, buffer, bytes_to_send, 0);
            if (bytes_sent <= 0) {
                std::cerr << "ERROR: Failed to send data during upload." << std::endl;
                break;
            }
            sent_bytes += bytes_sent;
        } else {
            break; // Should not happen if size calculation was correct
        }
    }

    file.close();

    // 5. Get final confirmation
    std::string final_response = read_line(sock);
    if (final_response.rfind("SUCCESS:", 0) == 0) {
        std::cout << "[SUCCESS] Uploaded " << filename << " (" << sent_bytes << " bytes)." << std::endl;
    } else {
        std::cerr << "[FAILED] Upload transfer completed, but server responded: " << final_response << std::endl;
    }
}

void handle_download(int sock, const std::string& filename) {
    // 1. Send DOWNLOAD command
    std::string command = "DOWNLOAD " + filename;
    send_data(sock, command);

    // 2. Get server's transfer start response (SUCCESS: TRANSFER_START <filesize>)
    std::string response_line = read_line(sock);
    if (response_line.empty() || response_line.rfind("SUCCESS: TRANSFER_START", 0) != 0) {
        std::cerr << "SERVER ERROR: " << (response_line.empty() ? "Connection lost." : response_line) << std::endl;
        return;
    }

    // Extract file size
    std::stringstream ss(response_line.substr(24)); // Start after "SUCCESS: TRANSFER_START "
    long long file_size;
    ss >> file_size;
    
    if (file_size <= 0) {
        std::cerr << "SERVER ERROR: Received invalid file size or transfer aborted." << std::endl;
        return;
    }

    // 3. Open local file for writing
    std::ofstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "ERROR: Could not open local file '" << filename << "' for writing." << std::endl;
        return;
    }

    std::cout << "Downloading " << filename << " (" << file_size << " bytes)..." << std::endl;

    // 4. Receive the file data
    const int CHUNK_SIZE = 4096;
    char buffer[CHUNK_SIZE];
    long long received_bytes = 0;

    while (received_bytes < file_size) {
        long long remaining = file_size - received_bytes;
        int bytes_to_receive = std::min((long long)CHUNK_SIZE, remaining);

        ssize_t bytes_read = recv(sock, buffer, bytes_to_receive, 0);

        if (bytes_read <= 0) {
            std::cerr << "ERROR: Connection closed unexpectedly during download." << std::endl;
            file.close();
            return;
        }

        file.write(buffer, bytes_read);
        received_bytes += bytes_read;
    }

    file.close();

    // 5. Get final confirmation (optional, but good practice)
    std::string final_response = read_line(sock);
    if (final_response.rfind("SUCCESS:", 0) == 0) {
        std::cout << "[SUCCESS] Downloaded " << filename << " (" << received_bytes << " bytes)." << std::endl;
    } else {
        std::cerr << "[FAILED] Download completed, but server responded: " << final_response << std::endl;
    }
}


// --- Client Main function ---
int main(int argc, char *argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <hostname> <port>" << std::endl;
        return 1;
    }

    const char* hostname = argv[1];
    int port = std::stoi(argv[2]);

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    
    struct hostent *server = gethostbyname(hostname);
    if (server == NULL) {
        std::cerr << "ERROR: No such host: " << hostname << std::endl;
        close(sock);
        return 1;
    }

    struct sockaddr_in serv_addr;
    std::memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    std::memcpy(&serv_addr.sin_addr.s_addr, server->h_addr, server->h_length);
    serv_addr.sin_port = htons(port);

    if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("connect");
        close(sock);
        return 1;
    }

    std::cout << "Connected to file server." << std::endl;
    
    // Read the server's initial welcome line
    std::string welcome_msg = read_line(sock);
    if (!welcome_msg.empty()) {
        std::cout << "[SERVER] " << welcome_msg << std::endl;
    }
    
    std::string response;
    std::string username, password;
    
    // --- Authentication Phase ---
    std::cout << "\n--- Authentication Required ---" << std::endl;
    std::cout << "Enter username: ";
    std::getline(std::cin, username);
    std::cout << "Enter password: ";
    std::getline(std::cin, password);
    
    std::string login_command = "LOGIN " + username + ":" + password;
    
    std::cout << "Attempting login..." << std::endl;
    bool logged_in = false;

    if (process_command_response(sock, login_command, response)) {
        std::cout << "[LOGIN SUCCESS] " << response << std::endl;
        logged_in = true;
    } else {
        std::cerr << "[LOGIN FAILED] " << response << std::endl;
    }

    // --- Main Command Loop ---
    if (logged_in) {
        std::cout << "\nAuthentication successful. Commands: LIST, UPLOAD <file>, DOWNLOAD <file>, HELP, EXIT." << std::endl;

        std::string input;
        while (std::cout << "> " && std::getline(std::cin, input)) {
            if (input.empty()) continue;

            // 1. Parse command and argument
            std::stringstream ss(input);
            std::string command;
            ss >> command;
            std::transform(command.begin(), command.end(), command.begin(), ::toupper);

            std::string argument;
            size_t pos = input.find(' ');
            if (pos != std::string::npos) {
                argument = input.substr(pos + 1);
            }

            if (command == "EXIT" || command == "QUIT") {
                process_command_response(sock, "EXIT", response);
                break;
            } else if (command == "UPLOAD") {
                if (argument.empty()) {
                    std::cerr << "ERROR: UPLOAD requires a filename." << std::endl;
                } else {
                    handle_upload(sock, argument);
                }
            } else if (command == "DOWNLOAD") {
                if (argument.empty()) {
                    std::cerr << "ERROR: DOWNLOAD requires a filename." << std::endl;
                } else {
                    handle_download(sock, argument);
                }
            } else {
                // Use the standard single-line response handler for other commands
                if (process_command_response(sock, input, response)) {
                    std::cout << "[SERVER SUCCESS] " << response << std::endl;
                } else {
                    std::cerr << "[SERVER ERROR] " << response << std::endl;
                }
            }
        }
    }

    std::cout << "Client closing connection." << std::endl;
    close(sock);
    return 0;
}