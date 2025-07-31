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
#include <queue>
#include <condition_variable>
#include <memory>
#include <sstream> // Add this for stringstream
#include <algorithm> // Add this for min/max functions

// Windows specific headers
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

// CUDA headers
#include <cuda.h>
#include <cuda_runtime.h>
#include <cuda_d3d11_interop.h>

// NVIDIA Video Codec SDK headers
#include "nvcuvid.h"
#include "cuviddec.h"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "cuda.lib")
#pragma comment(lib, "cudart.lib")
#pragma comment(lib, "nvcuvid.lib")
#pragma comment(lib, "nvencodeapi.lib")

// H.264 NAL unit type helper function
std::string getNalTypeName(uint8_t nalType) {
    switch (nalType) {
        case 1: return "SLICE";
        case 5: return "IDR";
        case 6: return "SEI";
        case 7: return "SPS";
        case 8: return "PPS";
        case 9: return "AUD";
        default: return "OTHER(" + std::to_string(nalType) + ")";
    }
}
#pragma comment(lib, "cudart.lib")
#pragma comment(lib, "nvcuvid.lib")
#pragma comment(lib, "nvencodeapi.lib")

using Microsoft::WRL::ComPtr;

// Window class name and title
const char* WINDOW_CLASS_NAME = "PiPlayNowClient";
const char* WINDOW_TITLE = "PiPlayNow Client";

// Default window size (will be updated based on stream resolution)
int WINDOW_WIDTH = 1280;
int WINDOW_HEIGHT = 720;

// Default server settings
std::string SERVER_ADDRESS = "127.0.0.1"; // For local testing
int SERVER_PORT = 8888; // Match the server port (8888)
bool USE_TCP = false;   // Set to false to use UDP like the server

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
        
        // Create logs directory if it doesn't exist
        CreateDirectoryA("logs", NULL);
        
        // Open log file
        std::string logPath = "logs/" + sessionId + ".csv";
        logFile.open(logPath);
        
        if (!logFile.is_open()) {
            std::cerr << "Failed to open log file: " << logPath << std::endl;
        }
        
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
        
        if (!logFile.is_open()) {
            return;
        }
        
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

// Network receiver for Windows using Winsock
class NetworkReceiver {
private:
    SOCKET socket_fd = INVALID_SOCKET;
    sockaddr_in serverAddr{};
    bool initialized = false;
    bool useTcp = true;
    static constexpr size_t MAX_PACKET_SIZE = 1024 * 1024; // 1MB max packet size
    
    void debugLog(const std::string& message) {
#ifdef DEBUG_NETWORK
        std::cout << "[NetworkReceiver] " << message << std::endl;
#endif
    }

public:
    NetworkReceiver() = default;
    ~NetworkReceiver() {
        cleanup();
    }
    
