# PiPlayNow: Ultra-Low-Latency Screen Capture and Streaming

A high-performance, low-latency screen capture and streaming system optimized for NVIDIA GPUs, using hardware-accelerated encoding for minimal processing overhead and latency.

## Features

- **DXGI Desktop Duplication** for efficient screen capture
- **NVIDIA NVENC hardware encoding** for ultra-low latency H.264 video
- **Low-latency optimized settings** for minimal encode delay
- **UDP streaming protocol** for fast network transmission
- **Performance telemetry** for tracking latency and throughput
- **Double-buffered pipeline** to maximize throughput

## System Requirements

### Server (Windows PC)
- Windows 10/11
- NVIDIA GPU with NVENC support (GTX 900 series or newer recommended)
- Microsoft Visual Studio 2022 (or Build Tools)
- CMake 3.10+

### Client
- Any device capable of receiving and decoding H.264 UDP streams
- Wired network connection recommended for lowest latency

## Getting Started

### Building and Running the Server

1. Clone this repository
2. Run `build_and_run_server.bat` from the project root directory
3. The server will start and listen for client connections on UDP port 8888

### Configuring a Client

You'll need a client application capable of:
1. Connecting to the server via UDP on port 8888
2. Receiving and parsing H.264 stream data
3. Hardware decoding the H.264 stream for display

## Performance Tuning

The server is already optimized for low latency with the following settings:
- Infinite GOP length with IDR frames inserted every 60 frames
- CBR rate control with minimal VBV buffer size
- Two-pass encoding for better quality
- No B-frames to reduce encoding complexity and latency

You can further adjust parameters in the `configureEncoderForLowLatency()` method to balance quality, bitrate, and latency according to your needs.

## Telemetry

The server automatically logs performance metrics to CSV files in the `logs` directory. Each session creates a new log file with timestamps for:
- Capture time
- Encode time
- Network transmission time
- Total end-to-end latency
- Frame size

## Acknowledgments

This project uses the NVIDIA Video Codec SDK for hardware-accelerated encoding.

## License

This project is licensed under the terms of the LICENSE file included in the repository.
