@echo off
echo PiPlayNow - Low Latency Screen Capture and Streaming - Windows Client

if not exist "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build" (
    mkdir "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
)

cd "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"

rem Check if CMakeCache.txt exists, if not or if there was a previous error, regenerate the project
if not exist CMakeCache.txt (
    echo No CMake cache found. Generating project files...
    "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" .. -G "Visual Studio 17 2022" -A x64
    if %ERRORLEVEL% neq 0 (
        echo Failed to generate project files.
        pause
        exit /b %ERRORLEVEL%
    )
) else (
    echo Using existing CMake configuration.
)

echo Building PiPlayNow Client...
"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" --build . --config Release
if %ERRORLEVEL% neq 0 (
    echo Build failed.
    pause
    exit /b %ERRORLEVEL%
)

echo Build successful!
echo.
echo ---------------------------------------------
echo Client is starting - connecting to server
echo Press ESC to exit the client
echo ---------------------------------------------
echo.

:: Default server address and port
set SERVER_ADDRESS=127.0.0.1
set SERVER_PORT=8080

:: Check if custom server address was provided
if not "%1"=="" (
    set SERVER_ADDRESS=%1
)

:: Check if custom port was provided
if not "%2"=="" (
    set SERVER_PORT=%2
)

echo Connecting to server at %SERVER_ADDRESS%:%SERVER_PORT%

:: Run the client
"c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build\Release\piplaynow_client.exe" %SERVER_ADDRESS% %SERVER_PORT%
