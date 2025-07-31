@echo off
echo Starting PiPlayNow System...

:: Start the server first
start "PiPlayNow Server" cmd /k "cd /d %~dp0\server\build\Release && piplaynow_server.exe --udp_port 8888"

:: Wait a few seconds for the server to initialize
timeout /t 3

:: Start the client connecting to the server
start "PiPlayNow Client" cmd /k "cd /d %~dp0\client\build\Release && piplaynow_client.exe 127.0.0.1 8888"

echo Both applications have been started.
