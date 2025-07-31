@echo off
echo Building PiPlayNow Windows Client...

:: Create build directory if it doesn't exist
if not exist build mkdir build
cd build

:: Configure with CMake
cmake .. -G "Visual Studio 17 2022" -A x64

:: Build with MSBuild
"C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" PiPlayNow.sln /p:Configuration=Release

:: Copy executable to project root
if exist Release\piplaynow_client.exe (
    copy Release\piplaynow_client.exe ..
    echo Build successful! Client executable created.
) else (
    echo Build failed. See error messages above.
)

cd ..
