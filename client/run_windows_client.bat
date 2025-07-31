@echo off
echo Running PiPlayNow Windows Client...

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
