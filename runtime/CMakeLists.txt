add_executable(onyx
    launcher/main.cpp
)

option(ONYX_COPY_GAME "Copy game folder after build" OFF)

target_link_libraries(onyx PRIVATE onyx_framework)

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
    ${ONYX_SHADERC_COMMAND}
    "$<TARGET_FILE_DIR:onyx>/${ONYX_SHADERC_FILENAME}"
    COMMAND ${CMAKE_COMMAND} -E make_directory
    $<TARGET_FILE_DIR:onyx>/shaders/include
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${BGFX_SHADER_INCLUDE_PATH}/bgfx_shader.sh"
    $<TARGET_FILE_DIR:onyx>/shaders/include/bgfx_shader.sh
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
    ${CMAKE_SOURCE_DIR}/shaders/varying.def.sc
    $<TARGET_FILE_DIR:onyx>/shaders/varying.def.sc
)

if(WIN32)
    add_custom_command(TARGET onyx POST_BUILD
        COMMAND ${CMAKE_COMMAND}
        "-DONYX_RUNTIME_DLLS=$<TARGET_RUNTIME_DLLS:onyx>"
        "-DONYX_RUNTIME_DIR=$<TARGET_FILE_DIR:onyx>"
        "-DONYX_SHADERC_RUNTIME_DIR=${ONYX_SHADERC_RUNTIME_DIR}"
        -P "${CMAKE_SOURCE_DIR}/cmake/copy_runtime_dlls.cmake"
        VERBATIM
    )
endif()
