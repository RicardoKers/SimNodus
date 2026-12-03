# E-13 analog engine bench (SIMNODUS_BUILD_ANALOG_BENCH, off by default).

# Coverage inventory: the netlist of every example as the session builds it.
add_executable(analog-netlist-dump netlist_dump.cpp)
target_link_libraries(analog-netlist-dump PRIVATE simnodus::netlist simnodus::library simnodus::io simnodus::warnings)

# Speed (G13a.6) and coverage with the engine (G13a.7).
add_executable(analog-bench bench_engine.cpp)
target_link_libraries(analog-bench PRIVATE simnodus::analog simnodus::warnings)
