set(root "${CMAKE_CURRENT_LIST_DIR}/../../..")
idf_component_register(SRCS "serial.cpp" "touch.cpp" "${root}/ui/editor.cpp" "${root}/ui/layout.cpp" "${root}/ui/keyboard.cpp" "${root}/ui/input.cpp" "${root}/ui/worksheet.cpp" "${root}/core/giac_session.cpp"
                       INCLUDE_DIRS "${root}/core" "${root}/ui"
                       PRIV_REQUIRES esp_driver_usb_serial_jtag esp_psram esp_lcd esp_timer vfs M5GFX-0.3.1
                       LDFRAGMENTS "giac.lf")
set(archive "${root}/build/core-p4/libgiac.a")
if(NOT CMAKE_SCRIPT_MODE_FILE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE OPENPICALC_UI_STORAGE)
    set_source_files_properties("${root}/core/giac_session.cpp" PROPERTIES
        COMPILE_OPTIONS "-isystem;${root}/build/p4-probe/src;-fno-strict-aliasing")
    add_prebuilt_library(openpicalc_giac "${archive}")
    idf_build_set_property(__LDGEN_LIBRARIES "${archive}" APPEND)
    idf_build_set_property(__LDGEN_DEPENDS "${archive}" APPEND)
    target_link_libraries(${COMPONENT_LIB} PRIVATE "-Wl,--whole-archive" openpicalc_giac "-Wl,--no-whole-archive")
endif()
