# file-sharing-project/client/CMakeLists.txt

# Define the executable target for the client using its source file.
add_executable(client client.cpp)

# Link necessary libraries: 'pthread' is required for thread-safe socket operations.
target_link_libraries(client pthread)

# CRITICAL: Install the target. This ensures the binary is created 
# in the correct path (e.g., /app/build/bin/client) for the Dockerfile's COPY command.
install(TARGETS client DESTINATION bin)