#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sstream>
#include <algorithm>
#include <filesystem>

using namespace std;
namespace fs = std::filesystem;

// --- Global Configuration and Database ---

// Simple user database: <username, password>
map<string, string> user_db = {
    {"admin", "securepass"},
    {"user1", "12345"},
    {"saira", "wipro"}
};

// Define the root directory for file storage
const string FILE_ROOT_DIR = "server_files";

// --- Helper Functions ---

void send_data(int sock, const string& data) {
    string msg = data + "\n";
    if (send(sock, msg.c_str(), msg.length(), 0) == -1) {
        cerr << "SERVER ERROR: Failed to send data to socket " << sock << endl;
    }
}

string read_line(int sock) {
    string line = "";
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

void parse_command(const string& input, string& command, string& argument) {
    stringstream ss(input);
    ss >> command;
    argument = "";
    
    size_t pos = input.find(' ');
    if (pos != string::npos) {
        argument = input.substr(pos + 1);
    }

    transform(command.begin(), command.end(), command.begin(), ::toupper);
}

/**
 * @brief Prevents path traversal vulnerabilities by cleaning the filename.
 */
string sanitize_filename(const string& filename) {
    string safe_filename = filename;
    // Replace ".." and "/" with "_" to prevent directory traversal
    size_t pos = safe_filename.find("..");
    while (pos != string::npos) {
        safe_filename.replace(pos, 2, "_");
        pos = safe_filename.find("..");
    }
    std::replace(safe_filename.begin(), safe_filename.end(), '/', '_');
    std::replace(safe_filename.begin(), safe_filename.end(), '\\', '_');

    if (safe_filename.empty() || safe_filename == ".") {
        return ""; 
    }
    return safe_filename;
}

// --- Authentication Handler ---

bool authenticate(const string& credentials, string& response_message) {
    size_t colon_pos = credentials.find(':');
    if (colon_pos == string::npos) {
        response_message = "Invalid LOGIN format. Use <username:password>.";
        return false;
    }

    string username = credentials.substr(0, colon_pos);
    string password = credentials.substr(colon_pos + 1);

    if (user_db.count(username) && user_db[username] == password) {
        response_message = "Welcome, " + username + ". Authentication successful.";
        return true;
    } else {
        response_message = "Authentication failed. Invalid username or password.";
        return false;
    }
}

// --- Command Implementations ---

void handle_upload(int sock, const string& argument, const string& username) {
    stringstream ss(argument);
    string filename;
    long long file_size;
    ss >> filename >> file_size;

    if (filename.empty() || file_size <= 0) {
        send_data(sock, "ERROR: Invalid UPLOAD format or size.");
        return;
    }

    string safe_filename = sanitize_filename(filename);
    if (safe_filename.empty()) {
        send_data(sock, "ERROR: Invalid filename.");
        return;
    }
    string file_path = FILE_ROOT_DIR + "/" + username + "/" + safe_filename;

    // 1. Acknowledge readiness
    send_data(sock, "SUCCESS: READY_FOR_TRANSFER");

    // 2. Receive file data
    ofstream file(file_path, ios::binary);
    if (!file.is_open()) {
        send_data(sock, "ERROR: Server failed to open file for writing.");
        return;
    }

    const int CHUNK_SIZE = 4096;
    char buffer[CHUNK_SIZE];
    long long received_bytes = 0;

    while (received_bytes < file_size) {
        long long remaining = file_size - received_bytes;
        int bytes_to_receive = min((long long)CHUNK_SIZE, remaining);

        ssize_t bytes_read = recv(sock, buffer, bytes_to_receive, 0);

        if (bytes_read <= 0) {
            cerr << "SERVER ERROR: Connection closed during upload by " << username << endl;
            file.close();
            fs::remove(file_path); 
            send_data(sock, "ERROR: Connection closed unexpectedly during file transfer.");
            return;
        }

        file.write(buffer, bytes_read);
        received_bytes += bytes_read;
    }

    file.close();
    send_data(sock, "SUCCESS: File uploaded successfully.");
}

void handle_download(int sock, const string& filename, const string& username) {
    string safe_filename = sanitize_filename(filename);
    if (safe_filename.empty()) {
        send_data(sock, "ERROR: Invalid filename.");
        return;
    }
    string file_path = FILE_ROOT_DIR + "/" + username + "/" + safe_filename;

    // 1. Check file existence and get size
    ifstream file(file_path, ios::binary | ios::ate);
    if (!file.is_open()) {
        send_data(sock, "ERROR: File not found or access denied.");
        return;
    }

    long long file_size = file.tellg();
    file.seekg(0, ios::beg); // Rewind to start

    // 2. Send transfer start message with size
    send_data(sock, "SUCCESS: TRANSFER_START " + to_string(file_size));

    // 3. Send file data
    const int CHUNK_SIZE = 4096;
    char buffer[CHUNK_SIZE];
    long long sent_bytes = 0;

    while (sent_bytes < file_size) {
        file.read(buffer, CHUNK_SIZE);
        ssize_t bytes_to_send = file.gcount();
        if (bytes_to_send > 0) {
            ssize_t bytes_sent = send(sock, buffer, bytes_to_send, 0);
            if (bytes_sent <= 0) {
                cerr << "SERVER ERROR: Failed to send data during download to " << username << endl;
                break;
            }
            sent_bytes += bytes_sent;
        } else {
            break; 
        }
    }

    file.close();

    if (sent_bytes == file_size) {
        send_data(sock, "SUCCESS: File downloaded successfully.");
    } else {
        send_data(sock, "ERROR: File transfer incomplete on server side.");
    }
}

void handle_list(int sock, const string& username) {
    string dir_path = FILE_ROOT_DIR + "/" + username;
    
    if (!fs::exists(dir_path)) {
        send_data(sock, "ERROR: User directory not found.");
        return;
    }

    string file_list = "";
    try {
        for (const auto& entry : fs::directory_iterator(dir_path)) {
            if (entry.is_regular_file()) {
                file_list += entry.path().filename().string() + " ";
            }
        }
    } catch (const fs::filesystem_error& e) {
        send_data(sock, "ERROR: Failed to read file storage directory.");
        return;
    }

    if (file_list.empty()) {
        send_data(sock, "SUCCESS: No files found.");
    } else {
        file_list.pop_back(); 
        send_data(sock, "SUCCESS: " + file_list);
    }
}

void handle_help(int sock) {
    string help_msg = 
        "Available commands: LIST (list files), UPLOAD <filename>, DOWNLOAD <filename>, EXIT (log out).";
    send_data(sock, "SUCCESS: " + help_msg);
}

// --- Client Handler Thread ---

void* handle_client(void* arg) {
    int client_sock = *(int*)arg;
    delete (int*)arg;

    cout << "New client connected on socket " << client_sock << endl;

    bool authenticated = false;
    string username = "unauthenticated";

    send_data(client_sock, "SUCCESS: File server ready. Please LOGIN <user:pass>");

    string command_line;
    string command, argument;
    
    while (true) {
        command_line = read_line(client_sock);

        if (command_line.empty() || command_line == "EXIT") {
            if (command_line == "EXIT") {
                send_data(client_sock, "SUCCESS: Logged out and closing connection.");
            }
            break;
        }

        parse_command(command_line, command, argument);

        // --- Authentication Gate ---
        if (!authenticated) {
            if (command == "LOGIN") {
                string response_msg;
                if (authenticate(argument, response_msg)) {
                    authenticated = true;
                    size_t colon_pos = argument.find(':');
                    username = argument.substr(0, colon_pos);
                    send_data(client_sock, "SUCCESS: " + response_msg);
                    
                    fs::create_directories(FILE_ROOT_DIR + "/" + username);

                } else {
                    send_data(client_sock, "ERROR: " + response_msg);
                }
            } else {
                send_data(client_sock, "ERROR: Access denied. Please LOGIN first.");
            }
            continue;
        }
        
        // --- Authenticated Commands ---
        if (command == "LIST") {
            handle_list(client_sock, username);
        } else if (command == "UPLOAD") {
            handle_upload(client_sock, argument, username);
        } else if (command == "DOWNLOAD") {
            handle_download(client_sock, argument, username);
        } else if (command == "HELP") {
            handle_help(client_sock);
        } else {
            send_data(client_sock, "ERROR: Unknown command '" + command + "'. Type HELP.");
        }
    }

    cout << "Client on socket " << client_sock << " (" << username << ") disconnected." << endl;
    close(client_sock);
    return NULL;
}


// --- Main Server Setup ---

int main(int argc, char *argv[]) {
    if (argc < 2) {
        cerr << "Usage: " << argv[0] << " <port>" << endl;
        return 1;
    }

    fs::create_directories(FILE_ROOT_DIR);
    
    int server_fd, new_socket;
    struct sockaddr_in address;
    int opt = 1;
    int port = atoi(argv[1]);
    int addrlen = sizeof(address);

    if ((server_fd = socket(AF_INET, SOCK_STREAM, 0)) == 0) {
        perror("socket failed");
        exit(EXIT_FAILURE);
    }

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR | SO_REUSEPORT, &opt, sizeof(opt))) {
        perror("setsockopt");
        exit(EXIT_FAILURE);
    }

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }

    if (listen(server_fd, 3) < 0) {
        perror("listen");
        exit(EXIT_FAILURE);
    }

    cout << "Secure File server listening on port " << port << "..." << endl;

    while (true) {
        if ((new_socket = accept(server_fd, (struct sockaddr *)&address, (socklen_t*)&addrlen)) < 0) {
            perror("accept");
            continue;
        }

        int *new_sock = new int;
        *new_sock = new_socket;

        pthread_t thread_id;
        if (pthread_create(&thread_id, NULL, handle_client, (void*)new_sock) < 0) {
            perror("could not create thread");
            delete new_sock;
            continue;
        }
        pthread_detach(thread_id);
    }

    close(server_fd);
    return 0;
}