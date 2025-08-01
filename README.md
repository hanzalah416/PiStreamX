# PiPlayNow

PiPlayNow is a low-latency game streaming solution designed to enable seamless gameplay experiences across devices. This project demonstrates a complete end-to-end system for streaming games from a high-performance PC to a lightweight client device, such as a Raspberry Pi. Leveraging advanced video encoding and decoding technologies, PiPlayNow ensures smooth and responsive gameplay even on resource-constrained devices.

## Features

- **Ultra-Low Latency Streaming**: Optimized for minimal delay to provide a responsive gaming experience.
- **High-Quality Video Encoding**: Utilizes NVIDIA's NVENC technology to encode game frames in real-time on the server.
- **Efficient Video Decoding**: Decodes H.264 video streams on the client using hardware-accelerated decoding.
- **Cross-Platform Compatibility**: Server runs on Windows with NVIDIA GPUs, while the client is designed for lightweight devices like Raspberry Pi.
- **Custom UDP Protocol**: Implements a custom packet-based protocol for reliable and efficient frame transmission.
- **DirectX11 Rendering**: Renders decoded frames on the client using DirectX11 for smooth visuals.

## Architecture

### Server
The server captures the game screen, encodes it using NVIDIA's NVENC hardware encoder, and streams the encoded frames to the client over a custom UDP protocol. Key components include:

- **Screen Capture**: Captures the game screen using DirectX.
- **Video Encoding**: Encodes frames in H.264 format using NVENC for high-quality and efficient compression.
- **Networking**: Streams encoded frames to the client using a custom UDP-based protocol.

### Client
The client receives the encoded frames, decodes them using hardware-accelerated decoding, and renders them on the screen. Key components include:

- **Video Decoding**: Decodes H.264 frames using hardware decoders (e.g., NVDEC on PC or OMX/MMAL on Raspberry Pi).
- **Rendering**: Displays the decoded frames using DirectX11.
- **Networking**: Reconstructs frames from UDP packets and handles out-of-order or lost packets.

## How It Works

1. **Server Initialization**:
   - Captures the game screen at the desired resolution (e.g., 1920x1200).
   - Encodes the frames in real-time using NVENC.
   - Streams the encoded frames to the client over UDP.

2. **Client Initialization**:
   - Receives the encoded frames and reconstructs them from UDP packets.
   - Decodes the frames using hardware-accelerated decoding.
   - Renders the frames on the screen using DirectX11.

3. **Low-Latency Optimization**:
   - Custom UDP protocol ensures minimal overhead and efficient frame delivery.
   - Hardware acceleration on both server and client minimizes processing delays.

## Requirements

### Server
- Windows PC with NVIDIA GPU (e.g., RTX 4070 Super).
- NVIDIA Video Codec SDK.
- DirectX11 runtime.

### Client
- Raspberry Pi or similar lightweight device.
- Hardware-accelerated H.264 decoder (e.g., OMX/MMAL).
- DirectX11 runtime (if running on Windows).

## Building and Running

### Server
1. Install the NVIDIA Video Codec SDK.
2. Build the server using CMake:
   ```
   cmake -S server -B server/build
   cmake --build server/build --config Release
   ```
3. Run the server executable:
   ```
   server/build/Release/piplaynow_server.exe
   ```

### Client
1. Build the client using CMake:
   ```
   cmake -S client -B client/build
   cmake --build client/build --config Release
   ```
2. Run the client executable:
   ```
   client/build/Release/piplaynow_client.exe <server_ip> <port>
   ```

## Use Case
PiPlayNow is ideal for scenarios where a high-performance gaming PC streams games to a lightweight client device, such as a Raspberry Pi. This setup allows users to enjoy high-quality gaming experiences on devices that lack the computational power to run modern games natively.

## Future Work
- Add support for additional video codecs (e.g., HEVC).
- Implement adaptive bitrate streaming for varying network conditions.
- Extend client compatibility to other platforms, such as Android.

## License
This project is licensed under the MIT License. See the LICENSE file for details.