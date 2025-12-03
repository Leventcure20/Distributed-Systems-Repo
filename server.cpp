#include <iostream>
#include <vector>
#include <string>
#include <algorithm>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

// Returns number of bits needed to represent n in binary
int bitLength(int n) {
    if (n <= 0) return 0;
    int length = 0;
    while (n > 0) {
        n >>= 1;   // shift right until n becomes 0
        length++;
    }
    return length;
}

// Elias Gamma encoding length for integer n
int gammaLength(int n) {
    int L = bitLength(n);   // Formula: 2 * L - 1, where L = bit length of n
    return 2 * L - 1;
}

// Elias Delta encoding length for integer n
int deltaLength(int n) {
    if (n == 1) return 1;   // Special case: delta encoding of 1 is just 1 bit
    int L = bitLength(n);   // Formula: (2 * bitLength(L) - 1) + (L - 1), where L = bit length of n
    int lenL = bitLength(L);
    return (2 * lenL - 1) + (L - 1);
}

// Fireman function to handle zombie processes
void fireman(int sig) {
    while (waitpid(-1, nullptr, WNOHANG) > 0);
}

// Function to send data through socket
bool sendData(int sockfd, const std::string& data) {
    int length = data.length();
    // Send length first
    if (send(sockfd, &length, sizeof(length), 0) < 0) {
        return false;
    }
    // Send actual data
    if (send(sockfd, data.c_str(), length, 0) < 0) {
        return false;
    }
    return true;
}

// Function to receive data through socket
bool receiveData(int sockfd, std::string& data) {
    int length;
    // Receive length first
    if (recv(sockfd, &length, sizeof(length), 0) <= 0) {
        return false;
    }
    // Receive actual data
    char* buffer = new char[length + 1];
    int totalReceived = 0;
    while (totalReceived < length) {
        int received = recv(sockfd, buffer + totalReceived, length - totalReceived, 0);
        if (received <= 0) {
            delete[] buffer;
            return false;
        }
        totalReceived += received;
    }
    buffer[length] = '\0';
    data = std::string(buffer);
    delete[] buffer;
    return true;
}

// Process client request - executed by child process
void processRequest(int clientSocket) {
    std::string original, symbolStr, seen;
    
    // Receive original message from client
    if (!receiveData(clientSocket, original)) {
        close(clientSocket);
        return;
    }
    
    // Receive symbol from client
    if (!receiveData(clientSocket, symbolStr)) {
        close(clientSocket);
        return;
    }
    char symbol = symbolStr[0];
    
    // Receive seen symbols from client
    if (!receiveData(clientSocket, seen)) {
        close(clientSocket);
        return;
    }
    
    // Create simplified message by removing seen symbols
    std::string currentMessage = original;
    for (int i = 0; i < seen.size(); i++) {
        currentMessage.erase(std::remove(
            currentMessage.begin(), 
            currentMessage.end(), 
            seen[i]), 
            currentMessage.end());
    }
    
    // Find positions of symbol in simplified message
    std::vector<int> positions;
    std::vector<int> difference;
    for (int i = 0; i < currentMessage.size(); i++) {
        if (currentMessage[i] == symbol) {
            positions.push_back(i + 1); // store as 1-based index
        }
    }
    
    int frequency = positions.size();
    int gamma_pos_bits = 0, gamma_diff_bits = 0;
    int delta_pos_bits = 0, delta_diff_bits = 0;
    
    // Calculate differences and bit lengths
    if (!positions.empty()) {
        // First occurrence is absolute
        difference.push_back(positions[0]);
        gamma_pos_bits += gammaLength(positions[0]);
        delta_pos_bits += deltaLength(positions[0]);
        
        // Rest are relative to the previous position
        for (int i = 1; i < positions.size(); i++) {
            difference.push_back(positions[i] - positions[i-1]);
            gamma_pos_bits += gammaLength(positions[i]);
            delta_pos_bits += deltaLength(positions[i]);
        }
    }
    
    // Calculate bit lengths for differences
    for (int i = 0; i < difference.size(); i++) {
        gamma_diff_bits += gammaLength(difference[i]);
        delta_diff_bits += deltaLength(difference[i]);
    }
    
    // Send results back to client
    // Send current message
    if (!sendData(clientSocket, currentMessage)) {
        close(clientSocket);
        return;
    }
    
    // Send frequency
    if (send(clientSocket, &frequency, sizeof(frequency), 0) < 0) {
        close(clientSocket);
        return;
    }
    
    // Send positions
    if (frequency > 0) {
        if (send(clientSocket, positions.data(), frequency * sizeof(int), 0) < 0) {
            close(clientSocket);
            return;
        }
    }
    
    // Send differences
    if (frequency > 0) {
        if (send(clientSocket, difference.data(), frequency * sizeof(int), 0) < 0) {
            close(clientSocket);
            return;
        }
    }
    
    // Send gamma position bits
    if (send(clientSocket, &gamma_pos_bits, sizeof(gamma_pos_bits), 0) < 0) {
        close(clientSocket);
        return;
    }
    
    // Send gamma difference bits
    if (send(clientSocket, &gamma_diff_bits, sizeof(gamma_diff_bits), 0) < 0) {
        close(clientSocket);
        return;
    }
    
    // Send delta position bits
    if (send(clientSocket, &delta_pos_bits, sizeof(delta_pos_bits), 0) < 0) {
        close(clientSocket);
        return;
    }
    
    // Send delta difference bits
    if (send(clientSocket, &delta_diff_bits, sizeof(delta_diff_bits), 0) < 0) {
        close(clientSocket);
        return;
    }
    
    // Close socket
    close(clientSocket);
}

