@echo off
echo Building PiPlayNow Server...

if not exist "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build" (
    mkdir "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build"
)

cd "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build"

"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" .. -G "Visual Studio 17 2022" -A x64
if %ERRORLEVEL% neq 0 (
    echo Failed to generate project files.
    pause
    exit /b %ERRORLEVEL%
)

"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" --build . --config Release
if %ERRORLEVEL% neq 0 (
    echo Build failed.
    pause
    exit /b %ERRORLEVEL%
)

echo Build successful!
echo.
echo Press any key to run the server...
pause > nul
"c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\server\build\Release\piplaynow_server.exe"
