# E-13 analog engine bench (SIMNODUS_BUILD_ANALOG_BENCH, off by default).

# Coverage inventory: the netlist of every example as the session builds it.
add_executable(analog-netlist-dump netlist_dump.cpp)
target_link_libraries(analog-netlist-dump PRIVATE simnodus::netlist simnodus::library simnodus::io simnodus::warnings)

# Speed (G13a.6) and coverage with the engine (G13a.7).
add_executable(analog-bench bench_engine.cpp)
target_link_libraries(analog-bench PRIVATE simnodus::analog simnodus::warnings)

# E-13 phase 3 (SN-314): the trajectory Newton (sequential, sequential scan,
# parallel CPU scan), mixed precision, ensembles and the OpenCL study.
find_package(Threads REQUIRED)
add_library(analog_trajectory STATIC
    trajectory/circuits.cpp
    trajectory/trajectory.cpp
    trajectory/opencl.cpp
    trajectory/gpu.cpp)
target_include_directories(analog_trajectory PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/trajectory")
# Khronos headers only; the OpenCL library is loaded at run time.
target_include_directories(analog_trajectory SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/third_party/opencl-headers")
target_compile_definitions(analog_trajectory PUBLIC CL_TARGET_OPENCL_VERSION=120)
target_link_libraries(analog_trajectory PUBLIC Threads::Threads ${CMAKE_DL_LIBS} PRIVATE simnodus::warnings)

add_executable(analog-trajectory-tests trajectory/trajectory_tests.cpp "${PROJECT_SOURCE_DIR}/tests/unit/test_main.cpp")
target_include_directories(analog-trajectory-tests PRIVATE "${PROJECT_SOURCE_DIR}/tests/unit")
target_link_libraries(analog-trajectory-tests PRIVATE analog_trajectory simnodus::warnings)
add_test(NAME analog-trajectory COMMAND analog-trajectory-tests "trajectory")
set_tests_properties(analog-trajectory PROPERTIES TIMEOUT 900)

# G13c.3 measurements: devices and launch latency, the gate summary, the
# scaling sweeps (ngspice through the runtime, for single cases).
add_executable(analog-trajectory-bench trajectory/bench_trajectory.cpp)
target_link_libraries(analog-trajectory-bench PRIVATE analog_trajectory simnodus::sim simnodus_json simnodus::warnings)
