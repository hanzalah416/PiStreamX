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
#include <sstream>

// Windows and Network includes (order matters!)
#include <WinSock2.h>
#include <windows.h>
#include <WS2tcpip.h>
#pragma comment(lib, "ws2_32.lib")

// CUDA includes (must come before NVENC and DirectX)
#ifdef _WIN32
#include <cuda.h>
#pragma comment(lib, "cuda.lib")
#pragma comment(lib, "cudart.lib")
#endif

// DirectX includes
#include <d3d11.h>
#include <dxgi1_2.h>

// NVIDIA Video Codec SDK includes
#include "nvEncodeAPI.h"

// Telemetry
struct FrameTelemetry {
    uint64_t frameId;
    std::chrono::high_resolution_clock::time_point captureStart;
    std::chrono::high_resolution_clock::time_point captureEnd;
    std::chrono::high_resolution_clock::time_point encodeStart;
    std::chrono::high_resolution_clock::time_point encodeEnd;
    std::chrono::high_resolution_clock::time_point sendStart;
    std::chrono::high_resolution_clock::time_point sendEnd;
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
        logFile << "frameId,captureStartMs,captureTimeMs,encodeTimeMs,sendTimeMs,totalLatencyMs,packetSizeBytes\n";
    }
    
    ~TelemetryLogger() {
        if (logFile.is_open()) {
            logFile.close();
        }
    }
    
    void logFrame(const FrameTelemetry& telemetry) {
        std::lock_guard<std::mutex> lock(logMutex);
        
        auto captureStartMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.captureStart.time_since_epoch()).count() / 1000.0;
            
        auto captureTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.captureEnd - telemetry.captureStart).count() / 1000.0;
            
        auto encodeTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.encodeEnd - telemetry.encodeStart).count() / 1000.0;
            
        auto sendTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.sendEnd - telemetry.sendStart).count() / 1000.0;
            
        auto totalLatencyMs = std::chrono::duration_cast<std::chrono::microseconds>(
            telemetry.sendEnd - telemetry.captureStart).count() / 1000.0;
        
        logFile << telemetry.frameId << ","
                << captureStartMs << ","
                << captureTimeMs << ","
                << encodeTimeMs << ","
                << sendTimeMs << ","
                << totalLatencyMs << ","
                << telemetry.packetSize << "\n";
        
        // Flush to ensure data is written in case of crash
        logFile.flush();
    }
};

// DXGI screen capture class
class ScreenCapture {
private:
    ID3D11Device* d3dDevice = nullptr;
    ID3D11DeviceContext* d3dContext = nullptr;
    IDXGIOutputDuplication* dxgiOutputDuplication = nullptr;
    ID3D11Texture2D* capturedTexture = nullptr;
    int width = 1920;
    int height = 1080;

public:
    ScreenCapture() = default;
    ~ScreenCapture() {
        cleanup();
    }
    
    bool initialize() {
        // Create D3D11 device
        D3D_FEATURE_LEVEL featureLevel;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, 
                                      D3D11_SDK_VERSION, &d3dDevice, &featureLevel, &d3dContext);
        if (FAILED(hr)) {
            std::cerr << "Failed to create D3D11 device. Error code: " << hr << std::endl;
            return false;
        }
        
