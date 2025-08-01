// nvdec_d3d11_client.cpp
// A working UDP-based client for receiving H.264 frames, decoding with NVDEC, and displaying via Direct3D11.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

// CUDA includes
#include <cuda.h>
#include <cuda_runtime.h>
#include <cuda_d3d11_interop.h>
#include <nvcuvid.h>
#define CUDA_FORCE_NO_DEPRECATION
#include <cudaD3D11.h>

#include <vector>
#include <iostream>
#include <string.h>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <array>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "cuda.lib")
#pragma comment(lib, "cudart.lib")
#pragma comment(lib, "nvcuvid.lib")
#pragma comment(lib, "cudart_static.lib")

// Use CUDA driver API functions instead of runtime API for D3D11 interop
#define CUDA_DRIVER_API

// Forward declarations for CUDA Driver API functions
extern "C" {
    CUresult CUDAAPI cuD3D11GetDevice(CUdevice* device, IDXGIAdapter* adapter);
    CUresult CUDAAPI cuGraphicsD3D11RegisterResource(CUgraphicsResource* pCudaResource, ID3D11Resource* pD3DResource, unsigned int Flags);
    CUresult CUDAAPI cuGraphicsMapResources(unsigned int count, CUgraphicsResource* resources, CUstream hStream);
    CUresult CUDAAPI cuGraphicsSubResourceGetMappedArray(CUarray* pArray, CUgraphicsResource resource, unsigned int arrayIndex, unsigned int mipLevel);
    CUresult CUDAAPI cuGraphicsUnmapResources(unsigned int count, CUgraphicsResource* resources, CUstream hStream);
    CUresult CUDAAPI cuMemcpy2D(const CUDA_MEMCPY2D* pCopy);
}

#define SERVER_PORT 8888
#define SERVER_IP "127.0.0.1"
#define MAX_PACKET_SIZE 65507  // Maximum safe UDP packet size
#define MAGIC_V1 0x1A // Simple 1-byte magic number for protocol version 1

// Minimal packet header (8 bytes)
#pragma pack(push, 1)
struct PacketHeader {
    uint8_t  magic;      // Protocol version identifier
    uint8_t  flags;      // Flags (bit 0: start of frame, bit 1: end of frame)
    uint16_t packetId;   // Sequence number within frame
    uint16_t payloadSize; // Size of payload
    uint16_t frameId;    // Frame identifier
};

// Extended header for start-of-frame packets (8 additional bytes)
struct FrameInfo {
    uint32_t totalSize;  // Total frame size
    uint16_t totalPackets; // Total number of packets
    uint16_t reserved;   // Reserved for future use
};
#pragma pack(pop)

// Maximum sizes
constexpr size_t MAX_PACKET_HEADER_SIZE = sizeof(PacketHeader);
constexpr size_t MAX_FRAME_INFO_SIZE = sizeof(FrameInfo);
constexpr size_t MAX_PACKET_PAYLOAD_SIZE = MAX_PACKET_SIZE - MAX_PACKET_HEADER_SIZE;

// Vertex shader code
const char* g_vertexShaderCode = R"(
struct VS_INPUT {
    float3 pos : POSITION;
    float2 tex : TEXCOORD;
};

struct VS_OUTPUT {
    float4 pos : SV_POSITION;
    float2 tex : TEXCOORD;
};

VS_OUTPUT main(VS_INPUT input) {
    VS_OUTPUT output;
    output.pos = float4(input.pos, 1.0f);
    output.tex = input.tex;
    return output;
}
)";

// NV12 to RGB conversion shader
const char* g_pixelShaderCode = R"(
Texture2D<float> Y_texture : register(t0);  // Y plane
Texture2D<float2> UV_texture : register(t1); // UV plane (NV12 format)
SamplerState texSampler : register(s0);

float4 main(float4 pos : SV_POSITION, float2 tex : TEXCOORD) : SV_Target
{
    // Sample Y and UV planes
    float y = Y_texture.Sample(texSampler, tex).r;
    float2 uv = UV_texture.Sample(texSampler, tex).rg - 0.5f;
    
    // YUV to RGB conversion matrix (BT.709)
    float3x3 yuv2rgb = float3x3(
        1.0f,  0.0f,      1.5748f,
        1.0f, -0.1873f,  -0.4681f,
        1.0f,  1.8556f,   0.0f
    );
    
    // Convert to RGB
    float3 rgb = mul(yuv2rgb, float3(y, uv.x, uv.y));
    return float4(saturate(rgb), 1.0f);
}
)";

ID3D11Device* g_pd3dDevice = nullptr;
ID3D11DeviceContext* g_pImmediateContext = nullptr;
IDXGISwapChain* g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_pRenderTargetView = nullptr;
ID3D11PixelShader* g_pPixelShader = nullptr;
ID3D11SamplerState* g_pSamplerState = nullptr;
ID3D11Buffer* g_pVertexBuffer = nullptr;
ID3D11InputLayout* g_pInputLayout = nullptr;
ID3D11VertexShader* g_pVertexShader = nullptr;

// Vertex structure
struct Vertex {
    float x, y, z;    // Position
    float u, v;       // Texture coordinates
};

// Full-screen quad vertices
const Vertex g_QuadVertices[] = {
    { -1.0f,  1.0f, 0.0f, 0.0f, 0.0f },
    {  1.0f,  1.0f, 0.0f, 1.0f, 0.0f },
    { -1.0f, -1.0f, 0.0f, 0.0f, 1.0f },
    {  1.0f, -1.0f, 0.0f, 1.0f, 1.0f }
};

// Forward declare the Window/D3D functions
HWND InitWindow(HINSTANCE hInstance);
bool InitD3D(HWND hWnd);
void CleanupD3D();

// Basic NVDEC implementation
class NvDecoder {
private:
    ID3D11Texture2D* displayTexture = nullptr;
    CUgraphicsResource cuDisplayResource = nullptr;
    bool frameReady = false;

public:
    ID3D11ShaderResourceView* textureSRV = nullptr;

public:
    // Public accessors
    ID3D11Texture2D* getDisplayTexture() const { return displayTexture; }
    bool isFrameReady() const { return frameReady; }
    void setFrameReady(bool ready) { frameReady = ready; }
    
public:
    ID3D11ShaderResourceView* UV_SRV = nullptr;
    CUcontext cuContext;
    CUvideoctxlock cuCtxLock;
    CUvideoparser cuParser;
    CUvideodecoder cuDecoder;
    int width = 0;
    int height = 0;

    NvDecoder() : frameReady(false), cuContext(nullptr), cuCtxLock(nullptr), 
                 cuParser(nullptr), cuDecoder(nullptr) {}
    
