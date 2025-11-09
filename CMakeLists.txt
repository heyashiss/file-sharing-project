# Set the minimum required version of CMake
cmake_minimum_required(VERSION 3.10)

# Define the project name
project(FileSharingProject CXX)

# Set the C++ standard to C++17 (required for std::filesystem)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Find the standard CMake Threads package (Required for the server's multithreading)
find_package(Threads REQUIRED)

# --- SERVER TARGET ---
# Create the executable named 'server_exec' from the source file
add_executable(server_exec server/server.cpp)

# Link necessary libraries: Threads and stdc++fs (filesystem)
target_link_libraries(server_exec 
    Threads::Threads
    stdc++fs
)

# --- CLIENT TARGET ---
# Create the executable named 'client_exec' from the source file
add_executable(client_exec client/client.cpp)

# Link necessary libraries: stdc++fs (filesystem)
target_link_libraries(client_exec 
    stdc++fs
)