        // Get DXGI device
        IDXGIDevice* dxgiDevice = nullptr;
        hr = d3dDevice->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgiDevice));
        if (FAILED(hr)) {
            std::cerr << "Failed to get DXGI device. Error code: " << hr << std::endl;
            return false;
        }
        
        // Get DXGI adapter
        IDXGIAdapter* dxgiAdapter = nullptr;
        hr = dxgiDevice->GetAdapter(&dxgiAdapter);
        dxgiDevice->Release();
        if (FAILED(hr)) {
            std::cerr << "Failed to get DXGI adapter. Error code: " << hr << std::endl;
            return false;
        }
        
        // Get output (monitor)
        IDXGIOutput* dxgiOutput = nullptr;
        hr = dxgiAdapter->EnumOutputs(0, &dxgiOutput);
        dxgiAdapter->Release();
        if (FAILED(hr)) {
            std::cerr << "Failed to get DXGI output. Error code: " << hr << std::endl;
            return false;
        }
        
        // Query for IDXGIOutput1
        IDXGIOutput1* dxgiOutput1 = nullptr;
        hr = dxgiOutput->QueryInterface(__uuidof(IDXGIOutput1), reinterpret_cast<void**>(&dxgiOutput1));
        dxgiOutput->Release();
        if (FAILED(hr)) {
            std::cerr << "Failed to get IDXGIOutput1. Error code: " << hr << std::endl;
            return false;
        }
        
        // Create desktop duplication
        hr = dxgiOutput1->DuplicateOutput(d3dDevice, &dxgiOutputDuplication);
        dxgiOutput1->Release();
        if (FAILED(hr)) {
            std::cerr << "Failed to create desktop duplication. Error code: " << hr << std::endl;
            return false;
        }
        
        // Create texture to hold captured frame
        D3D11_TEXTURE2D_DESC desc;
        ZeroMemory(&desc, sizeof(desc));
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        
        hr = d3dDevice->CreateTexture2D(&desc, nullptr, &capturedTexture);
        if (FAILED(hr)) {
            std::cerr << "Failed to create texture. Error code: " << hr << std::endl;
            return false;
        }
        
        return true;
    }
    
    bool captureFrame(std::vector<uint8_t>& frameData) {
        IDXGIResource* desktopResource = nullptr;
        DXGI_OUTDUPL_FRAME_INFO frameInfo;
        
        // Get the next frame
        HRESULT hr = dxgiOutputDuplication->AcquireNextFrame(100, &frameInfo, &desktopResource);
        if (FAILED(hr)) {
            if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
                // No new frame available
                return false;
            }
            std::cerr << "Failed to acquire next frame. Error code: " << hr << std::endl;
            return false;
        }
        
        // Get the desktop texture
        ID3D11Texture2D* desktopTexture = nullptr;
        hr = desktopResource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&desktopTexture));
        desktopResource->Release();
        if (FAILED(hr)) {
            std::cerr << "Failed to query desktop texture. Error code: " << hr << std::endl;
            dxgiOutputDuplication->ReleaseFrame();
            return false;
        }
        
        // Copy to our staging texture
        d3dContext->CopyResource(capturedTexture, desktopTexture);
        desktopTexture->Release();
        
        // Map the staging texture to read pixel data
        D3D11_MAPPED_SUBRESOURCE mappedResource;
        hr = d3dContext->Map(capturedTexture, 0, D3D11_MAP_READ, 0, &mappedResource);
        if (FAILED(hr)) {
            std::cerr << "Failed to map texture. Error code: " << hr << std::endl;
            dxgiOutputDuplication->ReleaseFrame();
            return false;
        }
        
        // Copy frame data
        frameData.resize(width * height * 4);
        uint8_t* src = static_cast<uint8_t*>(mappedResource.pData);
        
        for (int y = 0; y < height; y++) {
            memcpy(frameData.data() + y * width * 4, src + y * mappedResource.RowPitch, width * 4);
        }
        
        // Unmap and release
        d3dContext->Unmap(capturedTexture, 0);
        dxgiOutputDuplication->ReleaseFrame();
        
        return true;
    }
    
    void cleanup() {
        if (capturedTexture) {
            capturedTexture->Release();
            capturedTexture = nullptr;
        }
        if (dxgiOutputDuplication) {
            dxgiOutputDuplication->Release();
            dxgiOutputDuplication = nullptr;
        }
        if (d3dContext) {
            d3dContext->Release();
            d3dContext = nullptr;
        }
        if (d3dDevice) {
            d3dDevice->Release();
            d3dDevice = nullptr;
        }
    }
    
    int getWidth() const { return width; }
    int getHeight() const { return height; }
};

// Simple UDP network sender
class NetworkSender {
private:
    SOCKET socket = INVALID_SOCKET;
    sockaddr_in clientAddr{};
    int clientAddrLen = sizeof(sockaddr_in);
    bool initialized = false;
    const size_t MAX_UDP_PACKET_SIZE = 65000; // Slightly below the theoretical max of 65,507

public:
    NetworkSender() = default;
    ~NetworkSender() {
        cleanup();
    }
    