    ~NvDecoder() {
        if (UV_SRV) {
            UV_SRV->Release();
            UV_SRV = nullptr;
        }
        if (cuDecoder) {
            cuvidDestroyDecoder(cuDecoder);
        }
        if (cuParser) {
            cuvidDestroyVideoParser(cuParser);
        }
        if (cuCtxLock) {
            cuvidCtxLockDestroy(cuCtxLock);
        }
        if (cuContext) {
            cuCtxDestroy(cuContext);
        }
        if (displayTexture) {
            displayTexture->Release();
        }
        if (textureSRV) {
            textureSRV->Release();
        }
        if (cuDisplayResource) {
            cuGraphicsUnregisterResource(cuDisplayResource);
        }
    }

    // H.264 SPS for 1920x1200 (to match server output)
    static inline const std::array<uint8_t, 28> defaultSPS = {
        0x00, 0x00, 0x00, 0x01, 0x67, 0x42, 0xC0, 0x1F,
        0x8C, 0x8D, 0x40, 0x78, 0x02, 0xD9, 0x00, 0x00,
        0x03, 0x00, 0x01, 0x00, 0x00, 0x03, 0x00, 0x28,
        0x8F, 0x16, 0x2D, 0x9A
    };
    
    // H.264 PPS for 1920x1200
    static inline const std::array<uint8_t, 11> defaultPPS = {
        0x00, 0x00, 0x00, 0x01, 0x68, 0xC8, 0x42, 0x02,
        0x32, 0x35, 0x20
    };
    
    bool hasValidSequenceParams = false;
    
    void Init() {
        // Initialize CUDA
        CUresult result = cuInit(0);
        if (result != CUDA_SUCCESS) {
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "cuInit failed: " << errorStr << std::endl;
            return;
        }

        // Get CUDA device
        CUdevice cuDevice;
        result = cuDeviceGet(&cuDevice, 0);
        if (result != CUDA_SUCCESS) {
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "Failed to get CUDA device: " << errorStr << std::endl;
            return;
        }

        // Print device name
        char name[100];
        cuDeviceGetName(name, sizeof(name), cuDevice);
        std::cout << "Using CUDA Device: " << name << std::endl;

        // Create CUDA context
        result = cuCtxCreate(&cuContext, CU_CTX_SCHED_AUTO, cuDevice);
        if (result != CUDA_SUCCESS) {
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "Failed to create CUDA context: " << errorStr << std::endl;
            return;
        }

        // Make sure this is the current context
        result = cuCtxSetCurrent(cuContext);
        if (result != CUDA_SUCCESS) {
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "Failed to set CUDA context as current: " << errorStr << std::endl;
            return;
        }

        // Create CUDA video context lock
        result = cuvidCtxLockCreate(&cuCtxLock, cuContext);
        if (result != CUDA_SUCCESS) {
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "Failed to create CUDA video context lock: " << errorStr << std::endl;
            cuCtxDestroy(cuContext);
            return;
        }

        // Verify we have the correct context
        CUcontext current = nullptr;
        result = cuCtxGetCurrent(&current);
if (result != CUDA_SUCCESS || current == nullptr) {
    const char* errorStr;
    cuGetErrorString(result, &errorStr);
    std::cerr << "cuCtxGetCurrent failed: " << errorStr << std::endl;
    return;
}

if (current != cuContext) {
    std::cout << "Switching to correct CUDA context..." << std::endl;
    result = cuCtxSetCurrent(cuContext);
    if (result != CUDA_SUCCESS) {
        const char* errorStr;
        cuGetErrorString(result, &errorStr);
        std::cerr << "cuCtxSetCurrent failed: " << errorStr << std::endl;
        return;
    }
}
        // Create the video parser with proper display parameters
        CUVIDPARSERPARAMS parserParams = {};
        parserParams.CodecType = cudaVideoCodec_H264;
        parserParams.ulMaxNumDecodeSurfaces = 8;
        parserParams.ulClockRate = 1000;
        parserParams.ulErrorThreshold = 100;
        parserParams.ulMaxDisplayDelay = 4;  // Allow more buffering for display
        parserParams.pUserData = this;
        parserParams.pfnDecodePicture = HandlePictureDecode;
        parserParams.pfnDisplayPicture = HandlePictureDisplay;
        parserParams.pfnSequenceCallback = HandleVideoSequence;
        
        std::cout << "\n=== Creating Video Parser ===\n"
                  << "  CodecType: " << parserParams.CodecType << "\n"
                  << "  MaxNumDecodeSurfaces: " << parserParams.ulMaxNumDecodeSurfaces << "\n"
                  << "  ClockRate: " << parserParams.ulClockRate << "\n"
                  << "  ErrorThreshold: " << parserParams.ulErrorThreshold << "\n"
                  << "  MaxDisplayDelay: " << parserParams.ulMaxDisplayDelay << std::endl;

        // Initialize parser with error checking
        CUresult parserResult = cuvidCreateVideoParser(&cuParser, &parserParams);
        if (parserResult != CUDA_SUCCESS) {
            std::cerr << "Failed to create video parser: " << parserResult << std::endl;
            const char* errorStr;
            cuGetErrorString(parserResult, &errorStr);
            std::cerr << "Error description: " << errorStr << std::endl;
            return;
        }
        
        std::cout << "Video parser created successfully" << std::endl;
    }

