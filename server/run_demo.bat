@echo off
echo Building PiPlayNow Encoding Demo...

:: Check for NVIDIA Video Codec SDK directory
if not exist "external\nvidia_video_codec_sdk" (
    echo ERROR: NVIDIA Video Codec SDK not found in expected location:
    echo        %CD%\external\nvidia_video_codec_sdk
    echo Please ensure the SDK is correctly placed in the external directory.
    pause
    exit /b 1
)

:: Clear and recreate build directory to avoid cache issues
if exist demo_build\build rmdir /s /q demo_build\build
mkdir demo_build\build
cd demo_build\build

:: Configure with CMake with verbose output
echo Configuring with CMake...
cmake .. -G "Visual Studio 17 2022" -A x64 -DCMAKE_VERBOSE_MAKEFILE=ON
if %ERRORLEVEL% neq 0 (
    echo CMake configuration failed
    cd ..\..
    pause
    exit /b 1
)

:: Build the project
cmake --build . --config Release
if %ERRORLEVEL% neq 0 (
    echo Build failed
    cd ..\..
    pause
    exit /b 1
)

echo.
echo Running encoding demo...
echo.

:: Run the compiled demo
Release\demo.exe

echo.
echo Demo complete! Check the demo_output folder for results.
echo.

:: Create output directory if needed
if not exist "..\..\demo_output" mkdir "..\..\demo_output"

:: Navigate back to the server directory
cd ..\..

:: Open the viewer in browser if it exists
if exist "demo_output\comparison.html" (
    echo Opening HTML comparison viewer...
    start "" "demo_output\comparison.html"
)

pause