    bool initialize(const char* clientIP, int port) {
        // Initialize Winsock
        WSADATA wsaData;
        int result = WSAStartup(MAKEWORD(2, 2), &wsaData);
        if (result != 0) {
            std::cerr << "WSAStartup failed: " << result << std::endl;
            return false;
        }
        
        // Create socket
        socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (socket == INVALID_SOCKET) {
            std::cerr << "Error creating socket: " << WSAGetLastError() << std::endl;
            WSACleanup();
            return false;
        }
        
        // Set up client address
        clientAddr.sin_family = AF_INET;
        clientAddr.sin_port = htons(static_cast<u_short>(port));
        inet_pton(AF_INET, clientIP, &clientAddr.sin_addr);
        
        // Set socket buffer size
        int bufSize = 1024 * 1024; // 1MB buffer
        setsockopt(socket, SOL_SOCKET, SO_SNDBUF, (char*)&bufSize, sizeof(bufSize));
        
        initialized = true;
        return true;
    }
    
    bool sendPacket(const std::vector<uint8_t>& data) {
        if (!initialized || socket == INVALID_SOCKET) {
            return false;
        }
        
        // If data is small enough, send in one packet
        if (data.size() <= MAX_UDP_PACKET_SIZE) {
            int bytesSent = sendto(socket, reinterpret_cast<const char*>(data.data()), 
                                static_cast<int>(data.size()), 0, 
                                reinterpret_cast<sockaddr*>(&clientAddr), clientAddrLen);
                                
            if (bytesSent == SOCKET_ERROR) {
                std::cerr << "Send failed: " << WSAGetLastError() << std::endl;
                return false;
            }
            
            return true;
        }
        
        // For larger data, split into fragments
        // Simple fragmentation protocol:
        // First 4 bytes: Total fragments
        // Next 4 bytes: Fragment index
        // Next 4 bytes: Original data size
        // Remaining bytes: Fragment data
        
        size_t totalFragments = (data.size() + MAX_UDP_PACKET_SIZE - 1) / MAX_UDP_PACKET_SIZE;
        const size_t HEADER_SIZE = 12; // 4 bytes each for total fragments, fragment index, and data size
        const size_t FRAGMENT_PAYLOAD_SIZE = MAX_UDP_PACKET_SIZE - HEADER_SIZE;
        
        std::cout << "Fragmenting packet: " << data.size() << " bytes into " << totalFragments << " fragments" << std::endl;
        
        for (size_t i = 0; i < totalFragments; i++) {
            // Calculate fragment size
            size_t offset = i * FRAGMENT_PAYLOAD_SIZE;
            size_t fragmentSize = std::min(FRAGMENT_PAYLOAD_SIZE, data.size() - offset);
            
            // Create fragment with header
            std::vector<uint8_t> fragment(HEADER_SIZE + fragmentSize);
            
            // Add header information
            uint32_t* header = reinterpret_cast<uint32_t*>(fragment.data());
            header[0] = static_cast<uint32_t>(totalFragments);
            header[1] = static_cast<uint32_t>(i);
            header[2] = static_cast<uint32_t>(data.size());
            
            // Copy data segment
            memcpy(fragment.data() + HEADER_SIZE, data.data() + offset, fragmentSize);
            
            // Send fragment
            int bytesSent = sendto(socket, reinterpret_cast<const char*>(fragment.data()), 
                                  static_cast<int>(fragment.size()), 0, 
                                  reinterpret_cast<sockaddr*>(&clientAddr), clientAddrLen);
                                  
            if (bytesSent == SOCKET_ERROR) {
                std::cerr << "Send fragment " << i << " failed: " << WSAGetLastError() << std::endl;
                return false;
            }
            
            // Small delay between fragments to avoid overwhelming the network
            if (totalFragments > 1) {
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }
        
        return true;
    }
    
    void cleanup() {
        if (socket != INVALID_SOCKET) {
            closesocket(socket);
            socket = INVALID_SOCKET;
        }
        WSACleanup();
        initialized = false;
    }
};

// Placeholder for NVENC implementation
// In a real implementation, this would use the NVIDIA Video Codec SDK
class VideoEncoder {
private:
    int width = 0;
    int height = 0;
    
    // NVENC-specific members
    NV_ENC_INITIALIZE_PARAMS initializeParams = {0};
    NV_ENC_CONFIG encodeConfig = {0};
    void* encoder = nullptr;            // NV_ENC_INPUT_PTR in actual implementation
    CUcontext cuContext = nullptr;      // CUDA context
    CUdevice cuDevice = 0;              // CUDA device
    NV_ENCODE_API_FUNCTION_LIST nvenc;  // Function pointers to NVENC API
    
