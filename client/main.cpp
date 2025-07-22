#include <iostream>
#include <chrono>
#include <thread>
#include <vector>
#include <mutex>
#include <atomic>
#include <fstream>
#include <string>
#include <ctime>
#include <iomanip>

// SDL for rendering
#include <SDL2/SDL.h>

// Network
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

// V4L2 for hardware decode (headers only, implementation would be more complex)
#include <linux/videodev2.h>
#include <fcntl.h>
#include <sys/ioctl.h>

// Telemetry
struct FrameTelemetry {
    uint64_t frameId;
    std::chrono::high_resolution_clock::time_point receiveStart;
    std::chrono::high_resolution_clock::time_point receiveEnd;
    std::chrono::high_resolution_clock::time_point decodeStart;
    std::chrono::high_resolution_clock::time_point decodeEnd;
    std::chrono::high_resolution_clock::time_point renderStart;
    std::chrono::high_resolution_clock::time_point renderEnd;
    size_t packetSize;
};

class TelemetryLogger {
private:
    std::ofstream logFile;
    std::mutex logMutex;
    std::string sessionId;

public:
    TelemetryLogger() {
        // Create session ID based on timestamp
        auto now = std::chrono::system_clock::now();
        auto in_time_t = std::chrono::system_clock::to_time_t(now);
        std::stringstream ss;
        ss << "session_" << std::put_time(std::localtime(&in_time_t), "%Y%m%d_%H%M%S");
        sessionId = ss.str();
        
        // Open log file
        logFile.open("logs/" + sessionId + ".csv");
        
        // Write CSV header
        logFile << "frameId,receiveStartMs,receiveTimeMs,decodeTimeMs,renderTimeMs,totalLatencyMs,packetSizeBytes\n";
    }
    
    ~TelemetryLogger() {
        if (logFile.is_open()) {
            logFile.close();
        }
    }
    
    void logFrame(const FrameTelemetry& telemetry) {
        std::lock_guard<std::mutex> lock(logMutex);
        
        auto receiveStartMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.receiveStart.time_since_epoch()).count() / 1000.0;
            
        auto receiveTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.receiveEnd - telemetry.receiveStart).count() / 1000.0;
            
        auto decodeTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.decodeEnd - telemetry.decodeStart).count() / 1000.0;
            
        auto renderTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.renderEnd - telemetry.renderStart).count() / 1000.0;
            
        auto totalLatencyMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.renderEnd - telemetry.receiveStart).count() / 1000.0;
        
        logFile << telemetry.frameId << ","
                << receiveStartMs << ","
                << receiveTimeMs << ","
                << decodeTimeMs << ","
                << renderTimeMs << ","
                << totalLatencyMs << ","
                << telemetry.packetSize << "\n";
        
        // Flush to ensure data is written in case of crash
        logFile.flush();
    }
};

// Network receiver
class NetworkReceiver {
private:
    int socket_fd = -1;
    struct sockaddr_in serverAddr{};
    bool initialized = false;
    static constexpr size_t MAX_PACKET_SIZE = 65536;

public:
    NetworkReceiver() = default;
    ~NetworkReceiver() {
        cleanup();
    }
    
    bool initialize(int port) {
        // Create socket
        socket_fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (socket_fd < 0) {
            std::cerr << "Error creating socket" << std::endl;
            return false;
        }
        
        // Set up server address
        memset(&serverAddr, 0, sizeof(serverAddr));
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_addr.s_addr = htonl(INADDR_ANY);
        serverAddr.sin_port = htons(port);
        
        // Bind socket
        if (bind(socket_fd, (struct sockaddr*)&serverAddr, sizeof(serverAddr)) < 0) {
            std::cerr << "Error binding socket to port " << port << std::endl;
            close(socket_fd);
            socket_fd = -1;
            return false;
        }
        
        // Set socket buffer size
        int bufSize = 1024 * 1024; // 1MB buffer
        setsockopt(socket_fd, SOL_SOCKET, SO_RCVBUF, &bufSize, sizeof(bufSize));
        
        // Set non-blocking mode
        int flags = fcntl(socket_fd, F_GETFL, 0);
        fcntl(socket_fd, F_SETFL, flags | O_NONBLOCK);
        
        initialized = true;
        return true;
    }
    
