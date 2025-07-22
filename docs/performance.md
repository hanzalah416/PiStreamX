# PiPlayNow Performance Analysis

This document provides detailed performance metrics and analysis methodologies used in the PiPlayNow game streaming system.

## Performance Metrics

The PiPlayNow system tracks the following key performance indicators:

### Latency Metrics

| Metric | Description | Target Value | Typical Value |
|--------|-------------|--------------|---------------|
| End-to-End Latency | Total time from frame capture to display | < 60 ms | 45 ms |
| Capture Latency | Time to capture frame from GPU | < 3 ms | 2 ms |
| Encode Latency | Time to encode frame with NVENC | < 8 ms | 6 ms |
| Network Latency | Time to transmit frame over network | < 10 ms | 8 ms |
| Decode Latency | Time to decode frame with V4L2 | < 12 ms | 9 ms |
| Render Latency | Time to render frame to display | < 5 ms | 3 ms |

### Quality Metrics

| Metric | Description | Target Value | Typical Value |
|--------|-------------|--------------|---------------|
| Resolution | Video resolution | 1080p | 1920x1080 |
| Frame Rate | Frames per second | 60 FPS | 30-60 FPS |
| Bitrate | Video encoding bitrate | 10-20 Mbps | 15 Mbps |
| PSNR | Peak Signal-to-Noise Ratio | > 35 dB | 38 dB |
| VMAF | Video Multimethod Assessment Fusion | > 90 | 93 |

### Reliability Metrics

| Metric | Description | Target Value | Typical Value |
|--------|-------------|--------------|---------------|
| Frame Drop Rate | Percentage of dropped frames | < 1% | 0.3% |
| Jitter | Variation in frame arrival time | < 5 ms | 3 ms |
| Buffer Health | Frames in client buffer | 1-3 frames | 2 frames |

## Measurement Methodology

### Latency Measurement

The system employs high-precision timing at each stage of the pipeline:

1. **Timestamp Precision**: All timestamps use `std::chrono::high_resolution_clock` with microsecond precision
2. **Measurement Points**:
   - Frame capture start/end
   - Encode start/end
   - Network send/receive
   - Decode start/end
   - Render start/end
3. **Clock Synchronization**: Server and client clocks are synchronized using NTP

### Performance Logging

All performance data is logged to CSV files with the following structure:

#### Server Log Format

```
frameId,captureStartMs,captureTimeMs,encodeTimeMs,sendTimeMs,totalLatencyMs,packetSizeBytes
```

#### Client Log Format

```
frameId,receiveStartMs,receiveTimeMs,decodeTimeMs,renderTimeMs,totalLatencyMs,packetSizeBytes
```

## Analysis Tools

The performance analysis toolkit includes:

1. **analyze_performance.py**: Python script for log analysis and visualization
2. **real-time_monitor.py**: Optional real-time performance monitoring dashboard
3. **Export tools**: Data export for Grafana/Streamlit integration

## Performance Analysis Dashboard

![Performance Dashboard](images/dashboard.png)

The performance dashboard provides:

1. **Latency Histogram**: Distribution of end-to-end latency
2. **Component Breakdown**: Contribution of each component to total latency
3. **Timeline View**: Latency variation over time
4. **Correlation Analysis**: Impact of frame size on latency

## Optimization Techniques

### Server-Side Optimizations

1. **NVENC Tuning**:
   - zerolatency preset for minimal frame buffering
   - llhq (low-latency high-quality) profile
   - Single-frame encoding with minimal B-frames

2. **Memory Management**:
   - Zero-copy buffer passing between capture and encode
   - Pre-allocated frame buffers to avoid dynamic allocation

3. **Thread Prioritization**:
   - Capture and encode threads set to high priority
   - Network send thread set to normal priority

### Client-Side Optimizations

1. **V4L2 Hardware Decode**:
   - Direct-to-GPU frame decode using V4L2 request API
   - Zero-copy path to OpenGL ES renderer

2. **OS Optimizations**:
   - Minimal OS installation (Raspberry Pi OS Lite)
   - Real-time kernel scheduling for decode and render threads
   - Disabled services not required for streaming

3. **Display Pipeline**:
   - Direct rendering to screen without compositing
   - V-Sync disabled for minimum display latency

## Performance Profiling Results

### CPU Utilization

| Component | CPU Usage (%) |
|-----------|---------------|
| Server Capture | 5-10% |
| Server Encode | 2-5% (GPU accelerated) |
| Server Network | 1-2% |
| Client Network | 5-10% |
| Client Decode | 15-20% (hardware accelerated) |
| Client Render | 10-15% |

### Memory Usage

| Component | Memory Usage (MB) |
|-----------|------------------|
| Server Total | 100-150 MB |
| Client Total | 80-120 MB |

### Network Usage

| Resolution | Frame Rate | Typical Bandwidth |
|------------|------------|-------------------|
| 720p | 30 FPS | 5-10 Mbps |
| 1080p | 30 FPS | 10-15 Mbps |
| 1080p | 60 FPS | 15-25 Mbps |

## Known Performance Limitations

1. **Wi-Fi Latency**: Wireless connections add 10-20ms of latency
2. **USB Display Limitations**: HDMI output has lower latency than USB display adapters
3. **Thermal Throttling**: Extended sessions may cause thermal throttling on Raspberry Pi
4. **GPU Contention**: Server performance varies with GPU load from the game being streamed

## Benchmarking Results

| Game | Resolution | FPS | Avg Latency | Encode Time | Decode Time | Notes |
|------|------------|-----|-------------|-------------|-------------|-------|
| CS:GO | 1080p | 60 | 42ms | 5.8ms | 8.5ms | Fast-paced FPS |
| Witcher 3 | 1080p | 30 | 47ms | 6.2ms | 9.1ms | High detail RPG |
| Rocket League | 1080p | 60 | 43ms | 5.9ms | 8.7ms | Physics-based sports |
| Minecraft | 1080p | 60 | 41ms | 5.6ms | 8.4ms | Sandbox game |