    // Input/output buffers
    std::vector<void*> inputBuffers;
    std::vector<NV_ENC_REGISTERED_PTR> registeredResources;
    std::vector<NV_ENC_INPUT_PTR> encoderInputBuffers;
    std::vector<NV_ENC_OUTPUT_PTR> encoderOutputBuffers;
    int currentBufferIndex = 0;
    
public:
    VideoEncoder() = default;
    ~VideoEncoder() {
        cleanup();
    }
    
    void cleanup() {
        // Clean up NVENC resources
        if (encoder) {
            // Destroy encoder resources
            for (auto& resource : encoderOutputBuffers) {
                if (resource) {
                    nvenc.nvEncDestroyBitstreamBuffer(encoder, resource);
                }
            }
            
            for (auto& resource : encoderInputBuffers) {
                if (resource) {
                    nvenc.nvEncDestroyInputBuffer(encoder, resource);
                }
            }
            
            nvenc.nvEncDestroyEncoder(encoder);
            encoder = nullptr;
        }
        
        // Clean up CUDA resources
        for (auto& resource : registeredResources) {
            if (resource) {
                // cuMemFree would go here
            }
        }
        
        // Free CUDA context
        if (cuContext) {
            cuCtxDestroy(cuContext);
            cuContext = nullptr;
        }
    }
    
    bool initialize(int width, int height) {
        this->width = width;
        this->height = height;
        
        std::cout << "Initializing NVENC encoder (" << width << "x" << height << ")" << std::endl;
        
        // 1. Initialize CUDA and create a CUDA context
        std::cout << "Initializing CUDA..." << std::endl;
        CUresult cuResult = cuInit(0);
        if (cuResult != CUDA_SUCCESS) {
            std::cerr << "Failed to initialize CUDA: " << cuResult << std::endl;
            return false;
        }
        std::cout << "CUDA initialized successfully" << std::endl;
        
        std::cout << "Getting CUDA device..." << std::endl;
        cuResult = cuDeviceGet(&cuDevice, 0);
        if (cuResult != CUDA_SUCCESS) {
            std::cerr << "Failed to get CUDA device: " << cuResult << std::endl;
            return false;
        }
        
        // Get and display device name
        char deviceName[128];
        cuDeviceGetName(deviceName, sizeof(deviceName), cuDevice);
        std::cout << "CUDA device found: " << deviceName << std::endl;
        
        std::cout << "Creating CUDA context..." << std::endl;
        cuResult = cuCtxCreate(&cuContext, 0, cuDevice);
        if (cuResult != CUDA_SUCCESS) {
            std::cerr << "Failed to create CUDA context: " << cuResult << std::endl;
            return false;
        }
        std::cout << "CUDA context created successfully" << std::endl;
        
        // 2. Load the NVENC library and get function pointers
        std::cout << "Loading NVENC API..." << std::endl;
        nvenc.version = NV_ENCODE_API_FUNCTION_LIST_VER;
        NVENCSTATUS nvStatus = NvEncodeAPICreateInstance(&nvenc);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to create NVENC API instance: " << nvStatus << std::endl;
            return false;
        }
        std::cout << "NVENC API loaded successfully" << std::endl;
        
        // 3. Open an encoding session
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS encodeSessionParams = {0};
        encodeSessionParams.version = NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER;
        encodeSessionParams.apiVersion = NVENCAPI_VERSION;
        encodeSessionParams.device = cuContext;
        encodeSessionParams.deviceType = NV_ENC_DEVICE_TYPE_CUDA;
        
        nvStatus = nvenc.nvEncOpenEncodeSessionEx(&encodeSessionParams, &encoder);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to open NVENC encode session: " << nvStatus << std::endl;
            return false;
        }
        
        // 4. Set encoding parameters
        // Initialize params and config structures
        initializeParams.version = NV_ENC_INITIALIZE_PARAMS_VER;
        encodeConfig.version = NV_ENC_CONFIG_VER;
        initializeParams.encodeConfig = &encodeConfig;
        
        // Set encoding dimensions
        initializeParams.encodeWidth = width;
        initializeParams.encodeHeight = height;
        initializeParams.darWidth = width;
        initializeParams.darHeight = height;
        
