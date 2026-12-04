# Analog engine of experiment E-13 (SN-312): exact solutions between events
# for piecewise-linear circuits. Qt-free; Eigen 3.4.0 (MPL-2.0, header-only).
add_library(simnodus_analog STATIC
    circuit.cpp
    deck.cpp
    engine.cpp
    expression.cpp
    pwl_export.cpp
    topology.cpp
    transistor.cpp)
add_library(simnodus::analog ALIAS simnodus_analog)
target_include_directories(simnodus_analog PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_include_directories(simnodus_analog SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/third_party/eigen")
target_compile_definitions(simnodus_analog PUBLIC EIGEN_MPL2_ONLY)
target_link_libraries(simnodus_analog PRIVATE simnodus::warnings)