    bool receivePacket(std::vector<uint8_t>& data, int timeoutMs) {
        if (!initialized || socket_fd < 0) {
            return false;
        }
        
        // Set up timeout using select
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(socket_fd, &readSet);
        
        struct timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        
        int ready = select(socket_fd + 1, &readSet, nullptr, nullptr, &tv);
        if (ready <= 0) {
            return false; // Timeout or error
        }
        
        // Receive data
        data.resize(MAX_PACKET_SIZE);
        sockaddr_in clientAddr{};
        socklen_t clientAddrLen = sizeof(clientAddr);
        
        ssize_t bytesReceived = recvfrom(socket_fd, data.data(), data.size(), 0,
                                       (struct sockaddr*)&clientAddr, &clientAddrLen);
        
        if (bytesReceived <= 0) {
            return false;
        }
        
        // Resize data to actual received size
        data.resize(bytesReceived);
        return true;
    }
    
    void cleanup() {
        if (socket_fd >= 0) {
            close(socket_fd);
            socket_fd = -1;
        }
        initialized = false;
    }
};

// Placeholder for V4L2 hardware decoder
class VideoDecoder {
private:
    int width = 0;
    int height = 0;
    
public:
    VideoDecoder() = default;
    ~VideoDecoder() = default;
    
    bool initialize(int width, int height) {
        this->width = width;
        this->height = height;
        
        // In a real implementation, this would initialize V4L2 hardware decoder
        // For demonstration purposes, we'll just return true
        return true;
    }
    
    bool decodeFrame(const std::vector<uint8_t>& encodedFrame, std::vector<uint8_t>& rawFrame) {
        // In a real implementation, this would decode using V4L2 hardware
        // For demonstration, we'll just copy the data
        rawFrame = encodedFrame;
        
        // Simulate decoding time
        std::this_thread::sleep_for(std::chrono::milliseconds(9));
        
        return true;
    }
    
    int getWidth() const { return width; }
    int getHeight() const { return height; }
};

// SDL-based renderer
class Renderer {
private:
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    SDL_Texture* texture = nullptr;
    int width = 0;
    int height = 0;
    
public:
    Renderer() = default;
    ~Renderer() {
        cleanup();
    }
    
    bool initialize(int width, int height) {
        this->width = width;
        this->height = height;
        
        // Initialize SDL
        if (SDL_Init(SDL_INIT_VIDEO) < 0) {
            std::cerr << "SDL could not initialize! SDL_Error: " << SDL_GetError() << std::endl;
            return false;
        }
        
        // Create window
        window = SDL_CreateWindow("PiPlayNow Client", 
                                SDL_WINDOWPOS_UNDEFINED, 
                                SDL_WINDOWPOS_UNDEFINED,
                                width, height,
                                SDL_WINDOW_SHOWN);
        if (!window) {
            std::cerr << "Window could not be created! SDL_Error: " << SDL_GetError() << std::endl;
            return false;
        }
        
        // Create renderer
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED);
        if (!renderer) {
            std::cerr << "Renderer could not be created! SDL_Error: " << SDL_GetError() << std::endl;
            return false;
        }
        
        // Create texture
        texture = SDL_CreateTexture(renderer,
                                  SDL_PIXELFORMAT_ARGB8888,
                                  SDL_TEXTUREACCESS_STREAMING,
                                  width, height);
        if (!texture) {
            std::cerr << "Texture could not be created! SDL_Error: " << SDL_GetError() << std::endl;
            return false;
        }
        
