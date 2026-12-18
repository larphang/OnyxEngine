@echo off
cd /d "%~dp0"
if errorlevel 1 exit /b 1

if defined VCPKG_ROOT (
    cmake -U "CMAKE_TOOLCHAIN_FILE" -U "VCPKG_*" -S . -B build "-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" -DVCPKG_MANIFEST_MODE=ON "-DLUAJIT=%LUAJIT%" "-DONYX_DEPENDENCY_ROOT=%ONYX_DEPENDENCY_ROOT%" "-DONYX_BGFX_ROOT=%ONYX_BGFX_ROOT%"
) else (
    cmake -U "CMAKE_TOOLCHAIN_FILE" -U "VCPKG_*" -S . -B build "-DLUAJIT=%LUAJIT%" "-DONYX_DEPENDENCY_ROOT=%ONYX_DEPENDENCY_ROOT%" "-DONYX_BGFX_ROOT=%ONYX_BGFX_ROOT%"
)
if errorlevel 1 exit /b 1
