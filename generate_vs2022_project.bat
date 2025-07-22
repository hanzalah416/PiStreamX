@echo off
echo Generating Visual Studio 2022 project files for PiPlayNow Server...

if not exist "server\build-vs2022" mkdir server\build-vs2022
cd server\build-vs2022

:: Generate Visual Studio solution
cmake .. -G "Visual Studio 17 2022" -A x64

echo.
echo Solution generated in server\build-vs2022
echo Open PiPlayNow.sln in this directory with Visual Studio 2022
echo.

:: Open the solution with Visual Studio if available
if exist "PiPlayNow.sln" (
    echo Opening solution in Visual Studio 2022...
    start "" "PiPlayNow.sln"
) else (
    echo Solution file not found.
)

cd ..\..
pause
