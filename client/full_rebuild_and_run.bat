@echo off
echo ========================================================
echo      PiPlayNow Client - Full Rebuild and Run
echo ========================================================
echo.
echo This script will completely remove the build directory,
echo recreate it, generate a fresh Visual Studio project,
echo build the client, and run it.
echo.
echo Press any key to continue or Ctrl+C to cancel...
pause > nul

:: Use fixed paths like the server script
set CMAKE_EXE="C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set BUILD_DIR=c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build
set CLIENT_EXE=%BUILD_DIR%\Release\piplaynow_client.exe

echo Step 1: Removing existing build directory...
if exist "%BUILD_DIR%" (
    rmdir /s /q "%BUILD_DIR%"
    if %errorlevel% neq 0 (
        echo Error: Failed to remove build directory.
        echo You may need to close any applications using files in this directory.
        pause
        exit /b 1
    )
)

echo Step 2: Creating fresh build directory...
mkdir "%BUILD_DIR%"
cd "%BUILD_DIR%"

echo Step 3: Generating new Visual Studio project files...
%CMAKE_EXE% .. -G "Visual Studio 17 2022" -A x64
if %errorlevel% neq 0 (
    echo Error: Failed to generate Visual Studio project files.
    
    :: Check if error might be due to missing NVIDIA DLLs
    echo.
    echo Note: If you saw errors about missing NVIDIA DLL files, try running:
    echo       copy_nvidia_dlls.bat
    echo.
    echo Please check TROUBLESHOOTING.md for more solutions.
    pause
    exit /b 1
)

echo Step 4: Building the project...
%CMAKE_EXE% --build . --config Release
if %errorlevel% neq 0 (
    echo Error: Build failed.
    echo Please check TROUBLESHOOTING.md for solutions.
    pause
    exit /b 1
)

echo Build completed successfully.

:: Check if client executable exists
if not exist "%CLIENT_EXE%" (
    echo Error: Client executable not found at %CLIENT_EXE%
    echo Build may have succeeded but the executable was not created.
    echo Please check TROUBLESHOOTING.md for solutions.
    pause
    exit /b 1
)

echo Step 5: Running the client...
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
