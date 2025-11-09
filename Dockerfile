FROM gcc:11 AS builder

# Install CMake (our build tool)
RUN apt-get update && apt-get install -y cmake

# Set the working directory for the source code
WORKDIR /app

# Copy the entire project structure into the container
COPY . /app

# Run the CMake build process:
# 1. Create a separate directory for the build output (build/)
RUN cmake -B build

# 2. Compile the project
RUN cmake --build build

# --- STAGE 2: RUNNER ---
# This stage creates a very small final image containing ONLY the compiled executables.
FROM ubuntu:20.04

# Install necessary C++ runtime libraries (libstdc++6)
RUN apt-get update && apt-get install -y libstdc++6 && rm -rf /var/lib/apt/lists/*

# Set the working directory where the binaries will live
WORKDIR /usr/bin/app

# CRITICAL FIX 1: Create the dedicated storage directory (needed by server.cpp)
RUN mkdir -p storage

# Copy the compiled binaries from the 'builder' stage's build directory
COPY --from=builder /app/build/server/server /usr/bin/app/server
COPY --from=builder /app/build/client/client /usr/bin/app/client

# Expose the ports the server will use (5000 for commands, 8080 for monitoring)
EXPOSE 5000
EXPOSE 8080 

# CRITICAL FIX 2: Pass the port argument to the server upon startup
CMD ["/usr/bin/app/server", "5000"]