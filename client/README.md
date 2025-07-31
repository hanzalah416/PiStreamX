# PiPlayNow Client

This directory contains the client component for the PiPlayNow system. The client connects to the PiPlayNow server, receives encoded video frames, decodes them using hardware acceleration, and displays them on screen.

## Platform Support

The client supports two platforms:

1. **Windows** - Uses NVIDIA's NVDECODE API for hardware-accelerated H.264 decoding through Direct3D11
2. **Linux/Raspberry Pi** - Uses SDL for rendering and either V4L2 or FFmpeg for hardware decoding

## Prerequisites

### Windows

- Microsoft Visual Studio 2022 (Community Edition is fine)
- NVIDIA GPU with current drivers
- CUDA Toolkit (should match your GPU driver version)
- CMake 3.10 or later

### Linux / Raspberry Pi

- GCC or Clang compiler with C++17 support
- SDL2 development libraries
- V4L2 support (built into the kernel)
- CMake 3.10 or later

## Building

### Windows

1. First-time setup:
   - Run `generate_vs2022_project.bat` to generate Visual Studio project files
   - Alternatively, use the VS Code task "Generate VS2022 Client Project"

2. Building:
   - Run `build_windows_client.bat` to build the client
   - Alternatively, use the VS Code task "Build PiPlayNow Client"
   - Or open `build/PiPlayNow.sln` in Visual Studio 2022 and build the solution

3. Building and running in one step:
   - Run `build_and_run_client.bat` which will build and then run the client
   - The batch file will prompt for server IP and port

The executable will be built in the `build/Release` directory.

### Linux / Raspberry Pi

1. Open a terminal in this directory
2. Run the following commands:
   ```bash
   mkdir -p build
   cd build
   cmake ..
   make
   ```
3. The executable will be built in the `build` directory

## Running

### Windows

1. Make sure the PiPlayNow server is running
2. Run the client in one of these ways:
   - Use `build_and_run_client.bat` which will prompt for server IP and port
   - Run `piplaynow_client.exe [server_address] [server_port]` directly
   - Use the VS Code task "Run PiPlayNow Client" (connects to 127.0.0.1:8080)
   
   Default values:
   - Default server address: 127.0.0.1
   - Default server port: 8080

### Linux / Raspberry Pi

1. Make sure the PiPlayNow server is running
2. Run `./piplaynow_client [server_address] [server_port]`
   - Default server address: 127.0.0.1 
   - Default server port: 5000

## Performance Analysis

The client logs performance metrics to CSV files in the `logs` directory. Each session creates a new log file with the following metrics:

- Frame receive time
- Frame decode time
- Frame render time
- Total latency
- Frame size

You can analyze these logs to evaluate the performance of the system.

## Troubleshooting

### Windows

- Make sure your NVIDIA drivers are up to date
- Check that the nvcuvid.dll and nvencodeapi.dll files are present in the same directory as the executable
  - If these files are missing, run `copy_nvidia_dlls.bat` to attempt to copy them from your system
- If you encounter a "could not load cache" error or other build issues:
  - Run `clean_build.bat` to completely clean the build directory
  - Run `generate_vs2022_project.bat` to generate a fresh project
  - See `TROUBLESHOOTING.md` for more detailed solutions
- Try running the client as administrator if you encounter permission issues

### Linux / Raspberry Pi

- Make sure SDL2 is properly installed: `sudo apt install libsdl2-dev`
- Check that the server is accessible from the client machine
- Verify that the V4L2 device is available: `ls -l /dev/video*`
