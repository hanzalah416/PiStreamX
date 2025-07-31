# Troubleshooting CMake Cache Issues

If you encounter a "could not load cache" error when building the PiPlayNow client, follow these steps to resolve the issue:

## Quick Fix

1. Run `clean_build.bat` in the client directory to completely clean the build directory
2. Run `generate_vs2022_project.bat` to generate a fresh Visual Studio project
3. Run `build_windows_client.bat` to build the project

## Manual Fix

If the quick fix doesn't work, try these manual steps:

1. Delete the build directory:
   ```
   rmdir /s /q "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
   ```

2. Create a new build directory:
   ```
   mkdir "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
   ```

3. Generate a new CMake project:
   ```
   cd "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
   "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" .. -G "Visual Studio 17 2022" -A x64
   ```

4. Build the project:
   ```
   "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" --build . --config Release
   ```

## Visual Studio External Tool Setup

To set up an external tool in Visual Studio for building the PiPlayNow client:

1. Open Visual Studio 2022
2. Go to Tools > External Tools
3. Add a new tool with the following settings:

### Build PiPlayNow Client
- **Title:** Build PiPlayNow Client
- **Command:** C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe
- **Arguments:** --build "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build" --config Release
- **Initial directory:** c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client

### Clean PiPlayNow Client
- **Title:** Clean PiPlayNow Client
- **Command:** C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe
- **Arguments:** --build "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build" --target clean --config Release
- **Initial directory:** c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client

### Run PiPlayNow Client
- **Title:** Run PiPlayNow Client
- **Command:** c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build\Release\piplaynow_client.exe
- **Arguments:** 127.0.0.1 8080
- **Initial directory:** c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client

## Common Causes of Cache Issues

1. **Corrupt CMakeCache.txt file**: This can happen if the build process was interrupted
2. **Missing dependencies**: Make sure all required libraries and tools are installed
3. **Incorrect paths**: Verify that all file paths in CMakeLists.txt are correct
4. **Incompatible build configuration**: Make sure the CMake generator matches your Visual Studio version

## Missing NVIDIA SDK DLLs

If you see errors related to missing NVIDIA DLL files like:

```
CMake Error at CMakeLists.txt:53 (file):
  file COPY cannot find "C:/Users/.../nvidia_video_codec_sdk/Lib/x64/nvcuvid.dll": No error.

CMake Error at CMakeLists.txt:54 (file):
  file COPY cannot find "C:/Users/.../nvidia_video_codec_sdk/Lib/x64/nvencodeapi.dll": No error.
```

Follow these steps:

1. Check if the NVIDIA Video Codec SDK is properly installed in the `external/nvidia_video_codec_sdk` directory
2. If the SDK is installed but the DLL files are missing, you can:
   - Download the NVIDIA Video Codec SDK from NVIDIA's developer website
   - Copy the required DLLs (`nvcuvid.dll` and `nvencodeapi.dll`) to the client build directory manually
   - The DLLs might also be available in your NVIDIA GPU driver installation directory

3. Alternative solution using system DLLs:
   ```bat
   copy "C:\Windows\System32\nvcuvid.dll" "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
   copy "C:\Windows\System32\nvencodeapi.dll" "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
   ```

4. Use the `copy_nvidia_dlls.bat` script to automatically copy the DLLs from your system.

## Include Path Issues

If you see errors related to missing NVIDIA header files like:

```
Cannot open include file: '/external/nvidia_video_codec_sdk/Interface/nvcuvid.h': No such file or directory
```

Follow these steps:

1. Run the `setup_nvidia_sdk.bat` script to create a local copy of the NVIDIA SDK files
2. Make sure the include paths in `main.cpp` are correct:
   ```cpp
   #include "nvidia_sdk/Interface/nvcuvid.h"
   #include "nvidia_sdk/Interface/cuviddec.h"
   ```

3. If the error persists, try using the `complete_setup_and_build.bat` script which handles all setup and build steps

If you continue to experience issues, try opening the project directly in Visual Studio and using the built-in CMake support.
