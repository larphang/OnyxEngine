add_executable(onyx
    launcher/main.cpp
)

option(ONYX_COPY_GAME "Copy game folder after build" OFF)

target_link_libraries(onyx PRIVATE onyx_framework)
add_dependencies(onyx shaderc)

if(ONYX_COPY_GAME)
    add_custom_command(TARGET onyx POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_SOURCE_DIR}/game
        $<TARGET_FILE_DIR:onyx>/game
    )
endif()

add_custom_command(TARGET onyx POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${SOMI_SHADER_OUTPUT_DIR}
    $<TARGET_FILE_DIR:onyx>/shaders
)

add_custom_command(TARGET onyx POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    $<TARGET_FILE:shaderc>
    $<TARGET_FILE_DIR:onyx>/$<TARGET_FILE_NAME:shaderc>
    COMMAND ${CMAKE_COMMAND} -E make_directory
    $<TARGET_FILE_DIR:onyx>/shaders/include
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_SOURCE_DIR}/external/bgfx.cmake/bgfx/src/bgfx_shader.sh
    $<TARGET_FILE_DIR:onyx>/shaders/include/bgfx_shader.sh
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_SOURCE_DIR}/shaders/varying.def.sc
    $<TARGET_FILE_DIR:onyx>/shaders/varying.def.sc
)

if(WIN32)
    add_custom_command(TARGET onyx POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/external/bgfx.cmake/bgfx/tools/bin/windows/dxcompiler.dll
        $<TARGET_FILE_DIR:onyx>/dxcompiler.dll
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_SOURCE_DIR}/external/bgfx.cmake/bgfx/tools/bin/windows/dxil.dll
        $<TARGET_FILE_DIR:onyx>/dxil.dll
    )
endif()
