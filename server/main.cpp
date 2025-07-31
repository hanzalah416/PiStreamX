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
        bool outputFound = false;
        
        // First, enumerate and display all outputs
        UINT i = 0;
        while (dxgiAdapter->EnumOutputs(i, &dxgiOutput) != DXGI_ERROR_NOT_FOUND) {
            std::cout << "Found display output: " << i << std::endl;
            
            // Get output description
            DXGI_OUTPUT_DESC desc;
            if (SUCCEEDED(dxgiOutput->GetDesc(&desc))) {
                std::wcout << "  Display name: " << desc.DeviceName << std::endl;
                std::cout << "  Attached to desktop: " << (desc.AttachedToDesktop ? "Yes" : "No") << std::endl;
            }
            
            dxgiOutput->Release();
            ++i;
        }
        
        // Now try each output until one works
        for (UINT j = 0; j < i; j++) {
            std::cout << "Trying to duplicate display output: " << j << std::endl;
            
            hr = dxgiAdapter->EnumOutputs(j, &dxgiOutput);
            if (SUCCEEDED(hr)) {
                // Query for IDXGIOutput1
                IDXGIOutput1* dxgiOutput1 = nullptr;
                hr = dxgiOutput->QueryInterface(__uuidof(IDXGIOutput1), reinterpret_cast<void**>(&dxgiOutput1));
                
                if (SUCCEEDED(hr)) {
                    // Create desktop duplication
                    hr = dxgiOutput1->DuplicateOutput(d3dDevice, &dxgiOutputDuplication);
                    dxgiOutput1->Release();
                    
                    if (SUCCEEDED(hr)) {
                        std::cout << "Successfully created desktop duplication for output " << j << std::endl;
                        outputFound = true;
                        dxgiOutput->Release();
                        break; // Successfully created duplication
                    } else {
                        std::cerr << "Failed to create desktop duplication for output " << j << ". Error code: " << hr << std::endl;
                    }
                } else {
                    std::cerr << "Failed to get IDXGIOutput1 for output " << j << ". Error code: " << hr << std::endl;
                }
                
                dxgiOutput->Release();
            }
        }
        
        dxgiAdapter->Release();
        
        if (!outputFound) {
            std::cerr << "Failed to create desktop duplication for any output." << std::endl;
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

// GDI-based screen capture as a fallback method
class GDIScreenCapture {
private:
    int width = 1920;
    int height = 1080;
    HDC hdcScreen = NULL;
    HDC hdcMemory = NULL;
    HBITMAP hbmScreen = NULL;

public:
    GDIScreenCapture() = default;
    ~GDIScreenCapture() {
        cleanup();
    }
    
    bool initialize() {
        // Get screen dimensions
        width = GetSystemMetrics(SM_CXSCREEN);
        height = GetSystemMetrics(SM_CYSCREEN);
        
        std::cout << "Initializing GDI screen capture (" << width << "x" << height << ")" << std::endl;
        
        // Create device contexts
        hdcScreen = GetDC(NULL);
        if (!hdcScreen) {
            std::cerr << "Failed to get screen DC" << std::endl;
            return false;
        }
        
        hdcMemory = CreateCompatibleDC(hdcScreen);
        if (!hdcMemory) {
            std::cerr << "Failed to create compatible DC" << std::endl;
            cleanup();
            return false;
        }
        
        // Create compatible bitmap
        hbmScreen = CreateCompatibleBitmap(hdcScreen, width, height);
        if (!hbmScreen) {
            std::cerr << "Failed to create compatible bitmap" << std::endl;
            cleanup();
            return false;
        }
        
        // Select bitmap into memory DC
        SelectObject(hdcMemory, hbmScreen);
        
        std::cout << "GDI screen capture initialized: " << width << "x" << height << std::endl;
        return true;
    }
    
    bool captureFrame(std::vector<uint8_t>& frameData) {
        // Capture screen to memory DC
        if (!BitBlt(hdcMemory, 0, 0, width, height, hdcScreen, 0, 0, SRCCOPY)) {
            std::cerr << "BitBlt failed: " << GetLastError() << std::endl;
            return false;
        }
        
        // Get bitmap info
        BITMAP bmpScreen;
        GetObject(hbmScreen, sizeof(BITMAP), &bmpScreen);
        
        // Create bitmap info header
        BITMAPINFOHEADER bi;
        bi.biSize = sizeof(BITMAPINFOHEADER);
        bi.biWidth = width;
        bi.biHeight = -height; // Negative for top-down
        bi.biPlanes = 1;
        bi.biBitCount = 32;
        bi.biCompression = BI_RGB;
        bi.biSizeImage = 0;
        bi.biXPelsPerMeter = 0;
        bi.biYPelsPerMeter = 0;
        bi.biClrUsed = 0;
        bi.biClrImportant = 0;
        
        // Resize frame data
        frameData.resize(width * height * 4);
        
        // Get bitmap bits
        if (!GetDIBits(hdcMemory, hbmScreen, 0, height, frameData.data(), 
                     (BITMAPINFO*)&bi, DIB_RGB_COLORS)) {
            std::cerr << "GetDIBits failed: " << GetLastError() << std::endl;
            return false;
        }
        
        return true;
    }
    
    void cleanup() {
        if (hbmScreen) {
            DeleteObject(hbmScreen);
            hbmScreen = NULL;
        }
        if (hdcMemory) {
            DeleteDC(hdcMemory);
            hdcMemory = NULL;
        }
        if (hdcScreen) {
            ReleaseDC(NULL, hdcScreen);
            hdcScreen = NULL;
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
    int encodeWidth = 1280;  // Fixed encoding width
    int encodeHeight = 720;  // Fixed encoding height
    
    // NVENC-specific members
    NV_ENC_INITIALIZE_PARAMS initializeParams = {0};
    NV_ENC_CONFIG encodeConfig = {0};
    NV_ENC_CREATE_INPUT_BUFFER createInputBuffer = {0}; // Store this for later reference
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
        
        // Use 854x480 (480p) for encoding to reduce memory usage
        int encodeWidth = 854;
        int encodeHeight = 480;
        std::cout << "Setting fixed encode resolution to " << encodeWidth << "x" << encodeHeight << " for minimal memory usage" << std::endl;
        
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
        std::cout << "NVENC encode session opened successfully. Encoder handle: " << encoder << std::endl;
        
        // 4. Set encoding parameters
        // Initialize params and config structures
        initializeParams.version = NV_ENC_INITIALIZE_PARAMS_VER;
        encodeConfig.version = NV_ENC_CONFIG_VER;
        initializeParams.encodeConfig = &encodeConfig;
        
        std::cout << "Structure versions - initializeParams: " << initializeParams.version 
                  << ", encodeConfig: " << encodeConfig.version << std::endl;
        
        // Ensure dimensions are properly aligned for NVENC
        // Width must be at least divisible by 4, height by 2, but 16x16 is recommended
        int alignedWidth = ((encodeWidth + 15) / 16) * 16;   // Make sure it's divisible by 16
        int alignedHeight = ((encodeHeight + 15) / 16) * 16; // Make sure it's divisible by 16
        
        std::cout << "Original capture dimensions: " << width << "x" << height << std::endl;
        std::cout << "Encoding at: " << encodeWidth << "x" << encodeHeight << std::endl;
        std::cout << "Aligned dimensions: " << alignedWidth << "x" << alignedHeight << std::endl;
        
        // Set encoding dimensions
        initializeParams.encodeWidth = alignedWidth;
        initializeParams.encodeHeight = alignedHeight;
        initializeParams.darWidth = encodeWidth;    // Display aspect ratio uses original dimensions
        initializeParams.darHeight = encodeHeight;
        
        // REQUIRED: Set maximum encode dimensions to prevent over-allocation
        initializeParams.maxEncodeWidth = alignedWidth;
        initializeParams.maxEncodeHeight = alignedHeight;
        
        std::cout << "Aligned dimensions: " << alignedWidth << "x" << alignedHeight 
                  << " (original: " << width << "x" << height << ")" << std::endl;
        
        // Set frame rate
        initializeParams.frameRateNum = 60;
        initializeParams.frameRateDen = 1;
        initializeParams.enablePTD = 1;
        initializeParams.reportSliceOffsets = 0;
        initializeParams.enableSubFrameWrite = 0;
        
        // These lines were previously removed but are critical to prevent memory over-allocation
        initializeParams.maxEncodeWidth = alignedWidth;
        initializeParams.maxEncodeHeight = alignedHeight;
        
        // Basic H.264 configuration
        initializeParams.encodeGUID = NV_ENC_CODEC_H264_GUID;
        
        std::cout << "Encode dimensions: " << width << "x" << height << std::endl;
        std::cout << "Checking encoder handle before preset config: " << encoder << std::endl;
        
        // Use a preset to get basic configuration first
        NV_ENC_PRESET_CONFIG presetConfig = {0};
        presetConfig.version = NV_ENC_PRESET_CONFIG_VER;
        presetConfig.presetCfg.version = NV_ENC_CONFIG_VER;
        
        std::cout << "Preset config versions - presetConfig: " << presetConfig.version 
                  << ", presetCfg: " << presetConfig.presetCfg.version << std::endl;
        
        std::cout << "Calling nvEncGetEncodePresetConfigEx with ULTRA_LOW_LATENCY tuning..." << std::endl;
        
        // Use the newer API with tuning info for P1 preset
        NV_ENC_TUNING_INFO tuningInfo = NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY;
        nvStatus = nvenc.nvEncGetEncodePresetConfigEx(encoder, 
                                                     NV_ENC_CODEC_H264_GUID,
                                                     NV_ENC_PRESET_P1_GUID,
                                                     tuningInfo,
                                                     &presetConfig);
        std::cout << "nvEncGetEncodePresetConfigEx returned status: " << nvStatus << std::endl;
        
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to get P1 preset config with ULTRA_LOW_LATENCY: " << nvStatus << std::endl;
            
            // Try with LOW_LATENCY tuning instead
            std::cout << "Trying with LOW_LATENCY tuning..." << std::endl;
            tuningInfo = NV_ENC_TUNING_INFO_LOW_LATENCY;
            
            memset(&presetConfig, 0, sizeof(presetConfig));
            presetConfig.version = NV_ENC_PRESET_CONFIG_VER;
            presetConfig.presetCfg.version = NV_ENC_CONFIG_VER;
            
            nvStatus = nvenc.nvEncGetEncodePresetConfigEx(encoder, 
                                                         NV_ENC_CODEC_H264_GUID,
                                                         NV_ENC_PRESET_P1_GUID,
                                                         tuningInfo,
                                                         &presetConfig);
            std::cout << "LOW_LATENCY tuning returned status: " << nvStatus << std::endl;
        }
        
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to get P1 preset config with both tuning modes: " << nvStatus << std::endl;
            
            // Fallback to enumerating supported presets
            std::cout << "Attempting to enumerate supported presets..." << std::endl;
            uint32_t encodePresetCount = 0;
            nvStatus = nvenc.nvEncGetEncodePresetCount(encoder, NV_ENC_CODEC_H264_GUID, &encodePresetCount);
            std::cout << "Preset count query returned: " << nvStatus << ", count: " << encodePresetCount << std::endl;
            
            if (nvStatus == NV_ENC_SUCCESS && encodePresetCount > 0) {
                std::vector<GUID> presetGUIDs(encodePresetCount);
                uint32_t actualPresetCount = 0;
                nvStatus = nvenc.nvEncGetEncodePresetGUIDs(encoder, NV_ENC_CODEC_H264_GUID, 
                                                          presetGUIDs.data(), encodePresetCount, &actualPresetCount);
                
                if (nvStatus == NV_ENC_SUCCESS && actualPresetCount > 0) {
                    std::cout << "Trying first available preset with tuning info..." << std::endl;
                    
                    // Reset the preset config structure completely
                    memset(&presetConfig, 0, sizeof(presetConfig));
                    presetConfig.version = NV_ENC_PRESET_CONFIG_VER;
                    presetConfig.presetCfg.version = NV_ENC_CONFIG_VER;
                    
                    // Try the first preset with ULTRA_LOW_LATENCY tuning
                    nvStatus = nvenc.nvEncGetEncodePresetConfigEx(encoder, 
                                                                 NV_ENC_CODEC_H264_GUID,
                                                                 presetGUIDs[0],
                                                                 NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY,
                                                                 &presetConfig);
                    std::cout << "First preset config returned: " << nvStatus << std::endl;
                    
                    if (nvStatus != NV_ENC_SUCCESS) {
                        // Try with LOW_LATENCY instead
                        memset(&presetConfig, 0, sizeof(presetConfig));
                        presetConfig.version = NV_ENC_PRESET_CONFIG_VER;
                        presetConfig.presetCfg.version = NV_ENC_CONFIG_VER;
                        
                        nvStatus = nvenc.nvEncGetEncodePresetConfigEx(encoder, 
                                                                     NV_ENC_CODEC_H264_GUID,
                                                                     presetGUIDs[0],
                                                                     NV_ENC_TUNING_INFO_LOW_LATENCY,
                                                                     &presetConfig);
                        std::cout << "First preset with LOW_LATENCY returned: " << nvStatus << std::endl;
                    }
                }
            }
        }
        
        if (nvStatus == NV_ENC_SUCCESS) {
            // Successfully got preset configuration
            memcpy(&encodeConfig, &presetConfig.presetCfg, sizeof(encodeConfig));
            std::cout << "Using preset configuration successfully with tuning info" << std::endl;
        } else {
            // Final fallback - use manual configuration without presets
            std::cout << "All preset attempts failed, using manual configuration..." << std::endl;
            memset(&encodeConfig, 0, sizeof(encodeConfig));
            encodeConfig.version = NV_ENC_CONFIG_VER;
            
            // Set basic H.264 configuration manually
            encodeConfig.profileGUID = NV_ENC_H264_PROFILE_MAIN_GUID;
            encodeConfig.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CBR;
            encodeConfig.rcParams.averageBitRate = 5000000;
            encodeConfig.rcParams.maxBitRate = 5000000;
            encodeConfig.rcParams.vbvBufferSize = 5000000 / 60;
            encodeConfig.rcParams.vbvInitialDelay = 5000000 / 60;
            encodeConfig.gopLength = NVENC_INFINITE_GOPLENGTH;
            encodeConfig.frameIntervalP = 1;
            
            // H.264 specific settings
            encodeConfig.encodeCodecConfig.h264Config.sliceMode = 0; // Default slice mode
            encodeConfig.encodeCodecConfig.h264Config.sliceModeData = 0;
            encodeConfig.encodeCodecConfig.h264Config.idrPeriod = NVENC_INFINITE_GOPLENGTH;
            
            nvStatus = NV_ENC_SUCCESS; // Reset status for manual config
            std::cout << "Manual configuration set up" << std::endl;
        }
        
        // Customize encoding parameters for ultra-low latency streaming
        std::cout << "Applying ultra-minimal memory usage settings..." << std::endl;
        
        // Use CBR with very low bitrate to minimize memory usage
        encodeConfig.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CBR;
        encodeConfig.rcParams.averageBitRate = 1000000; // 1 Mbps
        encodeConfig.rcParams.maxBitRate = 1000000;     // 1 Mbps max
        
        // Use minimal VBV buffer size
        encodeConfig.rcParams.vbvBufferSize = 1000000 / 30;  // 33KB buffer (1 frame)
        encodeConfig.rcParams.vbvInitialDelay = 1000000 / 60; // Half buffer size
        
        // Set GOP structure for low latency
        encodeConfig.gopLength = 15; // 0.5 second at 30fps
        encodeConfig.frameIntervalP = 1; // No B-frames, only I and P frames
        
        // Configure H.264 specific settings for memory efficiency
        encodeConfig.encodeCodecConfig.h264Config.sliceMode = 0; // Default slice mode
        encodeConfig.encodeCodecConfig.h264Config.sliceModeData = 0;
        encodeConfig.encodeCodecConfig.h264Config.separateColourPlaneFlag = 0;
        encodeConfig.encodeCodecConfig.h264Config.disableDeblockingFilterIDC = 1; // Disable deblocking filter to save memory
        encodeConfig.encodeCodecConfig.h264Config.spsId = 0;
        encodeConfig.encodeCodecConfig.h264Config.ppsId = 0;
        encodeConfig.encodeCodecConfig.h264Config.idrPeriod = 15; // Match GOP length
        encodeConfig.encodeCodecConfig.h264Config.repeatSPSPPS = 1; // Repeat headers for streaming
        encodeConfig.encodeCodecConfig.h264Config.maxNumRefFrames = 1; // Absolute minimum reference frames
        
        // Set profile to baseline to minimize memory requirements
        encodeConfig.profileGUID = NV_ENC_H264_PROFILE_BASELINE_GUID;
        
        // Disable advanced features that use more memory
        encodeConfig.rcParams.enableAQ = 0; // Disable adaptive quantization
        encodeConfig.rcParams.enableMinQP = 0;
        encodeConfig.rcParams.enableMaxQP = 0;
        encodeConfig.rcParams.enableInitialRCQP = 0;
        
        // Ensure we're using exactly the right dimensions before initializing
        initializeParams = {0};
        initializeParams.version = NV_ENC_INITIALIZE_PARAMS_VER;
        initializeParams.encodeGUID = NV_ENC_CODEC_H264_GUID;
        initializeParams.presetGUID = NV_ENC_PRESET_P1_GUID;
        initializeParams.encodeWidth = alignedWidth;
        initializeParams.encodeHeight = alignedHeight;
        initializeParams.maxEncodeWidth = alignedWidth;    // CRITICAL for memory management
        initializeParams.maxEncodeHeight = alignedHeight;  // CRITICAL for memory management
        initializeParams.darWidth = encodeWidth;
        initializeParams.darHeight = encodeHeight;
        initializeParams.frameRateNum = 30;  // Reduced to 30fps to minimize memory requirements
        initializeParams.frameRateDen = 1;
        initializeParams.enablePTD = 1;                   // Important for proper timestamping
        initializeParams.reportSliceOffsets = 0;
        initializeParams.enableSubFrameWrite = 0;
        initializeParams.enableOutputInVidmem = 0;
        initializeParams.enableMEOnlyMode = 0;
        initializeParams.encodeConfig = &encodeConfig;    // CRITICAL: don't forget this pointer
        
        // Log detailed parameters for debugging
        std::cout << "About to initialize NVENC encoder with:" << std::endl;
        std::cout << "- Resolution: " << initializeParams.encodeWidth << "x" << initializeParams.encodeHeight << std::endl;
        std::cout << "- Max resolution: " << initializeParams.maxEncodeWidth << "x" << initializeParams.maxEncodeHeight << std::endl;
        std::cout << "- Bitrate: " << encodeConfig.rcParams.averageBitRate << std::endl;
        std::cout << "- Rate control: " << encodeConfig.rcParams.rateControlMode << std::endl;
        std::cout << "- Buffer size: " << encodeConfig.rcParams.vbvBufferSize << std::endl;
        std::cout << "- Encoder handle: " << encoder << std::endl;
        
        nvStatus = nvenc.nvEncInitializeEncoder(encoder, &initializeParams);
        std::cout << "nvEncInitializeEncoder returned status: " << nvStatus << std::endl;
        
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to initialize encoder with standard settings: " << nvStatus << std::endl;
            
            // Try with minimal profile settings
            std::cout << "Trying fallback with minimal profile settings..." << std::endl;
            
            // Reset encoder configuration
            memset(&encodeConfig, 0, sizeof(encodeConfig));
            encodeConfig.version = NV_ENC_CONFIG_VER;
            
            // Use baseline profile for H.264 with minimal features
            encodeConfig.profileGUID = NV_ENC_H264_PROFILE_BASELINE_GUID;
            encodeConfig.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CBR;
            encodeConfig.rcParams.averageBitRate = 1000000; // 1 Mbps
            encodeConfig.rcParams.maxBitRate = 1000000;
            encodeConfig.rcParams.vbvBufferSize = 1000000 / 30; // 33.3KB
            encodeConfig.rcParams.vbvInitialDelay = 1000000 / 60; // 16.7KB
            
            // Minimal GOP structure
            encodeConfig.gopLength = 30;
            encodeConfig.frameIntervalP = 1;
            
            // Minimal H.264 specific settings
            encodeConfig.encodeCodecConfig.h264Config.idrPeriod = 30;
            encodeConfig.encodeCodecConfig.h264Config.maxNumRefFrames = 1;
            
            // Further reduce resolution to 720p for fallback
            int fallbackWidth = 1280;
            int fallbackHeight = 720;
            
            // Ensure divisible by 16
            fallbackWidth = (fallbackWidth / 16) * 16;
            fallbackHeight = (fallbackHeight / 16) * 16;
            
            std::cout << "Fallback using reduced resolution: " << fallbackWidth << "x" << fallbackHeight << std::endl;
            
            // CRITICAL: Reset all initialization params properly
            memset(&initializeParams, 0, sizeof(initializeParams));
            initializeParams.version = NV_ENC_INITIALIZE_PARAMS_VER;
            initializeParams.encodeGUID = NV_ENC_CODEC_H264_GUID;
            initializeParams.presetGUID = NV_ENC_PRESET_P1_GUID;
            initializeParams.encodeWidth = fallbackWidth;
            initializeParams.encodeHeight = fallbackHeight;
            initializeParams.maxEncodeWidth = fallbackWidth;    // CRITICAL
            initializeParams.maxEncodeHeight = fallbackHeight;  // CRITICAL
            initializeParams.darWidth = fallbackWidth;
            initializeParams.darHeight = fallbackHeight;
            initializeParams.frameRateNum = 30;  // Lower framerate for fallback
            initializeParams.frameRateDen = 1;
            initializeParams.enablePTD = 1;
            initializeParams.encodeConfig = &encodeConfig;  // CRITICAL
            
            // Log fallback parameters
            std::cout << "Fallback parameters:" << std::endl;
            std::cout << "- Resolution: " << initializeParams.encodeWidth << "x" << initializeParams.encodeHeight << std::endl;
            std::cout << "- Max resolution: " << initializeParams.maxEncodeWidth << "x" << initializeParams.maxEncodeHeight << std::endl;
            std::cout << "- Bitrate: " << encodeConfig.rcParams.averageBitRate << " bps" << std::endl;
            
            // Try initialization again
            nvStatus = nvenc.nvEncInitializeEncoder(encoder, &initializeParams);
            std::cout << "Fallback initialization returned status: " << nvStatus << std::endl;
        }
        
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to initialize encoder: " << nvStatus << std::endl;
            
            // Print detailed error information
            switch (nvStatus) {
                case 1: std::cerr << "Error: NV_ENC_ERR_NO_ENCODE_DEVICE - No encode capable devices were detected" << std::endl; break;
                case 2: std::cerr << "Error: NV_ENC_ERR_UNSUPPORTED_PARAM - Unsupported parameter was passed by the application" << std::endl; break;
                case 3: std::cerr << "Error: NV_ENC_ERR_LOCK_BUSY - Encoder device busy, probably being used by other clients" << std::endl; break;
                case 4: std::cerr << "Error: NV_ENC_ERR_INVALID_PTR - One or more invalid pointers were passed by the application" << std::endl; break;
                case 5: std::cerr << "Error: NV_ENC_ERR_INVALID_EVENT - Invalid event registration/unregistration by application" << std::endl; break;
                case 6: std::cerr << "Error: NV_ENC_ERR_INVALID_PARAM - One or more invalid parameters were passed by the application" << std::endl; break;
                case 7: std::cerr << "Error: NV_ENC_ERR_INVALID_CALL - API call was not valid for current state" << std::endl; break;
                case 8: 
                    std::cerr << "Error: NV_ENC_ERR_OUT_OF_MEMORY - GPU memory was insufficient for operation" << std::endl;
                    std::cerr << "       - This can happen if maxEncodeWidth/maxEncodeHeight are not set properly" << std::endl;
                    std::cerr << "       - It can also happen if another application is using the GPU heavily" << std::endl;
                    std::cerr << "       - Try lowering resolution further or closing other GPU applications" << std::endl;
                    break;
                case 9: std::cerr << "Error: NV_ENC_ERR_ENCODER_NOT_INITIALIZED - Encoder not initialized, need to call NvEncInitializeEncoder() first" << std::endl; break;
                case 10: std::cerr << "Error: NV_ENC_ERR_UNSUPPORTED_DEVICE - Current GPU device isn't supported by NVENC" << std::endl; break;
                default: std::cerr << "Error: Unknown NVENC error code: " << nvStatus << std::endl; break;
            }
            
            // Print current encoder parameters for debugging
            std::cout << "Debugging encoder parameters:" << std::endl;
            std::cout << "- Encode dimensions: " << initializeParams.encodeWidth << "x" << initializeParams.encodeHeight << std::endl;
            std::cout << "- Max dimensions: " << initializeParams.maxEncodeWidth << "x" << initializeParams.maxEncodeHeight << std::endl;
            std::cout << "- Frame rate: " << initializeParams.frameRateNum << "/" << initializeParams.frameRateDen << std::endl;
            std::cout << "- Rate control mode: " << encodeConfig.rcParams.rateControlMode << std::endl;
            std::cout << "- Bitrate: " << encodeConfig.rcParams.averageBitRate << " bps" << std::endl;
            std::cout << "- VBV buffer size: " << encodeConfig.rcParams.vbvBufferSize << " bytes" << std::endl;
            
            return false;
        }
        
        // 5. Create input/output buffers
        // Allocate input buffers for frames
        NV_ENC_CREATE_BITSTREAM_BUFFER createBitstreamBuffer = {0};
        createBitstreamBuffer.version = NV_ENC_CREATE_BITSTREAM_BUFFER_VER;
        
        // Initialize our member variable
        this->createInputBuffer = {0};
        this->createInputBuffer.version = NV_ENC_CREATE_INPUT_BUFFER_VER;
        this->createInputBuffer.width = alignedWidth;   // Use aligned dimensions for 720p
        this->createInputBuffer.height = alignedHeight;
        this->createInputBuffer.memoryHeap = NV_ENC_MEMORY_HEAP_SYSMEM_CACHED;
        
        // Use ARGB for better compatibility with the BGRA byte order of captured frames
        // ABGR (A-B-G-R) = (0x000000FF, 0x0000FF00, 0x00FF0000, 0xFF000000) in memory
        // BGRA in memory = (B-G-R-A) which is compatible with ABGR format for NVENC
        this->createInputBuffer.bufferFmt = NV_ENC_BUFFER_FORMAT_ABGR; // Matches BGRA input
        
        // Create only 1 buffer to minimize memory usage
        int i = 0;
        std::cout << "Creating single input/output buffer to minimize memory usage" << std::endl;
        nvStatus = nvenc.nvEncCreateInputBuffer(encoder, &this->createInputBuffer);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to create input buffer: " << nvStatus << std::endl;
            return false;
        }
        encoderInputBuffers.push_back(this->createInputBuffer.inputBuffer);
        
        nvStatus = nvenc.nvEncCreateBitstreamBuffer(encoder, &createBitstreamBuffer);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to create bitstream buffer: " << nvStatus << std::endl;
            return false;
        }
        encoderOutputBuffers.push_back(createBitstreamBuffer.bitstreamBuffer);
        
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
        
        // Scale from original resolution to encoding resolution (1280x720)
        // Simple nearest-neighbor scaling for now
        float scaleX = static_cast<float>(width) / encodeWidth;
        float scaleY = static_cast<float>(height) / encodeHeight;
        
        for (int y = 0; y < encodeHeight; y++) {
            for (int x = 0; x < encodeWidth; x++) {
                // Calculate source coordinates
                int srcX = static_cast<int>(x * scaleX);
                int srcY = static_cast<int>(y * scaleY);
                
                // Ensure bounds checking
                srcX = std::min(srcX, width - 1);
                srcY = std::min(srcY, height - 1);
                
                // Copy the pixel
                int srcOffset = (srcY * width + srcX) * 4;
                int dstOffset = y * inputPitch + x * 4;
                
                // Copy BGRA pixel
                pInputBuffer[dstOffset + 0] = rawFrame[srcOffset + 0];  // B
                pInputBuffer[dstOffset + 1] = rawFrame[srcOffset + 1];  // G
                pInputBuffer[dstOffset + 2] = rawFrame[srcOffset + 2];  // R
                pInputBuffer[dstOffset + 3] = rawFrame[srcOffset + 3];  // A
            }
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
        picParams.bufferFmt = this->createInputBuffer.bufferFmt; // Reference the member variable
        picParams.inputWidth = encodeWidth;  // Use the encoding width (1280)
        picParams.inputHeight = encodeHeight; // Use the encoding height (720)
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
    
    // Try DXGI first, then fall back to GDI
    ScreenCapture screenCapture;
    GDIScreenCapture gdiScreenCapture;
    bool usingDXGI = false;
    
    // Initialize screen capture (try DXGI first)
    if (screenCapture.initialize()) {
        usingDXGI = true;
        std::cout << "Using DXGI Desktop Duplication for screen capture" << std::endl;
    } else {
        std::cout << "DXGI Desktop Duplication not available, trying GDI fallback..." << std::endl;
        if (!gdiScreenCapture.initialize()) {
            std::cerr << "Failed to initialize screen capture with either method" << std::endl;
            return 1;
        }
        std::cout << "Using GDI BitBlt for screen capture" << std::endl;
    }
    
    // Get screen dimensions from the active capture method
    int screenWidth = usingDXGI ? screenCapture.getWidth() : gdiScreenCapture.getWidth();
    int screenHeight = usingDXGI ? screenCapture.getHeight() : gdiScreenCapture.getHeight();
    
    // Initialize video encoder with the correct dimensions
    VideoEncoder videoEncoder;
    if (!videoEncoder.initialize(screenWidth, screenHeight)) {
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
    std::cout << "  Screen Capture: " << (usingDXGI ? "DXGI Desktop Duplication" : "GDI BitBlt") << std::endl;
    std::cout << "  Resolution: " << screenWidth << "x" << screenHeight << std::endl;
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
        
        // Capture frame using appropriate method
        telemetry.captureStart = std::chrono::high_resolution_clock::now();
        bool captureSuccess = usingDXGI ? 
            screenCapture.captureFrame(rawFrame) : 
            gdiScreenCapture.captureFrame(rawFrame);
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
