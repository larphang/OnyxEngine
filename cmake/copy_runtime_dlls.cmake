if(ONYX_RUNTIME_DLLS)
    foreach(runtime_dll IN LISTS ONYX_RUNTIME_DLLS)
        get_filename_component(runtime_dll_name "${runtime_dll}" NAME)
        file(COPY_FILE
            "${runtime_dll}"
            "${ONYX_RUNTIME_DIR}/${runtime_dll_name}"
            ONLY_IF_DIFFERENT
        )
    endforeach()
endif()

if(ONYX_SHADERC_RUNTIME_DIR)
    foreach(runtime_name dxcompiler.dll dxil.dll)
        set(runtime_file "${ONYX_SHADERC_RUNTIME_DIR}/${runtime_name}")
        if(EXISTS "${runtime_file}")
            file(COPY_FILE
                "${runtime_file}"
                "${ONYX_RUNTIME_DIR}/${runtime_name}"
                ONLY_IF_DIFFERENT
            )
        endif()
    endforeach()
endif()