    void DecodeAndDisplay(const uint8_t* data, size_t size) {
        std::cout << "\n=== Decoding Frame ===\n"
                  << "  Size: " << size << " bytes\n"
                  << "  NAL Units: ";
        
        // Parse NAL units
        size_t offset = 0;
        bool foundSPS = false;
        bool foundPPS = false;
        
        while (offset < size - 4) {
            // Find start code
            size_t startCode = 0;
            if (data[offset] == 0x00 && data[offset+1] == 0x00 && 
                data[offset+2] == 0x00 && data[offset+3] == 0x01) {
                startCode = 4;
            } else if (data[offset] == 0x00 && data[offset+1] == 0x00 && 
                       data[offset+2] == 0x01) {
                startCode = 3;
            }
            
            if (startCode > 0) {
                uint8_t nalType = data[offset + startCode] & 0x1F;
                printf("\n    NAL type %2d (0x%02X) at offset %zu: ", nalType, data[offset + startCode], offset);
                
                // Print NAL unit description
                switch (nalType) {
                    case 0x01: printf("Coded slice"); break;
                    case 0x05: printf("IDR slice"); break;
                    case 0x06: printf("SEI"); break;
                    case 0x07: printf("SPS"); foundSPS = true; break;
                    case 0x08: printf("PPS"); foundPPS = true; break;
                    case 0x09: printf("Access Unit Delimiter"); break;
                    default: printf("Other"); break;
                }
                
                offset += startCode;
            } else {
                offset++;
            }
        }
        
        if (!foundSPS || !foundPPS) {
            std::cout << "\n  WARNING: Missing " 
                      << (!foundSPS ? "SPS " : "") 
                      << (!foundPPS ? "PPS " : "") 
                      << "NAL units!" << std::endl;
            
            // Inject SPS/PPS with correct 1920x1200 resolution
            std::cout << "  Injecting SPS/PPS for 1920x1200..." << std::endl;
            
            // Create a buffer with SPS + PPS + frame data
            std::vector<uint8_t> newBuffer;
            newBuffer.reserve(defaultSPS.size() + defaultPPS.size() + size);
            
            // Add SPS and PPS
            newBuffer.insert(newBuffer.end(), defaultSPS.cbegin(), defaultSPS.cend());
            newBuffer.insert(newBuffer.end(), defaultPPS.cbegin(), defaultPPS.cend());
            
            // Add frame data
            newBuffer.insert(newBuffer.end(), data, data + size);
            
            // Use the new buffer
            data = newBuffer.data();
            size = newBuffer.size();
            
            std::cout << "  Injected " << (defaultSPS.size() + defaultPPS.size()) 
                      << " bytes of SPS/PPS, total size now: " << size << " bytes" << std::endl;
        }
        
        // Ensure we're in the correct CUDA context
        CUcontext current = nullptr;
        CUresult ctxResult = cuCtxGetCurrent(&current);
        if (ctxResult != CUDA_SUCCESS || current == nullptr) {
            std::cerr << "No valid CUDA context when decoding! Error: " << ctxResult << std::endl;
            return;
        }
        
        if (current != cuContext) {
            std::cerr << "Current context doesn't match decoder context, switching..." << std::endl;
            if (cuCtxSetCurrent(cuContext) != CUDA_SUCCESS) {
                std::cerr << "Failed to switch CUDA context!" << std::endl;
                return;
            }
        }

        if (!cuParser) {
            std::cerr << "Video parser not initialized!" << std::endl;
            return;
        }

        CUVIDSOURCEDATAPACKET packet = {};
        packet.payload_size = static_cast<unsigned int>(size);
        packet.payload = data;
        packet.flags = CUVID_PKT_ENDOFPICTURE;
        packet.timestamp = 0;  // Let decoder generate timestamps

        CUresult result = cuvidParseVideoData(cuParser, &packet);
        if (result != CUDA_SUCCESS) {
            std::cerr << "Failed to parse video data, error: " << result << std::endl;
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "Error description: " << errorStr << std::endl;
        } else {
            std::cout << "Successfully parsed video data" << std::endl;
        }
    }

    static int CUDAAPI HandleVideoSequence(void* userData, CUVIDEOFORMAT* format) {
        auto* self = reinterpret_cast<NvDecoder*>(userData);

        std::cout << "\n=== HandleVideoSequence Called ===\n"
                  << "  Codec: " << format->codec << "\n"
                  << "  Width: " << format->coded_width << "\n"
                  << "  Height: " << format->coded_height << "\n"
                  << "  Chroma Format: " << format->chroma_format << "\n"
                  << "  Progressive Sequence: " << format->progressive_sequence << "\n"
                  << "  Bit Depth: " << format->bit_depth_luma_minus8 + 8 << "\n"
                  << "  Min Num Decode Surfaces: " << format->min_num_decode_surfaces << std::endl;

        if (self->cuDecoder) {
            std::cout << "Destroying existing decoder" << std::endl;
            CUresult result = cuvidDestroyDecoder(self->cuDecoder);
            if (result != CUDA_SUCCESS) {
                std::cerr << "Failed to destroy decoder: " << result << std::endl;
            }
            self->cuDecoder = nullptr;
        }

        // Calculate scaled dimensions to fit within 1920x1080
        int targetWidth = format->coded_width;
        int targetHeight = format->coded_height;
        if (targetWidth > 1920 || targetHeight > 1080) {
            float scale = std::min(1920.0f / targetWidth, 1080.0f / targetHeight);
            targetWidth = static_cast<int>(targetWidth * scale);
            targetHeight = static_cast<int>(targetHeight * scale);
        }

        // Store the dimensions for later use
        self->width = targetWidth;
        self->height = targetHeight;

        CUVIDDECODECREATEINFO decodeInfo = {};
        decodeInfo.CodecType = format->codec;
        decodeInfo.ulWidth = format->coded_width;
        decodeInfo.ulHeight = format->coded_height;
        decodeInfo.ulNumDecodeSurfaces = 8;
        decodeInfo.ChromaFormat = format->chroma_format;
        decodeInfo.OutputFormat = cudaVideoSurfaceFormat_NV12;
        decodeInfo.DeinterlaceMode = cudaVideoDeinterlaceMode_Weave;
        decodeInfo.ulTargetWidth = targetWidth;
        decodeInfo.ulTargetHeight = targetHeight;
        decodeInfo.ulNumOutputSurfaces = 2;
        decodeInfo.ulCreationFlags = cudaVideoCreate_PreferCUVID;
        decodeInfo.vidLock = self->cuCtxLock;

        std::cout << "Creating decoder with parameters:\n"
                  << "  Target dimensions: " << decodeInfo.ulTargetWidth << "x" << decodeInfo.ulTargetHeight << "\n"
                  << "  Coded dimensions: " << decodeInfo.ulWidth << "x" << decodeInfo.ulHeight << "\n"
                  << "  Output format: " << decodeInfo.OutputFormat << "\n"
                  << "  Chroma format: " << decodeInfo.ChromaFormat << std::endl;

        // Make sure we have a valid CUDA context
        CUcontext current = nullptr;
        CUresult ctxResult = cuCtxGetCurrent(&current);
        if (ctxResult != CUDA_SUCCESS || current == nullptr) {
            std::cerr << "No valid CUDA context found! Error: " << ctxResult << std::endl;
            return 0;
        }

        CUresult result = cuvidCreateDecoder(&self->cuDecoder, &decodeInfo);
        if (result != CUDA_SUCCESS) {
            std::cerr << "cuvidCreateDecoder failed with error code: " << result << std::endl;
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "Error description: " << errorStr << std::endl;
            return 0;
        }

        std::cout << "Decoder created successfully: " << format->coded_width << "x" << format->coded_height << std::endl;
        return 1;
    }

    static int CUDAAPI HandlePictureDecode(void* userData, CUVIDPICPARAMS* picParams) {
        auto* self = reinterpret_cast<NvDecoder*>(userData);
        std::cout << "=== Decoding picture with CurrPicIdx: " << picParams->CurrPicIdx 
                  << " ===\n" << std::endl;

        // Save the raw H.264 bitstream for this picture
        static int frameCount = 0;
        std::string fileName = "frame_" + std::to_string(frameCount++) + ".h264";
        std::ofstream file(fileName, std::ios::binary);
        
        if (file.is_open()) {
            // Always write SPS and PPS first
            file.write(reinterpret_cast<const char*>(defaultSPS.data()), defaultSPS.size());
            file.write(reinterpret_cast<const char*>(defaultPPS.data()), defaultPPS.size());
            
            // Then write the frame data
            if (picParams->nBitstreamDataLen > 0 && picParams->pBitstreamData != nullptr) {
                file.write(reinterpret_cast<const char*>(picParams->pBitstreamData), 
                          picParams->nBitstreamDataLen);
                std::cout << "Saved complete frame with SPS/PPS (" 
                         << (defaultSPS.size() + defaultPPS.size()) << " bytes) + "
                         << "bitstream data (" << picParams->nBitstreamDataLen 
                         << " bytes) to " << fileName << std::endl;
            }
            file.close();
        } else {
            std::cerr << "Failed to open file for writing: " << fileName << std::endl;
        }

        // Decode the picture
        std::cout << "Calling cuvidDecodePicture..." << std::endl;
        CUresult result = cuvidDecodePicture(self->cuDecoder, picParams);
        if (result != CUDA_SUCCESS) {
            const char* errorStr;
            cuGetErrorString(result, &errorStr);
            std::cerr << "Failed to decode picture, error: " << result 
                      << " (" << errorStr << ")" << std::endl;
            return 0;
        }
        std::cout << "Successfully decoded picture - display callback should be triggered soon" << std::endl;
        return 1;
    }