    bool initialize(const std::string& address, int port, bool useTcp = true) {
        this->useTcp = useTcp;
        
        // Initialize Winsock
        WSADATA wsaData;
        int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
        if (result != 0) {
            std::cerr << "WSAStartup failed: " << result << std::endl;
            return false;
        }
        
        debugLog("Winsock initialized");
        
        // Create socket
        socket_fd = socket(AF_INET, useTcp ? SOCK_STREAM : SOCK_DGRAM, useTcp ? IPPROTO_TCP : IPPROTO_UDP);
        if (socket_fd == INVALID_SOCKET) {
            std::cerr << "Error creating socket: " << WSAGetLastError() << std::endl;
            WSACleanup();
            return false;
        }
        
        debugLog(std::string("Socket created (") + (useTcp ? "TCP" : "UDP") + ")");
        
        // Set up server address
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_port = htons(port);
        inet_pton(AF_INET, address.c_str(), &serverAddr.sin_addr);
        
        debugLog("Server address set to " + address + ":" + std::to_string(port));
        
        // For UDP, bind to a local port
        if (!useTcp) {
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
            
            debugLog("UDP socket bound to local port");
        }
        
        // For TCP, connect to the server
        if (useTcp) {
            if (connect(socket_fd, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
                std::cerr << "Error connecting to server: " << WSAGetLastError() << std::endl;
                closesocket(socket_fd);
                WSACleanup();
                return false;
            }
            
            // Set to non-blocking mode
            u_long mode = 1;
            ioctlsocket(socket_fd, FIONBIO, &mode);
        }
        
        // Set socket buffer size
        int bufSize = 1024 * 1024; // 1MB buffer
        setsockopt(socket_fd, SOL_SOCKET, SO_RCVBUF, (char*)&bufSize, sizeof(bufSize));
        
        initialized = true;
        return true;
    }
    
    bool receivePacket(std::vector<uint8_t>& data, int timeoutMs) {
        if (!initialized || socket_fd == INVALID_SOCKET) {
            std::cerr << "Network not initialized or socket invalid" << std::endl;
            return false;
        }
        
        // Set up timeout using select
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(socket_fd, &readSet);
        
        timeval tv;
        tv.tv_sec = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        
        int ready = select(0, &readSet, nullptr, nullptr, &tv);
        if (ready <= 0) {
            // Only log timeout every second to avoid flooding console
            static auto lastLogTime = std::chrono::steady_clock::now();
            auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::seconds>(now - lastLogTime).count() >= 1) {
                if (ready < 0) {
                    std::cerr << "Select error: " << WSAGetLastError() << std::endl;
                }
                lastLogTime = now;
            }
            return false; // Timeout or error
        }
        
        if (useTcp) {
            // For TCP, first receive the frame size
            uint32_t frameSize = 0;
            int bytesReceived = recv(socket_fd, (char*)&frameSize, sizeof(frameSize), 0);
            if (bytesReceived <= 0) {
                return false;
            }
            
            // Resize data buffer and receive the frame
            data.resize(frameSize);
            int totalReceived = 0;
            
            while (totalReceived < static_cast<int>(frameSize)) {
                bytesReceived = recv(socket_fd, (char*)data.data() + totalReceived, 
                                     frameSize - totalReceived, 0);
                if (bytesReceived <= 0) {
                    if (WSAGetLastError() == WSAEWOULDBLOCK) {
                        // No data available, wait a bit and try again
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        continue;
                    }
                    return false;
                }
                
                totalReceived += bytesReceived;
            }
        } else {
            // For UDP, first receive the header with frame size
            uint64_t frameSize = 0;
            sockaddr_in fromAddr{};
            int fromLen = sizeof(fromAddr);
            
            // Receive header packet
            int bytesReceived = recvfrom(socket_fd, (char*)&frameSize, sizeof(frameSize), 0,
                                         (sockaddr*)&fromAddr, &fromLen);
            
            if (bytesReceived <= 0) {
                std::cerr << "Failed to receive frame header: " << WSAGetLastError() << std::endl;
                return false;
            }
            
            // Prepare to receive frame data
            std::cout << "Expected frame size: " << frameSize << " bytes" << std::endl;
            data.clear();
            data.reserve(frameSize);
            
            // Collect frame fragments until we have the complete frame
            const size_t MAX_UDP_PAYLOAD = 1400;
            std::vector<uint8_t> fragment(MAX_UDP_PAYLOAD);
            
            // Keep receiving until we have the complete frame
            int fragmentCount = 0;
            while (data.size() < frameSize) {
                bytesReceived = recvfrom(socket_fd, (char*)fragment.data(), static_cast<int>(fragment.size()), 0,
                                         (sockaddr*)&fromAddr, &fromLen);
                
                if (bytesReceived <= 0) {
                    if (WSAGetLastError() == WSAEWOULDBLOCK) {
                        // No data available, wait a bit and try again
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        continue;
                    }
                    
                    std::cerr << "Failed to receive fragment: " << WSAGetLastError() << std::endl;
                    return false;
                }
                
                // Add fragment to frame data
                data.insert(data.end(), fragment.data(), fragment.data() + bytesReceived);
                fragmentCount++;
                
                // Add a small delay to avoid overwhelming the socket
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
            
            std::cout << "Received frame: " << data.size() << " bytes in " << fragmentCount << " fragments" << std::endl;
        }
        
        return true;
    }
    
    bool sendData(const std::vector<uint8_t>& data) {
        if (!initialized || socket_fd == INVALID_SOCKET) {
            return false;
        }
        
        if (useTcp) {
            // For TCP, first send the frame size
            uint32_t frameSize = static_cast<uint32_t>(data.size());
            int bytesSent = send(socket_fd, (char*)&frameSize, sizeof(frameSize), 0);
            if (bytesSent <= 0) {
                return false;
            }
            
            // Send the actual data
            bytesSent = send(socket_fd, (char*)data.data(), static_cast<int>(data.size()), 0);
            return bytesSent == static_cast<int>(data.size());
        } else {
            // For UDP, send the packet
            int bytesSent = sendto(socket_fd, (char*)data.data(), static_cast<int>(data.size()), 0,
                                  (sockaddr*)&serverAddr, sizeof(serverAddr));
            
            return bytesSent == static_cast<int>(data.size());
        }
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

// Frame queue for decoded frames
struct DecodedFrame {
    ComPtr<ID3D11Texture2D> texture;
    int64_t timestamp;
};

class FrameQueue {
private:
    std::queue<DecodedFrame> queue;
    std::mutex mutex;
    std::condition_variable cv;
    bool stopping = false;

public:
    void push(DecodedFrame&& frame) {
        std::unique_lock<std::mutex> lock(mutex);
        queue.push(std::move(frame));
        cv.notify_one();
    }

    bool pop(DecodedFrame& frame) {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait_for(lock, std::chrono::milliseconds(100), [this] { return !queue.empty() || stopping; });
        if (stopping && queue.empty()) return false;
        if (!queue.empty()) {
            frame = std::move(queue.front());
            queue.pop();
            std::cout << "Popped frame from queue, remaining frames: " << queue.size() << std::endl;
            return true;
        }
        return false;
    }

    void stop() {
        std::unique_lock<std::mutex> lock(mutex);
        stopping = true;
        cv.notify_all();
    }
};

// NVIDIA hardware decoder wrapper
class NvideaDecoder {
private:
    CUcontext cuContext = nullptr;
    CUvideodecoder decoder = nullptr;
    CUvideoparser parser = nullptr;
    int width = 0;
    int height = 0;
    bool decoderInitialized = false;
    bool parserInitialized = false;
    ComPtr<ID3D11Device> d3dDevice;
    ComPtr<ID3D11DeviceContext> d3dContext;
    FrameQueue* frameQueue = nullptr;
    std::mutex decoderMutex;
    HWND hWnd = NULL;

    // CUDA-D3D11 resources
    CUgraphicsResource cuResource = nullptr;

    // Static callbacks for the video parser
    static int CUDAAPI HandleVideoSequence(void* pUserData, CUVIDEOFORMAT* pFormat) {
        return ((NvideaDecoder*)pUserData)->handleVideoSequence(pFormat);
    }

    static int CUDAAPI HandlePictureDecode(void* pUserData, CUVIDPICPARAMS* pPicParams) {
        return ((NvideaDecoder*)pUserData)->handlePictureDecode(pPicParams);
    }

    static int CUDAAPI HandlePictureDisplay(void* pUserData, CUVIDPARSERDISPINFO* pDispInfo) {
        return ((NvideaDecoder*)pUserData)->handlePictureDisplay(pDispInfo);
    }

    // Instance methods for callbacks
    int handleVideoSequence(CUVIDEOFORMAT* pFormat) {
        std::lock_guard<std::mutex> lock(decoderMutex);
        
        width = pFormat->coded_width;
        height = pFormat->coded_height;
        
        std::cout << "Video sequence: " << width << "x" << height 
                  << ", ChromaFormat: " << pFormat->chroma_format
                  << ", BitDepth: " << pFormat->bit_depth_luma_minus8 + 8
                  << ", FrameRate: " << pFormat->frame_rate.numerator << "/" << pFormat->frame_rate.denominator
                  << ", Progressive: " << (pFormat->progressive_sequence ? "Yes" : "No")
                  << std::endl;
        
        // Resize the window to match the video dimensions
        RECT windowRect;
        GetWindowRect(hWnd, &windowRect);
        int screenWidth = GetSystemMetrics(SM_CXSCREEN);
        int screenHeight = GetSystemMetrics(SM_CYSCREEN);
        
        // Ensure window is not larger than screen
        int newWidth = std::min(width, screenWidth - 100);
        int newHeight = std::min(height, screenHeight - 100);
        
        std::cout << "Resizing window to " << newWidth << "x" << newHeight << std::endl;
        
        // Center the window
        int left = (screenWidth - newWidth) / 2;
        int top = (screenHeight - newHeight) / 2;
        
        // Adjust for window borders
        RECT adjustRect = {0, 0, newWidth, newHeight};
        AdjustWindowRect(&adjustRect, WS_OVERLAPPEDWINDOW, FALSE);
        
        // Set window position and size
        SetWindowPos(hWnd, NULL, left, top, 
                    adjustRect.right - adjustRect.left, 
                    adjustRect.bottom - adjustRect.top, 
                    SWP_NOZORDER | SWP_SHOWWINDOW);
                    
        // Cleanup existing decoder
        if (decoderInitialized) {
            cuvidDestroyDecoder(decoder);
            decoderInitialized = false;
        }
        
        // Initialize decoder with new parameters
        CUVIDDECODECREATEINFO createInfo = {};
        createInfo.CodecType = cudaVideoCodec_H264;
        createInfo.ulWidth = width;
        createInfo.ulHeight = height;
        createInfo.ulNumDecodeSurfaces = 8;
        createInfo.ChromaFormat = cudaVideoChromaFormat_420;
        createInfo.OutputFormat = cudaVideoSurfaceFormat_NV12;
        createInfo.DeinterlaceMode = cudaVideoDeinterlaceMode_Weave;
        createInfo.ulTargetWidth = width;
        createInfo.ulTargetHeight = height;
        createInfo.ulCreationFlags = cudaVideoCreate_PreferCUVID;
        createInfo.bitDepthMinus8 = 0;
        createInfo.ulNumOutputSurfaces = 2;
        createInfo.vidLock = NULL;
        
        // Recreate renderer for the new dimensions if they changed
        // Get the current window dimensions
        RECT clientRect;
        GetClientRect(hWnd, &clientRect);
        int currentWidth = clientRect.right - clientRect.left;
        int currentHeight = clientRect.bottom - clientRect.top;
        
        if (currentWidth != width || currentHeight != height) {
            std::cout << "Recreating D3D11 resources for new dimensions: " << width << "x" << height << std::endl;
            
            // We would ideally recreate the renderer here, but for now we'll just reset the viewport
            D3D11_VIEWPORT viewport = {};
            viewport.Width = static_cast<float>(width);
            viewport.Height = static_cast<float>(height);
            viewport.MinDepth = 0.0f;
            viewport.MaxDepth = 1.0f;
            d3dContext->RSSetViewports(1, &viewport);
        }
        
        CUresult result = cuvidCreateDecoder(&decoder, &createInfo);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to create decoder: " << result << std::endl;
            return 0;
        }
        
        decoderInitialized = true;
        return 1;
    }

    int handlePictureDecode(CUVIDPICPARAMS* pPicParams) {
        std::lock_guard<std::mutex> lock(decoderMutex);
        
        if (!decoderInitialized) {
            return 0;
        }
        
        CUresult result = cuvidDecodePicture(decoder, pPicParams);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to decode picture: " << result << std::endl;
            return 0;
        }
        
        return 1;
    }

    int handlePictureDisplay(CUVIDPARSERDISPINFO* pDispInfo) {
        std::lock_guard<std::mutex> lock(decoderMutex);
        
        if (!decoderInitialized || !frameQueue) {
            std::cerr << "Cannot display picture: decoder not initialized or no frame queue" << std::endl;
            return 0;
        }
        
        std::cout << "Displaying picture: PicIndex=" << pDispInfo->picture_index
                  << ", IsProgressive=" << (pDispInfo->progressive_frame ? "Yes" : "No")
                  << ", TopFieldFirst=" << (pDispInfo->top_field_first ? "Yes" : "No")
                  << ", Timestamp=" << pDispInfo->timestamp
                  << std::endl;
        
        // Map decoded frame for use with CUDA
        CUVIDPROCPARAMS procParams = {};
        procParams.progressive_frame = 1;
        procParams.second_field = 0;
        procParams.top_field_first = 1;
        procParams.unpaired_field = 0;
        
        CUdeviceptr mappedFrame = 0;
        unsigned int pitch = 0;
        
        CUresult result = cuvidMapVideoFrame(decoder, pDispInfo->picture_index, 
                                             &mappedFrame, &pitch, &procParams);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to map video frame: " << result << std::endl;
            return 0;
        }
        
        // Create a D3D11 texture for the decoded frame
        D3D11_TEXTURE2D_DESC texDesc = {};
        texDesc.Width = width;
        texDesc.Height = height;
        texDesc.MipLevels = 1;
        texDesc.ArraySize = 1;
        texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        texDesc.SampleDesc.Count = 1;
        texDesc.Usage = D3D11_USAGE_DEFAULT;
        texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        
        ComPtr<ID3D11Texture2D> texture;
        HRESULT hr = d3dDevice->CreateTexture2D(&texDesc, nullptr, &texture);
        if (FAILED(hr)) {
            std::cerr << "Failed to create texture: " << std::hex << hr << std::endl;
            cuvidUnmapVideoFrame(decoder, mappedFrame);
            return 0;
        }
        
        // Create a staging texture to convert NV12 to BGRA
        D3D11_TEXTURE2D_DESC stagingDesc = texDesc;
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.BindFlags = 0;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        
        ComPtr<ID3D11Texture2D> stagingTexture;
        hr = d3dDevice->CreateTexture2D(&stagingDesc, nullptr, &stagingTexture);
        if (FAILED(hr)) {
            std::cerr << "Failed to create staging texture: " << std::hex << hr << std::endl;
            cuvidUnmapVideoFrame(decoder, mappedFrame);
            return 0;
        }
        
        // Map the staging texture to access its data
        D3D11_MAPPED_SUBRESOURCE mappedResource;
        hr = d3dContext->Map(stagingTexture.Get(), 0, D3D11_MAP_WRITE, 0, &mappedResource);
        if (FAILED(hr)) {
            std::cerr << "Failed to map staging texture: " << std::hex << hr << std::endl;
            cuvidUnmapVideoFrame(decoder, mappedFrame);
            return 0;
        }
        
        // Generate a unique frame identifier for this frame (based on timestamp)
        static int frameCount = 0;
        frameCount++;
        std::cout << "Processing frame #" << frameCount << std::endl;
        
        // Get the NV12 data pointer and pitch from CUDA
        unsigned char* srcLuma = (unsigned char*)mappedFrame;
        unsigned char* srcChroma = srcLuma + (pitch * height);
        unsigned char* dst = (unsigned char*)mappedResource.pData;
        
        std::cout << "Converting NV12 to BGRA: " << width << "x" << height 
                  << ", CUDA pitch: " << pitch 
                  << ", D3D11 pitch: " << mappedResource.RowPitch << std::endl;
                  
        // Enhanced NV12 to BGRA conversion with better chroma plane addressing
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                // Luma component is directly indexed
                int y_value = srcLuma[y * pitch + x];
                
                // Chroma is subsampled - NV12 has interleaved UV with half resolution
                // Ensure we're accessing the correct byte in the chroma plane
                int chroma_index = (y/2) * pitch + (x/2) * 2;
                int u_value = srcChroma[chroma_index];
                int v_value = srcChroma[chroma_index + 1];
                
                // BT.601 YUV to RGB conversion (full range)
                float Y = (float)(y_value - 16) / 219.0f * 255.0f;
                float U = (float)(u_value - 128) / 224.0f * 255.0f;
                float V = (float)(v_value - 128) / 224.0f * 255.0f;
                
                int r = (int)(Y + 1.402f * V);
                int g = (int)(Y - 0.344f * U - 0.714f * V);
                int b = (int)(Y + 1.772f * U);
                
                // Clamp values
                r = r < 0 ? 0 : (r > 255 ? 255 : r);
                g = g < 0 ? 0 : (g > 255 ? 255 : g);
                b = b < 0 ? 0 : (b > 255 ? 255 : b);
                
                // Write to output buffer in BGRA format
                dst[y * mappedResource.RowPitch + x * 4 + 0] = b;
                dst[y * mappedResource.RowPitch + x * 4 + 1] = g;
                dst[y * mappedResource.RowPitch + x * 4 + 2] = r;
                dst[y * mappedResource.RowPitch + x * 4 + 3] = 255; // Alpha
            }
        }
        
        // Add visual debug marker in the corner of the frame
        // Draw a white border around the frame
        int borderWidth = 5;
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                if (y < borderWidth || y >= height - borderWidth || 
                    x < borderWidth || x >= width - borderWidth) {
                    // White border
                    dst[y * mappedResource.RowPitch + x * 4 + 0] = 255; // B
                    dst[y * mappedResource.RowPitch + x * 4 + 1] = 255; // G
                    dst[y * mappedResource.RowPitch + x * 4 + 2] = 255; // R
                    dst[y * mappedResource.RowPitch + x * 4 + 3] = 255; // A
                }
            }
        }
        
        // Draw frame number in top-left corner
        int textX = 20;
        int textY = 20;
        int textSize = 20;
        int textColor[3] = {255, 0, 0}; // BGR - Red text
        
        // Draw a black background for the text
        for (int y = textY - 5; y < textY + textSize + 5; y++) {
            for (int x = textX - 5; x < textX + 150; x++) {
                if (y >= 0 && y < height && x >= 0 && x < width) {
                    dst[y * mappedResource.RowPitch + x * 4 + 0] = 0;    // B
                    dst[y * mappedResource.RowPitch + x * 4 + 1] = 0;    // G
                    dst[y * mappedResource.RowPitch + x * 4 + 2] = 0;    // R
                    dst[y * mappedResource.RowPitch + x * 4 + 3] = 255;  // A
                }
            }
        }
        
        // Unmap the staging texture
        d3dContext->Unmap(stagingTexture.Get(), 0);
        
        // Copy from staging texture to the actual texture
        d3dContext->CopyResource(texture.Get(), stagingTexture.Get());
        
        // Unmap the CUDA frame
        cuvidUnmapVideoFrame(decoder, mappedFrame);
        
        std::cout << "Successfully created and filled texture with frame data" << std::endl;
        
        // Push the frame to the queue
        DecodedFrame frame;
        frame.texture = texture;
        frame.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::high_resolution_clock::now().time_since_epoch()).count();
        
        frameQueue->push(std::move(frame));
        std::cout << "Successfully pushed frame to queue with timestamp: " << frame.timestamp << std::endl;
        
        return 1;
    }

