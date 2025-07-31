@echo off
echo PiPlayNow - Low Latency Screen Capture and Streaming

if not exist "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build" (
    mkdir "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build"
)

cd "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build"

echo Configuring project with CMake...
"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" .. -G "Visual Studio 17 2022" -A x64
if %ERRORLEVEL% neq 0 (
    echo Failed to generate project files.
    pause
    exit /b %ERRORLEVEL%
)

echo Building PiPlayNow Server...
"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" --build . --config Release
if %ERRORLEVEL% neq 0 (
    echo Build failed.
    pause
    exit /b %ERRORLEVEL%
)

echo Build successful!
echo.
echo ---------------------------------------------
echo Server is starting on UDP port 8888
echo Press Ctrl+C to stop the server
echo ---------------------------------------------
echo.

"c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build\Release\piplaynow_server.exe"
