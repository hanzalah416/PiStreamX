# Hardware Acceleration Guide for PiPlayNow

This guide provides detailed information on hardware acceleration techniques used in the PiPlayNow streaming system, focusing on both server-side (NVIDIA NVENC) and client-side (Raspberry Pi V4L2) hardware acceleration.

## Server-Side: NVIDIA NVENC

### Overview

PiPlayNow leverages NVIDIA's hardware video encoder (NVENC) to achieve low-latency, high-quality video encoding with minimal CPU usage. NVENC is a dedicated hardware encoder built into NVIDIA GPUs that can encode H.264 and HEVC video streams with significantly lower latency than software encoders.

### Hardware Requirements

- **GPU**: NVIDIA GTX 1000 series or newer (RTX 4070 Super recommended)
- **Driver**: NVIDIA Graphics Driver 471.41 or newer
- **SDK**: NVIDIA Video Codec SDK 11.0 or newer

### NVENC Implementation

The server component interfaces with NVENC through one of two methods:

1. **Direct NVENC API** (via NVIDIA Video Codec SDK)
2. **FFmpeg with NVENC support**

#### Direct NVENC API Implementation

```cpp
// Simplified NVENC initialization example
NV_ENC_INITIALIZE_PARAMS initParams = {0};
initParams.encodeGUID = NV_ENC_CODEC_H264_GUID;
initParams.presetGUID = NV_ENC_PRESET_LOW_LATENCY_HQ_GUID;
initParams.frameRateNum = 60;
initParams.frameRateDen = 1;
initParams.enablePTD = 1;
initParams.reportSliceOffsets = 0;
initParams.enableSubFrameWrite = 0;
initParams.enableMEOnlyMode = 0;
initParams.enableOutputInVidmem = 0;

// Configure for low latency
NV_ENC_CONFIG encodeConfig = {0};
encodeConfig.gopLength = 30;  // I-frame interval
encodeConfig.frameIntervalP = 1;  // No B-frames for lower latency
encodeConfig.rcParams.rateControlMode = NV_ENC_PARAMS_RC_CBR;
encodeConfig.rcParams.averageBitRate = 15000000;  // 15 Mbps
encodeConfig.rcParams.maxBitRate = 20000000;  // 20 Mbps
encodeConfig.rcParams.vbvBufferSize = encodeConfig.rcParams.averageBitRate / 60;  // 1 frame buffer
encodeConfig.rcParams.vbvInitialDelay = encodeConfig.rcParams.vbvBufferSize;
```

#### FFmpeg NVENC Implementation

Using FFmpeg's NVENC support via command line or API:

```bash
ffmpeg -f dshow -i video="screen-capture-recorder" \
       -c:v h264_nvenc -preset llhq -zerolatency 1 -g 30 -bf 0 \
       -b:v 15M -maxrate 20M -bufsize 250k \
       -f mpegts udp://192.168.1.100:5000
```

### Optimizing NVENC for Low Latency

Key NVENC settings for minimal latency:

1. **Preset**: Use `llhq` (Low Latency High Quality) or `zerolatency` preset
2. **GOP Structure**: Use small GOP size (30 frames or less)
3. **B-frames**: Disable B-frames (`-bf 0`) to reduce encoding latency
4. **Reference Frames**: Limit reference frames to reduce encoding complexity
5. **VBV Buffer**: Set to minimum value (typically 1-2 frames worth of data)
6. **Rate Control**: Use CBR for consistent bitrate

### Monitoring NVENC Performance

NVENC performance can be monitored using:

1. **NVIDIA-SMI**: Check NVENC utilization with `nvidia-smi -q -d ENCODER`
2. **NVENC Session Count**: `nvidia-smi -q -d ENCODERSESSIONS`
3. **Custom Telemetry**: The built-in telemetry system in PiPlayNow

## Client-Side: Raspberry Pi Hardware Decoding

### Overview

The Raspberry Pi 4/5 includes dedicated hardware for decoding H.264 video streams. PiPlayNow leverages this hardware through the Video4Linux2 (V4L2) API with the request API extension, which provides a zero-copy path from network reception to display.

### Hardware Requirements

- **Hardware**: Raspberry Pi 4 (4GB+ RAM) or Pi 5
- **OS**: Raspberry Pi OS Lite (64-bit) recommended
- **Kernel**: 5.10 or newer with V4L2 request API support

### V4L2 Request API Implementation

The client component uses the V4L2 request API for hardware-accelerated decoding:

