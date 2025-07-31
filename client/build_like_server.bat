@echo off
echo PiPlayNow Client - Low Latency Game Streaming

if not exist "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build" (
    mkdir "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
)

cd "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"

:: First, rename the current CMakeLists.txt to backup
cd ..
if exist "CMakeLists.txt" (
    if exist "CMakeLists.txt.bak" (
        del "CMakeLists.txt.bak"
    )
    ren "CMakeLists.txt" "CMakeLists.txt.bak"
)

:: Copy the new CMakeLists.txt into place
if exist "CMakeLists.txt.new" (
    copy "CMakeLists.txt.new" "CMakeLists.txt"
)

cd "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"

echo Configuring project with CMake...
"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" .. -G "Visual Studio 17 2022" -A x64
if %ERRORLEVEL% neq 0 (
    echo Failed to generate project files.
    pause
    exit /b %ERRORLEVEL%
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
echo Server IP address (default: 127.0.0.1):
set /p IP=
if "%IP%"=="" set IP=127.0.0.1

echo Port (default: 8080):
set /p PORT=
if "%PORT%"=="" set PORT=8080
echo ---------------------------------------------
echo.

"c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build\Release\piplaynow_client.exe" %IP% %PORT%

pause