        // Basic H.264 configuration without preset
        initializeParams.encodeGUID = NV_ENC_CODEC_H264_GUID;
        
        // Set directly without using presets
        encodeConfig.profileGUID = NV_ENC_H264_PROFILE_BASELINE_GUID; // Basic profile for low latency
        encodeConfig.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CBR;
        encodeConfig.rcParams.averageBitRate = 5000000; // 5 Mbps
        encodeConfig.rcParams.maxBitRate = 5000000;
        encodeConfig.rcParams.vbvBufferSize = 5000000 / 60; // Single frame VBV buffer
        encodeConfig.rcParams.vbvInitialDelay = 5000000 / 60;
        encodeConfig.gopLength = NVENC_INFINITE_GOPLENGTH;
        encodeConfig.frameIntervalP = 1; // No B-frames
        
        // Set frame rate and bitrate
        initializeParams.frameRateNum = 60;
        initializeParams.frameRateDen = 1;
        initializeParams.enablePTD = 1;
        initializeParams.reportSliceOffsets = 0;
        initializeParams.enableSubFrameWrite = 0;
        initializeParams.maxEncodeWidth = width;
        initializeParams.maxEncodeHeight = height;
        
        // Skip preset configuration and use direct parameter settings
        // This is the basic approach that should work on any NVIDIA GPU
        std::cout << "Using basic NVENC configuration without presets" << std::endl;
        
        // Customize encoding parameters for ultra-low latency streaming
        // Rate control: constant bitrate with small VBV buffer
        encodeConfig.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CBR;
        encodeConfig.rcParams.averageBitRate = 5000000; // 5 Mbps
        encodeConfig.rcParams.maxBitRate = 5000000;     // Same as average for CBR
        
        // Very small VBV buffer for low latency (single frame)
        int frameRateNum = 60;
        int frameRateDen = 1;
        encodeConfig.rcParams.vbvBufferSize = encodeConfig.rcParams.averageBitRate / (frameRateNum / frameRateDen);
        encodeConfig.rcParams.vbvInitialDelay = encodeConfig.rcParams.vbvBufferSize;
        
        // Enable multi-pass encoding if available
        // Using quarter resolution for best performance/quality balance
        encodeConfig.rcParams.multiPass = NV_ENC_TWO_PASS_QUARTER_RESOLUTION;
        
        // Set GOP structure for low latency
        encodeConfig.gopLength = NVENC_INFINITE_GOPLENGTH; // Use infinite GOP for streaming
        encodeConfig.frameIntervalP = 1; // No B-frames, only I and P frames
        
        // Enable adaptive quantization for better quality per NVENC guide
        encodeConfig.rcParams.enableAQ = 1;
        encodeConfig.rcParams.aqStrength = 8; // Medium-high strength
        
