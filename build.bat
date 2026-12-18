@echo off
cd /d "%~dp0"
if errorlevel 1 exit /b 1

set "LUAJIT_OPTION=%LUAJIT%"
if /I "%~1"=="LUAJIT" goto parse_luajit
if /I "%~1"=="LUAJIT=TRUE" goto use_luajit
if /I "%~1"=="LUAJIT=ON" goto use_luajit
if /I "%~1"=="LUAJIT=FALSE" goto use_lua
if /I "%~1"=="LUAJIT=OFF" goto use_lua
if not "%~1"=="" goto invalid_option
goto configure

:parse_luajit
if /I "%~2"=="TRUE" goto use_luajit
if /I "%~2"=="ON" goto use_luajit
if /I "%~2"=="FALSE" goto use_lua
if /I "%~2"=="OFF" goto use_lua
goto invalid_option

:use_luajit
set "LUAJIT_OPTION=ON"
goto configure

:use_lua
set "LUAJIT_OPTION=OFF"
goto configure

:invalid_option
echo Usage: build.bat [LUAJIT=TRUE^|FALSE^|ON^|OFF]
exit /b 2

:configure

if defined LUAJIT_OPTION (
    cmake -S . -B build -DLUAJIT="%LUAJIT_OPTION%"
    if errorlevel 1 exit /b 1
)

cmake --build build --parallel
exit /b %errorlevel%