// Program flow:
// 1) Create and bind a TCP socket on the given port.
// 2) Listen for client connections and accept them in a loop.
// 3) For each client, fork a child process to handle the request.
// 4) Child process receives data, computes encoding results, and sends them back.
// 5) Parent closes the client socket and continues listening for new connections.
int main(int argc, char* argv[]) {
    // Check command line arguments
    if (argc != 2) {
        std::cerr << "Usage: " << argv[0] << " port_no" << std::endl;
        return 1;
    }
    //set port number
    int port = atoi(argv[1]);
    
    // Setup signal handler for zombie processes (fireman function)
    signal(SIGCHLD, fireman);
    
    // Create socket
    int serverSocket = socket(AF_INET, SOCK_STREAM, 0);
    if (serverSocket < 0) {
        std::cerr << "Error creating socket" << std::endl;
        return 1;
    }
    
    // Allow socket reuse
    int opt = 1;
    if (setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        std::cerr << "Error setting socket options" << std::endl;
        close(serverSocket);
        return 1;
    }
    
    // Setup server address structure
    struct sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_addr.s_addr = INADDR_ANY;
    serverAddr.sin_port = htons(port);
    
    // Bind socket
    if (bind(serverSocket, (struct sockaddr*)&serverAddr, sizeof(serverAddr)) < 0) {
        std::cerr << "Error binding socket" << std::endl;
        close(serverSocket);
        return 1;
    }
    
    // Listen for connections
    if (listen(serverSocket, 10) < 0) {
        std::cerr << "Error listening on socket" << std::endl;
        close(serverSocket);
        return 1;
    }
    
    // Accept connections in a loop
    while (true) {
        struct sockaddr_in clientAddr;
        socklen_t clientLen = sizeof(clientAddr);
        
        //accepting pending connections from socket
        int clientSocket = accept(serverSocket, (struct sockaddr*)&clientAddr, &clientLen);
        if (clientSocket < 0) {
            continue; // Continue accepting other connections
        }
        
        // Fork a child process to handle the request
        pid_t pid = fork();
        
        if (pid < 0) {
            // Fork failed
            close(clientSocket);
            continue;
        }
        else if (pid == 0) {
            // Child process
            close(serverSocket); // Child doesn't need the listening socket
            processRequest(clientSocket);
            exit(0);
        }
        else {
            // Parent process
            close(clientSocket); // Parent doesn't need the client socket
        }
    }
    
    close(serverSocket);
    return 0;
}
