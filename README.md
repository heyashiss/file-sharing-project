# 📂 Network File Sharing Application (C++ | Qt | Docker)

## Day 1: Socket Communication Setup (C++ & Docker)

**Objective:** Verify that the C++ Server and Client can compile using CMake inside Docker and successfully communicate via TCP Sockets.

### 1. Project Technology Stack

* **Core Logic:** C++ (C++17)
* **Build System:** CMake (Professional standard)
* **Networking:** POSIX Sockets
* **Containerization:** Docker (Multi-stage build)

### 2. Docker Execution Steps (The "Run" part)

Follow these steps precisely in your terminal. This assumes you have Docker installed and running on your system.

#### Step A: Build the Docker Image

```bash
# Make sure your terminal is in the main 'file-sharing-project' directory
docker build -t file-share-app .