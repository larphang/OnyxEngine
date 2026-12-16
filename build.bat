@echo off
cd /d "%~dp0"
if errorlevel 1 exit /b 1
cmake --build build --target shaderc --parallel 1
if errorlevel 1 exit /b 1
cmake --build build --parallel
exit /b %errorlevel%
