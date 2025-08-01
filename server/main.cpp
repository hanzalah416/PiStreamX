/*
* piStreamX - Low Latency Screen Capture and Encoding
* Based on NVIDIA Video Codec SDK examples
*/

#include <iostream>
#include <chrono>
#include <thread>
#include <vector>
#include <mutex>
#include <atomic>
#include <fstream>
#include <string>
#include <iostream>
#include <chrono>
#include <thread>
#include <vector>
#include <mutex>
#include <atomic>
#include <fstream>
#include <string>
#include <limits>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <algorithm>

// Windows and Network includes (order matters!)
#include <WinSock2.h>
#include <windows.h>
#include <WS2tcpip.h>
#pragma comment(lib, "ws2_32.lib")

constexpr uint8_t MAGIC_V1 = 0x1A; // Magic number for protocol version 1

// Packet structures must match client exactly
#pragma pack(push, 1)
struct PacketHeader {
    uint8_t  magic;      // Protocol version identifier
    uint8_t  flags;      // Flags (bit 0: start of frame, bit 1: end of frame)
    uint16_t packetId;   // Sequence number within frame
    uint16_t payloadSize; // Size of payload
    uint16_t frameId;    // Frame identifier
};

struct FrameInfo {
    uint32_t totalSize;  // Total frame size
    uint16_t totalPackets; // Total number of packets
    uint16_t reserved;   // Reserved for future use
};
#pragma pack(pop)

// DirectX includes
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h> // For ComPtr
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

// NVIDIA Video Codec SDK includes
#include "nvEncodeAPI.h"
#pragma comment(lib, "nvencodeapi.lib")

using Microsoft::WRL::ComPtr;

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
        
        // Create logs directory if it doesn't exist
        CreateDirectoryA("logs", NULL);
        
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
    ComPtr<ID3D11Device> d3d11Device;
    ComPtr<ID3D11DeviceContext> d3d11Context;
    ComPtr<IDXGIOutputDuplication> dxgiOutputDuplication;
    ComPtr<ID3D11Texture2D> capturedTexture;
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
                                      D3D11_SDK_VERSION, &d3d11Device, &featureLevel, &d3d11Context);
        if (FAILED(hr)) {
            std::cerr << "Failed to create D3D11 device. Error code: " << hr << std::endl;
            return false;
        }
        
        // Get DXGI device
        ComPtr<IDXGIDevice> dxgiDevice;
        hr = d3d11Device.As(&dxgiDevice);
        if (FAILED(hr)) {
            std::cerr << "Failed to get DXGI device. Error code: " << hr << std::endl;
            return false;
        }
        
        // Get DXGI adapter
        ComPtr<IDXGIAdapter> dxgiAdapter;
        hr = dxgiDevice->GetAdapter(&dxgiAdapter);
        if (FAILED(hr)) {
            std::cerr << "Failed to get DXGI adapter. Error code: " << hr << std::endl;
            return false;
        }
        
        // Get output (monitor)
        ComPtr<IDXGIOutput> dxgiOutput;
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
            
            dxgiOutput.Reset();
            ++i;
        }
        
        // Now try each output until one works
        for (UINT j = 0; j < i; j++) {
            std::cout << "Trying to duplicate display output: " << j << std::endl;
            
            hr = dxgiAdapter->EnumOutputs(j, &dxgiOutput);
            if (SUCCEEDED(hr)) {
                // Query for IDXGIOutput1
                ComPtr<IDXGIOutput1> dxgiOutput1;
                hr = dxgiOutput.As(&dxgiOutput1);
                
                if (SUCCEEDED(hr)) {
                    // Create desktop duplication
                    hr = dxgiOutput1->DuplicateOutput(d3d11Device.Get(), &dxgiOutputDuplication);
                    
                    if (SUCCEEDED(hr)) {
                        std::cout << "Successfully created desktop duplication for output " << j << std::endl;
                        outputFound = true;
                        
                        // Get output description for dimensions
                        DXGI_OUTPUT_DESC outputDesc;
                        dxgiOutput->GetDesc(&outputDesc);
                        width = outputDesc.DesktopCoordinates.right - outputDesc.DesktopCoordinates.left;
                        height = outputDesc.DesktopCoordinates.bottom - outputDesc.DesktopCoordinates.top;
                        
                        std::cout << "Using DXGI Desktop Duplication for screen capture" << std::endl;
                        std::cout << "Capture dimensions: " << width << "x" << height << std::endl;
                        break;
                    } else {
                        std::cerr << "Failed to create desktop duplication for output " << j << ". Error code: " << hr << std::endl;
                    }
                } else {
                    std::cerr << "Failed to get IDXGIOutput1 for output " << j << ". Error code: " << hr << std::endl;
                }
            }
        }
        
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
        
        hr = d3d11Device->CreateTexture2D(&desc, nullptr, &capturedTexture);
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
        ComPtr<ID3D11Texture2D> desktopTexture;
        hr = desktopResource->QueryInterface(IID_PPV_ARGS(&desktopTexture));
        desktopResource->Release();
        if (FAILED(hr)) {
            std::cerr << "Failed to query desktop texture. Error code: " << hr << std::endl;
            dxgiOutputDuplication->ReleaseFrame();
            return false;
        }
        
        // Copy the desktop texture to our staging texture
        d3d11Context->CopyResource(capturedTexture.Get(), desktopTexture.Get());
        
        // Map the staging texture to CPU memory
        D3D11_MAPPED_SUBRESOURCE mappedResource;
        hr = d3d11Context->Map(capturedTexture.Get(), 0, D3D11_MAP_READ, 0, &mappedResource);
        if (FAILED(hr)) {
            std::cerr << "Failed to map texture. Error code: " << hr << std::endl;
            dxgiOutputDuplication->ReleaseFrame();
            return false;
        }
        
        // Copy the frame data
        frameData.resize(width * height * 4); // BGRA format (4 bytes per pixel)
        
        const uint8_t* src = static_cast<const uint8_t*>(mappedResource.pData);
        uint8_t* dst = frameData.data();
        
        for (int y = 0; y < height; ++y) {
            memcpy(dst, src, width * 4);
            dst += width * 4;
            src += mappedResource.RowPitch;
        }
        
        // Unmap the texture
        d3d11Context->Unmap(capturedTexture.Get(), 0);
        
        // Release the frame
        dxgiOutputDuplication->ReleaseFrame();
        
        return true;
    }
    
    int getWidth() const { return width; }
    int getHeight() const { return height; }
    
    ID3D11Device* getD3D11Device() const { return d3d11Device.Get(); }
    
