#include <pthread.h>
#include <iostream>
#include <vector>
#include <string>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>

// Structure to hold results for each symbol
struct Result {
    char symbol;
    std::string seen;
    std::string original;
    std::string currentMessage;
    std::vector<int> positions, difference;
    int gamma_pos_bits = 0, gamma_diff_bits = 0;
    int delta_pos_bits = 0, delta_diff_bits = 0;
    int frequency = 0;
};

// Structure to pass arguments to each thread
struct ThreadArgs {
    Result* result;
    std::string hostname;
    int port;
};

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

// Thread function to communicate with server
void* communicateWithServer(void* args) {
    ThreadArgs* threadArgs = (ThreadArgs*)args;
    Result* result = threadArgs->result;
    
    // Create socket
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    if (sockfd < 0) {
        std::cerr << "Error creating socket" << std::endl;
        return nullptr;
    }
    
    // Get server address
    struct hostent* server = gethostbyname(threadArgs->hostname.c_str());
    if (server == nullptr) {
        std::cerr << "Error: no such host" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Setup server address structure
    struct sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    memcpy(&serverAddr.sin_addr.s_addr, server->h_addr, server->h_length);
    serverAddr.sin_port = htons(threadArgs->port);
    
    // Connect to server
    if (connect(sockfd, (struct sockaddr*)&serverAddr, sizeof(serverAddr)) < 0) {
        std::cerr << "Error connecting to server" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Send original message
    if (!sendData(sockfd, result->original)) {
        std::cerr << "Error sending original message" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Send symbol
    std::string symbolStr(1, result->symbol);
    if (!sendData(sockfd, symbolStr)) {
        std::cerr << "Error sending symbol" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Send seen symbols
    if (!sendData(sockfd, result->seen)) {
        std::cerr << "Error sending seen symbols" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Receive current message
    if (!receiveData(sockfd, result->currentMessage)) {
        std::cerr << "Error receiving current message" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Receive frequency
    if (recv(sockfd, &result->frequency, sizeof(result->frequency), 0) <= 0) {
        std::cerr << "Error receiving frequency" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Receive positions
    result->positions.resize(result->frequency);
    if (result->frequency > 0) {
        if (recv(sockfd, result->positions.data(), result->frequency * sizeof(int), 0) <= 0) {
            std::cerr << "Error receiving positions" << std::endl;
            close(sockfd);
            return nullptr;
        }
    }
    
    // Receive differences
    result->difference.resize(result->frequency);
    if (result->frequency > 0) {
        if (recv(sockfd, result->difference.data(), result->frequency * sizeof(int), 0) <= 0) {
            std::cerr << "Error receiving differences" << std::endl;
            close(sockfd);
            return nullptr;
        }
    }
    
    // Receive gamma position bits
    if (recv(sockfd, &result->gamma_pos_bits, sizeof(result->gamma_pos_bits), 0) <= 0) {
        std::cerr << "Error receiving gamma pos bits" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Receive gamma difference bits
    if (recv(sockfd, &result->gamma_diff_bits, sizeof(result->gamma_diff_bits), 0) <= 0) {
        std::cerr << "Error receiving gamma diff bits" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Receive delta position bits
    if (recv(sockfd, &result->delta_pos_bits, sizeof(result->delta_pos_bits), 0) <= 0) {
        std::cerr << "Error receiving delta pos bits" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Receive delta difference bits
    if (recv(sockfd, &result->delta_diff_bits, sizeof(result->delta_diff_bits), 0) <= 0) {
        std::cerr << "Error receiving delta diff bits" << std::endl;
        close(sockfd);
        return nullptr;
    }
    
    // Close socket
    close(sockfd);
    
    return nullptr;
}

// Program flow:
// 1) Read original message and list of symbols (space included).
// 2) For each symbol, create a Result with a snapshot of previously-seen symbols.
// 3) Spawn one thread per symbol (computeBits) to:
//    - remove earlier symbols, find positions/differences,
//    - compute Elias Gamma/Delta bit lengths, and store results.
// 4) Join all threads, aggregate totals, and print per spec.
int main(int argc, char* argv[]) {
    // Check command line arguments
    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " hostname port_no" << std::endl;
        return 1;
    }
    
    std::string hostname = argv[1];
    int port = atoi(argv[2]);
    
    // Read input - original message
    std::string message;
    std::getline(std::cin, message);
    
    // Vector to store results for each symbol
    std::vector<Result> results;
    std::string seen;
    
    // Read symbols from input
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        char symbol = line[0];
        if (seen.find(symbol) != std::string::npos) continue;
        //pass in symbol, original message, seen symbols, and push back to result vector
        Result result;
        result.symbol = symbol;
        result.original = message;
        result.seen = seen;
        results.push_back(result);
        seen += symbol;
    }
    
    // Create thread and argument arrays:
    // Each thread handles one symbol independently.
    // tid[i] holds the thread ID; threadArgs[i] stores data (symbol, hostname, port).
    int nSize = results.size();
    pthread_t* tid = new pthread_t[nSize];
    ThreadArgs* threadArgs = new ThreadArgs[nSize];
    
     // Create one worker thread for each symbol.
    // - tid[i] will store the thread ID.
    // - Each thread runs computeBits() on its own Result struct.
    // - We pass &result[i] (cast to void*) so the thread knows which symbol to process.
    for (int i = 0; i < nSize; i++) {
        threadArgs[i].result = &results[i];
        threadArgs[i].hostname = hostname;
        threadArgs[i].port = port;
        
        if (pthread_create(&tid[i], nullptr, communicateWithServer, (void*)&threadArgs[i]) != 0) {
            std::cerr << "Error creating thread" << std::endl;
            delete[] tid;
            delete[] threadArgs;
            return 1;
        }
    }
    
    // Join all threads
    for (int i = 0; i < nSize; i++) {
        pthread_join(tid[i], nullptr);
    }
    
    //total count of bits used for all symbols in positions and difference between positions
    int total_gamma_pos_bits = 0;
    int total_gamma_diff_bits = 0;
    int total_delta_pos_bits = 0;
    int total_delta_diff_bits = 0;
    
    /* Add total bit counts from all results, looping through each struct and 
    adding the gamma position bits, gamma difference bits, delta position bits,
    and delta difference bits */
    for (int i = 0; i < nSize; i++) {
        total_gamma_pos_bits += results[i].gamma_pos_bits;
        total_gamma_diff_bits += results[i].gamma_diff_bits;
        total_delta_pos_bits += results[i].delta_pos_bits;
        total_delta_diff_bits += results[i].delta_diff_bits;
    }
    
    // Print results for each symbol
    for (int i = 0; i < nSize; i++) {
        std::cout << "Symbol: " << results[i].symbol << ", Frequency: " << results[i].frequency << std::endl;
        std::cout << "Message: " << results[i].currentMessage << std::endl;
        std::cout << "Position(s): ";
        for (int j = 0; j < results[i].positions.size(); j++) {
            std::cout << results[i].positions[j];
            if (j + 1 < results[i].positions.size()) std::cout << " ";
        }
        std::cout << std::endl;
        //loop through difference array for i'th struct and print out position differences
        std::cout << "Difference between position(s): ";
        for (int k = 0; k < results[i].difference.size(); k++) {
            std::cout << results[i].difference[k];
            if (k + 1 < results[i].difference.size()) std::cout << " ";
        }
        std::cout << std::endl;
        // Print all Elias Gamma and Elias Delta bits to represent the positions and the difference between positions
        std::cout << "Number of bits to represent the position(s) (Elias Gamma): " << results[i].gamma_pos_bits << std::endl;
        std::cout << "Number of bits to represent the difference between position(s) (Elias Gamma): " << results[i].gamma_diff_bits << std::endl;
        std::cout << "Number of bits to represent the position(s) (Elias Delta): " << results[i].delta_pos_bits << std::endl;
        std::cout << "Number of bits to represent the difference between position(s) (Elias Delta): " << results[i].delta_diff_bits << std::endl;
        std::cout << std::endl;
    }
    
    // Print global totals
    std::cout << "Bits used for the positions (Elias Gamma encoding): " << total_gamma_pos_bits << std::endl;
    std::cout << "Bits used for the difference between positions (Elias Gamma encoding): " << total_gamma_diff_bits << std::endl;
    std::cout << std::endl;
    std::cout << "Bits used for the positions (Elias Delta encoding): " << total_delta_pos_bits << std::endl;
    std::cout << "Bits used for the difference between positions (Elias Delta encoding): " << total_delta_diff_bits << std::endl;
    
    // Free memory allocated for threads
    delete[] tid;
    delete[] threadArgs;
    
    return 0;
}