    void SaveFrameToFile(const uint8_t* data, int width, int height, int pitch) {
        static int frameCount = 0;
        
        // Get the executable path
        char exePath[MAX_PATH];
        GetModuleFileNameA(NULL, exePath, MAX_PATH);
        std::string path = std::string(exePath);
        path = path.substr(0, path.find_last_of("\\/"));
        std::string framesDir = path + "\\frames";
        
        // Create frames directory if it doesn't exist
        CreateDirectoryA(framesDir.c_str(), NULL);
        std::cout << "Frames directory: " << framesDir << std::endl;
        
        // Create BMP header
        BITMAPFILEHEADER fileHeader = {};
        BITMAPINFOHEADER infoHeader = {};
        
        fileHeader.bfType = 0x4D42; // "BM"
        fileHeader.bfSize = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + width * height;
        fileHeader.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
        
        infoHeader.biSize = sizeof(BITMAPINFOHEADER);
        infoHeader.biWidth = width;
        infoHeader.biHeight = -height; // Negative height for top-down image
        infoHeader.biPlanes = 1;
        infoHeader.biBitCount = 8; // 8-bit grayscale
        infoHeader.biCompression = BI_RGB;
        infoHeader.biSizeImage = width * height;
        
        // Create filename with frame number
        std::stringstream ss;
        ss << framesDir << "\\frame_" << std::setw(6) << std::setfill('0') << frameCount++ << ".bmp";
        std::string fullPath = ss.str();
        std::cout << "Attempting to save frame to: " << fullPath << std::endl;
        std::ofstream file(fullPath, std::ios::binary);
        
        if (!file.is_open()) {
            std::cerr << "Failed to open file for writing: " << fullPath << std::endl;
            return;
        }
        
        if (file.is_open()) {
            file.write(reinterpret_cast<char*>(&fileHeader), sizeof(BITMAPFILEHEADER));
            file.write(reinterpret_cast<char*>(&infoHeader), sizeof(BITMAPINFOHEADER));
            
            // Write image data line by line due to potential padding in the source
            std::vector<uint8_t> line(width);
            for (int y = 0; y < height; y++) {
                const uint8_t* srcLine = data + y * pitch;
                memcpy(line.data(), srcLine, width);
                file.write(reinterpret_cast<char*>(line.data()), width);
            }
            file.close();
            std::cout << "Saved frame to " << ss.str() << std::endl;
        }
    }

    static int CUDAAPI HandlePictureDisplay(void* userData, CUVIDPARSERDISPINFO* dispInfo) {
        auto* self = reinterpret_cast<NvDecoder*>(userData);
        CUdeviceptr dpSrcFrame = 0;
        unsigned int pitch = 0;
        CUVIDPROCPARAMS vidProcParams = {};
        std::cout << "Handling picture display" << std::endl;

        // Map the decoded frame
        if (cuvidMapVideoFrame(self->cuDecoder, dispInfo->picture_index, &dpSrcFrame, &pitch, &vidProcParams) != CUDA_SUCCESS) {
            std::cerr << "Failed to map video frame" << std::endl;
            return 0;
        }

        // If we have valid dimensions, create or update the display texture
        if (self->width > 0 && self->height > 0 && !self->displayTexture) {
            D3D11_TEXTURE2D_DESC texDesc = {};
            texDesc.Width = self->width;
            texDesc.Height = self->height;
            texDesc.MipLevels = 1;
            texDesc.ArraySize = 1;
            texDesc.Format = DXGI_FORMAT_NV12;  // Keep NV12 format from decoder
            texDesc.SampleDesc.Count = 1;
            texDesc.Usage = D3D11_USAGE_DEFAULT;
            texDesc.BindFlags = D3D11_BIND_DECODER | D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;

            if (FAILED(g_pd3dDevice->CreateTexture2D(&texDesc, nullptr, &self->displayTexture))) {
                std::cerr << "Failed to create display texture" << std::endl;
                cuvidUnmapVideoFrame(self->cuDecoder, dpSrcFrame);
                return 0;
            }

            // Create shader resource views for Y and UV planes
            D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};

            // Y plane view (luminance)
            srvDesc.Format = DXGI_FORMAT_R8_UNORM;
            srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srvDesc.Texture2D.MostDetailedMip = 0;
            srvDesc.Texture2D.MipLevels = 1;

            ID3D11ShaderResourceView* Y_SRV = nullptr;
            HRESULT hr = g_pd3dDevice->CreateShaderResourceView(self->displayTexture, &srvDesc, &Y_SRV);
            if (FAILED(hr)) {
                std::cerr << "Failed to create Y plane SRV" << std::endl;
                return 0;
            }

            // UV plane view (chroma)
            srvDesc.Format = DXGI_FORMAT_R8G8_UNORM;
            ID3D11ShaderResourceView* UV_SRV = nullptr;
            hr = g_pd3dDevice->CreateShaderResourceView(self->displayTexture, &srvDesc, &UV_SRV);
            if (FAILED(hr)) {
                Y_SRV->Release();
                std::cerr << "Failed to create UV plane SRV" << std::endl;
                return 0;
            }

            // Store both views and increment their reference counts
            self->textureSRV = Y_SRV;  // Store Y plane view
            self->UV_SRV = UV_SRV;     // Store UV plane view
            
            // Don't create another SRV - we already have both Y and UV views
            std::cout << "Created texture views - Y: " << Y_SRV << " UV: " << UV_SRV << std::endl;

            // Register the texture with CUDA
            IDXGIDevice* dxgiDevice = nullptr;
            if (FAILED(g_pd3dDevice->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDevice))) {
                std::cerr << "Failed to get DXGI device" << std::endl;
                return 0;
            }

            IDXGIAdapter* adapter = nullptr;
            if (FAILED(dxgiDevice->GetAdapter(&adapter))) {
                std::cerr << "Failed to get DXGI adapter" << std::endl;
                dxgiDevice->Release();
                return 0;
            }