private:
    void cleanup() {
        // Resources will be automatically released by ComPtr
    }
};

// Function pointer types for NVENC API
typedef NVENCSTATUS (NVENCAPI *PNVENCOPENENCODESESSION)(void* device, uint32_t deviceType, void** encoder);
typedef NVENCSTATUS (NVENCAPI *PNVENCGETENCODEGUIDCOUNT)(void*, uint32_t*);
typedef NVENCSTATUS (NVENCAPI *PNVENCGETENCODEGUIDS)(void*, GUID*, uint32_t, uint32_t*);
typedef NVENCSTATUS (NVENCAPI *PNVENCGETENCODEPRESETCOUNT)(void*, GUID, uint32_t*);
typedef NVENCSTATUS (NVENCAPI *PNVENCGETENCODEPRESETGUIDS)(void*, GUID, GUID*, uint32_t, uint32_t*);
typedef NVENCSTATUS (NVENCAPI *PNVENCGETENCODEPRESETCONFIG)(void*, GUID, GUID, NV_ENC_PRESET_CONFIG*);
typedef NVENCSTATUS (NVENCAPI *PNVENCGETENCODECAPS)(void*, GUID, NV_ENC_CAPS_PARAM*, int*);
typedef NVENCSTATUS (NVENCAPI *PNVENCINITIALIZEENCODER)(void*, NV_ENC_INITIALIZE_PARAMS*);
typedef NVENCSTATUS (NVENCAPI *PNVENCCREATEINPUTBUFFER)(void*, NV_ENC_CREATE_INPUT_BUFFER*);
typedef NVENCSTATUS (NVENCAPI *PNVENCCREATEBITSTREAMBUFFER)(void*, NV_ENC_CREATE_BITSTREAM_BUFFER*);
typedef NVENCSTATUS (NVENCAPI *PNVENCENCODEPICTURE)(void*, NV_ENC_PIC_PARAMS*);
typedef NVENCSTATUS (NVENCAPI *PNVENCLOCKBITSTREAM)(void*, NV_ENC_LOCK_BITSTREAM*);
typedef NVENCSTATUS (NVENCAPI *PNVENCUNLOCKBITSTREAM)(void*, NV_ENC_OUTPUT_PTR);
typedef NVENCSTATUS (NVENCAPI *PNVENCMAPINPUTRESOURCE)(void*, NV_ENC_MAP_INPUT_RESOURCE*);
typedef NVENCSTATUS (NVENCAPI *PNVENCUNMAPINPUTRESOURCE)(void*, NV_ENC_INPUT_PTR);
typedef NVENCSTATUS (NVENCAPI *PNVENCDESTROYINPUTBUFFER)(void*, NV_ENC_INPUT_PTR);
typedef NVENCSTATUS (NVENCAPI *PNVENCDESTROYBITSTREAMBUFFER)(void*, NV_ENC_OUTPUT_PTR);
typedef NVENCSTATUS (NVENCAPI *PNVENCINVALIDATEREFFRAMES)(void*, uint64_t);
typedef NVENCSTATUS (NVENCAPI *PNVENCREGISTERGPURESOURCE)(void*, NV_ENC_REGISTER_RESOURCE*);
typedef NVENCSTATUS (NVENCAPI *PNVENCUNREGISTERGPURESOURCE)(void*, NV_ENC_REGISTERED_PTR);
typedef NVENCSTATUS (NVENCAPI *PNVENCRECONFIGUREENCODER)(void*, NV_ENC_RECONFIGURE_PARAMS*);
typedef NVENCSTATUS (NVENCAPI *PNVENCDESTROYENCODER)(void*);
typedef NVENCSTATUS (NVENCAPI *PNVENCOPENENCODESESSIONEX)(NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS*, void**);

// Wrapper for NVENC functions
class NvEncFunctionList {
public:
    PNVENCOPENENCODESESSION nvEncOpenEncodeSession = nullptr;
    PNVENCGETENCODEGUIDCOUNT nvEncGetEncodeGUIDCount = nullptr;
    PNVENCGETENCODEGUIDS nvEncGetEncodeGUIDs = nullptr;
    PNVENCGETENCODEPRESETCOUNT nvEncGetEncodePresetCount = nullptr;
    PNVENCGETENCODEPRESETGUIDS nvEncGetEncodePresetGUIDs = nullptr;
    PNVENCGETENCODEPRESETCONFIG nvEncGetEncodePresetConfig = nullptr;
    PNVENCGETENCODECAPS nvEncGetEncodeCaps = nullptr;
    PNVENCINITIALIZEENCODER nvEncInitializeEncoder = nullptr;
    PNVENCCREATEINPUTBUFFER nvEncCreateInputBuffer = nullptr;
    PNVENCCREATEBITSTREAMBUFFER nvEncCreateBitstreamBuffer = nullptr;
    PNVENCENCODEPICTURE nvEncEncodePicture = nullptr;
    PNVENCLOCKBITSTREAM nvEncLockBitstream = nullptr;
    PNVENCUNLOCKBITSTREAM nvEncUnlockBitstream = nullptr;
    PNVENCMAPINPUTRESOURCE nvEncMapInputResource = nullptr;
    PNVENCUNMAPINPUTRESOURCE nvEncUnmapInputResource = nullptr;
    PNVENCDESTROYINPUTBUFFER nvEncDestroyInputBuffer = nullptr;
    PNVENCDESTROYBITSTREAMBUFFER nvEncDestroyBitstreamBuffer = nullptr;
    PNVENCINVALIDATEREFFRAMES nvEncInvalidateRefFrames = nullptr;
    PNVENCREGISTERGPURESOURCE nvEncRegisterResource = nullptr;
    PNVENCUNREGISTERGPURESOURCE nvEncUnregisterResource = nullptr;
    PNVENCRECONFIGUREENCODER nvEncReconfigureEncoder = nullptr;
    PNVENCDESTROYENCODER nvEncDestroyEncoder = nullptr;
    PNVENCOPENENCODESESSIONEX nvEncOpenEncodeSessionEx = nullptr;
};

