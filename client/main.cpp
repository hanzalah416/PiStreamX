// nvdec_d3d11_client.cpp
// A working UDP-based client for receiving H.264 frames, decoding with NVDEC, and displaying via Direct3D11.

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <d3d11.h>
#include <cuda.h>
#include <nvcuvid.h>
#include <vector>
#include <iostream>
#include <string.h>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "cuda.lib")
#pragma comment(lib, "nvcuvid.lib")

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

ID3D11Device* g_pd3dDevice = nullptr;
ID3D11DeviceContext* g_pImmediateContext = nullptr;
IDXGISwapChain* g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_pRenderTargetView = nullptr;

HWND InitWindow(HINSTANCE hInstance);
bool InitD3D(HWND hWnd);
void CleanupD3D();
void RenderFrame();

// Basic NVDEC implementation
class NvDecoder {
public:
    CUcontext cuContext;
    CUvideoctxlock cuCtxLock;
    CUvideoparser cuParser;
    CUvideodecoder cuDecoder;

    NvDecoder() {}

    void Init() {
        cuInit(0);
        CUdevice cuDevice;
        cuDeviceGet(&cuDevice, 0);
        cuCtxCreate(&cuContext, CU_CTX_SCHED_AUTO, cuDevice);
        cuvidCtxLockCreate(&cuCtxLock, cuContext);

        CUVIDPARSERPARAMS parserParams = {};
        parserParams.CodecType = cudaVideoCodec_H264;
        parserParams.ulMaxNumDecodeSurfaces = 1;
        parserParams.ulClockRate = 1000;
        parserParams.ulErrorThreshold = 0;
        parserParams.pUserData = this;
        parserParams.pfnDecodePicture = HandlePictureDecode;
        parserParams.pfnDisplayPicture = HandlePictureDisplay;
        parserParams.pfnSequenceCallback = HandleVideoSequence;

        cuvidCreateVideoParser(&cuParser, &parserParams);
    }

    void DecodeAndDisplay(const uint8_t* data, size_t size) {
        CUVIDSOURCEDATAPACKET packet = {};
        packet.payload_size = static_cast<unsigned int>(size);
        packet.payload = data;
        packet.flags = CUVID_PKT_ENDOFPICTURE;
        cuvidParseVideoData(cuParser, &packet);
    }

    static int CUDAAPI HandleVideoSequence(void* userData, CUVIDEOFORMAT* format) {
        auto* self = reinterpret_cast<NvDecoder*>(userData);

        if (self->cuDecoder) {
            cuvidDestroyDecoder(self->cuDecoder);
        }

        CUVIDDECODECREATEINFO decodeInfo = {};
        decodeInfo.CodecType = format->codec;
        decodeInfo.ulWidth = format->coded_width;
        decodeInfo.ulHeight = format->coded_height;
        decodeInfo.ulNumDecodeSurfaces = 8;
        decodeInfo.ChromaFormat = format->chroma_format;
        decodeInfo.OutputFormat = cudaVideoSurfaceFormat_NV12;
        decodeInfo.DeinterlaceMode = cudaVideoDeinterlaceMode_Weave;
        decodeInfo.ulTargetWidth = format->coded_width;
        decodeInfo.ulTargetHeight = format->coded_height;
        decodeInfo.ulNumOutputSurfaces = 2;
        decodeInfo.ulCreationFlags = cudaVideoCreate_PreferCUVID;
        decodeInfo.vidLock = self->cuCtxLock;

        CUresult result = cuvidCreateDecoder(&self->cuDecoder, &decodeInfo);
        if (result != CUDA_SUCCESS) {
            std::cerr << "cuvidCreateDecoder failed with error code: " << result << std::endl;
            return 0;
        }

        std::cout << "Decoder created: " << format->coded_width << "x" << format->coded_height << std::endl;
        return 1;
    }

    static int CUDAAPI HandlePictureDecode(void* userData, CUVIDPICPARAMS* picParams) {
        auto* self = reinterpret_cast<NvDecoder*>(userData);
        return cuvidDecodePicture(self->cuDecoder, picParams);
    }