            CUdevice cuDevice;
            CUresult result = cuD3D11GetDevice(&cuDevice, adapter);
            if (result != CUDA_SUCCESS) {
                std::cerr << "Failed to get CUDA device for D3D11" << std::endl;
                adapter->Release();
                dxgiDevice->Release();
                return 0;
            }

            adapter->Release();
            dxgiDevice->Release();

            result = cuGraphicsD3D11RegisterResource(&self->cuDisplayResource, 
                                                   self->displayTexture,
                                                   CU_GRAPHICS_REGISTER_FLAGS_NONE);
            if (result != CUDA_SUCCESS) {
                std::cerr << "Failed to register D3D11 texture with CUDA" << std::endl;
                return 0;
            }
        }

        // Copy the frame to the display texture using CUDA-D3D11 interop
        if (self->displayTexture) {
            CUresult result = cuGraphicsMapResources(1, &self->cuDisplayResource, 0);
            if (result != CUDA_SUCCESS) {
                std::cerr << "Failed to map graphics resource" << std::endl;
                return 0;
            }
            
            CUarray cuArray;
            result = cuGraphicsSubResourceGetMappedArray(&cuArray, self->cuDisplayResource, 0, 0);
            if (result != CUDA_SUCCESS) {
                cuGraphicsUnmapResources(1, &self->cuDisplayResource, 0);
                std::cerr << "Failed to get mapped array" << std::endl;
                return 0;
            }
            
            // Copy Y plane (Luma)
            CUDA_MEMCPY2D copyParams = {};
            copyParams.srcMemoryType = CU_MEMORYTYPE_DEVICE;
            copyParams.srcDevice = dpSrcFrame;
            copyParams.srcPitch = pitch;
            copyParams.dstMemoryType = CU_MEMORYTYPE_ARRAY;
            copyParams.dstArray = cuArray;
            copyParams.WidthInBytes = self->width;  // One byte per pixel for Y
            copyParams.Height = self->height;
            
            result = cuMemcpy2D(&copyParams);
            if (result != CUDA_SUCCESS) {
                const char* errorStr;
                cuGetErrorString(result, &errorStr);
                std::cerr << "Failed to copy Y plane: " << errorStr << std::endl;
                cuGraphicsUnmapResources(1, &self->cuDisplayResource, 0);
                return 0;
            }
            
            // Copy UV plane (Chroma)
            copyParams.srcDevice = dpSrcFrame + (pitch * self->height);  // UV data starts after Y
            copyParams.dstArray = cuArray;  // Same array, different plane
            copyParams.WidthInBytes = self->width;  // Width in bytes for UV plane
            copyParams.Height = self->height / 2;  // Half height for UV plane

            result = cuMemcpy2D(&copyParams);
            if (result != CUDA_SUCCESS) {
                const char* errorStr;
                cuGetErrorString(result, &errorStr);
                std::cerr << "Failed to copy frame data: " << errorStr << std::endl;
                cuGraphicsUnmapResources(1, &self->cuDisplayResource, 0);
                return 0;
            }
            std::cout << "Successfully copied frame data to texture" << std::endl;

            // Save frame to file for debugging
            std::vector<uint8_t> frameData(pitch * self->height);
            CUDA_MEMCPY2D downloadParams = {};
            downloadParams.srcMemoryType = CU_MEMORYTYPE_DEVICE;
            downloadParams.srcDevice = dpSrcFrame;
            downloadParams.srcPitch = pitch;
            downloadParams.dstMemoryType = CU_MEMORYTYPE_HOST;
            downloadParams.dstHost = frameData.data();
            downloadParams.dstPitch = pitch;
            downloadParams.WidthInBytes = pitch;
            downloadParams.Height = self->height;
            
            if (cuMemcpy2D(&downloadParams) == CUDA_SUCCESS) {
                // Save both Y and UV planes
                static int frameCount = 0;
                std::string fileName = "decoded_frame_" + std::to_string(frameCount++) + ".nv12";
                std::ofstream file(fileName, std::ios::binary);
                
                if (file.is_open()) {
                    // Write Y plane (width * height)
                    file.write(reinterpret_cast<const char*>(frameData.data()), 
                             self->width * self->height);
                    
                    // Write UV plane (width * height / 2)
                    file.write(reinterpret_cast<const char*>(frameData.data() + pitch * self->height), 
                             (self->width * self->height) / 2);
                    
                    file.close();
                    std::cout << "Saved decoded NV12 frame to " << fileName << std::endl;
                }

                // Also save as grayscale BMP for easy viewing
                self->SaveFrameToFile(frameData.data(), self->width, self->height, pitch);
            }
            
            result = cuGraphicsUnmapResources(1, &self->cuDisplayResource, 0);
            if (result != CUDA_SUCCESS) {
                std::cerr << "Failed to unmap graphics resource" << std::endl;
                return 0;
            }
            
            std::cout << "Successfully copied frame to D3D11 texture" << std::endl;
            self->setFrameReady(true);  // Mark frame as ready for display
        }

        cuvidUnmapVideoFrame(self->cuDecoder, dpSrcFrame);
        return 1;
    }
};

// Forward declare RenderFrame after NvDecoder class definition
void RenderFrame(NvDecoder* pDecoder);

int main(int argc, char** argv) {
    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);

    SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        std::cerr << "Failed to create socket: " << WSAGetLastError() << std::endl;
        WSACleanup();
        return -1;
    }

    // Configure socket
    int timeout = 1000; // 1 second timeout
    if (setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (char*)&timeout, sizeof(timeout)) == SOCKET_ERROR) {
        std::cerr << "Failed to set receive timeout: " << WSAGetLastError() << std::endl;
        closesocket(sock);
        WSACleanup();
        return -1;
    }
    if (setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (char*)&timeout, sizeof(timeout)) == SOCKET_ERROR) {
        std::cerr << "Failed to set send timeout: " << WSAGetLastError() << std::endl;
        closesocket(sock);
        WSACleanup();
        return -1;
    }

    // Increase receive and send buffer sizes
    int bufferSize = 16 * 1024 * 1024; // 16MB buffer
    if (setsockopt(sock, SOL_SOCKET, SO_RCVBUF, (char*)&bufferSize, sizeof(bufferSize)) == SOCKET_ERROR) {
        std::cerr << "Failed to set receive buffer size: " << WSAGetLastError() << std::endl;
        closesocket(sock);
        WSACleanup();
        return -1;
    }
    if (setsockopt(sock, SOL_SOCKET, SO_SNDBUF, (char*)&bufferSize, sizeof(bufferSize)) == SOCKET_ERROR) {
        std::cerr << "Failed to set send buffer size: " << WSAGetLastError() << std::endl;
        closesocket(sock);
        WSACleanup();
        return -1;
    }

    // Verify the buffer sizes were set correctly
    int actualRecvBufSize = 0;
    int actualSendBufSize = 0;
    int optLen = sizeof(int);
    
    if (getsockopt(sock, SOL_SOCKET, SO_RCVBUF, (char*)&actualRecvBufSize, &optLen) == 0) {
        std::cout << "Actual receive buffer size: " << actualRecvBufSize << " bytes" << std::endl;
    }
    if (getsockopt(sock, SOL_SOCKET, SO_SNDBUF, (char*)&actualSendBufSize, &optLen) == 0) {
        std::cout << "Actual send buffer size: " << actualSendBufSize << " bytes" << std::endl;
    }

    sockaddr_in localAddr = {};
    localAddr.sin_family = AF_INET;
    localAddr.sin_port = htons(0);
    localAddr.sin_addr.s_addr = INADDR_ANY;
    if (bind(sock, (sockaddr*)&localAddr, sizeof(localAddr)) == SOCKET_ERROR) {
        std::cerr << "Failed to bind socket: " << WSAGetLastError() << std::endl;
        closesocket(sock);
        WSACleanup();
        return -1;
    }

    sockaddr_in serverAddr = {};
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(SERVER_PORT);
    if (inet_pton(AF_INET, SERVER_IP, &serverAddr.sin_addr) != 1) {
        std::cerr << "Failed to set server IP: " << WSAGetLastError() << std::endl;
        closesocket(sock);
        WSACleanup();
        return -1;
    }

    std::cout << "Socket initialized successfully" << std::endl;

    const char* connectMsg = "CONNECT";
    sendto(sock, connectMsg, static_cast<int>(strlen(connectMsg)), 0, (sockaddr*)&serverAddr, sizeof(serverAddr));

    HINSTANCE hInstance = GetModuleHandle(NULL);
    HWND hWnd = InitWindow(hInstance);
    if (!InitD3D(hWnd)) return -1;

    NvDecoder decoder;
    decoder.Init();

    std::vector<uint8_t> buffer;