        return true;
    }
    
    bool renderFrame(const std::vector<uint8_t>& frameData) {
        if (!texture || !renderer) {
            return false;
        }
        
        // Update texture with new frame data
        SDL_UpdateTexture(texture, nullptr, frameData.data(), width * 4);
        
        // Clear screen
        SDL_RenderClear(renderer);
        
        // Render texture
        SDL_RenderCopy(renderer, texture, nullptr, nullptr);
        
        // Update screen
        SDL_RenderPresent(renderer);
        
        return true;
    }
    
    void cleanup() {
        if (texture) {
            SDL_DestroyTexture(texture);
            texture = nullptr;
        }
        if (renderer) {
            SDL_DestroyRenderer(renderer);
            renderer = nullptr;
        }
        if (window) {
            SDL_DestroyWindow(window);
            window = nullptr;
        }
        SDL_Quit();
    }
};

int main() {
    std::cout << "PiPlayNow - Client Component" << std::endl;
    std::cout << "============================" << std::endl;
    
    // Create logs directory if it doesn't exist
    system("mkdir -p logs");
    
    // Configuration
    const int PORT = 5000;
    const int WIDTH = 1920;
    const int HEIGHT = 1080;
    
    // Initialize components
    NetworkReceiver networkReceiver;
    if (!networkReceiver.initialize(PORT)) {
        std::cerr << "Failed to initialize network receiver" << std::endl;
        return 1;
    }
    
    VideoDecoder videoDecoder;
    if (!videoDecoder.initialize(WIDTH, HEIGHT)) {
        std::cerr << "Failed to initialize video decoder" << std::endl;
        return 1;
    }
    
    Renderer renderer;
    if (!renderer.initialize(WIDTH, HEIGHT)) {
        std::cerr << "Failed to initialize renderer" << std::endl;
        return 1;
    }
    
    TelemetryLogger telemetryLogger;
    
    // Main loop
    std::cout << "Starting client loop. Press Ctrl+C to exit." << std::endl;
    
    uint64_t frameId = 0;
    std::vector<uint8_t> encodedFrame;
    std::vector<uint8_t> rawFrame;
    bool quit = false;
    
    while (!quit) {
        // Handle SDL events
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) {
                quit = true;
            }
        }
        
        FrameTelemetry telemetry;
        telemetry.frameId = frameId++;
        
        // Receive frame
        telemetry.receiveStart = std::chrono::high_resolution_clock::now();
        bool receiveSuccess = networkReceiver.receivePacket(encodedFrame, 100);
        telemetry.receiveEnd = std::chrono::high_resolution_clock::now();
        
        if (!receiveSuccess) {
            continue;
        }
        
        // Decode frame
        telemetry.decodeStart = std::chrono::high_resolution_clock::now();
        bool decodeSuccess = videoDecoder.decodeFrame(encodedFrame, rawFrame);
        telemetry.decodeEnd = std::chrono::high_resolution_clock::now();
        
        if (!decodeSuccess) {
            std::cerr << "Failed to decode frame " << frameId << std::endl;
            continue;
        }
        
        // Render frame
        telemetry.renderStart = std::chrono::high_resolution_clock::now();
        bool renderSuccess = renderer.renderFrame(rawFrame);
        telemetry.renderEnd = std::chrono::high_resolution_clock::now();
        
        if (!renderSuccess) {
            std::cerr << "Failed to render frame " << frameId << std::endl;
            continue;
        }
        
        // Log telemetry
        telemetry.packetSize = encodedFrame.size();
        telemetryLogger.logFrame(telemetry);
        
        // Print status every 100 frames
        if (frameId % 100 == 0) {
            auto receiveTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.receiveEnd - telemetry.receiveStart).count() / 1000.0;
                
            auto decodeTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.decodeEnd - telemetry.decodeStart).count() / 1000.0;
                
            auto renderTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.renderEnd - telemetry.renderStart).count() / 1000.0;
                
            auto totalLatencyMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.renderEnd - telemetry.receiveStart).count() / 1000.0;
                
            std::cout << "Frame " << frameId << ": "
                      << "Receive: " << receiveTimeMs << "ms, "
                      << "Decode: " << decodeTimeMs << "ms, "
                      << "Render: " << renderTimeMs << "ms, "
                      << "Total: " << totalLatencyMs << "ms, "
                      << "Size: " << encodedFrame.size() / 1024 << "KB" << std::endl;
        }
    }
    
    return 0;
}
