# E-13 analog engine bench (SIMNODUS_BUILD_ANALOG_BENCH, off by default).

# Coverage inventory: the netlist of every example as the session builds it.
add_executable(analog-netlist-dump netlist_dump.cpp)
target_link_libraries(analog-netlist-dump PRIVATE simnodus::netlist simnodus::library simnodus::io simnodus::warnings)