// NVENC encoder class
class NVENCEncoder {
private:
    void* encoder = nullptr;
    NvEncFunctionList nvenc;
    HMODULE nvEncLib = nullptr;
    
    // D3D11 resources
    ComPtr<ID3D11Device> d3d11Device;
    ComPtr<ID3D11DeviceContext> d3d11Context;
    
    // NVENC resources
    NV_ENC_INITIALIZE_PARAMS initializeParams = {NV_ENC_INITIALIZE_PARAMS_VER};
    NV_ENC_CONFIG encodeConfig = {NV_ENC_CONFIG_VER};
    
    // Input and output buffers
    struct EncoderBuffer {
        void* inputBuffer = nullptr;
        void* bitstreamBuffer = nullptr;
        ComPtr<ID3D11Texture2D> texture;
        void* registeredResource = nullptr;
    };
    
    std::vector<EncoderBuffer> encoderBuffers;
    int currentBufferIndex = 0;
    
    int width = 0;
    int height = 0;
    int encodeWidth = 0;
    int encodeHeight = 0;
    bool initialized = false;
    
public:
    NVENCEncoder() = default;
    ~NVENCEncoder() {
        cleanup();
    }
    
    bool initialize(int width, int height, ID3D11Device* d3d11Device) {
        this->width = width;
        this->height = height;
        this->d3d11Device = d3d11Device;
        d3d11Device->GetImmediateContext(&d3d11Context);
        
        // For best performance while maintaining quality, choose resolution divisible by 16
        encodeWidth = (width + 15) / 16 * 16;
        encodeHeight = (height + 15) / 16 * 16;
        
        std::cout << "Initializing NVENC encoder with resolution " << width << "x" << height << std::endl;
        std::cout << "Aligned encode dimensions: " << encodeWidth << "x" << encodeHeight << std::endl;
        
        // Load NVENC API
        if (!loadNvEncApi()) {
            std::cerr << "Failed to load NVENC API" << std::endl;
            return false;
        }
        
        // Open an encoding session
        NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS openParams = {NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER};
        openParams.device = d3d11Device;
        openParams.deviceType = NV_ENC_DEVICE_TYPE_DIRECTX;
        openParams.apiVersion = NVENCAPI_VERSION;
        
        NVENCSTATUS nvStatus = nvenc.nvEncOpenEncodeSessionEx(&openParams, &encoder);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to open NVENC encode session: " << nvStatus << std::endl;
            return false;
        }
        
        // Initialize encoder for low latency
        if (!configureEncoderForLowLatency()) {
            std::cerr << "Failed to configure encoder" << std::endl;
            return false;
        }
        
        // Create input and output buffers
        if (!createBuffers()) {
            std::cerr << "Failed to create encoder buffers" << std::endl;
            return false;
        }
        
        initialized = true;
        std::cout << "NVENC encoder initialized successfully" << std::endl;
        return true;
    }
    
    bool encodeFrame(const std::vector<uint8_t>& rawFrame, std::vector<uint8_t>& encodedFrame) {
        if (!initialized || encoderBuffers.empty()) {
            std::cerr << "Encoder not properly initialized" << std::endl;
            return false;
        }
        
        // Validate frame size
        if (rawFrame.size() != width * height * 4) {
            std::cerr << "Invalid frame size: " << rawFrame.size() 
                      << " bytes (expected " << width * height * 4 << " bytes)" << std::endl;
            return false;
        }
        
        // Use current buffer in ring buffer
        auto& buffer = encoderBuffers[currentBufferIndex];
        
        // Upload frame data to the texture
        if (!uploadFrameData(buffer, rawFrame)) {
            std::cerr << "Failed to upload frame data" << std::endl;
            return false;
        }
        
        // Map registered resource to input buffer
        NV_ENC_MAP_INPUT_RESOURCE mapParams = {NV_ENC_MAP_INPUT_RESOURCE_VER};
        mapParams.registeredResource = buffer.registeredResource;
        
        NVENCSTATUS nvStatus = nvenc.nvEncMapInputResource(encoder, &mapParams);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to map input resource: " << nvStatus << std::endl;
            return false;
        }
        
        // Encode the frame
        NV_ENC_PIC_PARAMS picParams = {NV_ENC_PIC_PARAMS_VER};
        picParams.inputBuffer = mapParams.mappedResource;
        picParams.bufferFmt = NV_ENC_BUFFER_FORMAT_ARGB;
        picParams.inputWidth = encodeWidth;
        picParams.inputHeight = encodeHeight;
        picParams.outputBitstream = buffer.bitstreamBuffer;
        picParams.completionEvent = nullptr;
        picParams.pictureStruct = NV_ENC_PIC_STRUCT_FRAME;
        
        // Set frame type as needed
        static int frameCount = 0;
        if (frameCount++ % 60 == 0) {
            // Force an IDR frame every 60 frames for better stream resilience
            picParams.encodePicFlags = NV_ENC_PIC_FLAG_FORCEIDR;
        }
        
        // Add additional debug output
        std::cout << "Encoding frame " << frameCount << " with dimensions " 
                  << picParams.inputWidth << "x" << picParams.inputHeight << std::endl;
        
        nvStatus = nvenc.nvEncEncodePicture(encoder, &picParams);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to encode picture: " << nvStatus << std::endl;
            std::cerr << "  Input dimensions: " << picParams.inputWidth << "x" << picParams.inputHeight << std::endl;
            std::cerr << "  Buffer format: " << picParams.bufferFmt << std::endl;
            nvenc.nvEncUnmapInputResource(encoder, mapParams.mappedResource);
            return false;
        }
        
        // Unmap input resource
        nvenc.nvEncUnmapInputResource(encoder, mapParams.mappedResource);
        
        // Lock the bitstream to get the encoded data
        NV_ENC_LOCK_BITSTREAM lockParams = {NV_ENC_LOCK_BITSTREAM_VER};
        lockParams.outputBitstream = buffer.bitstreamBuffer;
        lockParams.doNotWait = false;
        
        nvStatus = nvenc.nvEncLockBitstream(encoder, &lockParams);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to lock bitstream: " << nvStatus << std::endl;
            return false;
        }
        
        // Copy the encoded data
        encodedFrame.resize(lockParams.bitstreamSizeInBytes);
        memcpy(encodedFrame.data(), lockParams.bitstreamBufferPtr, lockParams.bitstreamSizeInBytes);
        
        // Unlock the bitstream
        nvStatus = nvenc.nvEncUnlockBitstream(encoder, buffer.bitstreamBuffer);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to unlock bitstream: " << nvStatus << std::endl;
            return false;
        }
        
        // Move to the next buffer
        currentBufferIndex = (currentBufferIndex + 1) % encoderBuffers.size();
        
        return true;
    }
    
