cmake_minimum_required(VERSION 3.21)

project(onyx LANGUAGES C CXX)

option(LUAJIT "Build with LuaJIT instead of Lua 5.5" OFF)

set(ONYX_DEPENDENCY_ROOT "" CACHE PATH
    "Optional install prefix containing Onyx's third-party dependencies")
if(ONYX_DEPENDENCY_ROOT)
    list(PREPEND CMAKE_PREFIX_PATH "${ONYX_DEPENDENCY_ROOT}")
endif()

set(ONYX_BGFX_ROOT "" CACHE PATH
    "Optional install prefix containing a prebuilt bgfx.cmake package")
if(ONYX_BGFX_ROOT)
    list(PREPEND CMAKE_PREFIX_PATH "${ONYX_BGFX_ROOT}")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_options(/FS)
endif()

find_package(bgfx CONFIG REQUIRED)
if(NOT TARGET bgfx::bgfx)
    message(FATAL_ERROR "The bgfx package must provide the bgfx::bgfx target.")
endif()

if(TARGET bgfx::shaderc)
    set(ONYX_SHADERC_COMMAND "$<TARGET_FILE:bgfx::shaderc>")
    set(ONYX_SHADERC_FILENAME "$<TARGET_FILE_NAME:bgfx::shaderc>")
    set(ONYX_SHADERC_DEPENDENCY bgfx::shaderc)
    set(ONYX_SHADERC_RUNTIME_DIR "$<TARGET_FILE_DIR:bgfx::shaderc>")
else()
    find_program(ONYX_SHADERC_EXECUTABLE NAMES shaderc bgfx-shaderc REQUIRED)
    set(ONYX_SHADERC_COMMAND "${ONYX_SHADERC_EXECUTABLE}")
    get_filename_component(ONYX_SHADERC_FILENAME
        "${ONYX_SHADERC_EXECUTABLE}" NAME)
    set(ONYX_SHADERC_DEPENDENCY "${ONYX_SHADERC_EXECUTABLE}")
    get_filename_component(ONYX_SHADERC_RUNTIME_DIR
        "${ONYX_SHADERC_EXECUTABLE}" DIRECTORY)
endif()

if(BGFX_SHADER_INCLUDE_PATH AND
   NOT EXISTS "${BGFX_SHADER_INCLUDE_PATH}/bgfx_shader.sh")
    unset(BGFX_SHADER_INCLUDE_PATH)
    unset(BGFX_SHADER_INCLUDE_PATH CACHE)
endif()
if(NOT BGFX_SHADER_INCLUDE_PATH)
    find_path(BGFX_SHADER_INCLUDE_PATH bgfx_shader.sh
        HINTS ${CMAKE_PREFIX_PATH}
        PATH_SUFFIXES include/bgfx bgfx
    )
endif()
if(NOT BGFX_SHADER_INCLUDE_PATH OR
   NOT EXISTS "${BGFX_SHADER_INCLUDE_PATH}/bgfx_shader.sh")
    message(FATAL_ERROR
        "Could not find bgfx_shader.sh. Install the bgfx development headers.")
endif()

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
            COMMAND ${ONYX_SHADERC_COMMAND}
                -f "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SHADER_NAME}.sc"
                -o "${SHADER_OUTPUT}"
                --type ${SHADER_TYPE}
                --platform ${platform}
                -p ${profile}
                --varyingdef "${CMAKE_CURRENT_SOURCE_DIR}/shaders/varying.def.sc"
                -i "${BGFX_SHADER_INCLUDE_PATH}"
            DEPENDS ${ONYX_SHADERC_DEPENDENCY}
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${SHADER_NAME}.sc"
                "${CMAKE_CURRENT_SOURCE_DIR}/shaders/varying.def.sc"
            VERBATIM
        )
        set_property(GLOBAL APPEND PROPERTY ONYX_SHADER_BINARIES "${SHADER_OUTPUT}")
    endforeach()
endfunction()

if(WIN32)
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
