# PiPlayNow Windows Client

This is the Windows client for the PiPlayNow low-latency streaming system. It uses NVIDIA's NVDECODE for hardware-accelerated H.264 decoding.

## Prerequisites

- Windows 10 or later
- Visual Studio 2022 (Community Edition is fine)
- NVIDIA GPU with current drivers
- CUDA Toolkit installed
- CMake 3.10 or later

## Building the Client

There are two ways to build the client:

### Option 1: Build Only

1. Double-click `build_windows_client.bat` in the project root directory
2. Wait for the build to complete
3. After building, run the client with `client\run_windows_client.bat [server_address] [server_port]`

### Option 2: Build and Run

1. Double-click `build_and_run_client.bat` in the project root directory
2. This will build the client and then immediately launch it
3. Default connection is to localhost (127.0.0.1) on port 8080

## Command Line Arguments

When running the client, you can specify the server address and port:

```
run_windows_client.bat [server_address] [server_port]
```

Examples:
- `run_windows_client.bat` - Connect to localhost (127.0.0.1) on port 8080
- `run_windows_client.bat 192.168.1.100` - Connect to 192.168.1.100 on port 8080
- `run_windows_client.bat 192.168.1.100 8888` - Connect to 192.168.1.100 on port 8888

## Troubleshooting

### Build Issues

If you encounter build issues, make sure:

1. Visual Studio 2022 is properly installed
2. CUDA Toolkit is installed and matches your GPU driver version
3. The paths to cmake.exe in the batch files are correct for your system

### Runtime Issues

If the client fails to run:

1. Check that the server is running and accessible
2. Verify that your NVIDIA drivers are up to date
3. Make sure the nvcuvid.dll and nvencodeapi.dll files are present in the build directory

## Performance Analysis

The client logs performance metrics to CSV files in the `logs` directory. Each session creates a new log file with metrics on frame receive time, decode time, render time, and total latency.
