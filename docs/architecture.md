# PiPlayNow Architecture

This document describes the high-level architecture of the PiPlayNow game streaming system.

## System Overview

PiPlayNow is designed as a client-server architecture where:

1. The **Server** (Windows PC with RTX 4070 Super) captures, encodes, and streams game content
2. The **Client** (Raspberry Pi) receives, decodes, and displays the streamed content

## Data Flow

```
+------------------------+     +-------------------------+
|      GAME HOST         |     |      CLIENT            |
| (Windows, RTX 4070)    |     | (Raspberry Pi, Linux)  |
+------------------------+     +-------------------------+
|                        |     |                         |
| +------------------+   |     |   +------------------+  |
| | Game Rendering   |   |     |   | UDP Receiver     |  |
| +------------------+   |     |   +------------------+  |
|          |             |     |          |              |
| +------------------+   |     |   +------------------+  |
| | DXGI Capture     |   |     |   | H.264 Decoder    |  |
| +------------------+   |     |   | (V4L2 Hardware)  |  |
|          |             |     |   +------------------+  |
| +------------------+   |     |          |              |
| | NVENC H.264      |   |     |   +------------------+  |
| | Hardware Encoder |   |     |   | SDL2/OpenGL ES   |  |
| +------------------+   |     |   | Renderer         |  |
|          |             |     |   +------------------+  |
| +------------------+   |     |                         |
| | UDP Sender       |---|-----|-> Network (LAN)        |
| +------------------+   |     |                         |
|                        |     |                         |
| +------------------+   |     |   +------------------+  |
| | Telemetry Logger |   |     |   | Telemetry Logger |  |
| +------------------+   |     |   +------------------+  |
|                        |     |                         |
+------------------------+     +-------------------------+
```

## Component Descriptions

### Server Components

1. **Game Rendering**: The game running on the Windows PC
2. **DXGI Capture**: DirectX Graphics Infrastructure used to capture frames from the game window
3. **NVENC H.264 Encoder**: NVIDIA's hardware-accelerated video encoder
4. **UDP Sender**: Custom low-latency network transport layer
5. **Telemetry Logger**: Records timestamps and performance metrics for each frame

### Client Components

1. **UDP Receiver**: Receives encoded video packets from the server
2. **H.264 Decoder**: Hardware-accelerated video decoder using V4L2 on Raspberry Pi
3. **SDL2/OpenGL ES Renderer**: Displays decoded frames on screen
4. **Telemetry Logger**: Records timestamps and performance metrics for each frame

## Performance Monitoring

Both the server and client components include comprehensive telemetry logging:

- **Server** logs capture time, encode time, and send time for each frame
- **Client** logs receive time, decode time, and render time for each frame

These logs are combined and analyzed using the `analyze_performance.py` script to generate:

- Latency histograms
- Component timing breakdowns
- Timeline visualizations
- Statistical reports

## Optimization Techniques

1. **Low-Latency Encoding**: Using NVENC with zerolatency and llhq presets
2. **Hardware Acceleration**: Using GPU for encoding and decoding
3. **Custom UDP Protocol**: Minimizes overhead for reduced latency
4. **Minimal OS**: Raspberry Pi OS Lite to reduce overhead

## Future Enhancements

1. **Adaptive Bitrate**: Adjust video quality based on network conditions
2. **Audio Streaming**: Add audio support using Opus codec
3. **WebRTC Integration**: More robust networking with NAT traversal
4. **Controller Input**: Bidirectional gamepad input support
