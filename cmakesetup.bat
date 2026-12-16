@echo off
cd /d "%~dp0"
if errorlevel 1 exit /b 1
if not defined VCPKG_ROOT (
    echo VCPKG_ROOT must point to the vcpkg installation directory.
    exit /b 1
)

cmake -U "SDL3_*" -U "SDL3_DIR" -U "LUA_*" -U "Lua_DIR" -S . -B build -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_INSTALLED_DIR="%CD%\build\vcpkg_installed" -DVCPKG_MANIFEST_DIR="%CD%" -DVCPKG_MANIFEST_MODE=ON
if errorlevel 1 exit /b 1