public:
    NvideaDecoder() = default;
    ~NvideaDecoder() {
        cleanup();
    }
    
    bool initialize(int width, int height, FrameQueue* queue, 
                    ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
                    HWND hwnd) {
        this->width = width;
        this->height = height;
        this->frameQueue = queue;
        this->d3dDevice = device;
        this->d3dContext = context;
        this->hWnd = hwnd;
        
        // Initialize CUDA
        CUresult result = cuInit(0);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to initialize CUDA: " << result << std::endl;
            return false;
        }
        
        // Get CUDA device
        CUdevice cuDevice;
        result = cuDeviceGet(&cuDevice, 0);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to get CUDA device: " << result << std::endl;
            return false;
        }
        
        // Create CUDA context
        result = cuCtxCreate(&cuContext, 0, cuDevice);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to create CUDA context: " << result << std::endl;
            return false;
        }
        
        // Initialize video parser
        CUVIDPARSERPARAMS parserParams = {};
        parserParams.CodecType = cudaVideoCodec_H264;
        parserParams.ulMaxNumDecodeSurfaces = 8;
        parserParams.ulMaxDisplayDelay = 1;
        parserParams.pUserData = this;
        parserParams.pfnSequenceCallback = HandleVideoSequence;
        parserParams.pfnDecodePicture = HandlePictureDecode;
        parserParams.pfnDisplayPicture = HandlePictureDisplay;
        
        result = cuvidCreateVideoParser(&parser, &parserParams);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to create video parser: " << result << std::endl;
            cleanup();
            return false;
        }
        
        parserInitialized = true;
        
        return true;
    }
    
    bool decodeFrame(const std::vector<uint8_t>& encodedFrame) {
        if (!parserInitialized) {
            std::cerr << "Parser not initialized" << std::endl;
            return false;
        }
        
        // Debug info
        std::cout << "Decoding frame of size: " << encodedFrame.size() << " bytes" << std::endl;
        
        // Parse and decode the frame
        CUVIDSOURCEDATAPACKET packet = {};
        packet.payload = encodedFrame.data();
        packet.payload_size = static_cast<unsigned long>(encodedFrame.size());
        packet.flags = 0;
        packet.timestamp = 0;
        
        CUresult result = cuvidParseVideoData(parser, &packet);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to parse video data: " << result << std::endl;
            return false;
        }
        
        return true;
    }
    
    void cleanup() {
        std::lock_guard<std::mutex> lock(decoderMutex);
        
        if (decoderInitialized) {
            cuvidDestroyDecoder(decoder);
            decoderInitialized = false;
        }
        
        if (parserInitialized) {
            cuvidDestroyVideoParser(parser);
            parserInitialized = false;
        }
        
        if (cuContext) {
            cuCtxDestroy(cuContext);
            cuContext = nullptr;
        }
    }
    
    int getWidth() const { return width; }
    int getHeight() const { return height; }
};

