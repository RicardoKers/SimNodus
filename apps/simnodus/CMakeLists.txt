# SimNodus desktop application (Qt 6 Widgets, ADR 0081).
find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Network Svg)

set(CMAKE_AUTOMOC ON)

set(SIMNODUS_VERSION_FULL "${PROJECT_VERSION}")
if(SIMNODUS_VERSION_SUFFIX)
    string(APPEND SIMNODUS_VERSION_FULL "-${SIMNODUS_VERSION_SUFFIX}")
endif()
set(SIMNODUS_VERSION_FULL "${SIMNODUS_VERSION_FULL}" PARENT_SCOPE)
configure_file(version.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/generated/simnodus/version.hpp" @ONLY)

# Everything except main() lives in a library so the GUI tests use the same code.
add_library(simnodus_ui STATIC
    analyzer_window.cpp
    analyzer_window.hpp
    app_settings.cpp
    app_settings.hpp
    chart_import_dialog.cpp
    chart_import_dialog.hpp
    chart_painter.cpp
    chart_painter.hpp
    component_panel.cpp
    component_panel.hpp
    control_server.cpp
    control_server.hpp
    diagram_export.cpp
    diagram_export.hpp
    document.cpp
    document.hpp
    fuses_dialog.cpp
    fuses_dialog.hpp
    io_link.cpp
    io_link.hpp
    engine_process.cpp
    engine_process.hpp
    main_window.cpp
    main_window.hpp
    memory_window.cpp
    memory_window.hpp
    register_window.cpp
    register_window.hpp
    messages_panel.cpp
    messages_panel.hpp
    presenter.cpp
    presenter.hpp
    properties_panel.cpp
    properties_panel.hpp
    run_controller.cpp
    run_controller.hpp
    schematic_scene.cpp
    schematic_scene.hpp
    schematic_view.cpp
    schematic_view.hpp
    scope_widget.cpp
    logic_widget.cpp
    logic_widget.hpp
    uart_terminal.cpp
    uart_terminal.hpp
    user_models.cpp
    user_models.hpp
    scope_widget.hpp
    settings_dialog.cpp
    settings_dialog.hpp
    wifi_dialog.cpp
    wifi_dialog.hpp
    symbol_painter.cpp
    symbol_painter.hpp
    theme.cpp
    theme.hpp
    tone_output.cpp
    tone_output.hpp)
target_include_directories(simnodus_ui PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(simnodus_ui PUBLIC Qt6::Widgets Qt6::Network Qt6::Svg simnodus::automation simnodus::session simnodus::devices simnodus::engine_link simnodus::editing simnodus::io
    simnodus::netlist simnodus::mcu PRIVATE simnodus::warnings)
if(WIN32)
    target_link_libraries(simnodus_ui PRIVATE winmm) # buzzer sound (SN-228)
endif()
# Last-resort examples location for running from a build tree.
target_compile_definitions(simnodus_ui PRIVATE SIMNODUS_SOURCE_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")

# Application icon: Qt resource for the windows, Windows resource for the .exe.
set(SIMNODUS_ICON_FILE "${PROJECT_SOURCE_DIR}/resources/icons/simnodus.ico")
set(_simnodus_icon_sources "${PROJECT_SOURCE_DIR}/resources/icons/icons.qrc")
if(WIN32)
    configure_file(simnodus.rc.in "${CMAKE_CURRENT_BINARY_DIR}/generated/simnodus.rc" @ONLY)
    list(APPEND _simnodus_icon_sources "${CMAKE_CURRENT_BINARY_DIR}/generated/simnodus.rc")
endif()
add_executable(simnodus main.cpp ${_simnodus_icon_sources})
set_target_properties(simnodus PROPERTIES WIN32_EXECUTABLE ON AUTORCC ON)
target_link_libraries(simnodus PRIVATE simnodus_ui simnodus::warnings)
target_compile_definitions(simnodus PRIVATE SIMNODUS_SOURCE_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
# The engine process (SN-151) sits next to the application.
add_dependencies(simnodus simnodus-engine)

# Translations (UI-16): resources/translations/*.ts become .qm files in
# translations/ next to the executable. Without Qt's LinguistTools the
# application runs in English.
find_package(Qt6 6.4 QUIET COMPONENTS LinguistTools)
if(Qt6LinguistTools_FOUND)
    file(GLOB _simnodus_ts_files "${PROJECT_SOURCE_DIR}/resources/translations/*.ts")
    set_source_files_properties(${_simnodus_ts_files} PROPERTIES OUTPUT_LOCATION "${CMAKE_CURRENT_BINARY_DIR}/translations")
    qt_add_lrelease(simnodus TS_FILES ${_simnodus_ts_files} QM_FILES_OUTPUT_VARIABLE SIMNODUS_QM_FILES)
    add_custom_command(TARGET simnodus POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:simnodus>/translations"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${SIMNODUS_QM_FILES} "$<TARGET_FILE_DIR:simnodus>/translations"
        VERBATIM)
    set(SIMNODUS_TRANSLATIONS_DIR "${CMAKE_CURRENT_BINARY_DIR}/translations" PARENT_SCOPE)
else()
    message(STATUS "Qt LinguistTools not found: the application is built without translations")
endif()

# Layout of an installed (or packaged) application:
#   Windows: simnodus.exe, Qt runtime (windeployqt), ngspice/ with the engine
#   Linux:   bin/simnodus, share/simnodus/ngspice; system libngspice
if(WIN32)
    install(TARGETS simnodus simnodus-engine simnodus-cli RUNTIME DESTINATION .)
    if(SIMNODUS_QM_FILES)
        install(FILES ${SIMNODUS_QM_FILES} DESTINATION translations)
    endif()
    install(FILES "${PROJECT_SOURCE_DIR}/resources/ngspice/spinit" DESTINATION ngspice)
    set(SIMNODUS_NGSPICE_RUNTIME_DIR "${PROJECT_SOURCE_DIR}/build/deps/ngspice-runtime" CACHE PATH
        "Staged ngspice runtime to bundle (tools/fetch_backends.py)")
    if(EXISTS "${SIMNODUS_NGSPICE_RUNTIME_DIR}/ngspice.dll")
        install(FILES
            "${SIMNODUS_NGSPICE_RUNTIME_DIR}/ngspice.dll"
            "${SIMNODUS_NGSPICE_RUNTIME_DIR}/libomp140.x86_64.dll"
            "${SIMNODUS_NGSPICE_RUNTIME_DIR}/sndfile.dll"
            "${SIMNODUS_NGSPICE_RUNTIME_DIR}/samplerate.dll"
            "${SIMNODUS_NGSPICE_RUNTIME_DIR}/spice2poly.cm"
            "${SIMNODUS_NGSPICE_RUNTIME_DIR}/COPYING"
            DESTINATION ngspice)
        # Same layout next to the build-tree executable, for running during development.
        add_custom_command(TARGET simnodus POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${SIMNODUS_NGSPICE_RUNTIME_DIR}" "$<TARGET_FILE_DIR:simnodus>/ngspice"
            COMMAND "${CMAKE_COMMAND}" -E copy "${PROJECT_SOURCE_DIR}/resources/ngspice/spinit" "$<TARGET_FILE_DIR:simnodus>/ngspice/spinit"
            VERBATIM)
    else()
        message(STATUS "ngspice runtime not staged; the install tree will not contain the engine")
    endif()
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/resources/package/README.txt"
        "${PROJECT_SOURCE_DIR}/resources/package/THIRD-PARTY-NOTICES.txt" DESTINATION .)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/resources/package/licenses/" DESTINATION licenses)
    install(FILES "${PROJECT_SOURCE_DIR}/docs/user/QUICK_START.md" DESTINATION . RENAME QUICK-START.md)
    install(FILES "${PROJECT_SOURCE_DIR}/docs/user/USER_GUIDE.md" DESTINATION . RENAME USER-GUIDE.md)
    install(FILES "${PROJECT_SOURCE_DIR}/docs/user/MICROCONTROLLER.md" DESTINATION .)
    install(FILES "${PROJECT_SOURCE_DIR}/docs/user/AUTOMATION.md" DESTINATION .)
    # The guides in Brazilian Portuguese keep their names, so their links between each other work.
    install(FILES "${PROJECT_SOURCE_DIR}/docs/user/pt-BR/QUICK_START.md" "${PROJECT_SOURCE_DIR}/docs/user/pt-BR/USER_GUIDE.md"
        "${PROJECT_SOURCE_DIR}/docs/user/pt-BR/MICROCONTROLLER.md" DESTINATION pt-BR)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/nlohmann/LICENSE.MIT" DESTINATION licenses RENAME nlohmann-json-MIT.txt)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/lwip/COPYING" DESTINATION licenses RENAME lwip-BSD-3-Clause.txt)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/eigen/COPYING.MPL2" DESTINATION licenses RENAME Eigen-MPL-2.0.txt)
    # The ESP32-C3's ROM, rebuilt from Espressif's ROM ELF at run time (ADR 0106).
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/esp-rom-elfs/esp32c3_rev3_rom.elf" DESTINATION roms)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/esp-rom-elfs/LICENSE" DESTINATION licenses RENAME esp-rom-elfs-Apache-2.0.txt)
    # The Arduino UNO's bootloader (SN-261): Optiboot, GPL-2.0-or-later, with its source.
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/optiboot/optiboot_atmega328.hex" DESTINATION roms)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/third_party/optiboot/" DESTINATION licenses/optiboot)
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/resources/library/" DESTINATION library)
    # Example projects with their firmware (ELF, C source and linker script) and memory contents.
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/examples/" DESTINATION examples
        FILES_MATCHING PATTERN "*.snx" PATTERN "*.elf" PATTERN "*.c" PATTERN "*.ld" PATTERN "*.md" PATTERN "*.hex" PATTERN "*.bin" PATTERN "*.lib" PATTERN "*.csv")
    # MSVC C++ runtime next to the executable (app-local deployment).
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
    set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
    include(InstallRequiredSystemLibraries)
