@echo off
echo ========================================================
echo        PiPlayNow Client - Clean Build Directory
echo ========================================================
echo.
echo This script will completely remove the build directory and 
echo all generated files. This is useful for resolving cache
echo issues and starting with a clean build environment.
echo.
echo Press any key to continue or Ctrl+C to cancel...
pause > nul

set BUILD_DIR=c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\build

if exist "%BUILD_DIR%" (
    echo Removing build directory: %BUILD_DIR%
    rmdir /s /q "%BUILD_DIR%"
    
    if %errorlevel% neq 0 (
        echo Error: Failed to remove build directory.
        echo You may need to close any applications using files in this directory.
        pause
        exit /b 1
    )
    
    echo Build directory successfully removed.
) else (
    echo Build directory does not exist. Nothing to clean.
)

echo.
echo Creating new build directory...
mkdir "%BUILD_DIR%"

echo.
echo Clean completed successfully.
echo.
echo Next steps:
echo 1. Run generate_vs2022_project.bat to generate a new project
echo 2. Run build_windows_client.bat to build the project
echo.
pause