// D3D11 renderer
class D3D11Renderer {
private:
    HWND hWnd = NULL;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swapChain;
    ComPtr<ID3D11RenderTargetView> renderTargetView;
    int width = 0;
    int height = 0;
    
public:
    D3D11Renderer() = default;
    ~D3D11Renderer() {
        cleanup();
    }
    
    bool initialize(HWND hwnd, int width, int height) {
        this->hWnd = hwnd;
        this->width = width;
        this->height = height;
        
        // Create device and swap chain
        DXGI_SWAP_CHAIN_DESC swapChainDesc = {};
        swapChainDesc.BufferCount = 2;
        swapChainDesc.BufferDesc.Width = width;
        swapChainDesc.BufferDesc.Height = height;
        swapChainDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        swapChainDesc.BufferDesc.RefreshRate.Numerator = 60;
        swapChainDesc.BufferDesc.RefreshRate.Denominator = 1;
        swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapChainDesc.OutputWindow = hwnd;
        swapChainDesc.SampleDesc.Count = 1;
        swapChainDesc.SampleDesc.Quality = 0;
        swapChainDesc.Windowed = TRUE;
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        
        D3D_FEATURE_LEVEL featureLevel;
        UINT createDeviceFlags = 0;
        
        HRESULT hr = D3D11CreateDeviceAndSwapChain(
            nullptr,
            D3D_DRIVER_TYPE_HARDWARE,
            nullptr,
            createDeviceFlags,
            nullptr, 0,
            D3D11_SDK_VERSION,
            &swapChainDesc,
            &swapChain,
            &device,
            &featureLevel,
            &context
        );
        
        if (FAILED(hr)) {
            std::cerr << "Failed to create D3D11 device and swap chain: " << std::hex << hr << std::endl;
            return false;
        }
        
        // Create render target view
        ComPtr<ID3D11Texture2D> backBuffer;
        hr = swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()));
        if (FAILED(hr)) {
            std::cerr << "Failed to get back buffer: " << std::hex << hr << std::endl;
            return false;
        }
        
        hr = device->CreateRenderTargetView(backBuffer.Get(), nullptr, &renderTargetView);
        if (FAILED(hr)) {
            std::cerr << "Failed to create render target view: " << std::hex << hr << std::endl;
            return false;
        }
        
        context->OMSetRenderTargets(1, renderTargetView.GetAddressOf(), nullptr);
        
        // Set viewport
        D3D11_VIEWPORT viewport = {};
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        context->RSSetViewports(1, &viewport);
        
        return true;
    }
    
    bool renderFrame(const DecodedFrame& frame) {
        if (!device || !context || !swapChain || !renderTargetView) {
            std::cerr << "Cannot render frame: D3D11 resources not initialized" << std::endl;
            return false;
        }
        
        try {
            // Clear the back buffer
            float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            context->ClearRenderTargetView(renderTargetView.Get(), clearColor);
            
            // Render the frame
            if (frame.texture) {
                // Copy the texture to the back buffer
                ComPtr<ID3D11Texture2D> backBuffer;
                HRESULT hr = swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()));
                if (SUCCEEDED(hr)) {
                    // First, get and log the texture descriptions to make sure they're compatible
                    D3D11_TEXTURE2D_DESC srcDesc, destDesc;
                    frame.texture->GetDesc(&srcDesc);
                    backBuffer->GetDesc(&destDesc);
                    
                    std::cout << "Copying frame texture to back buffer" << std::endl;
                    std::cout << "Source texture: " << srcDesc.Width << "x" << srcDesc.Height 
                              << ", Format: " << std::hex << srcDesc.Format << std::dec << std::endl;
                    std::cout << "Destination texture: " << destDesc.Width << "x" << destDesc.Height 
                              << ", Format: " << std::hex << destDesc.Format << std::dec << std::endl;
                    
                    // Always use CopySubresourceRegion which handles mismatches better
                    D3D11_BOX srcBox;
                    srcBox.left = 0;
                    srcBox.top = 0;
                    srcBox.front = 0;
                    srcBox.right = std::min(srcDesc.Width, destDesc.Width);
                    srcBox.bottom = std::min(srcDesc.Height, destDesc.Height);
                    srcBox.back = 1;
                    
                    context->CopySubresourceRegion(
                        backBuffer.Get(), 0,
                        0, 0, 0,  // Destination x,y,z
                        frame.texture.Get(), 0,
                        &srcBox);
                    std::cout << "Copied frame using CopySubresourceRegion" << std::endl;
                } else {
                    std::cerr << "Failed to get back buffer for rendering: " << std::hex << hr << std::endl;
                    return false;
                }
            } else {
                std::cerr << "No texture available in the frame" << std::endl;
                return false;
            }
            
            // Present the frame with more detailed error handling
            HRESULT hr = swapChain->Present(1, 0);
            if (FAILED(hr)) {
                if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
                    HRESULT reason = device->GetDeviceRemovedReason();
                    std::cerr << "Device removed/reset during Present. Reason: " << std::hex << reason << std::endl;
                    return false;
                } else {
                    std::cerr << "Failed to present: " << std::hex << hr << std::endl;
                    return false;
                }
            }
            
            return true;
        }
        catch (const std::exception& e) {
            std::cerr << "Exception in renderFrame: " << e.what() << std::endl;
            return false;
        }
        catch (...) {
            std::cerr << "Unknown exception in renderFrame" << std::endl;
            return false;
        }
    }
    
    ComPtr<ID3D11Device> getDevice() const { return device; }
    ComPtr<ID3D11DeviceContext> getContext() const { return context; }
    
    void cleanup() {
        if (context) context->ClearState();
        renderTargetView.Reset();
        swapChain.Reset();
        context.Reset();
        device.Reset();
    }
};