MSG msg;
while (true) {
    // Process all pending Windows messages
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
        
        if (msg.message == WM_QUIT) {
            goto cleanup; // Exit both loops
        }
    }

    // Make socket non-blocking
    u_long mode = 1;
    ioctlsocket(sock, FIONBIO, &mode);

    uint8_t packet[MAX_PACKET_SIZE];
    sockaddr_in fromAddr;
    int fromLen = sizeof(fromAddr);

    // Try to receive UDP packet
    int bytesReceived = recvfrom(sock, (char*)packet, MAX_PACKET_SIZE, 0,
                                 (sockaddr*)&fromAddr, &fromLen);

    if (bytesReceived == SOCKET_ERROR) {
        int error = WSAGetLastError();
        if (error == WSAEWOULDBLOCK || error == WSAETIMEDOUT) {
            // No data available, just render current frame and continue
            RenderFrame(&decoder);
            Sleep(1); // Add a small sleep to prevent CPU spin
            continue;
        }
        std::cerr << "Socket error receiving packet: " << error << std::endl;
        continue;
    }

    // ✅ Parse header
    if (bytesReceived < sizeof(PacketHeader)) {
        std::cerr << "Received packet too small to contain header." << std::endl;
        continue;
    }

    PacketHeader packetHeader;
    memcpy(&packetHeader, packet, sizeof(PacketHeader));

    std::cout << "Received packet header:"
              << "\n  Magic: 0x" << std::hex << static_cast<int>(packetHeader.magic)
              << "\n  Flags: 0x" << std::hex << static_cast<int>(packetHeader.flags)
              << "\n  Packet ID: " << std::dec << packetHeader.packetId
              << "\n  Frame ID: " << packetHeader.frameId
              << "\n  Payload Size: " << packetHeader.payloadSize << " bytes" << std::endl;

    if (packetHeader.magic != MAGIC_V1) {
        std::cerr << "Invalid magic number!" << std::endl;
        continue;
    }

    if (packetHeader.payloadSize == 0 || packetHeader.payloadSize > MAX_PACKET_PAYLOAD_SIZE) {
        std::cerr << "Invalid payload size!" << std::endl;
        continue;
    }

    const uint8_t* payload = packet + sizeof(PacketHeader);
    int payloadBytes = bytesReceived - sizeof(PacketHeader);

    if (payloadBytes < packetHeader.payloadSize) {
        std::cerr << "Truncated payload. Expected: " << packetHeader.payloadSize
                  << ", Got: " << payloadBytes << std::endl;
        continue;
    }

    static std::vector<uint8_t> frameBuffer;
    static uint16_t currentFrameId = 0;
    static size_t receivedBytes = 0;
    static size_t expectedBytes = 0;
    static uint16_t expectedPackets = 0;
    static bool frameInProgress = false;

    // Handle new frame start
    if (packetHeader.flags & 0x01) {
        if (payloadBytes < sizeof(FrameInfo)) {
            std::cerr << "FrameInfo too small!" << std::endl;
            continue;
        }

        FrameInfo frameInfo;
        memcpy(&frameInfo, payload, sizeof(FrameInfo));

        std::cout << "Starting new frame: " << packetHeader.frameId
                  << " (size: " << frameInfo.totalSize
                  << ", packets: " << frameInfo.totalPackets << ")" << std::endl;

        frameBuffer.clear();
        frameBuffer.reserve(frameInfo.totalSize);
        currentFrameId = packetHeader.frameId;
        receivedBytes = 0;
        expectedBytes = frameInfo.totalSize;
        expectedPackets = frameInfo.totalPackets;
        frameInProgress = true;

        payload += sizeof(FrameInfo);
        payloadBytes -= sizeof(FrameInfo);
    }

    if (!frameInProgress || packetHeader.frameId != currentFrameId) {
        std::cerr << "Unexpected frame state or frame ID mismatch." << std::endl;
        continue;
    }

    // Append payload data to frame buffer
    if (receivedBytes + payloadBytes > expectedBytes) {
        std::cerr << "Payload would exceed expected frame size." << std::endl;
        continue;
    }

    frameBuffer.insert(frameBuffer.end(), payload, payload + payloadBytes);
    receivedBytes += payloadBytes;

    std::cout << "Received packet " << packetHeader.packetId 
              << " (" << payloadBytes << " bytes), total: " 
              << receivedBytes << "/" << expectedBytes << std::endl;

    if (receivedBytes >= expectedBytes) {
        std::cout << "Frame complete! Size: " << frameBuffer.size() << " bytes" << std::endl;
        
        // Check for H.264 start code
        bool hasStartCode = false;
        if (frameBuffer.size() >= 4) {
            if (frameBuffer[0] == 0x00 && frameBuffer[1] == 0x00 && 
                frameBuffer[2] == 0x00 && frameBuffer[3] == 0x01) {
                hasStartCode = true;
            } else if (frameBuffer[0] == 0x00 && frameBuffer[1] == 0x00 && 
                       frameBuffer[2] == 0x01) {
                hasStartCode = true;
            }
        }
        std::cout << "Frame " << (hasStartCode ? "has" : "does not have") << " H.264 start code" << std::endl;
        
        // Save the complete H.264 frame for debugging
        static int completeFrameCount = 0;
        std::string debugFileName = "complete_frame_" + std::to_string(completeFrameCount++) + ".h264";
        std::ofstream debugFile(debugFileName, std::ios::binary);
        if (debugFile.is_open()) {
            debugFile.write(reinterpret_cast<const char*>(frameBuffer.data()), frameBuffer.size());
            debugFile.close();
            std::cout << "Saved complete frame to " << debugFileName << std::endl;
            
            // Print first few bytes for debugging
            std::cout << "First bytes: ";
            for (int i = 0; i < std::min(16, static_cast<int>(frameBuffer.size())); i++) {
                printf("%02X ", frameBuffer[i]);
            }
            std::cout << std::endl;
        }
        
        decoder.DecodeAndDisplay(frameBuffer.data(), frameBuffer.size());
        RenderFrame(&decoder);
        frameInProgress = false;
    }

    if (GetAsyncKeyState(VK_ESCAPE)) {
        PostQuitMessage(0);
        break;
    }
}