else()
    install(TARGETS simnodus simnodus-engine simnodus-cli RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    if(SIMNODUS_QM_FILES)
        install(FILES ${SIMNODUS_QM_FILES} DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/translations")
    endif()
    install(FILES "${PROJECT_SOURCE_DIR}/resources/ngspice/spinit"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/ngspice")
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/resources/library/" DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/library")
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/esp-rom-elfs/esp32c3_rev3_rom.elf"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/roms")
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/esp-rom-elfs/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/licenses" RENAME esp-rom-elfs-Apache-2.0.txt)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/lwip/COPYING"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/licenses" RENAME lwip-BSD-3-Clause.txt)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/eigen/COPYING.MPL2"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/licenses" RENAME Eigen-MPL-2.0.txt)
    install(FILES "${PROJECT_SOURCE_DIR}/third_party/optiboot/optiboot_atmega328.hex"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/roms")
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/third_party/optiboot/"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/licenses/optiboot")
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/examples/" DESTINATION "${CMAKE_INSTALL_DATADIR}/simnodus/examples"
        FILES_MATCHING PATTERN "*.snx" PATTERN "*.elf" PATTERN "*.c" PATTERN "*.ld" PATTERN "*.hex" PATTERN "*.bin" PATTERN "*.lib" PATTERN "*.csv")
    install(FILES "${PROJECT_SOURCE_DIR}/resources/package/simnodus.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    foreach(_size 16 24 32 48 64 128 256 512)
        install(FILES "${PROJECT_SOURCE_DIR}/resources/icons/simnodus_${_size}.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_size}x${_size}/apps" RENAME simnodus.png)
    endforeach()
endif()

if(BUILD_TESTING)
    add_subdirectory("${PROJECT_SOURCE_DIR}/tests/gui" "${CMAKE_BINARY_DIR}/tests/gui")
endif()