```cpp
// Simplified V4L2 decoder initialization
int fd = open("/dev/video11", O_RDWR);  // H.264 decoder device
struct v4l2_format fmt = {0};
fmt.type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
fmt.fmt.pix_mp.width = 1920;
fmt.fmt.pix_mp.height = 1080;
fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264;
fmt.fmt.pix_mp.num_planes = 1;
ioctl(fd, VIDIOC_S_FMT, &fmt);

// Set up output format (decoded frames)
fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
fmt.fmt.pix_mp.width = 1920;
fmt.fmt.pix_mp.height = 1080;
fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_RGB32;  // Or NV12/YUV for faster rendering
fmt.fmt.pix_mp.num_planes = 1;
ioctl(fd, VIDIOC_S_FMT, &fmt);
```

### Zero-Copy Pipeline

For optimal performance, PiPlayNow implements a zero-copy pipeline:

1. **Network to Memory**: Packet data is received directly into DMA-able memory
2. **Decode to DRM/DRI**: V4L2 decoder outputs directly to DRM/DRI buffer
3. **DRM/DRI to Display**: Direct rendering from GPU buffer to display

This eliminates costly memory copies between CPU and GPU.

### OpenGL ES Integration

The decoded frames are rendered using OpenGL ES for hardware-accelerated scaling and presentation:

```cpp
// Example of EGL/OpenGL ES setup for direct rendering
EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
eglInitialize(display, NULL, NULL);

// Create EGL context
EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
eglMakeCurrent(display, surface, surface, context);

// Create texture from decoded frame
GLuint texture;
glGenTextures(1, &texture);
glBindTexture(GL_TEXTURE_2D, texture);

// Import V4L2 buffer as EGL image
EGLImage image = eglCreateImage(display, context, EGL_LINUX_DMA_BUF_EXT, 
                               (EGLClientBuffer)NULL, attribs);
glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, image);

// Render using texture
// ... rendering code ...
```

### Optimizing Raspberry Pi for Low Latency

Key optimizations for the Raspberry Pi client:

1. **CPU Governor**: Set to `performance` mode
   ```bash
   echo "performance" | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor
   ```

2. **GPU Memory**: Allocate sufficient GPU memory (256MB minimum)
   ```bash
   # In /boot/config.txt
   gpu_mem=256
   ```

3. **DRM Direct Rendering**: Enable direct rendering
   ```bash
   # In /boot/config.txt
   dtoverlay=vc4-kms-v3d
   ```

4. **Process Priority**: Run client with high priority
   ```bash
   sudo nice -n -20 ./piplaynow_client
   ```

5. **Disable Unnecessary Services**:
   ```bash
   sudo systemctl disable bluetooth.service
   sudo systemctl disable avahi-daemon.service
   # Other non-essential services
   ```

## Performance Monitoring and Tuning

### Server-Side Monitoring

Tools for monitoring NVENC performance:

1. **nvidia-smi**: Monitor GPU utilization
2. **NVENC Stats**: Built-in telemetry in PiPlayNow
3. **GPU-Z**: Third-party tool for detailed GPU monitoring

### Client-Side Monitoring

Tools for monitoring Raspberry Pi performance:

1. **vcgencmd**: Monitor temperature and clock speeds
   ```bash
   vcgencmd measure_temp
   vcgencmd measure_clock arm
   ```

2. **htop**: Monitor CPU usage
3. **PiPlayNow Telemetry**: Built-in performance monitoring

### Fine-Tuning Recommendations

#### For NVENC:

- **Quality vs. Latency**: Adjust preset between `llhq` and `zerolatency`
- **Bitrate**: Start at 15 Mbps for 1080p and adjust based on quality needs
- **Resolution Scaling**: Consider 720p for extremely low latency requirements

#### For Raspberry Pi:

- **Cooling**: Ensure adequate cooling (heatsink + fan recommended)
- **Power Supply**: Use a high-quality 3A power supply to prevent throttling
- **Display Output**: HDMI offers lower latency than USB display adapters

## Troubleshooting

### Common NVENC Issues

1. **NVENC Session Limit**: NVIDIA limits concurrent sessions (typically 3 for consumer cards)
   - **Solution**: Close other applications using NVENC

2. **Driver Compatibility**: NVENC requires specific driver versions
   - **Solution**: Update to latest NVIDIA drivers

3. **GPU Contention**: Game and encoder competing for resources
   - **Solution**: Limit in-game FPS or use a separate encoding GPU

### Common Raspberry Pi Issues

1. **Thermal Throttling**: Pi reduces clock speed when overheating
   - **Solution**: Improve cooling, check with `vcgencmd measure_temp`

2. **Memory Fragmentation**: Long sessions may fragment memory
   - **Solution**: Restart client periodically for extended sessions

3. **V4L2 Device Busy**: Video decode device already in use
   - **Solution**: Ensure no other applications are using the decoder