        // Initialize the encoder
        nvStatus = nvenc.nvEncInitializeEncoder(encoder, &initializeParams);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to initialize encoder: " << nvStatus << std::endl;
            return false;
        }
        
        // 5. Create input/output buffers
        // Allocate input buffers for frames
        NV_ENC_CREATE_BITSTREAM_BUFFER createBitstreamBuffer = {0};
        createBitstreamBuffer.version = NV_ENC_CREATE_BITSTREAM_BUFFER_VER;
        
        NV_ENC_CREATE_INPUT_BUFFER createInputBuffer = {0};
        createInputBuffer.version = NV_ENC_CREATE_INPUT_BUFFER_VER;
        createInputBuffer.width = width;
        createInputBuffer.height = height;
        createInputBuffer.memoryHeap = NV_ENC_MEMORY_HEAP_SYSMEM_CACHED;
        createInputBuffer.bufferFmt = NV_ENC_BUFFER_FORMAT_ABGR;
        
        // Create 2 sets of buffers for double buffering
        for (int i = 0; i < 2; i++) {
            nvStatus = nvenc.nvEncCreateInputBuffer(encoder, &createInputBuffer);
            if (nvStatus != NV_ENC_SUCCESS) {
                std::cerr << "Failed to create input buffer " << i << ": " << nvStatus << std::endl;
                return false;
            }
            encoderInputBuffers.push_back(createInputBuffer.inputBuffer);
            
            nvStatus = nvenc.nvEncCreateBitstreamBuffer(encoder, &createBitstreamBuffer);
            if (nvStatus != NV_ENC_SUCCESS) {
                std::cerr << "Failed to create bitstream buffer " << i << ": " << nvStatus << std::endl;
                return false;
            }
            encoderOutputBuffers.push_back(createBitstreamBuffer.bitstreamBuffer);
        }
        
        std::cout << "NVENC encoder initialized successfully" << std::endl;
        return true;
    }
    
    bool isUsingRealNvenc() const {
        // Check if we have a successful NVENC initialization
        return nvenc.nvEncOpenEncodeSessionEx != nullptr && encoder != nullptr;
    }
    
    bool encodeFrame(const std::vector<uint8_t>& rawFrame, std::vector<uint8_t>& encodedFrame) {
        if (!encoder || encoderInputBuffers.empty() || encoderOutputBuffers.empty()) {
            std::cerr << "Encoder not properly initialized" << std::endl;
            return false;
        }
        
        // Use current buffer in ring buffer
        NV_ENC_INPUT_PTR inputBuffer = encoderInputBuffers[currentBufferIndex];
        NV_ENC_OUTPUT_PTR outputBuffer = encoderOutputBuffers[currentBufferIndex];
        
        // 1. Map input buffer for writing
        NV_ENC_LOCK_INPUT_BUFFER lockInputParams = {0};
        lockInputParams.version = NV_ENC_LOCK_INPUT_BUFFER_VER;
        lockInputParams.inputBuffer = inputBuffer;
        
        NVENCSTATUS nvStatus = nvenc.nvEncLockInputBuffer(encoder, &lockInputParams);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to lock input buffer: " << nvStatus << std::endl;
            return false;
        }
        
        // 2. Copy frame data to input buffer
        uint8_t* pInputBuffer = static_cast<uint8_t*>(lockInputParams.bufferDataPtr);
        int inputPitch = lockInputParams.pitch;
        
        // Copy raw frame data to NVENC buffer
        for (int y = 0; y < height; y++) {
            memcpy(pInputBuffer + y * inputPitch, 
                   rawFrame.data() + y * width * 4, 
                   width * 4);
        }
        
        // Unlock input buffer
        nvStatus = nvenc.nvEncUnlockInputBuffer(encoder, inputBuffer);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to unlock input buffer: " << nvStatus << std::endl;
            return false;
        }
        
        // 3. Encode frame
        NV_ENC_PIC_PARAMS picParams = {0};
        picParams.version = NV_ENC_PIC_PARAMS_VER;
        picParams.inputBuffer = inputBuffer;
        picParams.bufferFmt = NV_ENC_BUFFER_FORMAT_ABGR;
        picParams.inputWidth = width;
        picParams.inputHeight = height;
        picParams.outputBitstream = outputBuffer;
        picParams.completionEvent = nullptr;
        picParams.pictureStruct = NV_ENC_PIC_STRUCT_FRAME;
        
        nvStatus = nvenc.nvEncEncodePicture(encoder, &picParams);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to encode picture: " << nvStatus << std::endl;
            return false;
        }
        
        // 4. Lock bitstream buffer to retrieve encoded data
        NV_ENC_LOCK_BITSTREAM lockBitstreamParams = {0};
        lockBitstreamParams.version = NV_ENC_LOCK_BITSTREAM_VER;
        lockBitstreamParams.outputBitstream = outputBuffer;
        
        nvStatus = nvenc.nvEncLockBitstream(encoder, &lockBitstreamParams);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to lock bitstream buffer: " << nvStatus << std::endl;
            return false;
        }
        
        // 5. Copy encoded data to output vector
        encodedFrame.resize(lockBitstreamParams.bitstreamSizeInBytes);
        memcpy(encodedFrame.data(), lockBitstreamParams.bitstreamBufferPtr, lockBitstreamParams.bitstreamSizeInBytes);
        
        // Unlock bitstream buffer
        nvStatus = nvenc.nvEncUnlockBitstream(encoder, outputBuffer);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to unlock bitstream buffer: " << nvStatus << std::endl;
            return false;
        }
        
        // Update buffer index for next frame
        currentBufferIndex = (currentBufferIndex + 1) % encoderInputBuffers.size();
        
        return true;
    }
};

