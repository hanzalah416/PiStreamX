@echo off
echo Generating PiPlayNow Client Visual Studio 2022 Project...

rem Create build directory if it doesn't exist
if not exist "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build" (
    mkdir "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"
)

rem Change to the build directory
cd "c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build"

rem Remove existing CMake cache
if exist CMakeCache.txt (
    del /f /q CMakeCache.txt
)

rem Remove other CMake generated files
if exist cmake_install.cmake (
    del /f /q cmake_install.cmake
)

if exist CMakeFiles (
    rmdir /s /q CMakeFiles
)

rem Generate new project files with CMake
"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" .. -G "Visual Studio 17 2022" -A x64

if %ERRORLEVEL% neq 0 (
    echo Failed to generate project files.
    
    rem Check if the error was due to missing NVIDIA DLL files
    echo.
    echo Checking if error was due to missing NVIDIA DLL files...
    echo.
    
    if exist "CMakeFiles\CMakeError.log" (
        findstr /C:"nvcuvid.dll" "CMakeFiles\CMakeError.log" >nul
        if %ERRORLEVEL% equ 0 (
            echo NVIDIA DLL files missing error detected.
            echo.
            echo The build failed because the required NVIDIA DLL files are missing.
            echo Please run copy_nvidia_dlls.bat to attempt to copy these files from your system.
            echo.
            echo You can also manually copy the required DLL files as explained in TROUBLESHOOTING.md
            echo.
        )
    )
    
    echo See error messages above and check TROUBLESHOOTING.md for detailed solutions.
    pause
    exit /b %ERRORLEVEL%
)

echo.
echo Visual Studio 2022 project has been successfully generated.
echo You can now:
echo  1. Open the solution in Visual Studio: client\build\PiPlayNow.sln
echo  2. Build the project with build_windows_client.bat
echo  3. Or use the VS Code external tool to build the project
echo.

pause