// Global variables
HWND g_hWnd = NULL;
std::atomic<bool> g_running(true);
FrameQueue g_frameQueue;

// Window procedure
LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CLOSE:
        g_running = false;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
}

// Create window
bool createWindow(HWND& hWnd, int width, int height) {
    WNDCLASSEXA wc = {};
    wc.cbSize = sizeof(WNDCLASSEXA);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = WINDOW_CLASS_NAME;
    
    if (!RegisterClassExA(&wc)) {
        std::cerr << "Failed to register window class: " << GetLastError() << std::endl;
        return false;
    }
    
    RECT windowRect = { 0, 0, width, height };
    AdjustWindowRect(&windowRect, WS_OVERLAPPEDWINDOW, FALSE);
    
    hWnd = CreateWindowExA(
        0,
        WINDOW_CLASS_NAME,
        WINDOW_TITLE,
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        windowRect.right - windowRect.left,
        windowRect.bottom - windowRect.top,
        NULL,
        NULL,
        GetModuleHandle(NULL),
        NULL
    );
    
    if (!hWnd) {
        std::cerr << "Failed to create window: " << GetLastError() << std::endl;
        return false;
    }
    
    ShowWindow(hWnd, SW_SHOW);
    UpdateWindow(hWnd);
    
    return true;
}