int main() {
    std::cout << "PiPlayNow - Server Component" << std::endl;
    std::cout << "============================" << std::endl;
    
    // Create logs directory if it doesn't exist
    CreateDirectoryA("logs", nullptr);
    
    // Initialize components
    ScreenCapture screenCapture;
    if (!screenCapture.initialize()) {
        std::cerr << "Failed to initialize screen capture" << std::endl;
        return 1;
    }
    
    VideoEncoder videoEncoder;
    if (!videoEncoder.initialize(screenCapture.getWidth(), screenCapture.getHeight())) {
        std::cerr << "Failed to initialize video encoder" << std::endl;
        return 1;
    }
    
    NetworkSender networkSender;
    if (!networkSender.initialize("127.0.0.1", 5000)) {  // Changed to localhost for testing
        std::cerr << "Failed to initialize network sender" << std::endl;
        return 1;
    }
    
    TelemetryLogger telemetryLogger;
    
    // Main loop
    std::cout << "Starting streaming loop. Press Ctrl+C to exit." << std::endl;
    std::cout << "--------------------------------------------" << std::endl;
    std::cout << "Component Status:" << std::endl;
    std::cout << "  Screen Capture: Initialized" << std::endl;
    std::cout << "  Resolution: " << screenCapture.getWidth() << "x" << screenCapture.getHeight() << std::endl;
    std::cout << "  Video Encoder: " << (videoEncoder.isUsingRealNvenc() ? "Real NVENC" : "Simulated NVENC") << std::endl;
    std::cout << "  Network Target: " << "127.0.0.1" << ":" << "5000" << std::endl;
    std::cout << "  Telemetry Logging: Enabled" << std::endl;
    std::cout << "--------------------------------------------" << std::endl;
    
    uint64_t frameId = 0;
    std::vector<uint8_t> rawFrame;
    std::vector<uint8_t> encodedFrame;
    
    while (true) {
        FrameTelemetry telemetry;
        telemetry.frameId = frameId++;
        
        // Capture frame
        telemetry.captureStart = std::chrono::high_resolution_clock::now();
        bool captureSuccess = screenCapture.captureFrame(rawFrame);
        telemetry.captureEnd = std::chrono::high_resolution_clock::now();
        
        if (!captureSuccess) {
            std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60fps
            continue;
        }
        
        // Encode frame
        telemetry.encodeStart = std::chrono::high_resolution_clock::now();
        bool encodeSuccess = videoEncoder.encodeFrame(rawFrame, encodedFrame);
        telemetry.encodeEnd = std::chrono::high_resolution_clock::now();
        
        if (!encodeSuccess) {
            std::cerr << "Failed to encode frame " << frameId << std::endl;
            continue;
        }
        
        // Send frame
        telemetry.sendStart = std::chrono::high_resolution_clock::now();
        bool sendSuccess = networkSender.sendPacket(encodedFrame);
        telemetry.sendEnd = std::chrono::high_resolution_clock::now();
        
        if (!sendSuccess) {
            std::cerr << "Failed to send frame " << frameId << std::endl;
            continue;
        }
        
        // Log telemetry
        telemetry.packetSize = encodedFrame.size();
        telemetryLogger.logFrame(telemetry);
        
        // Print status every 100 frames
        if (frameId % 100 == 0) {
            auto captureTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.captureEnd - telemetry.captureStart).count() / 1000.0;
                
            auto encodeTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.encodeEnd - telemetry.encodeStart).count() / 1000.0;
                
            auto sendTimeMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.sendEnd - telemetry.sendStart).count() / 1000.0;
                
            auto totalLatencyMs = std::chrono::duration_cast<std::chrono::microseconds>(
                telemetry.sendEnd - telemetry.captureStart).count() / 1000.0;
                
            std::cout << "Frame " << frameId << ": "
                      << "Capture: " << captureTimeMs << "ms, "
                      << "Encode: " << encodeTimeMs << "ms, "
                      << "Send: " << sendTimeMs << "ms, "
                      << "Total: " << totalLatencyMs << "ms, "
                      << "Size: " << encodedFrame.size() / 1024 << "KB";
            
            // Add fragmentation info
            if (encodedFrame.size() > 65000) {
                size_t fragments = (encodedFrame.size() + 65000 - 1) / 65000;
                std::cout << " (split into " << fragments << " fragments)";
            }
            
            std::cout << std::endl;
        }
        
        // Target ~60fps
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    
    return 0;
}
