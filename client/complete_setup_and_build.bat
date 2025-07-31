@echo off
echo ========================================================
echo      PiPlayNow Client - Complete Setup and Build
echo ========================================================
echo.
echo This script will:
echo 1. Set up the NVIDIA SDK
echo 2. Clean the build directory
echo 3. Generate Visual Studio project files
echo 4. Build the client
echo 5. Run the client
echo.
echo Press any key to continue or Ctrl+C to cancel...
pause > nul

setlocal enabledelayedexpansion

:: Run NVIDIA SDK setup script
echo Step 1: Setting up NVIDIA SDK...
call setup_nvidia_sdk.bat

:: Define variables
set CMAKE_EXE="C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set BUILD_DIR=%~dp0build
set CLIENT_EXE=%BUILD_DIR%\Release\piplaynow_client.exe

:: Clean the build directory
echo Step 2: Cleaning build directory...
if exist "%BUILD_DIR%" (
    rmdir /s /q "%BUILD_DIR%"
    if !errorlevel! neq 0 (
        echo Error: Failed to remove build directory.
        echo You may need to close any applications using files in this directory.
        pause
        exit /b 1
    )
)

:: Create build directory
echo Step 3: Creating build directory...
mkdir "%BUILD_DIR%"
cd "%BUILD_DIR%"

:: Generate Visual Studio project
echo Step 4: Generating Visual Studio project files...
%CMAKE_EXE% .. -G "Visual Studio 17 2022" -A x64
if !errorlevel! neq 0 (
    echo Error: Failed to generate Visual Studio project files.
    echo Please check the error messages above.
    pause
    exit /b 1
)

:: Copy NVIDIA DLLs
echo Step 5: Copying NVIDIA DLLs...
cd ..
call copy_nvidia_dlls.bat

:: Build the project
echo Step 6: Building the project...
%CMAKE_EXE% --build "%BUILD_DIR%" --config Release
if !errorlevel! neq 0 (
    echo Error: Build failed.
    echo Please check the error messages above.
    pause
    exit /b 1
)

echo Build completed successfully.

:: Check if client executable exists
if not exist "%CLIENT_EXE%" (
    echo Error: Client executable not found at %CLIENT_EXE%
    echo Build may have succeeded but the executable was not created.
    pause
    exit /b 1
)

:: Run the client
echo Step 7: Running the client...
echo.
echo Server IP address (default: 127.0.0.1):
set /p IP=">> "
if "!IP!"=="" set IP=127.0.0.1

echo Port (default: 8080):
set /p PORT=">> "
if "!PORT!"=="" set PORT=8080

echo.
echo Connecting to %IP%:%PORT%...
"%CLIENT_EXE%" %IP% %PORT%

pause