private:
    bool loadNvEncApi() {
        // Load NVENC library
        nvEncLib = LoadLibraryA("nvEncodeAPI64.dll");
        if (!nvEncLib) {
            std::cerr << "Failed to load nvEncodeAPI64.dll" << std::endl;
            return false;
        }
        
        // Get entry point
        typedef NVENCSTATUS (NVENCAPI *NvEncodeAPIGetMaxSupportedVersionProc)(uint32_t*);
        NvEncodeAPIGetMaxSupportedVersionProc nvEncGetMaxSupportedVersion = 
            (NvEncodeAPIGetMaxSupportedVersionProc)GetProcAddress(nvEncLib, "NvEncodeAPIGetMaxSupportedVersion");
        
        if (!nvEncGetMaxSupportedVersion) {
            std::cerr << "Failed to get NvEncodeAPIGetMaxSupportedVersion entry point" << std::endl;
            return false;
        }
        
        uint32_t version = 0;
        NVENCSTATUS nvStatus = nvEncGetMaxSupportedVersion(&version);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to query max supported version: " << nvStatus << std::endl;
            return false;
        }
        
        uint32_t currentVersion = (NVENCAPI_MAJOR_VERSION << 4) | NVENCAPI_MINOR_VERSION;
        if (currentVersion > version) {
            std::cerr << "Current driver version does not support this NVENC version" << std::endl;
            return false;
        }
        
        // Get function list
        typedef NVENCSTATUS (NVENCAPI *NvEncodeAPICreateInstanceProc)(NV_ENCODE_API_FUNCTION_LIST*);
        NvEncodeAPICreateInstanceProc nvEncodeAPICreateInstance = 
            (NvEncodeAPICreateInstanceProc)GetProcAddress(nvEncLib, "NvEncodeAPICreateInstance");
        
        if (!nvEncodeAPICreateInstance) {
            std::cerr << "Failed to get NvEncodeAPICreateInstance entry point" << std::endl;
            return false;
        }
        
        NV_ENCODE_API_FUNCTION_LIST encFuncList = {NV_ENCODE_API_FUNCTION_LIST_VER};
        nvStatus = nvEncodeAPICreateInstance(&encFuncList);
        if (nvStatus != NV_ENC_SUCCESS) {
            std::cerr << "Failed to create NVENC API instance: " << nvStatus << std::endl;
            return false;
        }
        
        // Copy function pointers
        nvenc.nvEncOpenEncodeSession = encFuncList.nvEncOpenEncodeSession;
        nvenc.nvEncGetEncodeGUIDCount = encFuncList.nvEncGetEncodeGUIDCount;
        nvenc.nvEncGetEncodeGUIDs = encFuncList.nvEncGetEncodeGUIDs;
        nvenc.nvEncGetEncodePresetCount = encFuncList.nvEncGetEncodePresetCount;
        nvenc.nvEncGetEncodePresetGUIDs = encFuncList.nvEncGetEncodePresetGUIDs;
        nvenc.nvEncGetEncodePresetConfig = encFuncList.nvEncGetEncodePresetConfig;
        nvenc.nvEncGetEncodeCaps = encFuncList.nvEncGetEncodeCaps;
        nvenc.nvEncInitializeEncoder = encFuncList.nvEncInitializeEncoder;
        nvenc.nvEncCreateInputBuffer = encFuncList.nvEncCreateInputBuffer;
        nvenc.nvEncCreateBitstreamBuffer = encFuncList.nvEncCreateBitstreamBuffer;
        nvenc.nvEncEncodePicture = encFuncList.nvEncEncodePicture;
        nvenc.nvEncLockBitstream = encFuncList.nvEncLockBitstream;
        nvenc.nvEncUnlockBitstream = encFuncList.nvEncUnlockBitstream;
        nvenc.nvEncMapInputResource = encFuncList.nvEncMapInputResource;
        nvenc.nvEncUnmapInputResource = encFuncList.nvEncUnmapInputResource;
        nvenc.nvEncDestroyInputBuffer = encFuncList.nvEncDestroyInputBuffer;
        nvenc.nvEncDestroyBitstreamBuffer = encFuncList.nvEncDestroyBitstreamBuffer;
        nvenc.nvEncInvalidateRefFrames = encFuncList.nvEncInvalidateRefFrames;
        nvenc.nvEncRegisterResource = encFuncList.nvEncRegisterResource;
        nvenc.nvEncUnregisterResource = encFuncList.nvEncUnregisterResource;
        nvenc.nvEncReconfigureEncoder = encFuncList.nvEncReconfigureEncoder;
        nvenc.nvEncDestroyEncoder = encFuncList.nvEncDestroyEncoder;
        nvenc.nvEncOpenEncodeSessionEx = encFuncList.nvEncOpenEncodeSessionEx;
        
        std::cout << "NVENC API loaded successfully" << std::endl;
        return true;
    }
    
  bool configureEncoderForLowLatency() {
    // First check if the input dimensions are a multiple of 16
    if (encodeWidth % 16 != 0 || encodeHeight % 16 != 0) {
      std::cout << "Warning: Adjusting dimensions to be multiple of 16..." << std::endl;
      encodeWidth = (width + 15) / 16 * 16;
      encodeHeight = (height + 15) / 16 * 16;
      std::cout << "New encode dimensions: " << encodeWidth << "x" << encodeHeight << std::endl;
    }

    // Check if H.264 encoding is supported
    uint32_t encodeGUIDCount = 0;
    NVENCSTATUS nvStatus = nvenc.nvEncGetEncodeGUIDCount(encoder, &encodeGUIDCount);
    if (nvStatus != NV_ENC_SUCCESS) {
        std::cerr << "Failed to get encode GUID count: " << nvStatus << std::endl;
        return false;
    }

    std::vector<GUID> encodeGUIDs(encodeGUIDCount);
    nvStatus = nvenc.nvEncGetEncodeGUIDs(encoder, encodeGUIDs.data(), encodeGUIDCount, &encodeGUIDCount);
    if (nvStatus != NV_ENC_SUCCESS) {
        std::cerr << "Failed to get encode GUIDs: " << nvStatus << std::endl;
        return false;
    }

    bool h264Supported = false;
    for (uint32_t i = 0; i < encodeGUIDCount; i++) {
        if (memcmp(&encodeGUIDs[i], &NV_ENC_CODEC_H264_GUID, sizeof(GUID)) == 0) {
            h264Supported = true;
            break;
        }
    }

    if (!h264Supported) {
        std::cerr << "H.264 encoding not supported on this GPU" << std::endl;
        return false;
    }

    // Get preset GUIDs
    uint32_t presetGUIDCount = 0;
    nvStatus = nvenc.nvEncGetEncodePresetCount(encoder, NV_ENC_CODEC_H264_GUID, &presetGUIDCount);
    if (nvStatus != NV_ENC_SUCCESS) {
        std::cerr << "Failed to get preset count: " << nvStatus << std::endl;
        return false;
    }

    std::vector<GUID> presetGUIDs(presetGUIDCount);
    nvStatus = nvenc.nvEncGetEncodePresetGUIDs(encoder, NV_ENC_CODEC_H264_GUID, presetGUIDs.data(), presetGUIDCount, &presetGUIDCount);
    if (nvStatus != NV_ENC_SUCCESS) {
        std::cerr << "Failed to get preset GUIDs: " << nvStatus << std::endl;
        return false;
    }

    // Use the low latency preset if available, otherwise use the first available preset
    GUID selectedPresetGUID = presetGUIDs[0];
    bool presetFound = false;

    // Look for a low latency preset
    for (const auto& presetGUID : presetGUIDs) {
        NV_ENC_PRESET_CONFIG presetConfig = {NV_ENC_PRESET_CONFIG_VER};
        presetConfig.presetCfg.version = NV_ENC_CONFIG_VER;

        nvStatus = nvenc.nvEncGetEncodePresetConfig(encoder, NV_ENC_CODEC_H264_GUID, presetGUID, &presetConfig);
        if (nvStatus == NV_ENC_SUCCESS) {
            selectedPresetGUID = presetGUID;
            presetFound = true;
            std::cout << "Using compatible preset for low latency configuration" << std::endl;
            break;
        }
    }

    if (!presetFound) {
        std::cerr << "No compatible preset found for low latency configuration" << std::endl;
        return false;
    }

    // Initialize encoder parameters with the selected preset
    initializeParams.version = NV_ENC_INITIALIZE_PARAMS_VER;
    initializeParams.encodeGUID = NV_ENC_CODEC_H264_GUID;
    initializeParams.presetGUID = selectedPresetGUID;
    initializeParams.encodeWidth = encodeWidth;
    initializeParams.encodeHeight = encodeHeight;
    initializeParams.darWidth = width;
    initializeParams.darHeight = height;
    initializeParams.frameRateNum = 60;
    initializeParams.frameRateDen = 1;
    initializeParams.enablePTD = 1;
    initializeParams.reportSliceOffsets = 0;
    initializeParams.enableSubFrameWrite = 0;
    initializeParams.maxEncodeWidth = encodeWidth;
    initializeParams.maxEncodeHeight = encodeHeight;

    NV_ENC_PRESET_CONFIG presetConfig = {NV_ENC_PRESET_CONFIG_VER};
    presetConfig.presetCfg.version = NV_ENC_CONFIG_VER;

    nvStatus = nvenc.nvEncGetEncodePresetConfig(encoder, NV_ENC_CODEC_H264_GUID, selectedPresetGUID, &presetConfig);
    if (nvStatus != NV_ENC_SUCCESS) {
        std::cerr << "Failed to get preset config: " << nvStatus << std::endl;
        return false;
    }

    // Copy the preset config to our encoder config
    memcpy(&encodeConfig, &presetConfig.presetCfg, sizeof(encodeConfig));

    // Customize the config for low latency
    encodeConfig.profileGUID = NV_ENC_H264_PROFILE_BASELINE_GUID; // Use baseline for maximum compatibility
    encodeConfig.gopLength = NVENC_INFINITE_GOPLENGTH;
    encodeConfig.frameIntervalP = 1;  // Use only P-frames (no B-frames)

    // Configure rate control for CBR low latency
    encodeConfig.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CBR;

    // Calculate bit rate based on resolution (0.1 bits per pixel at 60 fps)
    uint32_t bitRateInKBps = static_cast<uint32_t>((encodeWidth * encodeHeight * 60 * 0.1) / 1000);
    encodeConfig.rcParams.averageBitRate = bitRateInKBps * 1000;  // In bps
    encodeConfig.rcParams.maxBitRate = encodeConfig.rcParams.averageBitRate;

    // Set VBV buffer size for low latency
    encodeConfig.rcParams.vbvBufferSize = encodeConfig.rcParams.averageBitRate / 60;
    encodeConfig.rcParams.vbvInitialDelay = encodeConfig.rcParams.vbvBufferSize;

    // Specify output in byte stream format (Annex B)
    encodeConfig.encodeCodecConfig.h264Config.outputAUD = 1;
    encodeConfig.encodeCodecConfig.h264Config.sliceMode = 0;  // Disable slice mode for simplicity

    // Set config pointer
    initializeParams.encodeConfig = &encodeConfig;

    // Initialize the encoder
    std::cout << "Initializing encoder with selected preset..." << std::endl;
    nvStatus = nvenc.nvEncInitializeEncoder(encoder, &initializeParams);
    if (nvStatus != NV_ENC_SUCCESS) {
        std::cerr << "Failed to initialize encoder: " << nvStatus << std::endl;
        return false;
    }

    std::cout << "Encoder initialized successfully" << std::endl;
    return true;
}
    bool createBuffers() {
        // Create input and output buffers for double buffering
        encoderBuffers.resize(2);
        
        for (int i = 0; i < 2; i++) {
            auto& buffer = encoderBuffers[i];
            
            // Create input texture
            D3D11_TEXTURE2D_DESC texDesc = {};
            texDesc.Width = encodeWidth;
            texDesc.Height = encodeHeight;
            texDesc.MipLevels = 1;
            texDesc.ArraySize = 1;
            texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            texDesc.SampleDesc.Count = 1;
            texDesc.SampleDesc.Quality = 0;
            texDesc.Usage = D3D11_USAGE_DEFAULT;
            texDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
            texDesc.CPUAccessFlags = 0;
            texDesc.MiscFlags = 0;
            
            HRESULT hr = d3d11Device->CreateTexture2D(&texDesc, nullptr, &buffer.texture);
            if (FAILED(hr)) {
                std::cerr << "Failed to create input texture: " << hr << std::endl;
                return false;
            }
            
            // Register texture with NVENC
            NV_ENC_REGISTER_RESOURCE registerParams = {NV_ENC_REGISTER_RESOURCE_VER};
            registerParams.resourceType = NV_ENC_INPUT_RESOURCE_TYPE_DIRECTX;
            registerParams.resourceToRegister = buffer.texture.Get();
            registerParams.width = encodeWidth;
            registerParams.height = encodeHeight;
            registerParams.bufferFormat = NV_ENC_BUFFER_FORMAT_ARGB;
            registerParams.bufferUsage = NV_ENC_INPUT_IMAGE;
            
            NVENCSTATUS nvStatus = nvenc.nvEncRegisterResource(encoder, &registerParams);
            if (nvStatus != NV_ENC_SUCCESS) {
                std::cerr << "Failed to register resource: " << nvStatus << std::endl;
                return false;
            }
            
            buffer.registeredResource = registerParams.registeredResource;
            
            // Create bitstream buffer for output
            NV_ENC_CREATE_BITSTREAM_BUFFER createBitstreamParams = {NV_ENC_CREATE_BITSTREAM_BUFFER_VER};
            
            nvStatus = nvenc.nvEncCreateBitstreamBuffer(encoder, &createBitstreamParams);
            if (nvStatus != NV_ENC_SUCCESS) {
                std::cerr << "Failed to create bitstream buffer: " << nvStatus << std::endl;
                return false;
            }
            
            buffer.bitstreamBuffer = createBitstreamParams.bitstreamBuffer;
        }
        
        std::cout << "Created " << encoderBuffers.size() << " encoder buffers" << std::endl;
        return true;
    }
    
    bool uploadFrameData(EncoderBuffer& buffer, const std::vector<uint8_t>& frameData) {
        // Create staging texture
        ComPtr<ID3D11Texture2D> stagingTexture;
        D3D11_TEXTURE2D_DESC stagingDesc = {};
        stagingDesc.Width = width;
        stagingDesc.Height = height;
        stagingDesc.MipLevels = 1;
        stagingDesc.ArraySize = 1;
        stagingDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        stagingDesc.SampleDesc.Count = 1;
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        
        HRESULT hr = d3d11Device->CreateTexture2D(&stagingDesc, nullptr, &stagingTexture);
        if (FAILED(hr)) {
            std::cerr << "Failed to create staging texture: " << hr << std::endl;
            return false;
        }
        
        // Map staging texture
        D3D11_MAPPED_SUBRESOURCE mapped;
        hr = d3d11Context->Map(stagingTexture.Get(), 0, D3D11_MAP_WRITE, 0, &mapped);
        if (FAILED(hr)) {
            std::cerr << "Failed to map staging texture: " << hr << std::endl;
            return false;
        }
        
        // Copy frame data to staging texture
        const uint8_t* src = frameData.data();
        uint8_t* dst = reinterpret_cast<uint8_t*>(mapped.pData);
        
        for (int y = 0; y < height; y++) {
            memcpy(dst, src, width * 4);
            src += width * 4;
            dst += mapped.RowPitch;
        }
        
        d3d11Context->Unmap(stagingTexture.Get(), 0);
        
        // Copy from staging texture to input texture
        d3d11Context->CopyResource(buffer.texture.Get(), stagingTexture.Get());
        
        return true;
    }
    
    void cleanup() {
        if (encoder) {
            // Destroy all resources
            for (auto& buffer : encoderBuffers) {
                if (buffer.bitstreamBuffer) {
                    nvenc.nvEncDestroyBitstreamBuffer(encoder, buffer.bitstreamBuffer);
                }
                
                if (buffer.registeredResource) {
                    nvenc.nvEncUnregisterResource(encoder, buffer.registeredResource);
                }
            }
            
            // Destroy encoder
            nvenc.nvEncDestroyEncoder(encoder);
            
            // No need to close session - nvEncDestroyEncoder does this
            encoder = nullptr;
        }
        
        // Unload library
        if (nvEncLib) {
            FreeLibrary(nvEncLib);
            nvEncLib = nullptr;
        }
    }
};

