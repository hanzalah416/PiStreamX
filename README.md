# PiPlayNow: Ultra-Low-Latency Game Streaming System

![PiPlayNow Banner](docs/images/banner.png)

> A GeForce NOW-inspired personal game streaming stack with hardware-accelerated encoding/decoding, optimized network transport, and comprehensive performance telemetry.

## 🎮 Project Overview

PiPlayNow is a high-performance, low-latency game streaming system that allows you to play PC games remotely on a Raspberry Pi. The system captures gameplay from a high-end Windows PC with an RTX 4070 Super GPU, encodes it in real-time using NVIDIA's NVENC hardware encoder, streams it over a local network using an optimized UDP protocol, and decodes it on a Raspberry Pi for display.

**Average System Performance:**
- **End-to-End Latency:** ~45ms
- **Encode Time:** ~6ms (NVENC hardware acceleration)
- **Decode Time:** ~9ms (V4L2 hardware acceleration)
- **Network Jitter:** < 10ms on LAN
- **Resolution/FPS:** 1080p at 30-60 FPS

## 🧩 System Architecture

![System Architecture](docs/images/architecture.png)

### High-Level Design

The system consists of two main components:

1. **Game Host / Server (Windows PC with RTX 4070 Super + Ryzen 7700X)**
   - Captures game frames using DXGI/DirectX 11
   - Encodes video using NVIDIA NVENC (via FFmpeg or NVIDIA Video Codec SDK)
   - Optimizes for low-latency with H.264 zerolatency/llhq presets
   - Sends frames over custom UDP-based transport protocol
   - Collects comprehensive telemetry at microsecond precision

2. **Client (Raspberry Pi 4/5 running 64-bit Raspberry Pi OS Lite)**
   - Receives UDP video stream
   - Hardware-accelerates decoding via V4L2 request API
   - Renders frames using SDL2 or OpenGL ES
   - Sends controller input back to server
   - Logs performance metrics for analysis

## 🛠️ Technologies Used

| Component | Technologies |
|-----------|--------------|
| Screen Capture | DXGI, DirectX 11 |
| Video Encoding | NVIDIA NVENC, FFmpeg, NVIDIA Video Codec SDK |
| Network Transport | Custom UDP Protocol (Future: QUIC, WebRTC) |
| Video Decoding | FFmpeg, GStreamer, V4L2 Request API |
| Rendering | SDL2, OpenGL ES |
| Performance Analysis | Python (Pandas, Matplotlib, NumPy) |
| Optional Visualization | Grafana, Streamlit |

## 📊 Performance Telemetry

![Latency Dashboard](docs/images/latency_dashboard.png)

The system includes comprehensive telemetry at every stage:

**Server-side metrics:**
- Frame capture timestamp
- Encode start/end time
- Frame send time
- Packet size and ID

**Client-side metrics:**
- Frame receive timestamp
- Decode start/end time
- Render/display time
- Full round-trip latency

All metrics are logged to CSV/JSON files and can be analyzed using the included Python scripts to generate:
- Frame latency histograms
- Network jitter graphs
- Encode/decode time plots

## 🚀 Getting Started

### Prerequisites

**Server (Windows PC):**
- Windows 10/11
- NVIDIA GPU with NVENC support (GTX 1000 series or newer)
- Visual Studio 2022 with C++ development tools
- FFmpeg development libraries
- NVIDIA Video Codec SDK

**Client (Raspberry Pi):**
- Raspberry Pi 4 (4GB+ RAM) or Pi 5
- Raspberry Pi OS Lite (64-bit)
- Network connectivity to server

### Installation

#### Server Setup
```bash
# Clone the repository
git clone https://github.com/yourusername/piplaynow.git
cd piplaynow

# Build the server component (Windows)
cd server
mkdir build
cd build
cmake .. -G "Visual Studio 17 2022" -A x64
cmake --build . --config Release
```

Alternatively, on Windows you can use the included batch files:
```
cd server
generate_vs2022_project.bat  # Generate Visual Studio 2022 project files
build_and_run_server.bat     # Build and run the server
```

#### Client Setup (Windows)
```
cd client
generate_vs2022_project.bat  # Generate Visual Studio 2022 project files
build_windows_client.bat     # Build the client
build_and_run_client.bat     # Or build and run the client in one step
```

If you encounter CMake cache errors during the build process:
```
cd client
clean_build.bat              # Clean the build directory
generate_vs2022_project.bat  # Generate fresh project files
```

#### Client Setup (Raspberry Pi)
cmake ..
cmake --build . --config Release
```

#### Client Setup
```bash
# On Raspberry Pi
sudo apt update
sudo apt install -y ffmpeg libsdl2-dev v4l-utils

# Clone the repository
git clone https://github.com/yourusername/piplaynow.git
cd piplaynow/client

# Build the client
mkdir build && cd build
cmake ..
make -j4
```

## 🧪 Future Enhancements

- [ ] Implement adaptive bitrate streaming based on network conditions
- [ ] Add audio streaming using Opus codec
- [ ] Develop a WebRTC fallback for improved NAT traversal
- [ ] Create an on-screen telemetry overlay for real-time monitoring
- [ ] Support for HDR content
- [ ] Multi-client support

## 📄 License

This project is licensed under the MIT License - see the [LICENSE](LICENSE) file for details.

## 🔗 Additional Resources

- [Performance Analysis Dashboard](docs/performance.md)
- [Network Protocol Specification](docs/protocol.md)
- [Hardware Acceleration Guide](docs/hardware_acceleration.md)
- [Demo Video](https://youtube.com/your_demo_video)

---

*This project was developed as a demonstration of low-latency game streaming technologies similar to those used in NVIDIA's GeForce NOW.*
