#pragma once

#include <vector>
#include <stdint.h>
#include <chrono>

// Forward declarations
struct AVCodec;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;

// Video decoder class using hardware acceleration
class VideoDecoder {
private:
    int width = 0;
    int height = 0;
    
    // FFmpeg components
    AVCodecContext* codecContext = nullptr;
    AVCodec* codec = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* packet = nullptr;
    
    bool initialized = false;

public:
    VideoDecoder();
    ~VideoDecoder();
    
    bool initialize(int width, int height);
    bool decodeFrame(const std::vector<uint8_t>& encodedData, std::vector<uint8_t>& decodedFrame);
    void cleanup();
    
    // Performance measurement
    std::chrono::high_resolution_clock::time_point decodeStart;
    std::chrono::high_resolution_clock::time_point decodeEnd;
    
    int getWidth() const { return width; }
    int getHeight() const { return height; }
};