cleanup:
    std::cout << "Starting cleanup..." << std::endl;
    
    // Restore blocking mode before cleanup
    u_long mode = 0;
    ioctlsocket(sock, FIONBIO, &mode);

    // Close all D3D resources first
    std::cout << "Cleaning up D3D resources..." << std::endl;
    CleanupD3D();
    
    // Close socket
    std::cout << "Closing socket..." << std::endl;
    closesocket(sock);
    WSACleanup();
    
    std::cout << "Cleanup complete. Press any key to exit." << std::endl;
    system("pause");
    
    // Make sure all console output is flushed
    std::cout.flush();
    
    // Sleep briefly to ensure resources are released
    Sleep(1000);
    
    return 0;
}

HWND InitWindow(HINSTANCE hInstance) {
    WNDCLASSEXA wc = { sizeof(WNDCLASSEXA), CS_CLASSDC, DefWindowProcA, 0, 0,
                       hInstance, NULL, NULL, NULL, NULL,
                       "NVDECClientWindow", NULL };
    RegisterClassExA(&wc);
    // Create window with default size of 1920x1080
    HWND hWnd = CreateWindowA(wc.lpszClassName, "PiPlayNow Client",
                              WS_OVERLAPPEDWINDOW, 100, 100, 1920, 1080,
                              NULL, NULL, wc.hInstance, NULL);
    ShowWindow(hWnd, SW_SHOWDEFAULT);
    UpdateWindow(hWnd);
    return hWnd;
}

// Forward declare RenderFrame function
void RenderFrame(NvDecoder* pDecoder);

bool InitD3D(HWND hWnd) {
    HRESULT hr;

    // Create DXGI Factory
    IDXGIFactory* dxgiFactory = nullptr;
    hr = CreateDXGIFactory(__uuidof(IDXGIFactory), (void**)&dxgiFactory);
    if (FAILED(hr)) {
        std::cerr << "Failed to create DXGI Factory" << std::endl;
        return false;
    }

    // Find NVIDIA adapter
    IDXGIAdapter* nvidiaAdapter = nullptr;
    for (UINT i = 0; ; ++i) {
        IDXGIAdapter* adapter = nullptr;
        if (dxgiFactory->EnumAdapters(i, &adapter) == DXGI_ERROR_NOT_FOUND)
            break;

        DXGI_ADAPTER_DESC desc;
        adapter->GetDesc(&desc);

        std::wstring name(desc.Description);
        std::wcout << L"Found adapter: " << name << std::endl;
        
        if (name.find(L"NVIDIA") != std::wstring::npos) {
            nvidiaAdapter = adapter;  // keep this one
            std::wcout << L"Selected NVIDIA adapter: " << name << std::endl;
            break;
        }

        adapter->Release();
    }

    if (!nvidiaAdapter) {
        std::cerr << "NVIDIA adapter not found!" << std::endl;
        dxgiFactory->Release();
        return false;
    }

    // Create device and swapchain
    DXGI_SWAP_CHAIN_DESC scd = {};
    scd.BufferCount = 1;
    scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hWnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;

    // Now use the NVIDIA adapter explicitly
    hr = D3D11CreateDeviceAndSwapChain(
        nvidiaAdapter,
        D3D_DRIVER_TYPE_UNKNOWN, // Must be UNKNOWN when passing adapter
        nullptr, 
        0,
        nullptr,
        0,
        D3D11_SDK_VERSION,
        &scd,
        &g_pSwapChain,
        &g_pd3dDevice,
        nullptr,
        &g_pImmediateContext
    );

    // Clean up
    nvidiaAdapter->Release();
    dxgiFactory->Release();

    if (FAILED(hr)) {
        std::cerr << "Failed to create D3D11 device and swapchain" << std::endl;
        return false;
    }

    // Create render target view
    ID3D11Texture2D* pBackBuffer = nullptr;
    hr = g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (LPVOID*)&pBackBuffer);
    if (FAILED(hr)) return false;

    hr = g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pRenderTargetView);
    pBackBuffer->Release();
    if (FAILED(hr)) return false;

    // Compile pixel shader
    ID3DBlob* pPSBlob = nullptr;
    ID3DBlob* pErrorBlob = nullptr;
    hr = D3DCompile(g_pixelShaderCode, strlen(g_pixelShaderCode), nullptr, nullptr, nullptr,
                    "main", "ps_4_0", 0, 0, &pPSBlob, &pErrorBlob);
    
    if (FAILED(hr)) {
        if (pErrorBlob) {
            std::cerr << "Shader compilation failed: " << (char*)pErrorBlob->GetBufferPointer() << std::endl;
            pErrorBlob->Release();
        }
        return false;
    }

    // Create pixel shader
    hr = g_pd3dDevice->CreatePixelShader(pPSBlob->GetBufferPointer(),
                                        pPSBlob->GetBufferSize(),
                                        nullptr,
                                        &g_pPixelShader);
    pPSBlob->Release();
    if (FAILED(hr)) return false;

    // Create sampler state
    D3D11_SAMPLER_DESC sampDesc = {};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sampDesc.MinLOD = 0;
    sampDesc.MaxLOD = D3D11_FLOAT32_MAX;

    hr = g_pd3dDevice->CreateSamplerState(&sampDesc, &g_pSamplerState);
    if (FAILED(hr)) return false;

    // Compile vertex shader
    ID3DBlob* pVSBlob = nullptr;
    hr = D3DCompile(g_vertexShaderCode, strlen(g_vertexShaderCode), nullptr, nullptr, nullptr,
                    "main", "vs_4_0", 0, 0, &pVSBlob, &pErrorBlob);
    
    if (FAILED(hr)) {
        if (pErrorBlob) {
            std::cerr << "Vertex shader compilation failed: " << (char*)pErrorBlob->GetBufferPointer() << std::endl;
            pErrorBlob->Release();
        }
        return false;
    }

    // Create vertex shader
    hr = g_pd3dDevice->CreateVertexShader(pVSBlob->GetBufferPointer(),
                                         pVSBlob->GetBufferSize(),
                                         nullptr,
                                         &g_pVertexShader);
    if (FAILED(hr)) {
        pVSBlob->Release();
        return false;
    }

    // Create input layout
    D3D11_INPUT_ELEMENT_DESC layout[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 }
    };

    hr = g_pd3dDevice->CreateInputLayout(layout, 2, pVSBlob->GetBufferPointer(),
                                       pVSBlob->GetBufferSize(), &g_pInputLayout);
    pVSBlob->Release();
    if (FAILED(hr)) return false;

    // Create vertex buffer
    D3D11_BUFFER_DESC bd = {};
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.ByteWidth = sizeof(g_QuadVertices);
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;

    D3D11_SUBRESOURCE_DATA initData = {};
    initData.pSysMem = g_QuadVertices;

    hr = g_pd3dDevice->CreateBuffer(&bd, &initData, &g_pVertexBuffer);
    if (FAILED(hr)) return false;

    // Set up the pipeline
    g_pImmediateContext->OMSetRenderTargets(1, &g_pRenderTargetView, nullptr);
    g_pImmediateContext->VSSetShader(g_pVertexShader, nullptr, 0);
    g_pImmediateContext->PSSetShader(g_pPixelShader, nullptr, 0);
    g_pImmediateContext->PSSetSamplers(0, 1, &g_pSamplerState);
    g_pImmediateContext->IASetInputLayout(g_pInputLayout);
    
    return true;
}

