@echo off
echo ========================================================
echo      PiPlayNow Client - Copy NVIDIA DLL Files
echo ========================================================
echo.
echo This script will attempt to find and copy the required NVIDIA DLL files
echo for the PiPlayNow client from your system directories.
echo.

set BUILD_DIR=%~dp0build
set NVIDIA_DLL_SOURCE=%SystemRoot%\System32
set TARGET_DIR=%BUILD_DIR%

echo Build directory: %BUILD_DIR%
echo.

:: Check if build directory exists, if not create it
if not exist "%BUILD_DIR%" (
    echo Creating build directory...
    mkdir "%BUILD_DIR%"
    echo.
)

echo Checking for required NVIDIA DLL files...

:: Check and copy nvcuvid.dll
if exist "%NVIDIA_DLL_SOURCE%\nvcuvid.dll" (
    echo Found nvcuvid.dll in System32. Copying to build directory...
    copy /Y "%NVIDIA_DLL_SOURCE%\nvcuvid.dll" "%TARGET_DIR%"
    if %errorlevel% neq 0 (
        echo Error: Failed to copy nvcuvid.dll
    ) else (
        echo Successfully copied nvcuvid.dll
    )
) else (
    echo WARNING: nvcuvid.dll not found in System32.
    echo You may need to download the NVIDIA Video Codec SDK.
)

:: Check and copy nvencodeapi.dll
if exist "%NVIDIA_DLL_SOURCE%\nvencodeapi.dll" (
    echo Found nvencodeapi.dll in System32. Copying to build directory...
    copy /Y "%NVIDIA_DLL_SOURCE%\nvencodeapi.dll" "%TARGET_DIR%"
    if %errorlevel% neq 0 (
        echo Error: Failed to copy nvencodeapi.dll
    ) else (
        echo Successfully copied nvencodeapi.dll
    )
) else (
    echo WARNING: nvencodeapi.dll not found in System32.
    echo You may need to download the NVIDIA Video Codec SDK.
)

echo.
echo --------------------------------------------------------
echo Alternative locations to check for NVIDIA DLLs:
echo.
echo 1. NVIDIA GPU driver installation directory:
echo    - Usually under C:\Program Files\NVIDIA Corporation\
echo.
echo 2. NVIDIA Video Codec SDK (if downloaded):
echo    - Extract the SDK and copy DLLs from the Lib/x64 folder
echo.
echo 3. Download from NVIDIA Developer website:
echo    - Visit https://developer.nvidia.com/nvidia-video-codec-sdk
echo    - You need to register for a free developer account
echo --------------------------------------------------------
echo.

pause
