add_executable(sim_tests sim_tests.cpp)
target_include_directories(sim_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sim_tests PRIVATE simnodus::sim simnodus::warnings)
add_test(NAME sim-unit COMMAND sim_tests)

add_executable(engine_tests engine_tests.cpp library_engine_tests.cpp session_engine_tests.cpp session_mcu_tests.cpp
    remote_session_tests.cpp device_tests.cpp automation_engine_tests.cpp session_events_tests.cpp logic_events_tests.cpp
    transistor_events_tests.cpp)
target_include_directories(engine_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(engine_tests PRIVATE simnodus::session simnodus::analog simnodus::engine_link simnodus::emu simnodus::netlist simnodus::editing simnodus::io simnodus::automation simnodus::warnings)
target_compile_definitions(engine_tests PRIVATE SIMNODUS_TEST_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/resources/library"
    SIMNODUS_TEST_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples"
    SIMNODUS_SOURCE_ROM_DIR="${PROJECT_SOURCE_DIR}/third_party/esp-rom-elfs")
if(SIMNODUS_NGSPICE_LIBRARY)
    add_test(NAME engine-ngspice
        COMMAND engine_tests "${SIMNODUS_NGSPICE_LIBRARY}" "${PROJECT_SOURCE_DIR}/resources/ngspice")
    set_tests_properties(engine-ngspice PROPERTIES TIMEOUT 900)
else()
    message(STATUS "engine-ngspice test skipped: SIMNODUS_NGSPICE_LIBRARY is not set")
endif()

add_executable(model_tests model_tests.cpp library_tests.cpp io_tests.cpp operations_tests.cpp netlist_tests.cpp block_tests.cpp
    examples_tests.cpp automation_tests.cpp
    test_main.cpp)
target_include_directories(model_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(model_tests PRIVATE simnodus::model simnodus::library simnodus::io simnodus::editing
    simnodus::netlist simnodus::automation simnodus::warnings)
target_compile_definitions(model_tests PRIVATE SIMNODUS_TEST_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/resources/library"
    SIMNODUS_TEST_EXAMPLES_DIR="${PROJECT_SOURCE_DIR}/examples")
add_test(NAME model-unit COMMAND model_tests)

add_executable(emu_tests emu_tests.cpp)
target_include_directories(emu_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(emu_tests PRIVATE simnodus::emu simnodus::warnings)
add_test(NAME emu-unit COMMAND emu_tests "${PROJECT_SOURCE_DIR}/examples")

# RV32IMC core of experiment E-08: directed cases, the architecture tests and
# the differential corpus recorded from QEMU (docs/experiments/E-08-plan.md).
add_executable(riscv_tests riscv_tests.cpp)
target_include_directories(riscv_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(riscv_tests PRIVATE simnodus::emu simnodus::warnings)
add_test(NAME emu-riscv-unit COMMAND riscv_tests "${PROJECT_SOURCE_DIR}" "riscv: ")
add_test(NAME emu-riscv-arch COMMAND riscv_tests "${PROJECT_SOURCE_DIR}" "riscv-arch: ")
add_test(NAME emu-riscv-differential COMMAND riscv_tests "${PROJECT_SOURCE_DIR}" "riscv-diff: ")

# AVRe+ core of experiment E-10 (SN-256): directed cases from the instruction
# set manual and the differential corpus recorded from avr8js
# (docs/experiments/E-10-plan.md).
add_executable(avr_tests avr_tests.cpp)
target_include_directories(avr_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(avr_tests PRIVATE simnodus::emu simnodus::warnings)
add_test(NAME emu-avr-unit COMMAND avr_tests "${PROJECT_SOURCE_DIR}" "avr: ")
add_test(NAME emu-avr-differential COMMAND avr_tests "${PROJECT_SOURCE_DIR}" "avr-diff: ")
add_test(NAME emu-avr-benchmark COMMAND avr_tests "${PROJECT_SOURCE_DIR}" "avr-bench: ")
add_test(NAME emu-atmega8 COMMAND avr_tests "${PROJECT_SOURCE_DIR}" "atmega8: ")
add_test(NAME emu-atmega328 COMMAND avr_tests "${PROJECT_SOURCE_DIR}" "atmega328: ")
add_test(NAME emu-atmega32 COMMAND avr_tests "${PROJECT_SOURCE_DIR}" "atmega32: ")
add_test(NAME emu-avr-gdb COMMAND avr_tests "${PROJECT_SOURCE_DIR}" "avr-gdb: ")

# Cortex-M4F core of experiment E-12 (SN-293): the FPU's arithmetic against
# the ARM pseudocode's cases and the host's IEEE single precision
# (docs/experiments/E-12-plan.md).
add_executable(m4_tests m4_tests.cpp)
target_include_directories(m4_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(m4_tests PRIVATE simnodus::emu simnodus::warnings)
add_test(NAME emu-m4-unit COMMAND m4_tests "${PROJECT_SOURCE_DIR}" "m4: ")
add_test(NAME emu-m4-differential COMMAND m4_tests "${PROJECT_SOURCE_DIR}" "m4-diff: ")
add_test(NAME emu-m4-benchmark COMMAND m4_tests "${PROJECT_SOURCE_DIR}" "m4-bench: ")

# STM32F407 machine of experiment E-12 (SN-294): the owned firmware of
# examples/firmware/f4_* and the chip's registers.
add_executable(f4_tests f4_tests.cpp)
target_include_directories(f4_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(f4_tests PRIVATE simnodus::emu simnodus::warnings)
add_test(NAME emu-stm32f407 COMMAND f4_tests "${PROJECT_SOURCE_DIR}")

# ESP32-C3 machine of experiment E-08 (SN-244): unmodified ESP-IDF and
# MicroPython images from tests/experiments/esp32c3/firmware.
add_executable(esp32c3_tests esp32c3_tests.cpp)
target_include_directories(esp32c3_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(esp32c3_tests PRIVATE simnodus::emu simnodus::warnings)
add_test(NAME emu-esp32c3 COMMAND esp32c3_tests "${PROJECT_SOURCE_DIR}")

# Analog engine of experiment E-13 (SN-312): unit cases, the analytic and
# structural cases of gate G13a and the prototype's golden data
# (docs/experiments/E-13-plan.md).
add_executable(analog_tests analog_tests.cpp transistor_tests.cpp held_events_tests.cpp segments_tests.cpp test_main.cpp)
target_include_directories(analog_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(analog_tests PRIVATE simnodus::analog simnodus::warnings)
target_compile_definitions(analog_tests PRIVATE
    SIMNODUS_ANALOG_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/experiments/analog-engine/golden")
add_test(NAME analog-unit COMMAND analog_tests "analog")

# E-13 (SN-312, G13a.3/G13a.4): the analog engine against ngspice.
add_executable(analog_ngspice_tests analog_ngspice_tests.cpp)
target_include_directories(analog_ngspice_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(analog_ngspice_tests PRIVATE simnodus::analog simnodus::sim simnodus::warnings)
if(SIMNODUS_NGSPICE_LIBRARY)
    add_test(NAME analog-ngspice
        COMMAND analog_ngspice_tests "${SIMNODUS_NGSPICE_LIBRARY}" "${PROJECT_SOURCE_DIR}/resources/ngspice")
    set_tests_properties(analog-ngspice PROPERTIES TIMEOUT 900)
endif()
