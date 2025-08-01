@echo off
echo Starting piStreamX System...

:: Start the server first
start "piStreamX Server" cmd /k "cd /d %~dp0\server\build\Release && piStreamX_server.exe --udp_port 8888"

:: Wait a few seconds for the server to initialize
timeout /t 3

:: Start the client connecting to the server
start "piStreamX Client" cmd /k "cd /d %~dp0\client\build\Release && piStreamX_client.exe"

echo Both applications have been started.