    static int CUDAAPI HandlePictureDisplay(void* userData, CUVIDPARSERDISPINFO* dispInfo) {
        auto* self = reinterpret_cast<NvDecoder*>(userData);
        CUdeviceptr dpSrcFrame = 0;
        unsigned int pitch = 0;

        cuvidMapVideoFrame(self->cuDecoder, dispInfo->picture_index, &dpSrcFrame, &pitch, nullptr);
        cuvidUnmapVideoFrame(self->cuDecoder, dpSrcFrame);
        return 1;
    }
};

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

while (true) {
    uint8_t packet[MAX_PACKET_SIZE];
    sockaddr_in fromAddr;
    int fromLen = sizeof(fromAddr);

    // ✅ Receive entire UDP packet (header + payload) in one call
    int bytesReceived = recvfrom(sock, (char*)packet, MAX_PACKET_SIZE, 0,
                                 (sockaddr*)&fromAddr, &fromLen);

    if (bytesReceived == SOCKET_ERROR) {
        int error = WSAGetLastError();
        if (error == WSAETIMEDOUT) continue;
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
    static size_t remainingBytes = 0;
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

        frameBuffer.resize(frameInfo.totalSize);
        currentFrameId = packetHeader.frameId;
        remainingBytes = frameInfo.totalSize;
        expectedPackets = frameInfo.totalPackets;
        frameInProgress = true;

        payload += sizeof(FrameInfo);
        payloadBytes -= sizeof(FrameInfo);
    }

    if (!frameInProgress || packetHeader.frameId != currentFrameId) {
        std::cerr << "Unexpected frame state or frame ID mismatch." << std::endl;
        continue;
    }

    size_t offset = packetHeader.packetId * MAX_PACKET_PAYLOAD_SIZE;

    if (offset + payloadBytes > frameBuffer.size()) {
        std::cerr << "Payload would overflow frame buffer." << std::endl;
        continue;
    }

    std::copy(payload, payload + payloadBytes, frameBuffer.begin() + offset);
    remainingBytes -= payloadBytes;

    if (remainingBytes == 0) {
        decoder.DecodeAndDisplay(frameBuffer.data(), frameBuffer.size());
        RenderFrame();
        frameInProgress = false;
    }

    if (GetAsyncKeyState(VK_ESCAPE)) break;
}

    // Cleanup
    CleanupD3D();
    closesocket(sock);
    WSACleanup();
    system("pause");
    return 0;
}

HWND InitWindow(HINSTANCE hInstance) {
    WNDCLASSEXA wc = { sizeof(WNDCLASSEXA), CS_CLASSDC, DefWindowProcA, 0, 0,
                       hInstance, NULL, NULL, NULL, NULL,
                       "NVDECClientWindow", NULL };
    RegisterClassExA(&wc);
    HWND hWnd = CreateWindowA(wc.lpszClassName, "PiPlayNow Client",
                              WS_OVERLAPPEDWINDOW, 100, 100, 1280, 720,
                              NULL, NULL, wc.hInstance, NULL);
    ShowWindow(hWnd, SW_SHOWDEFAULT);
    UpdateWindow(hWnd);
    return hWnd;
}

bool InitD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC scd = {};
    scd.BufferCount = 1;
    scd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hWnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;

    if (FAILED(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE,
                                             nullptr, 0, nullptr, 0,
                                             D3D11_SDK_VERSION, &scd,
                                             &g_pSwapChain, &g_pd3dDevice,
                                             nullptr, &g_pImmediateContext))) {
        return false;
    }

    ID3D11Texture2D* pBackBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), (LPVOID*)&pBackBuffer);
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pRenderTargetView);
    pBackBuffer->Release();

    g_pImmediateContext->OMSetRenderTargets(1, &g_pRenderTargetView, nullptr);
    return true;
}

void CleanupD3D() {
    if (g_pImmediateContext) g_pImmediateContext->ClearState();
    if (g_pRenderTargetView) g_pRenderTargetView->Release();
    if (g_pSwapChain) g_pSwapChain->Release();
    if (g_pImmediateContext) g_pImmediateContext->Release();
    if (g_pd3dDevice) g_pd3dDevice->Release();
}

void RenderFrame() {
    float clearColor[4] = { 0.1f, 0.1f, 0.1f, 1.0f };
    g_pImmediateContext->ClearRenderTargetView(g_pRenderTargetView, clearColor);
    g_pSwapChain->Present(1, 0);
}