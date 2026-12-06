# Current state

Updated: 2026-12-06 (release 0.21.0 prepared at the owner's request, not published; SN-326 merged, E-14 complete: `tanh` and `pwl` of an unknown as segments, tables of one voltage and settled latch nodes, 79 of the 81 examples on the event engine, G14c met with 36's LED at rest accepted by the owner; E-14 phase 4 merged: the report, speed and agreement on all examples, DE14 decided by the owner with ADR 0112; phase 3 merged: the motors on the event engine as sampled sources, 75 of the 81 examples); 2026-12-03 (E-14 phase 2 built: transistors as PWL tables, flattened subcircuits and W switches, examples 80-81; phase 1 merged: logic parts as events, examples 76-79; freeze moved to 2027-01-29 and experiment E-14 approved by the owner; SN-319: Simulate > Event-Driven Analog Engine; SN-318: a 1-Wire decoder; SN-317: the analyzer's plot keeps an envelope of older samples; experiment E-13 merged, DE13 decided by the owner); 2026-11-24 (release 0.20.0; the owner's requests SN-305 to SN-310: examples in category folders, a smaller digital input and a digital output, the 4N25 and PC817 optocouplers, a teaching RAM 16x4, net highlighting, diagram export to SVG and PNG); 2026-11-18 (SN-304, SN-303: the digital LED matrix); 2026-11-16 (release 0.19.0; E-12 closed, DE12: the STM32F407 is no longer experimental; DE9 waits for the owner). Keep this file short: present state, last results, next
steps. Replace it, do not append. History of the first development line
(2026-08-31 → 2026-10-06) is in
[archive/2026-10-legacy/CURRENT.md](../archive/2026-10-legacy/CURRENT.md);
details of each change are in the [CHANGELOG](../../CHANGELOG.md) and the ADRs.

## Where we are

- **Release 0.21.0 prepared on 2026-12-06** (the owner's request; branch
  `release/0.21.0`): E-13's own event-driven analog engine and E-14's
  logic, transistors, motors, regulators and sensors on it (experimental,
  Simulate > Event-Driven Analog Engine, SN-319; 79 of the 81 examples;
  ngspice stays the default), the comparison examples 76-81, the 1-Wire
  decoder (SN-318) and the analyzer's envelope at a 1 µs step (SN-317).
  The GUI pass found that `sim.advance` right after a pause could wait
  until its timeout (example 76 at a thousandth of real time); fixed in
  the release, with a test. Not published: the owner tests the package,
  then the tag and the GitHub release at the owner's word.
- **Freeze moved to 2027-01-29 (owner, 2026-12-03)**: classes start in
  mid-February with theory and simulate from March; rehearsal by
  2027-02-12, go/no-go and 1.0 by 2027-02-26
  ([roadmap](ROADMAP.md)). Releases continue every two weeks, each when the
  owner asks.