namespace UDPServerConstants {
    static constexpr size_t MAX_PACKET_SIZE = 65507;      // Maximum safe UDP packet size
    static constexpr size_t HEADER_SIZE = sizeof(PacketHeader);
    static constexpr size_t FRAME_INFO_SIZE = sizeof(FrameInfo);
    static constexpr size_t MAX_PAYLOAD_SIZE = MAX_PACKET_SIZE - HEADER_SIZE;
    static constexpr size_t RECEIVE_BUFFER_SIZE = MAX_PACKET_SIZE;  // Buffer for recvfrom()
}

// Simple UDP networking class
class UDPServer {
private:
    SOCKET serverSocket;
    sockaddr_in clientAddr;
    bool clientConnected;
    std::vector<uint8_t> receiveBuffer;

    void cleanup() {
        if (serverSocket != INVALID_SOCKET) {
            closesocket(serverSocket);
            serverSocket = INVALID_SOCKET;
        }
        WSACleanup();
    }
    
public:
    UDPServer() : serverSocket(INVALID_SOCKET), clientConnected(false) {}
    ~UDPServer() {
        cleanup();
    }
    
    bool initialize(int port = 8888) {
        // Initialize receive buffer
        receiveBuffer.resize(UDPServerConstants::RECEIVE_BUFFER_SIZE);
        
        // Initialize Winsock
        WSADATA wsaData;
        if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
            std::cerr << "WSAStartup failed" << std::endl;
            return false;
        }
        
