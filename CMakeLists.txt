cmake_minimum_required(VERSION 3.20)

if(DEFINED ENV{VCPKG_ROOT})
    set(CMAKE_TOOLCHAIN_FILE
        "$ENV{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake"
        CACHE STRING "")
endif()

project(onyx LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/FS)
endif()

set(BGFX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS ON CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_BIN2C OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_SHADER ON CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_GEOMETRY OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS_TEXTURE OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BGFX_CUSTOM_TARGETS OFF CACHE BOOL "" FORCE)
add_subdirectory(external/bgfx.cmake ${CMAKE_BINARY_DIR}/bgfx)

set(SOMI_SHADER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/onyx-shaders")
function(onyx_compile_builtin_shaders platform profile suffix)
    foreach(SHADER_NAME vs_2d fs_2d vs_texture fs_texture)
        if(SHADER_NAME MATCHES "^vs_")
            set(SHADER_TYPE vertex)
        else()
            set(SHADER_TYPE fragment)
        endif()
        set(SHADER_OUTPUT
            "${SOMI_SHADER_OUTPUT_DIR}/${SHADER_NAME}_${suffix}.bin")
        add_custom_command(
            OUTPUT "${SHADER_OUTPUT}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${SOMI_SHADER_OUTPUT_DIR}"
            COMMAND $<TARGET_FILE:shaderc>
                -f "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SHADER_NAME}.sc"
                -o "${SHADER_OUTPUT}"
                --type ${SHADER_TYPE}
                --platform ${platform}
                -p ${profile}
                --varyingdef "${CMAKE_CURRENT_SOURCE_DIR}/shaders/varying.def.sc"
                -i "${CMAKE_CURRENT_SOURCE_DIR}/external/bgfx.cmake/bgfx/src"
            DEPENDS shaderc "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SHADER_NAME}.sc"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/varying.def.sc"
            VERBATIM
        )
        set_property(GLOBAL APPEND PROPERTY ONYX_SHADER_BINARIES "${SHADER_OUTPUT}")
    endforeach()
endfunction()

if(WIN32)
    onyx_compile_builtin_shaders(windows s_6_0 dxil)
    onyx_compile_builtin_shaders(windows s_5_0 dxbc)
    onyx_compile_builtin_shaders(windows spirv spirv)
    onyx_compile_builtin_shaders(windows 140 glsl)
elseif(APPLE)
    onyx_compile_builtin_shaders(osx metal metal)
    onyx_compile_builtin_shaders(osx spirv spirv)
    onyx_compile_builtin_shaders(osx 140 glsl)
else()
    onyx_compile_builtin_shaders(linux spirv spirv)
    onyx_compile_builtin_shaders(linux 140 glsl)
endif()

get_property(SOMI_SHADER_BINARIES GLOBAL PROPERTY ONYX_SHADER_BINARIES)
add_custom_target(onyx_shaders DEPENDS ${SOMI_SHADER_BINARIES})

add_subdirectory(engine)
add_subdirectory(runtime)
