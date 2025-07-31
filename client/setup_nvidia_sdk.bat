@echo off
echo ========================================================
echo      PiPlayNow Client - Setup NVIDIA SDK Links
echo ========================================================
echo.
echo This script will check if the NVIDIA SDK is properly set up
echo and create necessary symbolic links if needed.
echo.

set SDK_SRC=c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\external\nvidia_video_codec_sdk
set SDK_DST=c:\Users\Hanza\OneDrive\Desktop\cs\piPlayNow\client\nvidia_sdk

echo Checking if NVIDIA SDK directory exists...
if not exist "%SDK_SRC%" (
    echo ERROR: NVIDIA SDK directory not found at:
    echo %SDK_SRC%
    echo.
    echo Please make sure the NVIDIA Video Codec SDK is installed.
    echo.
    pause
    exit /b 1
)

echo NVIDIA SDK found at: %SDK_SRC%
echo.

echo Creating local NVIDIA SDK directory if it doesn't exist...
if not exist "%SDK_DST%" (
    mkdir "%SDK_DST%"
    echo Created directory: %SDK_DST%
) else (
    echo Directory already exists: %SDK_DST%
)

echo.
echo Creating Interface directory and copying header files...
if not exist "%SDK_DST%\Interface" (
    mkdir "%SDK_DST%\Interface"
)

echo Copying header files...
copy /Y "%SDK_SRC%\Interface\*.h" "%SDK_DST%\Interface\"
if %errorlevel% neq 0 (
    echo ERROR: Failed to copy header files.
    pause
    exit /b 1
)

echo.
echo Creating Lib directory and copying library files...
if not exist "%SDK_DST%\Lib\x64" (
    mkdir "%SDK_DST%\Lib\x64"
)

echo Copying library files...
if exist "%SDK_SRC%\Lib\x64\*.lib" (
    copy /Y "%SDK_SRC%\Lib\x64\*.lib" "%SDK_DST%\Lib\x64\"
)

if exist "%SDK_SRC%\Lib\x64\*.dll" (
    copy /Y "%SDK_SRC%\Lib\x64\*.dll" "%SDK_DST%\Lib\x64\"
)

echo.
echo NVIDIA SDK setup complete.
echo.
echo Next steps:
echo 1. Run full_rebuild_and_run.bat to rebuild the project with the new SDK setup
echo.

pause