void CleanupD3D() {
    if (g_pImmediateContext) g_pImmediateContext->ClearState();
    if (g_pRenderTargetView) g_pRenderTargetView->Release();
    if (g_pSwapChain) g_pSwapChain->Release();
    if (g_pImmediateContext) g_pImmediateContext->Release();
    if (g_pd3dDevice) g_pd3dDevice->Release();
    if (g_pPixelShader) g_pPixelShader->Release();
    if (g_pSamplerState) g_pSamplerState->Release();
    if (g_pVertexBuffer) g_pVertexBuffer->Release();
    if (g_pInputLayout) g_pInputLayout->Release();
    if (g_pVertexShader) g_pVertexShader->Release();
}

void RenderFrame(NvDecoder* pDecoder) {
    static int frameCount = 0;
    
    // Validate decoder and D3D11 context
    if (!pDecoder) {
        std::cerr << "RenderFrame: Decoder is null" << std::endl;
        return;
    }
    
    if (!g_pImmediateContext || !g_pRenderTargetView) {
        std::cerr << "RenderFrame: D3D11 not initialized" << std::endl;
        return;
    }

    // Debug output for texture and SRV state
    std::cout << "\n=== Frame " << frameCount << " Render State ===\n"
              << "  Frame Ready: " << (pDecoder->isFrameReady() ? "Yes" : "No") << "\n"
              << "  Display Texture: " << (pDecoder->getDisplayTexture() ? "Valid" : "Null") << "\n"
              << "  Y Plane SRV: " << (pDecoder->textureSRV ? "Valid" : "Null") << "\n"
              << "  UV Plane SRV: " << (pDecoder->UV_SRV ? "Valid" : "Null") << "\n"
              << "  Dimensions: " << pDecoder->width << "x" << pDecoder->height << std::endl;
              
    // Clear render target
    const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    g_pImmediateContext->ClearRenderTargetView(g_pRenderTargetView, clearColor);
    
    // Validate we have everything needed for rendering
    if (pDecoder && pDecoder->getDisplayTexture() && pDecoder->isFrameReady()) {
        // Validate shader resource views
        if (!pDecoder->textureSRV || !pDecoder->UV_SRV) {
            std::cerr << "ERROR: Missing shader resource views for Y or UV plane" << std::endl;
            return;
        }

        std::cout << "Rendering frame " << frameCount++ 
                 << " with display texture " << pDecoder->getDisplayTexture() 
                 << " (" << pDecoder->width << "x" << pDecoder->height << ")" << std::endl;

        // Configure viewport to match window size while maintaining aspect ratio
        RECT clientRect;
        GetClientRect(GetActiveWindow(), &clientRect);
        float windowWidth = static_cast<float>(clientRect.right - clientRect.left);
        float windowHeight = static_cast<float>(clientRect.bottom - clientRect.top);
        
        // Calculate aspect ratio preserving viewport
        float videoAspect = static_cast<float>(pDecoder->width) / pDecoder->height;
        float windowAspect = windowWidth / windowHeight;
        
        D3D11_VIEWPORT viewport = {};
        if (windowAspect > videoAspect) {
            // Window is wider than video
            viewport.Height = windowHeight;
            viewport.Width = windowHeight * videoAspect;
            viewport.TopLeftX = (windowWidth - viewport.Width) / 2;
            viewport.TopLeftY = 0;
        } else {
            // Window is taller than video
            viewport.Width = windowWidth;
            viewport.Height = windowWidth / videoAspect;
            viewport.TopLeftX = 0;
            viewport.TopLeftY = (windowHeight - viewport.Height) / 2;
        }
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        
        std::cout << "Setting viewport: " << viewport.Width << "x" << viewport.Height 
                  << " at (" << viewport.TopLeftX << "," << viewport.TopLeftY << ")" << std::endl;
        
        g_pImmediateContext->RSSetViewports(1, &viewport);

        // Set up D3D11 pipeline state
        const UINT stride = sizeof(Vertex);
        const UINT offset = 0;
        
        // Validate pipeline resources
        if (!g_pInputLayout || !g_pVertexBuffer || !g_pVertexShader || !g_pPixelShader || !g_pSamplerState) {
            std::cerr << "ERROR: Missing D3D11 pipeline resources" << std::endl;
            return;
        }
        
        // Set pipeline state
        g_pImmediateContext->IASetInputLayout(g_pInputLayout);
        g_pImmediateContext->IASetVertexBuffers(0, 1, &g_pVertexBuffer, &stride, &offset);
        g_pImmediateContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        g_pImmediateContext->VSSetShader(g_pVertexShader, nullptr, 0);
        g_pImmediateContext->PSSetShader(g_pPixelShader, nullptr, 0);
        g_pImmediateContext->PSSetSamplers(0, 1, &g_pSamplerState);

        // Bind Y and UV textures to pixel shader
        ID3D11ShaderResourceView* const srvs[2] = { pDecoder->textureSRV, pDecoder->UV_SRV };
        g_pImmediateContext->PSSetShaderResources(0, 2, srvs);
        
        // Draw the fullscreen quad
        g_pImmediateContext->Draw(4, 0);
        
        // Debug output for successful render
        std::cout << "Frame " << frameCount << " rendered successfully" << std::endl;
    }

    // Present the frame with vsync
    if (g_pSwapChain) {
        HRESULT hr = g_pSwapChain->Present(1, 0);
        if (FAILED(hr)) {
            std::cerr << "ERROR: Failed to present frame, HRESULT: 0x" 
                      << std::hex << hr << std::dec << std::endl;
        }
    }
}