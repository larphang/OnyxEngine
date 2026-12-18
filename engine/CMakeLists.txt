file(GLOB_RECURSE ONYX_FRAMEWORK_SRC CONFIGURE_DEPENDS
    src/*.cpp
)

add_library(onyx_framework STATIC ${ONYX_FRAMEWORK_SRC})

target_include_directories(onyx_framework PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(MSVC)
    target_compile_options(onyx_framework PUBLIC /Zc:__cplusplus /Zc:preprocessor)
endif()

add_dependencies(onyx_framework onyx_shaders)

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)

if(LUAJIT)
    find_path(LUAJIT_INCLUDE_DIR lua.h
        HINTS ${CMAKE_PREFIX_PATH}
        PATH_SUFFIXES
            include/luajit
            include/luajit-2.1
            include/luajit-2.0
            luajit
            luajit-2.1
            luajit-2.0
    )
    find_library(LUAJIT_LIBRARY
        NAMES lua51 luajit luajit-5.1 lua5.1
        HINTS ${CMAKE_PREFIX_PATH}
        PATH_SUFFIXES lib lib64
    )
    if(NOT LUAJIT_INCLUDE_DIR OR NOT LUAJIT_LIBRARY)
        message(FATAL_ERROR
            "LUAJIT=ON requires the LuaJIT development headers and library.")
    endif()
    set(LUA_INCLUDE_DIR "${LUAJIT_INCLUDE_DIR}")
    set(LUA_LIBRARIES "${LUAJIT_LIBRARY}")
else()
    find_package(Lua 5.5.0 EXACT REQUIRED)
endif()

target_link_libraries(onyx_framework PUBLIC
    SDL3::SDL3
    SDL3_image::SDL3_image
    SDL3_ttf::SDL3_ttf
    ${LUA_LIBRARIES}
    bgfx::bgfx
)
target_include_directories(onyx_framework PUBLIC ${LUA_INCLUDE_DIR})
target_include_directories(onyx_framework PRIVATE
    ${CMAKE_SOURCE_DIR}/external/miniaudio
)

if(WIN32)
    target_link_libraries(onyx_framework PRIVATE
        avrt
        dsound
        gdi32
        ole32
        psapi
        winmm
    )
elseif(APPLE)
    target_link_libraries(onyx_framework PRIVATE
        "-framework AudioToolbox"
        "-framework CoreAudio"
        "-framework CoreFoundation"
    )
elseif(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(onyx_framework PRIVATE
        Threads::Threads
        ${CMAKE_DL_LIBS}
        m
    )
endif()
