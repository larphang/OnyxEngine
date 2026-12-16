file(GLOB_RECURSE ONYX_FRAMEWORK_SRC CONFIGURE_DEPENDS
    src/*.cpp
)

add_library(onyx_framework STATIC ${ONYX_FRAMEWORK_SRC})

target_include_directories(onyx_framework PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

add_dependencies(onyx_framework onyx_shaders)

find_package(SDL3 CONFIG REQUIRED)
find_package(SDL3_image CONFIG REQUIRED)
find_package(SDL3_mixer CONFIG REQUIRED)
find_package(SDL3_ttf CONFIG REQUIRED)
find_package(Lua REQUIRED)

target_link_libraries(onyx_framework PUBLIC
    SDL3::SDL3
    SDL3_image::SDL3_image
    SDL3_mixer::SDL3_mixer
    SDL3_ttf::SDL3_ttf
    ${LUA_LIBRARIES}
    bgfx
    bx
    bimg
)
target_include_directories(onyx_framework PUBLIC ${LUA_INCLUDE_DIR})

if(WIN32)
    target_link_libraries(onyx_framework PRIVATE
        gdi32
        psapi
    )
endif()