        // Create socket
        serverSocket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (serverSocket == INVALID_SOCKET) {
            std::cerr << "Socket creation failed: " << WSAGetLastError() << std::endl;
            WSACleanup();
            return false;
        }
        
        // Bind socket
        sockaddr_in serverAddr;
        serverAddr.sin_family = AF_INET;
        serverAddr.sin_addr.s_addr = INADDR_ANY;
        serverAddr.sin_port = htons(port);
        
        if (bind(serverSocket, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
            std::cerr << "Bind failed: " << WSAGetLastError() << std::endl;
            closesocket(serverSocket);
            WSACleanup();
            return false;
        }
        
        // Set non-blocking mode
        u_long mode = 1;
        if (ioctlsocket(serverSocket, FIONBIO, &mode) == SOCKET_ERROR) {
            std::cerr << "Failed to set non-blocking mode: " << WSAGetLastError() << std::endl;
        }
        
        std::cout << "UDP server initialized on port " << port << std::endl;
        return true;
    }
    
    bool waitForClient(int timeoutMs = 5000) {
        if (clientConnected) {
            return true;
        }
        
        int addrLen = sizeof(clientAddr);
        
        auto startTime = std::chrono::steady_clock::now();
        
        while (true) {
            // Check for a connection request packet using properly sized buffer
            int bytesReceived = recvfrom(serverSocket, reinterpret_cast<char*>(receiveBuffer.data()), 
                                       static_cast<int>(receiveBuffer.size()), 0, 
                                       (sockaddr*)&clientAddr, &addrLen);
            
            if (bytesReceived > 0) {
                char clientIP[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &clientAddr.sin_addr, clientIP, sizeof(clientIP));
                std::cout << "Client connected from " << clientIP << ":" << ntohs(clientAddr.sin_port) << std::endl;
                
                // Send acknowledgment
                const char* ack = "CONNECTED";
                sendto(serverSocket, ack, static_cast<int>(strlen(ack)), 0, (sockaddr*)&clientAddr, sizeof(clientAddr));
                
                clientConnected = true;
                return true;
            }
            
            // Check timeout
            auto currentTime = std::chrono::steady_clock::now();
            auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(currentTime - startTime).count();
            
            if (elapsedMs >= timeoutMs) {
                return false;
            }
            
            // Sleep to avoid busy waiting
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    
    bool sendFrame(const std::vector<uint8_t>& frameData) {
        if (!clientConnected) {
            return false;
        }

        static uint16_t frameId = 0;
        const size_t totalSize = frameData.size();
        
        // Check if frame size exceeds what we can handle
        if (totalSize > UINT32_MAX) {
            std::cerr << "Frame size " << totalSize << " exceeds maximum supported size" << std::endl;
            return false;
        }
        
        // Calculate total packets needed
        const size_t calculatedPackets = (totalSize + UDPServerConstants::MAX_PAYLOAD_SIZE - 1) / UDPServerConstants::MAX_PAYLOAD_SIZE;
        
        // Check if packet count exceeds uint16_t range
        if (calculatedPackets > UINT16_MAX) {
            std::cerr << "Required packet count " << calculatedPackets 
                      << " exceeds maximum supported packets (" << UINT16_MAX << ")" << std::endl;
            return false;
        }
        
        const uint16_t totalPackets = static_cast<uint16_t>(calculatedPackets);
        
        // Prepare frame info
        FrameInfo frameInfo;
        frameInfo.totalSize = static_cast<uint32_t>(totalSize);
        frameInfo.totalPackets = totalPackets;
        frameInfo.reserved = 0;
        
        std::cout << "Sending frame " << frameId << " (size: " << totalSize 
                  << ", packets: " << totalPackets << ")" << std::endl;
                  
        // Send packets
        for (uint16_t packetId = 0; packetId < totalPackets; packetId++) {
            // Calculate starting offset in frame data
            size_t prevPacketPayload = UDPServerConstants::MAX_PAYLOAD_SIZE;
            if (packetId == 0) {
                prevPacketPayload -= UDPServerConstants::FRAME_INFO_SIZE;
            }
            size_t offset = packetId * prevPacketPayload;
            size_t remaining = totalSize - offset;
            
            // For first packet, account for FrameInfo in payload size
            size_t maxPayload = (packetId == 0) 
                ? UDPServerConstants::MAX_PAYLOAD_SIZE - UDPServerConstants::FRAME_INFO_SIZE
                : UDPServerConstants::MAX_PAYLOAD_SIZE;
                
            uint16_t payloadSize = static_cast<uint16_t>(std::min(remaining, maxPayload));
            
            // Prepare packet header
            PacketHeader header;
            header.magic = MAGIC_V1;
            header.flags = (packetId == 0) ? 0x01 : 0x00; // Set start flag for first packet
            header.flags |= (packetId == totalPackets - 1) ? 0x02 : 0x00; // Set end flag for last packet
            header.packetId = packetId;
            header.payloadSize = payloadSize;
            header.frameId = frameId;
            
            // Log packet header we're about to send
            std::cout << "Sending packet header:"
                      << "\n  Magic: 0x" << std::hex << static_cast<int>(header.magic)
                      << "\n  Flags: 0x" << std::hex << static_cast<int>(header.flags)
                      << "\n  Packet ID: " << std::dec << header.packetId
                      << "\n  Frame ID: " << header.frameId
                      << "\n  Payload Size: " << header.payloadSize << " bytes" << std::endl;
            
            // Create complete packet
            std::vector<uint8_t> packet;
            packet.reserve(sizeof(PacketHeader) + (packetId == 0 ? sizeof(FrameInfo) : 0) + payloadSize);
            
            // Add header
            const uint8_t* headerBytes = reinterpret_cast<const uint8_t*>(&header);
            packet.insert(packet.end(), headerBytes, headerBytes + sizeof(PacketHeader));
            
            // Add frame info for first packet
            if (packetId == 0) {
                const uint8_t* frameInfoBytes = reinterpret_cast<const uint8_t*>(&frameInfo);
                packet.insert(packet.end(), frameInfoBytes, frameInfoBytes + sizeof(FrameInfo));
            }
            
            // Add payload
            packet.insert(packet.end(), 
                         frameData.begin() + offset,
                         frameData.begin() + offset + payloadSize);
                         
            // Send packet
            int result = sendto(serverSocket, 
                              reinterpret_cast<const char*>(packet.data()),
                              static_cast<int>(packet.size()),
                              0, (sockaddr*)&clientAddr, sizeof(clientAddr));
                              
            if (result == SOCKET_ERROR) {
                int error = WSAGetLastError();
                std::cerr << "Failed to send packet " << packetId << "/" << totalPackets 
                          << ". Error: " << error << std::endl;
                return false;
            }
            
            std::cout << "Sent packet " << packetId << "/" << totalPackets 
                      << " (size: " << packet.size() << " bytes)" << std::endl;
        }
        
        frameId++;
        return true;
    }
};

int main() {
    std::cout << "piStreamX Low Latency Screen Capture Server" << std::endl;
    std::cout << "==========================================" << std::endl;
    
    // Initialize telemetry
    TelemetryLogger telemetryLogger;
    
    // Initialize screen capture
    ScreenCapture screenCapture;
    if (!screenCapture.initialize()) {
        std::cerr << "Failed to initialize screen capture" << std::endl;
        return 1;
    }
    
    // Initialize encoder
    NVENCEncoder encoder;
    if (!encoder.initialize(screenCapture.getWidth(), screenCapture.getHeight(), screenCapture.getD3D11Device())) {
        std::cerr << "Failed to initialize encoder" << std::endl;
        return 1;
    }
    
    // Initialize network
    UDPServer server;
    if (!server.initialize(8888)) {
        std::cerr << "Failed to initialize UDP server" << std::endl;
        return 1;
    }
    
    std::cout << "Waiting for client connection..." << std::endl;
    if (!server.waitForClient(60000)) { // Wait up to 60 seconds
        std::cerr << "No client connected within timeout period" << std::endl;
        return 1;
    }
    
    std::cout << "Starting streaming loop" << std::endl;
    
    // Streaming loop
    std::vector<uint8_t> capturedFrame;
    std::vector<uint8_t> encodedFrame;
    uint64_t frameId = 0;
    
    while (true) {
        FrameTelemetry telemetry;
        telemetry.frameId = frameId++;
        
        // Capture frame
        telemetry.captureStart = std::chrono::high_resolution_clock::now();
        bool frameAvailable = screenCapture.captureFrame(capturedFrame);
        telemetry.captureEnd = std::chrono::high_resolution_clock::now();
        
        if (!frameAvailable) {
            // No new frame, skip this iteration
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        
        // Encode frame
        telemetry.encodeStart = std::chrono::high_resolution_clock::now();
        if (!encoder.encodeFrame(capturedFrame, encodedFrame)) {
            std::cerr << "Failed to encode frame" << std::endl;
            break;
        }
        telemetry.encodeEnd = std::chrono::high_resolution_clock::now();
        
        // Send frame
        telemetry.sendStart = std::chrono::high_resolution_clock::now();
        if (!server.sendFrame(encodedFrame)) {
            std::cerr << "Failed to send frame" << std::endl;
            break;
        }
        telemetry.sendEnd = std::chrono::high_resolution_clock::now();
        
        // Log telemetry
        telemetry.packetSize = encodedFrame.size();
        telemetryLogger.logFrame(telemetry);
        
        // Print stats occasionally
        if (frameId % 100 == 0) {
            auto captureTime = std::chrono::duration_cast<std::chrono::milliseconds>(
                telemetry.captureEnd - telemetry.captureStart).count();
                
            auto encodeTime = std::chrono::duration_cast<std::chrono::milliseconds>(
                telemetry.encodeEnd - telemetry.encodeStart).count();
                
            auto sendTime = std::chrono::duration_cast<std::chrono::milliseconds>(
                telemetry.sendEnd - telemetry.sendStart).count();
                
            auto totalTime = std::chrono::duration_cast<std::chrono::milliseconds>(
                telemetry.sendEnd - telemetry.captureStart).count();
                
            std::cout << "Frame " << frameId << ": "
                      << "Capture: " << captureTime << "ms, "
                      << "Encode: " << encodeTime << "ms, "
                      << "Send: " << sendTime << "ms, "
                      << "Total: " << totalTime << "ms, "
                      << "Size: " << encodedFrame.size() << " bytes" << std::endl;
        }
        
        // Cap frame rate if needed
        // std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60 FPS
    }
    
    std::cout << "Streaming ended" << std::endl;
    return 0;
}
