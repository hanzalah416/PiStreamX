@echo off
setlocal enabledelayedexpansion

set CMAKE_EXE="C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set BUILD_DIR=%~dp0build
set CLIENT_EXE=%BUILD_DIR%\Release\piplaynow_client.exe

echo Building PiPlayNow client...

:: Check if build directory exists, if not create it
if not exist "%BUILD_DIR%" (
    echo Creating build directory...
    mkdir "%BUILD_DIR%"
    
    :: Generate VS project files
    echo Generating Visual Studio project files...
    cd "%BUILD_DIR%"
    %CMAKE_EXE% .. -G "Visual Studio 17 2022" -A x64
    
    if !errorlevel! neq 0 (
        echo Error generating Visual Studio project files.
        echo Please see TROUBLESHOOTING.md for solutions.
        pause
        exit /b 1
    )
) else (
    :: Check if CMakeCache.txt exists
    if not exist "%BUILD_DIR%\CMakeCache.txt" (
        echo CMake cache not found. Regenerating project files...
        cd "%BUILD_DIR%"
        %CMAKE_EXE% .. -G "Visual Studio 17 2022" -A x64
        
        if !errorlevel! neq 0 (
            echo Error regenerating Visual Studio project files.
            
            :: Check if the error was due to missing NVIDIA DLL files
            echo.
            echo Checking if error was due to missing NVIDIA DLL files...
            echo.
            
            if exist "%BUILD_DIR%\CMakeFiles\CMakeError.log" (
                findstr /C:"nvcuvid.dll" "%BUILD_DIR%\CMakeFiles\CMakeError.log" >nul
                if !errorlevel! equ 0 (
                    echo NVIDIA DLL files missing error detected.
                    echo.
                    echo The build failed because the required NVIDIA DLL files are missing.
                    echo Please run copy_nvidia_dlls.bat to attempt to copy these files from your system.
                    echo.
                    echo You can also manually copy the required DLL files as explained in TROUBLESHOOTING.md
                    echo.
                )
            )
            
            echo Please see TROUBLESHOOTING.md for detailed solutions.
            pause
            exit /b 1
        )
    )
)

:: Build the project
echo Building project...
%CMAKE_EXE% --build "%BUILD_DIR%" --config Release

if %errorlevel% neq 0 (
    echo Build failed. Please see TROUBLESHOOTING.md for solutions.
    pause
    exit /b 1
)

echo Build completed successfully.

:: Check if client executable exists
if not exist "%CLIENT_EXE%" (
    echo Error: Client executable not found at %CLIENT_EXE%
    echo Build may have succeeded but the executable was not created.
    echo Please see TROUBLESHOOTING.md for solutions.
    pause
    exit /b 1
)

:: Run the client
echo Running PiPlayNow client...
echo Server IP address (default: 127.0.0.1):
set /p IP=">> "
if "!IP!"=="" set IP=127.0.0.1

echo Port (default: 8080):
set /p PORT=">> "
if "!PORT!"=="" set PORT=8080

echo Connecting to %IP%:%PORT%...
"%CLIENT_EXE%" %IP% %PORT%

pause