- **Experiment E-14 approved (2026-12-03)**
  ([plan](../experiments/E-14-plan.md), SN-320..SN-324): the event engine
  for logic as events (G14a, by 12-19), bipolar and MOS transistors as PWL
  (G14b, by 2027-01-12) and, as research with a stopping criterion on
  01-15, products of unknowns (G14c); comparison examples and
  `tools/compare_engines.py` against ngspice (the owner's addition). A
  phase is merged at the owner's word once its gate is met; ngspice stays
  the default.
  - Phase 0 (SN-320): `sim.run`/`sim.start` choose the engine,
    `tools/compare_engines.py` and its reports; in `main` (pull requests
    #356 and #357).
  - Phase 1 (SN-321), pull request #358: 39 logic parts with
    an event model (`events` in the part's file, run by
    `src/devices/logic.cpp`): inputs are watches at the SPICE model's
    thresholds, outputs step after its delay. Examples 17, 21, 23, 31, 32,
    34, 37, 72 and 75 now run on the engine, with the new comparison
    examples 76-79 (67 of 79 on the engine). G14a met
    ([results](../experiments/E-14-results.md#phase-1-sn-321)); G14a.2 with
    an LED load reads 1.8 mV, all of it the LED's PWL fit, and the owner
    accepted it on 2026-12-03 as met (the output's own law within 1 mV).
    In `main` since 2026-12-03. Found on the way: the 4511's latch leaked
    in its SPICE model (fixed); SN-325, an ngspice segment restart adds a
    clock edge to a 74HC14 oscillator (example 37 on ngspice).
  - Phase 2 (SN-322), pull request #359, in `main` since 2026-12-04:
    bipolar transistors (Gummel-Poon DC) and LEVEL 1 MOSFETs tabulated exactly as
    ngspice computes them on a grid of their junction voltages and
    interpolated over its triangles (`src/analog/transistor.cpp`), vendor
    subcircuits flattened, current-controlled switches (W). Examples 04, 35
    and 74 joined, with the new comparison examples 80 (an IRLZ44N PWM
    switch) and 81 (a BC547B common-emitter stage): 72 of 81 on the engine.
    G14b met; speed 1.03x to 3.7x the faster ngspice configuration on 04,
    74 and 80 (80, by 3 %: 2.29x against 2.22x)
    ([results](../experiments/E-14-results.md#phase-2-sn-322)). Found and
    fixed: memory held by remembered trials (74 grew 40 MB in three
    minutes), the root search's speed (example 80 from 0.68x to 2.29x).
  - Phase 3 (SN-323, research), pull request #360, in `main` since
    2026-12-06: way 1 as
    *sampled* sources (a part's file lists them: the motors' back-EMF,
    torque, load and Hall sensors, the steppers' angle), evaluated exactly
    at every event and input change and at least every 20 µs and held as
    straight lines in between, and nodes the inputs alone decide solved
    exactly (the L298's and the bridge's logic inputs). Examples 41, 64 and
    65 run on the engine: 74 of 81 ([results](../experiments/E-14-results.md#phase-3-sn-323)).
    G14c.1 met on all three against ngspice converged (speed within
    0.55 %, phase currents' mean within 0.21 % and RMS within 0.63 %).
    G14c.2: 41 at 3.3x the faster ngspice configuration, 64 a tie (0.94x
    to 1.06x in five alternating rounds), 65 not met (0.83x), which the
    owner accepted on 2026-12-06. Found and fixed: switching instants
    inside a step drawn as ramps in the history (64's floating phase), the
    topology build's speed (example 28 now faster than ngspice without
    splitting). Way 2 (PWL of the functions) not built: 22, 36, 42, 43, 62
    and 63 stay on ngspice.
  - Phase 4 (SN-324), pull request #361, in `main` since 2026-12-06: the
    [conclusions](../experiments/E-14-results.md#phase-4-sn-324-conclusions)
    measured on `main`: 75 of 81 examples on the engine, 57 of the 74
    compared within 1 % at every point and the rest by named cause; speed a
    median of 3.0 times the faster ngspice configuration (five below 1: 68,
    44, 65, 38, 64, where ngspice's averaged edges pay) and faster than
    ngspice with exact edges on all 75. DE14 decided by the owner on
    2026-12-06 ([ADR 0112](../decisions/0112-event-engine-coverage-after-e14.md)):
    (A) phases 1-3 stay in the option; (B) the default decided after the
    first term on six recorded points; (C1) way 2 in one dimension (`tanh`
    and `pwl` of an unknown: 22, 36, 63) before the freeze as SN-326;
    (C2) products, `exp` and `ddt` after 1.0.
  - SN-326 (DE14 (C1)), pull request #362, in `main` since 2026-12-06:
    `tanh` of an unknown as 40 segments within 0.001, `pwl` of
    an unknown exactly, a part of an expression that reads one voltage as a
    table of segments (the TL431), and *settled* nodes (library key
    `settled`): the Hall and inductive sensors' latch solved from the
    inputs at each input change, keeping its hysteresis. The owner added 43
    on 2026-12-06. 22, 36, 43 and 63 run on the engine: 79 of 81 (42's
    `ddt` and 62's `exp` stay on ngspice) ([results](../experiments/E-14-results.md#sn-326-de14-c1-way-2-in-one-dimension)).
    G14c.1 against ngspice converged: 22, 43 and 63 within 0.09 %; 36 the
    same except its LED's cathode with the Hall sensor off, 4.99 V against
    3.75 V (33 % of full scale), set by the LED's segments at nanoamperes
    (E-13's fit, DE14 (B)(6)); the LED is dark on both, and the owner
    accepted it on 2026-12-06. G14c.2 met: 3.2 to 13.5 times the faster
    ngspice configuration. No other example changed.
- **SN-319 (owner's request of 2026-12-03)**: Simulate > Event-Driven
  Analog Engine (Experimental) turns the E-13 engine on and off without the
  environment variable: an application setting, never the project's; the
  choice reaches the engine process in the run request (engine protocol 16)
  and the status bar names the engine. ngspice stays the default. In
  `main` since 2026-12-03 (pull request #354); not released.
- **SN-318**: a 1-Wire decoder in the Logic tab, the first open item of the
  review of 2026-11-11 (resets with presence, ROM commands named, bytes,
  Search ROM; checked on example 40's DS18B20). Not released.
- **SN-317 (owner's report of 2026-12-03)**: at a 1 µs step the Signal
  Analyzer drew only its last 0.2 s (200 000 samples per channel). A plotted
  channel now keeps the lowest and highest value of every 250 µs of the
  samples that fall out, back to 25 s, so the window stays full; measurements,
  lanes, differences and CSV keep the full-resolution samples. Not released.
- **Experiment E-13, in `main` since 2026-12-03** (owner's request of
  2026-12-02, merged at his word; [plan](../experiments/E-13-plan.md),
  [results](../experiments/E-13-results.md), SN-311..SN-316): an own
  event-driven engine for piecewise-linear circuits (`src/analog/`) with
  exact edges from the firmware, and a time-parallel Newton with a GPU
  study. Selected by Simulate > Event-Driven Analog Engine (SN-319) or
  `SIMNODUS_ANALOG_ENGINE=events` (experimental); not released yet. Phase 1
  meets gate G13a (26.9x real time on the synchronous buck, 9.7x with the
  PWL diode; within 0.06 % of ngspice on the same model). Phase 2 meets G13b (measured on Windows; the Linux `ctest`
  passes on the pull request's CI): with the variable, 54 of the 75
  examples run on the engine (the others on ngspice with an Info note),
  exact edges at 14.6-20.8x real time on examples 10, 13 and 14 (ngspice:
  3.6-4.6x), input crossings within 0.3 ns, 10 minutes flat in memory.
  Phase 3 (research only, `tests/experiments/analog-engine/trajectory/`):
  the trajectory Newton in C++ reproduces the prototype's iterations
  (G13c.1 met); mixed precision meets G13c.2 on the CPU and the RTX 3050
  (1.31e-9 V against 1e-9 V in one case on the Iris Xe); G13c.3 found no
  measured case where the GPU beats the best CPU alternative (step by
  step on the threads). Phase 4: the report. **DE13 decided** by the owner
  on 2026-12-03 after his manual test,
  [ADR 0111](../decisions/0111-own-event-driven-analog-engine.md)
  accepted: (A) the event engine stays as an experimental option, (B)
  exact edges whenever it is asked for (SN-316, built), (C) the GPU line
  stops.
- **Release 0.20.0 published on 2026-11-24** (tag `v0.20.0`, GitHub release with
  `SimNodus-0.20.0-windows-x64.zip` and `-setup.exe`), asked by the owner after
  his test of the 2026-11-24 preview:
  - SN-305..SN-310 (owner's requests): the examples in seven category
    folders (File > Examples submenus; projects name `../firmware/...`); a
    smaller digital input and a **digital output**; the **4N25** and the
    **PC817** (moved from Sensors) with a real phototransistor, example 74;
    a **RAM 16x4** for teaching, example 75; no ground symbol needed for
    circuits of only digital I/O, gates and that RAM (`hidden_ground`);
    **View > Highlight Net** (H, `view.net`); **File > Export Diagram** to
    PNG/SVG, light or dark (`view.export`; Qt SVG is now a dependency).
  - SN-303, SN-304: the **8x8 LED matrix (digital)** (a MAX7219 game from
    0.35x to 3.7x real time) and the matrix's row pins at the top, so
    matrices sit edge to edge; older projects must reconnect R1-R8.
  - SN-301: the **ESP32-C3 SuperMini** (experimental, example 73). SN-302:
    the status bar's speed after a speed change and the Logic tab's axis.
  - Fixed: the Memory Viewer for a chip without a board that names its
    group (example 32's ROM).
  - `tools/generate_device_parts.py` is out of step with the DHT22,
    DS18B20, HC-SR04 and LM75 JSON (hand edits of SN-280): running it
    reverts them; restore those four after running it.
  - Next: the owner has a DevKitM-1 and a SuperMini in hand: the bench
    comparison of both (G8b.1 ROM and consoles; G9b.2, G9b.3 Wi-Fi against
    a real access point) and decision DE9.
- **Release 0.19.0 published on 2026-11-16** (tag `v0.19.0`, GitHub release with
  `SimNodus-0.19.0-windows-x64.zip` and `-setup.exe`), asked by the owner
  after the E-12 bench sessions and his test of SN-300:
  - E-12: the STM32F407VET6 on the own emulator (Cortex-M4F, examples 67 to
    71), compared with a real chip and no longer experimental (ADR 0110);
    the ADCs and the DAC take their reference from VREF+ on the diagram.
  - SN-290, SN-291: the Register Viewer.
  - SN-300: the **Digital input** part (0 V or 3.3 V / 5 V, changed with a
    click) and a **Keyboard key** for switches, push buttons and digital
    inputs (`interactive.key_parameter`; handled in `schematic_view.cpp`,
    which takes the key before a menu's shortcut while running), example 72.
  - Fixed: a crash when the window closed with a part selected; nets named
    like a number ("3V3") read by a chip's pin.
- **Release 0.18.0 published on 2026-11-11** (tag `v0.18.0`, GitHub release with
  `SimNodus-0.18.0-windows-x64.zip` and `-setup.exe`), after the owner's
  tests of the 2026-11-10 and 2026-11-11 previews:
  - SN-281: the chart recorder on the schematic.
  - SN-282..SN-284: the code review's fixes, faster runs (drivers only for
    wired pins: a blink from 5.7x to 15.6x real time) and a lighter window
    while running (the GUI thread from 28-49% to 11-20% busy).
  - SN-285: the Memory Viewer for large memories, the 1 us step, Expand all
    / Collapse all in the component tree, the terminal's Up arrow.
  - SN-286, SN-288: I2C, SPI and UART decoders in the Logic tab, kept with
    the settings and reached by `analyzer.set`. SN-287: the chart recorder
    painted while its record grows.
  - SN-289: Go to, Find and bytes edited in a running chip.
- **Release 0.17.0 published on 2026-11-09** (tag `v0.17.0`, GitHub release with
  `SimNodus-0.17.0-windows-x64.zip` and `-setup.exe`), after the owner's
  tests of the 2026-11-08 energy preview and the 2026-11-09 preview:
  - SN-271..SN-275: the DC motor's live load, several live controls per
    part, the two-axis joystick (example 61), solar panels with MPPT
    (example 62), lithium batteries with a CC/CV charger (example 63).
  - E-11 / SN-276..SN-278, experimental: BLDC and PMSM motors, the
    three-phase bridge with current sense, six-step (example 64, about
    0.35x real time) and FOC (example 65, about 0.3x); faster board runs
    (drives averaged over at least one maximum step, ADR 0091 update).
  - SN-279, SN-280: live values per part (`live`, `more_values`), sensors
    set with the mouse, C and L initial values, Pause in the Signal
    Analyzer, a wire's segment dragged alone, selection while running, an
    ESP32-C3 without firmware waiting for an upload, the encoder's
    quadrature (`rate`, `detents`), junction nodes carried over segments,
    kept memory files named after the project, notes on every example.
- **Release 0.16.0 published on 2026-11-08** (tag `v0.16.0`, GitHub release with
  `SimNodus-0.16.0-windows-x64.zip` and `-setup.exe`), after the owner's
  tests of the 2026-11-06b, 2026-11-08 and 2026-11-08b previews with the
  Arduino IDE (example 60; two boards as server and client; DHCP and a fixed
  address; two boards on an MQTT broker on the internet; ConsoleWiFi's ping;
  uploads through UART0):
  - **ESP32-C3 Wi-Fi, experimental** (E-09, SN-264..SN-269): the radio and
    MAC model, SimNodus's virtual access point with WPA2-PSK, hardware CCMP
    and the AES accelerator, DHCP/ARP/DNS, the gateway to the computer's
    network with lwIP 2.2.1 behind a NAT (off by default, confirmed on a
    project's first run, ports on 127.0.0.1), **Simulate > Wi-Fi Network...**,
    example 60. Fixed addresses answered through the gateway (#294); ping
    through the gateway (#295).
  - SN-270: uploads through UART0 at 921600 baud (SYSCLK_CONF's crystal
    frequency read 0, which left UART0 at 115200 baud; #296).
  - Waiting on the owner: DE9 (recommended: keep the Wi-Fi experimental,
    ADR 0109) and the comparisons with real ESP32-C3 boards (G9b.2, G9b.3).
- **Release 0.15.0 published on 2026-11-05** (tag `v0.15.0`), after the owner's tests of the
  2026-11-05 preview (examples 50, 55 and 58 with avr-gdb 7.8) and the
  2026-11-05b preview (the waiting message per chip and per board):
  - SN-262, GDB for the AVR chips and the UNO with `avr-gdb`: an `AvrTarget`
    for the GDB server with avr-gdb's registers and address spaces (flash
    from 0, SRAM from 0x800000, EEPROM from 0x810000), breakpoints,
    watchpoints on SRAM and I/O, `load` as on the Blue Pill. avr-gdb 7.8 is
    in Microchip Studio 7 and MPLAB XC8 2.36, not in the Arduino tools.
  - The *Waiting for the debugger* message names only the debugger of each
    board's chip and, with several boards, each board's port (#282).
  - A warning when one net carries two label names (`label-conflict`).
- **Release 0.14.0 published on 2026-11-04** (tag `v0.14.0`, GitHub release
  with `SimNodus-0.14.0-windows-x64.zip` and `-setup.exe`), after the owner's test of the
  2026-11-04b preview (the AVR examples 50-59 and the UNO's upload from the
  Arduino IDE through Eterlogic's virtual port pair):
  - **ESP32-C3**:
    - MicroPython's files kept in the flash (SN-248);
    - continuous ADC with DMA and the temperature sensor (SN-247);
    - GDB for RISC-V (SN-249);
    - an application `.bin` placed with its `flash_args`;
    - the GDB client takeover and the `stepi` fix.
  - **ATmega8-PU and ATmega8A-PU**, compared with a real chip (E-10, DE10, ADR 0108, SN-255..SN-259;
    PRs #262-#267, #269, #270):
    - the AVRe+ core and the whole chip: ports, timers, USART, ADC,
      comparator, SPI, TWI, EEPROM, watchdog, sleep, Timer2 asynchronous,
      brown-out;
    - fuses with the **Fuses...** dialog, the **Crystal** part, the EEPROM
      kept in the project and in the Memory Viewer, VCC read from the
      circuit;
    - examples 50-54 and the guide section *ATmega8 and ATmega8A*.
  - **ATmega328P-PU and ATmega328-PU**, experimental (SN-260): the same
    emulator with the 328's registers and vectors mapped onto one machine;
    CKDIV8/CLKPR, Timer0/2 with two outputs, PCINT, the watchdog's
    interrupt, the 1.1 V reference and temperature sensor, the ADC's auto
    trigger, the extended fuse; examples 55-57 and the guide section
    *ATmega328 and ATmega328P*.
  - **Arduino UNO R3**, experimental (SN-261): the 328P with the Arduino
    fuses and Optiboot (GPL, shipped with its source); DTR auto-reset on the
    USB link; the flash an upload writes and the EEPROM kept; example 58.
  - **ATmega32-PU and ATmega32A-PU**, experimental (SN-263): PDIP-40 with
    port A, JTAG on PC2-PC5 at the factory fuses, INT2, Timer0's OC0, the
    differential ADC; example 59.
  - The owner tested the ESP32-C3 changes with the 2026-11-02b preview.
- **Release 0.13.0 published on 2026-11-01** after the owner's test of the
  package: tag `v0.13.0`, GitHub release with
  `SimNodus-0.13.0-windows-x64.zip` and `-setup.exe`. New in 0.13: the
  **ESP32-C3-DevKitM-1 board, experimental** (decision DE1 provisional, ADR
  0106; PRs #242-#245): ESP-IDF, Arduino and MicroPython flash images run
  unmodified with GPIO, LEDC PWM, one-shot ADC, I2C0, SPI2 with GDMA and RMT
  at the pin level (examples 45-48); its **serial ports reach the computer**
  (SN-252-254, ADR 0107, PR #248): a virtual COM pair or `tcp:PORT` (RFC
  2217), DTR/RTS into download mode, uploads kept as `<designator>-flash.bin`,
  UART0/UART1 bit by bit on their pins. The owner checked (2026-11-01, with
  Eterlogic's virtual port pair and an RFC 2217 build of Thonny): the Arduino
  IDE upload and monitor through UART0 and USB Serial/JTAG, Thonny with
  MicroPython on both ports, esptool. YouTube channel in the READMEs and
  guides (SN-241).
- **Release 0.12.0 published on 2026-10-27** after the owner's test of
  the package: tag `v0.12.0`, GitHub release with
  `SimNodus-0.12.0-windows-x64.zip` and `SimNodus-0.12.0-windows-x64-setup.exe`.
  Releases 0.1.0-0.11.0 were published between 2026-10-14 and 10-26.
  Community: Discord server https://discord.gg/AsjGNtMnef (README, user
  guides, package README) besides GitHub Issues.
- **New in 0.12:** new values of ngspice parts apply at once in
  an interactive run (SN-232), Autoscale with one 0 V height per unit
  (SN-233), `view.fit` with a grid `area` and a canvas `region` (SN-231).
  From the videos request of 2026-10-27 (the owner's private repository
  `RicardoKers/simnodus-videos`, window driven by `simnodus-cli connect`):
  `analyzer.set`/`analyzer.autoscale` (SN-234), Auto scales per channel
  (SN-235), time zoom while paused (SN-236, owner's request), the drawn
  pointer, key badges, highlights, `view.locate` and `ui.*` input through
  the real widgets (SN-238), smooth camera, `view.panels`, `view.font`,
  `--scale`, `view.dialog` (SN-239), `sim.control` with `over` and for
  chips' live values, `project.new` with a name (SN-240).
- **Serial Port part (SN-237, ADR 0105, example 44):** a real serial port of
  the computer on RX, TX and GND (TTL 3.3/5 V; baud, data bits, parity, stop
  bits; `loopback`). Automated tests use `loopback`; the owner tested the
  package before the release.
- **New in 0.11:** File > Save with Firmware (SN-219) and the placement
  shortcuts V, I, Shift+V, Shift+I (SN-220); sensors and transducers
  (SN-221, example 36); logic chips in DIP packages (SN-222, example 37); I2C
  chips with an OLED (SN-223, example 38); SPI chips and the HX711 (SN-224,
  example 39); timed one-wire chips (SN-225, example 40); motors and motion
  (SN-226, example 41); power and interface parts (SN-227); buzzers with
  sound on Windows (SN-228, example 42); automation parts (SN-229, example
  43).
- **New in 0.10:** user guides in Brazilian Portuguese (`docs/user/pt-BR`,
  Help > User Guide by interface language; `check_repository.py` keeps them
  in step with the English ones); the classroom robustness pass
  (`tools/examples_pass.py`, `tools/examples_gui_pass.py`; shared thresholds
  in the logic parts, `tools/spice_levels.py`; one floating-net message per
  group).
- **New in 0.9:** Cortex-M3 instruction timing with flash wait states,
  calibrated on the owner's Blue Pill (SN-181, `cycle_loops` firmware,
  Simulate > Settings, engine protocol 9); the owner's CubeMX ADC+DMA project
  matched the board; polish from the owner's test (adjustable sources drag
  up to raise, simple transistors converge from 0 V, copying messages,
  meter polarity marks, live values of selected wires and probes).
- **New in 0.8 — connectivity (ADR 0104):** `simnodus-cli` with the JSON
  command vocabulary (`src/automation`; build, check, inspect, simulate,
  measure, save; `Session::pause_at`, engine protocol 8; SN-215); the same
  commands controlling the window (Tools > Allow External Control or
  `--control`, `simnodus-cli connect`; edits in the undo history, runs shown
  live, `view.pace`/`view.caption` for recorded tutorials; SN-216);
  `simnodus-cli mcp [--window]`, the commands as MCP tools (SN-217); external
  I/O parts and the TCP link for virtual plants (Simulate > External I/O,
  shown only with such parts; SN-218). Owner's tests on 2026-10-25: Claude
  Code built and simulated an LED circuit with captions in the window through
  MCP (registered with `claude mcp add --scope user`), and the link drove the
  owner's Godot plant correctly.
- **Also new in 0.8:** a behavioral 555 timer (SN-213, example 34;
  interactive segments carry capacitor node voltages with `.ic`) and any
  vendor `.SUBCKT` as a part of its own via Place > Subcircuit (SN-214, ADR
  0097 update, example 35).
- **New in 0.7:** adjustable and controlled sources (SN-209, example 29), a
  4x4 matrix keypad (SN-210, example 30), ideal A/D and D/A converters
  (SN-211, example 31), parallel ROM and RAM and chips without a board
  (SN-212, ADR 0103, examples 32 and 33).
- **New in 0.6:** CRC, IWDG, WWDG, RTC/BKP (SN-187, example 24); chips for
  microcontrollers with hybrid coupling (SN-203, ADR 0102: 74HC595, example
  25); SPI1/2 master, MAX7219, 8x8 matrix and 4-digit display, glow averaged
  over 20 ms (SN-204, example 26); I2C1/2 master with 24C02, LM75 and PCF8574
  (SN-205, example 27); HD44780 character LCD with its text on the schematic
  (SN-206, example 28); fixes from the owner's test and live chip parameters
  (SN-207); Memory Viewer for the 24C02 (SN-208).
- **New in 0.5:** simulations in a separate engine process (#182, ADR 0101:
  `simnodus-engine`; an engine crash ends only the run), Windows installer
  (#177, ADR 0100), Brazilian Portuguese interface (#176), dark theme (#178),
  user guide with known limitations (#181), polish from the owner's test
  (#179).
- **New in 0.4:** blocks drawn by the user (#163, ADR 0098, PRJ-06 complete
  with vendor subcircuits #161, ADR 0097); latches, flip-flops, counters and
  a shift register (#164, ADR 0099); regulators and references (#165);
  7-segment displays and decoders with real pinouts (#169, #171); teaching
  models and diode kinds (#162); Digital-style splitters (#168); model folders
  (#167); symbol ergonomics (#166); Signal Analyzer speed, stable scrolling
  and trigger marker (#170, #172-#174); examples 19-23.
- **New in 0.3:** logic gates and buses with splitters (ADR 0096), text
  notes, model variants with the user's model folders (ADR 0095),
  potentiometer position, USART RX from the pin, Export VCD, Renode removed
  (ADR 0094).
- **Carried over from 0.2:**
  - Analog interactive editor (phase 1): component sets A and B (B: PNP, PMOS,
    Zener, op-amp, lamp, relay, DC motor, transformer), undo/redo, `.snx` files, examples 01–23, continuous interactive
    simulation with ngspice (ADR 0080), transient mode.
  - Signal Analyzer: scope with probes, roll/trigger, cursors, measurements,
    per-channel vertical scale, 0 V markers and offsets (SN-189), CSV/PNG
    export; Logic tab (pin and probe lanes); UART terminal.
  - Blue Pill (STM32F103) running ELF firmware in **SimNodus's own emulator**
    (ADR 0089/0090; 0.2 still had Renode 1.16.1 as a legacy option): GPIO, EXTI,
    USART with frames on the TX pin and board-to-board links, TIM1–TIM4 with
    PWM and input capture, ADC1/2, DMA1, RCC at 72 MHz; STM32CubeIDE HAL
    projects run unchanged. Firmware edges reach the circuit as step averages
    (ADR 0091) or, with *Exact microcontroller edges*, exactly (ADR 0093).
  - Debugging from STM32CubeIDE or arm-none-eabi-gdb (Simulate > Debug
    Firmware with GDB): breakpoints, stepping, watchpoints, `load` like an
    ST-LINK; the circuit pauses with the firmware. Gate G4 met by the owner.
  - Lessons 1–3 with firmware and notes in `examples/lessons/`.
- **Owner's tests passed:** CubeMX/CubeIDE TIM1 PWM project, 10 kHz PWM with
  a 10 µs step and exact edges (0.2x real time, acceptable), CubeIDE
  debugging, the 0.2 package on a clean VM, and (2026-10-25) the owner's own
  CubeMX ADC+DMA project: the same circuit on a Blue Pill and in SimNodus
  printed coherent voltages on the serial port, matching the voltage at the
  analog input (differences only from real resistor tolerance).

## Next steps

**E-14 is complete** (SN-320..SN-326 in `main`,
[ADR 0112](../decisions/0112-event-engine-coverage-after-e14.md)): the
event engine, still experimental, runs 79 of the 81 examples. Not released
since 0.20.0: E-13, SN-317..SN-319 and E-14, prepared as 0.21.0 (above).
SN-325 (the ngspice segment restart) is in the backlog.

0. **AVR track** (experiment E-10, [plan](../experiments/E-10-plan.md),
   [results](../experiments/E-10-results.md); tasks SN-255..SN-263 in the
   [backlog](BACKLOG.md)). Released in 0.14.0: the ATmega8/8A (compared with
   the owner's chip, DE10, ADR 0108; the ADC's ±2 LSB and example 53's chips
   not measured), and, experimental, the ATmega328/328P, the ATmega32/32A and
   the Arduino UNO with Optiboot (uploads from the Arduino IDE checked by the
   owner through Eterlogic's virtual port pair); GDB with `avr-gdb` (SN-262)
   in 0.15.0. Next, with the owner's go:
   - comparisons with real chips and boards that end the experimental mark:
     examples 55-57 on a 328P with a USBasp (factory fuses, 1 MHz), 58 on an
     UNO, 59 on an ATmega32.
1. **ESP32-C3 track** (experiment E-08, [plan](../experiments/E-08-plan.md),
   [results](../experiments/E-08-results.md); ADRs 0106 and 0107). Released:
   the DevKitM-1 board with GPIO, LEDC, ADC, I2C0, SPI2 with GDMA, RMT and
   the serial ports to the computer (0.13.0); MicroPython's files kept in the
   flash (SN-248), the continuous ADC with GDMA and the temperature sensor
   (SN-247) and GDB with `riscv32-esp-elf-gdb` (SN-249) in 0.14.0; Wi-Fi,
   experimental (E-09, [plan](../experiments/E-09-plan.md),
   [results](../experiments/E-09-results.md), SN-264..SN-269) and uploads
   through UART0 at 921600 baud (SN-270) in 0.16.0. Next:
   - **DE9**, the owner's decision (recommended: keep the Wi-Fi
     experimental and record ADR 0109: the MAC model, the access point in our
     own code, lwIP behind a NAT, the gateway policy), then the board
     comparisons G9b.2 and G9b.3 with the owner's DevKitM-1 and a real
     access point;
   - with the owner's boards (DevKitM-1, SuperMini): the ROM and console
     comparison (G8b.1), which ends the experimental mark; also check the
     two guesses of ADR 0107 (SPI1 reads without `USR_COMMAND`, the data
     bus past SRAM1 reading 0) and the 3-instruction interrupt latency.
2. Speed: MicroPython's `sleep_ms` below 10 ms busy-waits (FreeRTOS tick of
   10 ms), so such loops run at about 30 % of real time (the emulator does
   about 47 MIPS, the chip 160 MHz). A faster core loop or idle detection
   would help; not planned yet.
3. The videos repository adopts the recording commands (it notes them in
   its `CLAUDE.md`); a video of the ESP32-C3 with the Arduino IDE and
   Thonny would fit the YouTube channel.
4. SN-230 (HC-05) when the owner asks. Still slow on a 2026 laptop: example
   26 (LED matrix, 0.4x), 24 and 15 (about 1x). SN-186 postponed. Run
   `tools/examples_pass.py` and `tools/examples_gui_pass.py` before each
   release.
5. Classroom feedback (postponed: academic calendar).
6. **Energy and motor control parts** (SN-271..SN-280): released in 0.17.0
   ([E-11 results](../experiments/E-11-results.md)); the BLDC and PMSM
   parts stay experimental. G11b (six-step in real time) is still not met.
7. **Chart recorder on the schematic** (SN-281, AN-11, owner's request of
   2026-11-10): done on `main` after 0.17.0 (two channels, resized by its
   corner, fixed or rolling time axis, auto or manual scale, CSV reference
   overlay kept in the project, CSV/PNG export, example 66, 10x and 100x in
   the speed box). The owner tested the 2026-11-10 preview: everything
   worked.

8. **Review of 2026-11-11** (SN-282..SN-284, on `main` after 0.17.0):
   security and robustness fixes and faster board circuits; pins connected
   to nothing are left out of the circuit (a blink from 5x to 15x real
   time); the window's thread is half as busy or less while running
   (CHANGELOG). Found and still open, most valuable first:
   - the Register Viewer (SN-290, SN-291, after 0.18.0:
     `register_window.cpp`, maps in `src/mcu/register_map_data.cpp`) has no
     ESP32-C3 map and is out of reach of external control;
   - the chart recorder and the logic lanes draw every point
     (`chart_painter.cpp`, `logic_widget.cpp`); a character or graphic
     display is decoded at every paint;
   - `halt_background` ignores its timeout: a value changed while a debugger
     holds the firmware cuts the segment under a live engine thread
     (`simulation_session.cpp` `run_segment`); the window waits up to 30 s
     on a stuck engine (`engine_process.cpp`);
   - logic parts as behavioral sources make ngspice-bound circuits slow
     (examples 23, 26); KLU gave nothing. A GPU would not help: the
     matrices are tiny and the time goes to device evaluation and iterations.
9. **STM32F4 track** (owner's request of 2026-11-11): the STM32F407VET6
   as a bare LQFP-100 chip clocked by the Crystal on the diagram, compared
   with the owner's test board (25 MHz crystal, SWD).
   [Plan](../experiments/E-12-plan.md) with gates G12a (Cortex-M4F core
   with the FPU), G12b (firmware in the circuit, board comparison) and G12c
   (timers, ADC, DAC, SPI, I2C, DMA, RTC); tasks SN-292..SN-299. Approved
   on 2026-11-11. Done: the Cortex-M4F core (`src/emu/cpu_m4.cpp`,
   `softfloat32.cpp`, tests `m4_tests`), gate G12a met on the host
   ([results](../experiments/E-12-results.md)); the machine
   (`src/emu/stm32f407.*`, `simnodus-emu --stm32f407`, tests `f4_tests`,
   firmware `examples/firmware/f4_*` built by `tools/build_f4_firmware.py`)
   with RCC, GPIO, SYSCFG, EXTI and the six serial ports (SN-294); the part
   `stm32f407vet6_lqfp100` (`tools/generate_stm32_parts.py`, the adapter
   `Stm32F407Machine` in `mcu_machine.cpp`, the crystals read from the
   diagram, NRST, BOOT0, GDB with the FPU's registers, the Register
   Viewer's map, example 67, the guide's section; SN-295); the timers
   TIM1-TIM14 (one model shared with the F103: dead time, encoder, TRGO),
   ADC1-ADC3 and the DAC (`stm32f4_analog.*`) driving PA4/PA5 as an analog
   source in the circuit (`PinState::analog_volts`), AF pins as inputs
   while nothing drives them, firmware `f4_analog`, example 68 (SN-297);
   SPI1-3 and I2C1-3 (the F103's models, now configured by the chip),
   DMA1/DMA2 (`stm32f4_dma.*`), the RTC and RNG (`stm32f4_system.*`), the
   watchdogs, CRC, the backup SRAM, ADC and DAC DMA, firmware `f4_buses`,
   `f4_rtc`, `f4_station` (`f4_common/f4_peripherals.h`), `f4_hal_buses`
   (the STM32CubeF4 HAL, `cube.json`), examples 69 to 71
   (SN-298; G12c.1 to G12c.6 on the host). Board (2026-11-13): examples 67,
   68, 69, 70 and 71 behave as in the simulator (69 after a breadboard
   wiring fix; its MAX7219 on 5 V takes the 3.3 V levels; a 24C08 works for
   the 24C02); a run now warns about 5 V chips below their datasheet's high
   input level (`input_high_ratio`); example 71's time and voltages are
   similar on the board (G12c.7). Bench session of 2026-11-15 (SN-296
   done): `f4_float` prints the simulator's checksums on the chip; the
   Cortex-M4's timing calibrated with `f4_timing` (27 loops in four flash
   setups; `Cpu::m4_cost`, `Cpu::set_art_flash`): within 0.24 % with no
   wait state or the ART accelerator on, within 14 % with it off;
   `f4_blink`'s loop 751.8 ms against the board's 751.7 ms; STM32CubeIDE
   debugs a CubeMX project at 168 MHz in the circuit (a *GDB Hardware
   Debugging* configuration). Every gate of E-12 is met (the review in the
   results). **Decision DE12 (owner, 2026-11-15,
   [ADR 0110](../decisions/0110-stm32f4-on-the-own-emulator.md)): the
   STM32F407 is no longer experimental**; the part, examples 67 to 71, the
   status text and the guides lost the label. E-12 is closed. Bench
   session of 2026-11-16: the ADC gives the ideal code for the board's
   3.25 V reference within 0.5 % and the DAC its voltage within 13 mV; a
   byte at 115200 baud takes 87 us; the RTC, its alarm and the watchdog's
   reset as simulated; the SFRs view works; `rtc_open` falls back to the
   LSI when the crystal the backup domain remembers is gone (the board's
   LSI is 34.3 kHz: its minute takes 56 s); example 71's PWM is 230 us
   high with `pwm 230` printed in the same capture. The ADCs
   and the DAC take their reference from VREF+ on the diagram (it was a
   fixed 3.3 V); nets named like a number ("3V3") reach a chip's pins
   (they were saved under a name ngspice does not give back). Not done: the supply voltage (VDD) is not read, PH0/PH1 are
   not GPIO, the pinout and the alternate function table are from memory
   of the datasheet. STM32CubeF4 1.28.3 is in ~/STM32Cube/Repository.
   The owner's bench: ST-LINK V2 and V3, a USB-serial adapter, a logic
   analyzer; a 32.768 kHz crystal can go on the breadboard. An ELF alone
   (`f4_clock.elf`) debugs in STM32CubeIDE with a path mapping for its
   sources (steps in the guide); nothing of E-12's bench work is open.

## Known constraints

- Release zips are built locally with Qt 6.11.1 (`tools/package_windows.py`);
  CI artifacts use Qt 6.10.2.
- Junction charge on nodes with an inductor, a source or a subcircuit is not
  carried across interactive segments (other junction nodes are, SN-280).
- Windows sleep granularity gives up to ~25 ms pacing lag.
- Exact microcontroller edges cost speed (0.8x–2.9x real time at 100 µs;
  0.2x at 10 µs with 10 kHz PWM).
- USART RX from the pin needs exact edges or bits of four circuit steps;
  bytes reach DR about 0.4 ms after their stop bit.
- Examples close to or below real time on a 2026 laptop: 26 (LED matrix,
  0.4x), 24 and 15 (about 1x), 23 (1.2x), 44 with `loopback` (0.7x, the
  firmware's endless echo); listed in the user guide.

## Resuming in a new session

- **Owner:** writes in Portuguese; repository content stays in English. Asks
  for token economy: no unnecessary tests or packages. Ask before cutting a
  release; PRs may be squash-merged once `Build (Linux)` and `Build (Windows)`
  pass.
- **Local folder:** `D:\03_Projects\01_Actives\SimNodus_project`, a Git clone
  on `main`, in sync with GitHub. `handoff/` and `START_HERE.md` are local
  only.
- **Toolchain (owner's laptop):** VS 18 Build Tools (MSVC 14.51), Qt 6.11.1
  in `C:\Qt\6.11.1\msvc2022_64`, CMake/Ninja from the Build Tools. Run
  commands in a developer shell (`vcvars64.bat`; it needs
  `C:\Program Files (x86)\Microsoft Visual Studio\Installer` on `PATH`).
  Firmware is built with the GNU Tools for STM32 14.3.rel1 inside the owner's
  STM32CubeIDE 2.1.1 (`python tools/build_firmware.py` finds it; `hal_clock`
  also needs STM32CubeF1 1.8.7 in `~/STM32Cube/Repository`).
- **AVR (E-10):**
  - avr-gdb 7.8 is not in the Arduino tools; it comes with Microchip
    Studio 7 (`C:\Program Files (x86)\Atmel\Studio\7.0\toolchain\avr8\avr8-gnu-toolchain\bin`)
    and MPLAB XC8 2.36 (`C:\Program Files\Microchip\xc8\v2.36\avr\bin`).
    `simnodus-emu --avr atmega328p file.elf --gdb 3333` serves it without
    the window.
  - avr-gcc 7.3.0 and avr-libc 2.0.0 come from the Arduino AVR core 1.8.8
    of `build/tools/arduino-cli` (its data folder is `D:\data`), with avrdude
    8.0.0 next to them.
  - `python tools/build_avr_firmware.py` rebuilds `examples/firmware/avr_*`
    reproducibly; `python tools/generate_avr_parts.py` regenerates the chip
    and Crystal parts.
  - The differential oracle is avr8js 0.21.1 in `build/tools/avr8js`
    (`tests/experiments/avr-differential/README.md`).
  - `simnodus-emu --avr atmega8 file.elf|.hex` runs firmware without the
    circuit.
- **MCP for this agent:** the user-scope `simnodus` server points to
  `C:\Program Files\SimNodus\simnodus-cli.exe mcp --window` (the installed
  0.13.0; re-registered on 2026-11-05 after the old 0.7.0-dev folder was
  deleted). Its calls need the window open with Tools > Allow External
  Control.
- **Intermittent tests:** `engine-ngspice` (ngspice "cannot recover") and
  `gui-smoke` sometimes fail under parallel load, on CI too; they pass when
  run again or on their own.
- **Build and test:** `python tools/fetch_backends.py` (once), then
  `cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_PREFIX_PATH=C:/Qt/6.11.1/msvc2022_64`, `cmake --build build/dev`,
  `ctest --test-dir build/dev -j 8` (about 3 min),
  `python tools/check_repository.py`. GUI test executables print nothing to
  the console; use `-o file.txt,txt` and `QT_QPA_PLATFORM=offscreen`, with
  `build/deps/ngspice-runtime` on `PATH`.
- **Test package for the owner:** `python tools/package_windows.py
  --build-dir build/dev` writes `dist/SimNodus-<version>-windows-x64.zip`
  and runs the packaged `--check-engine` and `--smoke-test`.
- **Preview package:** after `cmake --build build/release`,
  `package_windows.py --build-dir build/release --windeployqt
  C:/Qt/6.11.1/msvc2022_64/bin/windeployqt.exe --output <folder>`, then copy
  the zip to `dist/SimNodus-<next>-preview-<date>-windows-x64.zip` (the folder
  inside keeps the CMake version). Its checks do not run the ESP32-C3: open
  example 48 with the packaged `simnodus-cli exec` and `sim.read` (chip texts
  under `displays`).
- **ESP32-C3 tools (under `build/`, not in Git):** ESP-IDF v5.5.2 in
  `build/esp-idf` with `IDF_TOOLS_PATH=build/espressif`; build an app from a
  `.bat` that clears `MSYSTEM`, calls `export.bat`, then `idf.py set-target
  esp32c3`, `idf.py build`, `idf.py merge-bin` (the merged image is in
  `build/merged.bin`). `arduino-cli` 1.5.1 in `build/tools/arduino-cli` with
  its `arduino-cli.yaml` (Arduino-ESP32 3.3.12; images are LGPL, so test
  them by hand and do not commit them). `simnodus-emu --esp32c3 image.bin
  --usb "text\r@ms" --trace-io` runs an image alone and traces register
  accesses; `--strap 0x4` starts the ROM's download mode and `--link
  usb=tcp:4002` (or `uart0=`) links a port to a program in real time, so
  `--trace-io` follows an esptool session register by register. esptool
  4.12 is `build/espressif/python_env/idf5.5_py3.11_env/Scripts/esptool.exe`
  (`--port rfc2217://localhost:4000`). The owner tests the links with
  Eterlogic's virtual port pair and a Thonny build with RFC 2217
  (https://github.com/RicardoKers/Thonny-RFC2217). The Linux CI's GCC errors show earlier with
  `build/tools/riscv32-esp-elf/bin/riscv32-esp-elf-g++ -fsyntax-only
  -std=c++20 -Wall -Wextra -Wpedantic -Werror -Isrc -Ithird_party`.
- **Example projects** are built with `simnodus-cli exec` scripts
  (`hello` with `"directory": "examples/<NN_Category>"`, `component.add`,
  `wire.connect`, `label.add`, `probe.add`, `circuit.check`,
  `project.save`; delete the `.snx.bak`); every example needs a probe; a
  firmware path is `../firmware/...`. `view.export` in a window started with
  `--control` (offscreen: `QT_QPA_PLATFORM=offscreen`,
  `QT_QPA_FONTDIR=C:\Windows\Fonts`, `SIMNODUS_CONTROL_NAME` set) gives a
  PNG to check a layout.
- **Release:** `build/release` is configured with `-DSIMNODUS_VERSION_SUFFIX=`
  (empty; `main` stays `dev`); bump the version in CMake first, build,
  `package_windows.py --build-dir build/release --installer` (Inno Setup 6,
  `winget install JRSoftware.InnoSetup`), run `tools/examples_pass.py` and
  `tools/examples_gui_pass.py --qt-bin C:/Qt/6.11.1/msvc2022_64/bin` on
  `build/release`, date the CHANGELOG section, tag `vX.Y.Z`,
  `gh release create` with the zip and the setup.exe.
- **User guides:** `docs/user/pt-BR` translates QUICK_START, USER_GUIDE and
  MICROCONTROLLER; a change to one of them includes the same change in the
  translation and its new source hash (`check_repository.py` prints it).
- **Generated parts:** the library JSON of logic, storage, display, timer,
  converter, regulator, sensor, logic chip, motion, power/interface, I/O, solar, battery and BLDC parts comes from `tools/generate_*_parts.py`;
  edit the generator and rerun it, not the JSON.
- **Pitfalls met so far:** ninja kept stale objects in `build/dev`
  (header changes not seen: 0 recorded dependencies, then heap corruption in
  the tests) because some objects had been compiled where cl's Portuguese
  "Observação: incluindo arquivo:" did not match the prefix in
  `rules.ninja`; build from a cmd shell with vcvars (code page 850), and if
  `ninja -t deps <obj>` shows `#deps 0`, rebuild with `--clean-first`. Qt 6.4's moc (Linux CI) cannot parse C++20
  standard headers, so Q_OBJECT headers include project headers only under
  `#ifndef Q_MOC_RUN`; GCC treats missing aggregate initializers and implicit
  `[=]` captures as errors (check firmware-side code with
  `arm-none-eabi-g++ -fsyntax-only`); never delete a widget inside its own
  signal (defer with `QTimer::singleShot(0, ...)`); offscreen GUI tests must
  send mouse-move events explicitly; connect to a child widget only after it
  is created (a `connect` with a null sender fails silently: this was the
  0 V marker bug); compare the event stream with what the circuit reads
  before blaming a backend.