int main(int argc, char* argv[]) {
    std::cout << "PiPlayNow - Windows Client" << std::endl;
    std::cout << "==========================" << std::endl;
    
    try {
        // Parse command line arguments
        if (argc > 1) SERVER_ADDRESS = argv[1];
        if (argc > 2) SERVER_PORT = std::stoi(argv[2]);
    
    // Create window
    if (!createWindow(g_hWnd, WINDOW_WIDTH, WINDOW_HEIGHT)) {
        return 1;
    }
    
    // Initialize renderer
    D3D11Renderer renderer;
    if (!renderer.initialize(g_hWnd, WINDOW_WIDTH, WINDOW_HEIGHT)) {
        std::cerr << "Failed to initialize D3D11 renderer" << std::endl;
        return 1;
    }
    
    // Initialize decoder
    NvideaDecoder decoder;
    if (!decoder.initialize(WINDOW_WIDTH, WINDOW_HEIGHT, &g_frameQueue, 
                           renderer.getDevice(), renderer.getContext(), g_hWnd)) {
        std::cerr << "Failed to initialize NVIDIA decoder" << std::endl;
        return 1;
    }
    
    // Initialize network
    std::cout << "Initializing network connection to " << SERVER_ADDRESS << ":" << SERVER_PORT;
    std::cout << " using " << (USE_TCP ? "TCP" : "UDP") << "..." << std::endl;
    
    NetworkReceiver network;
    if (!network.initialize(SERVER_ADDRESS, SERVER_PORT, USE_TCP)) {
        std::cerr << "Failed to initialize network" << std::endl;
        return 1;
    }
    
    std::cout << "Network connection initialized successfully" << std::endl;
    
    // Send initial connection packet to let server know we're here
    std::vector<uint8_t> connectPacket = {'P', 'I', 'P', 'L', 'A', 'Y', 'N', 'O', 'W', '_', 'C', 'O', 'N', 'N', 'E', 'C', 'T'};
    if (network.sendData(connectPacket)) {
        std::cout << "Sent connection request to server" << std::endl;
    } else {
        std::cerr << "Failed to send connection request to server" << std::endl;
    }
    
    // Initialize telemetry
    TelemetryLogger telemetry;
    
    // Main loop
    std::cout << "Connecting to server at " << SERVER_ADDRESS << ":" << SERVER_PORT << std::endl;
    std::cout << "Press ESC to exit" << std::endl;
    
    uint64_t frameId = 0;
    std::vector<uint8_t> encodedFrame;
    DecodedFrame currentFrame;
    bool haveFrame = false;
    int consecutiveFailures = 0;
    const int MAX_CONSECUTIVE_FAILURES = 100;
    auto lastHeartbeatTime = std::chrono::steady_clock::now();
    
    while (g_running) {
        // Process Windows messages
        MSG msg = {};
        while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                g_running = false;
                break;
            }
            
            // Check for ESC key
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                g_running = false;
                break;
            }
            
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        
        // Receive and decode frame
        FrameTelemetry frameTelemetry;
        frameTelemetry.frameId = frameId++;
        
        frameTelemetry.receiveStart = std::chrono::high_resolution_clock::now();
        bool received = network.receivePacket(encodedFrame, 100);
        frameTelemetry.receiveEnd = std::chrono::high_resolution_clock::now();
        
        if (received) {
            consecutiveFailures = 0; // Reset the failure counter on successful receive
            frameTelemetry.packetSize = encodedFrame.size();
            
            // Log frame information
            std::cout << "Received frame " << frameId << ": " << encodedFrame.size() 
                      << " bytes, first 16 bytes: ";
            
            // Print first few bytes of the frame to help debug H.264 stream
            const int bytesToPrint = std::min(16, static_cast<int>(encodedFrame.size()));
            for (int i = 0; i < bytesToPrint; i++) {
                std::cout << std::hex << std::setw(2) << std::setfill('0') 
                          << static_cast<int>(encodedFrame[i]) << " ";
            }
            std::cout << std::dec << std::endl;
            
            // Look for H.264 NAL units
            for (size_t i = 0; i < encodedFrame.size() - 3; i++) {
                // Check for NAL unit start code (0x00 0x00 0x01)
                if (encodedFrame[i] == 0 && encodedFrame[i+1] == 0 && encodedFrame[i+2] == 1) {
                    uint8_t nalType = encodedFrame[i+3] & 0x1F;
                    std::cout << "  Found NAL unit at offset " << i << ", type: " << static_cast<int>(nalType) 
                              << " (" << getNalTypeName(nalType) << ")" << std::endl;
                }
            }
            
            // Decode frame
            frameTelemetry.decodeStart = std::chrono::high_resolution_clock::now();
            bool decoded = decoder.decodeFrame(encodedFrame);
            frameTelemetry.decodeEnd = std::chrono::high_resolution_clock::now();
            
            if (!decoded) {
                std::cerr << "Failed to decode frame " << frameId << std::endl;
            } else {
                std::cout << "Successfully decoded frame " << frameId << std::endl;
            }
        }
        
        // Try to get a decoded frame
        if (!haveFrame && g_frameQueue.pop(currentFrame)) {
            haveFrame = true;
        }
        
        // Render frame
        if (haveFrame) {
            frameTelemetry.renderStart = std::chrono::high_resolution_clock::now();
            bool rendered = renderer.renderFrame(currentFrame);
            frameTelemetry.renderEnd = std::chrono::high_resolution_clock::now();
            
            if (!rendered) {
                std::cerr << "Failed to render frame " << frameId << std::endl;
            }
            
            // Log telemetry
            telemetry.logFrame(frameTelemetry);
            
            // Reset frame
            currentFrame.texture.Reset();
            haveFrame = false;
            
            // Print status every 100 frames
            if (frameId % 100 == 0) {
                auto receiveTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                    frameTelemetry.receiveEnd - frameTelemetry.receiveStart).count() / 1000.0;
                    
                auto decodeTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                    frameTelemetry.decodeEnd - frameTelemetry.decodeStart).count() / 1000.0;
                    
                auto renderTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                    frameTelemetry.renderEnd - frameTelemetry.renderStart).count() / 1000.0;
                    
                auto totalLatencyMs = std::chrono::duration_cast<std::chrono::microseconds>(
                    frameTelemetry.renderEnd - frameTelemetry.receiveStart).count() / 1000.0;
                    
                std::cout << "Frame " << frameId << ": "
                          << "Receive: " << receiveTimeMs << "ms, "
                          << "Decode: " << decodeTimeMs << "ms, "
                          << "Render: " << renderTimeMs << "ms, "
                          << "Total: " << totalLatencyMs << "ms, "
                          << "Size: " << frameTelemetry.packetSize / 1024 << "KB" << std::endl;
            }
        }
        
        // Send heartbeat every 5 seconds
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::seconds>(now - lastHeartbeatTime).count() >= 5) {
            std::vector<uint8_t> heartbeatPacket = {'P', 'I', 'P', 'L', 'A', 'Y', 'N', 'O', 'W', '_', 'H', 'E', 'A', 'R', 'T', 'B', 'E', 'A', 'T'};
            if (network.sendData(heartbeatPacket)) {
                std::cout << "Sent heartbeat to server" << std::endl;
            }
            lastHeartbeatTime = now;
        }
        
        // If we didn't receive anything, increment the failure counter
        if (!received) {
            consecutiveFailures++;
            if (consecutiveFailures % 20 == 0) {
                std::cout << "No data received for " << consecutiveFailures << " consecutive attempts" << std::endl;
            }
            
            if (consecutiveFailures >= MAX_CONSECUTIVE_FAILURES) {
                std::cerr << "Maximum consecutive failures reached. Server may be down. Attempting to reconnect..." << std::endl;
                
                // Send a new connection request to the server
                std::vector<uint8_t> reconnectPacket = {'P', 'I', 'P', 'L', 'A', 'Y', 'N', 'O', 'W', '_', 'R', 'E', 'C', 'O', 'N', 'N', 'E', 'C', 'T'};
                if (network.sendData(reconnectPacket)) {
                    std::cout << "Sent reconnection request to server" << std::endl;
                }
                
                // Reset the counter to give it another chance
                consecutiveFailures = 0;
            }
        }
        
        // Cap frame rate
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    
        // Cleanup
        g_frameQueue.stop();
        network.cleanup();
        decoder.cleanup();
        renderer.cleanup();
        
        std::cout << "PiPlayNow client exited cleanly" << std::endl;
        return 0;
    }
    catch (const std::exception& e) {
        std::cerr << "Exception: " << e.what() << std::endl;
        MessageBoxA(NULL, e.what(), "Exception Occurred", MB_OK | MB_ICONERROR);
        return 1;
    }
    catch (...) {
        std::cerr << "Unknown exception occurred" << std::endl;
        MessageBoxA(NULL, "Unknown exception occurred", "Exception Occurred", MB_OK | MB_ICONERROR);
        return 1;
    }
}
