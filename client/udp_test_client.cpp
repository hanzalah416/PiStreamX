#include <iostream>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <vector>
#include <chrono>
#include <thread>
#include <string>
#include <fstream>

#pragma comment(lib, "ws2_32.lib")

// Simple UDP client for testing
class TestClient {
private:
    SOCKET socket_fd = INVALID_SOCKET;
    sockaddr_in serverAddr{};
    bool initialized = false;
    
public:
    TestClient() = default;
    ~TestClient() {
        cleanup();
    }
    
    bool initialize(const std::string& address, int port) {
        // Initialize Winsock
        WSADATA wsaData;
        int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
        if (result != 0) {
            std::cerr << "WSAStartup failed: " << result << std::endl;
            return false;
        }
        
        // Create socket
        socket_fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (socket_fd == INVALID_SOCKET) {
            std::cerr << "Error creating socket: " << WSAGetLastError() << std::endl;
            WSACleanup();
            return false;
        }
        
        // Set up server address
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_port = htons(port);
        inet_pton(AF_INET, address.c_str(), &serverAddr.sin_addr);
        
        // Bind to a local port
        sockaddr_in clientAddr{};
        clientAddr.sin_family = AF_INET;
        clientAddr.sin_addr.s_addr = INADDR_ANY;
        clientAddr.sin_port = 0; // Let the OS assign a port
        
        if (bind(socket_fd, (sockaddr*)&clientAddr, sizeof(clientAddr)) == SOCKET_ERROR) {
            std::cerr << "Error binding socket: " << WSAGetLastError() << std::endl;
            closesocket(socket_fd);
            WSACleanup();
            return false;
        }
        
        // Set receive buffer size
        int bufSize = 1024 * 1024; // 1MB buffer
        setsockopt(socket_fd, SOL_SOCKET, SO_RCVBUF, (char*)&bufSize, sizeof(bufSize));
        
        initialized = true;
        return true;
    }
    
    bool sendConnectionRequest() {
        if (!initialized) return false;
        
        std::vector<uint8_t> connectPacket = {'P', 'I', 'P', 'L', 'A', 'Y', 'N', 'O', 'W', '_', 'C', 'O', 'N', 'N', 'E', 'C', 'T'};
        return sendData(connectPacket);
    }
    
    bool sendData(const std::vector<uint8_t>& data) {
        if (!initialized) return false;
        
        int bytesSent = sendto(socket_fd, (char*)data.data(), data.size(), 0,
                              (sockaddr*)&serverAddr, sizeof(serverAddr));
        
        return bytesSent == data.size();
    }
    
    bool receiveData(std::vector<uint8_t>& data, int timeoutMs) {
        if (!initialized) return false;
        
        // Set up timeout using select
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(socket_fd, &readSet);
        
        timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        
        int ready = select(0, &readSet, nullptr, nullptr, &tv);
        if (ready <= 0) {
            return false; // Timeout or error
        }
        
        // Receive data
        data.resize(1024 * 1024); // 1MB max packet size
        sockaddr_in fromAddr{};
        int fromLen = sizeof(fromAddr);
        
        int bytesReceived = recvfrom(socket_fd, (char*)data.data(), data.size(), 0,
                                   (sockaddr*)&fromAddr, &fromLen);
        
        if (bytesReceived <= 0) {
            return false;
        }
        
        // Resize data to actual received size
        data.resize(bytesReceived);
        
        char fromAddrStr[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &fromAddr.sin_addr, fromAddrStr, INET_ADDRSTRLEN);
        std::cout << "Received " << bytesReceived << " bytes from " << fromAddrStr << ":" << ntohs(fromAddr.sin_port) << std::endl;
        
        return true;
    }
    
    void cleanup() {
        if (socket_fd != INVALID_SOCKET) {
            closesocket(socket_fd);
            socket_fd = INVALID_SOCKET;
        }
        
        WSACleanup();
        initialized = false;
    }
};

// Save binary data to file
void saveToFile(const std::vector<uint8_t>& data, const std::string& filename) {
    std::ofstream file(filename, std::ios::binary);
    if (file.is_open()) {
        file.write((char*)data.data(), data.size());
        file.close();
        std::cout << "Saved " << data.size() << " bytes to " << filename << std::endl;
    } else {
        std::cerr << "Failed to open file: " << filename << std::endl;
    }
}

int main(int argc, char* argv[]) {
    std::cout << "PiPlayNow UDP Test Client" << std::endl;
    std::cout << "=========================" << std::endl;
    
    std::string serverAddress = "127.0.0.1";
    int serverPort = 8888;
    
    // Parse command line arguments
    if (argc > 1) serverAddress = argv[1];
    if (argc > 2) serverPort = std::stoi(argv[2]);
    
    // Initialize client
    TestClient client;
    if (!client.initialize(serverAddress, serverPort)) {
        std::cerr << "Failed to initialize client" << std::endl;
        return 1;
    }
    
    std::cout << "Connected to server at " << serverAddress << ":" << serverPort << std::endl;
    
    // Send connection request
    if (!client.sendConnectionRequest()) {
        std::cerr << "Failed to send connection request" << std::endl;
        return 1;
    }
    
    std::cout << "Connection request sent" << std::endl;
    std::cout << "Waiting for data..." << std::endl;
    
    // Receive frames
    int frameCount = 0;
    std::vector<uint8_t> receivedData;
    
    while (frameCount < 10) { // Receive up to 10 frames for testing
        if (client.receiveData(receivedData, 5000)) {
            // First 4 bytes should be the frame size
            if (receivedData.size() > 4) {
                uint32_t frameSize = *reinterpret_cast<uint32_t*>(receivedData.data());
                std::cout << "Frame " << frameCount << ": " << receivedData.size() << " bytes (reported size: " << frameSize << " bytes)" << std::endl;
                
                // Save frame data to file for inspection
                saveToFile(receivedData, "frame_" + std::to_string(frameCount) + ".h264");
                
                frameCount++;
            }
        } else {
            std::cout << "No data received within timeout" << std::endl;
        }
    }
    
    std::cout << "Test completed" << std::endl;
    return 0;
}
