# Backlog

Revision 2 — 2026-10-14. Tasks for the rebuilt product. IDs from SN-100 upward;
the previous backlog (SN-001..SN-045) is archived in
[archive/2026-10-legacy/BACKLOG.md](../archive/2026-10-legacy/BACKLOG.md).
Status: `todo`, `doing`, `done`. A task is `done` only when its check passes.

## Phase 0 — Reset (until 2026-10-16)

| ID | Task | Check | Status |
|---|---|---|---|
| SN-100 | New requirements, UI spec, architecture, roadmap, ADRs 0079–0081, archive of legacy planning | Owner review; repository checker passes | done |
| SN-101 | Move previous product code (`src/`, `apps/`, related tests) to `legacy/`, keep backend experiments; simplified CMake and CI | Clean configure/build on Linux; CI green | done |
| SN-102 | Application skeleton: main window with three resizable/collapsible columns, analyzer window, settings persistence, empty canvas with grid/zoom/pan | Runs on Linux (offscreen smoke test) and Windows | done |
| SN-103 | Spike S1 — continuous ngspice run: pacing in the data callback, external sources for controls, memory growth and segmented restart with initial conditions | Report with measured memory/speed; recommendation recorded in ADR 0080 | done |
| SN-104 | Spike S2 — ngspice on Windows: runtime loading of the bundled DLL, version 47 vs Linux distribution version | Same netlist gives same result on both | done |

## Phase 1 — Analog interactive editor, release 0.1 (until 2026-10-30)

| ID | Task | Requirements | Status |
|---|---|---|---|
| SN-110 | Document model with stable IDs and edit commands; unit tests | UI-08, PRJ-01 | done |
| SN-111 | Library format, loader and component set A symbols/templates | PRJ-04, SIM-06, UI-04 | done |
| SN-112 | Canvas: place, select, move, rotate, mirror, delete, copy/paste, undo/redo | UI-05, UI-08, UI-09, UI-11 | done |
| SN-113 | Wiring with orthogonal routing, junctions, attachment on move, net labels, ground | UI-06, UI-07 | done |
| SN-114 | Properties panel with engineering notation and validation | UI-10 | done |
| SN-115 | `.snx` save/open, recent files, backup, examples menu | PRJ-01..03, UI-15 | done |
| SN-116 | Connectivity, pre-run checks and SPICE generation with golden tests | SIM-05 | done |
| SN-117 | ngspice engine wrapper (runtime load, callbacks, errors) | SIM-04 | done |
| SN-118 | Interactive run: pacing, speed factor, controls, bounded memory, status | SIM-01, SIM-02, INT-01, UI-13 | done |
| SN-119 | Interactive components and live rendering (switches, button, pot, LED, meters, tooltips, live values) | INT-02..05 | done |
| SN-120 | Signal Analyzer scope: channels, roll/trigger, zoom, cursors, measurements, CSV/PNG | AN-01..06, AN-09 | done |
| SN-121 | Transient mode and settings dialog | SIM-03 | done |
| SN-122 | Messages panel, diagnostics with locate | UI-12, SIM-05 | done |
| SN-123 | Windows package 0.1 (zip with Qt runtime and ngspice), quick-start guide, 4–6 analog examples | NF-02 | done |

## Phase 2 — MCU GPIO, release 0.2 (until 2026-11-13; released 2026-10-18)

| ID | Task | Requirements | Status |
|---|---|---|---|
| SN-130 | Renode engine wrapper (Linux and Windows, pinned 1.16.1), process lifecycle, time control | MCU-02 | done |
| SN-131 | Blue Pill component, board profile, ELF selection/reload, pin state display | MCU-01, INT-06 | done |
| SN-132 | Coupler: lockstep quantum, GPIO output electrical model into ngspice | MCU-02, MCU-03 | done |
| SN-133 | GPIO input with Schmitt thresholds and EXTI | MCU-04 | done |
| SN-134 | UART terminal | MCU-05, AN-08 | done |
| SN-135 | Logic lanes in the analyzer | AN-07 | done |
| SN-136 | Lesson 1 and 2 example projects with firmware source | — | done |
| SN-137 | Clock model: RCC ready flags (HSE, PLL, SWS) and SysTick/CPU speed following the configured clock, so STM32CubeIDE HAL projects run | MCU-01, MCU-08 | done |

## Emulator track — own STM32 emulator (parallel, from 2026-10-16)

Plan, gates and decisions: [MCU_EMULATOR_PLAN.md](MCU_EMULATOR_PLAN.md);
design: [MCU_EMULATOR.md](../architecture/MCU_EMULATOR.md); [ADR 0089](../decisions/0089-own-stm32-emulator.md) (proposed).

| ID | Task | Milestone / gate | Requirements | Status |
|---|---|---|---|---|
| SN-170 | Experiment E-07: prototype emulator (`src/emu`, CLI, Thumb-2 core, exceptions, tier-1 devices), differential tests against Renode and QEMU, benchmark | N0 / G0a, G0b (met 10-15, D0) | MCU-11 | done |
| SN-186 | Spike E-07b: fast edges into the analog engine (breakpoints, rise times, logic-only nets) with a synthetic edge stream | N2 start (was N0; not run before D0) | MCU-10 | postponed 2026-10-25 (PWM part answered by SN-176 / ADR 0091; serial frames remain; the owner has no lesson that needs them — revisit for a serial frame on the scope or a serial module on RX) |
| SN-171 | Extract the `McuBackend` interface in nanoseconds with `analog_at`; current runner becomes `RenodeMcuRunner` | N1 / G1 | MCU-11 | done (analog input as `set_analog`, ADR 0092) |
| SN-172 | `NativeMcuRunner` and engine selection per board profile, with a settings override | N1 / G1 | MCU-11 | done (runner and diagnostics in Messages; the engine selection went with Renode, SN-183) |
| SN-173 | MCU tests on both engines plus native-only timing assertions; deterministic window coupling; measured `L` | N1 / G1 | MCU-02 | done |
| SN-174 | Packaging, MICROCONTROLLER.md per engine, owner test build | N1 / G1 | MCU-09 | done (owner tried the build on 2026-10-15) |
| SN-175 | Nanosecond MCU times in the session; USART frames on TX and RX sampling | N2 / G2 | MCU-10 | done 2026-10-18 (TX frames, board-to-board links; RX from the circuit not sampled) |
| SN-176 | Firmware edges into the circuit (PWM averages) | N2 / G2 | MCU-10 | done: step-averaged drive (ADR 0091); breakpoints measured, not taken |
| SN-177 | TIM1–4 with PWM on the pins | N3 / G3 | MCU-07 | done (example 13) |
| SN-178 | ADC1–2 with conservative synchronization to the circuit | N3 / G3 | MCU-06 | done (ADR 0092, example 14) |
| SN-179 | DMA1 as needed by HAL ADC+DMA and UART+DMA | N3 / G3 | MCU-06 | done (example 15, HAL project; owner's own CubeMX ADC+DMA project matched the board on 2026-10-25) |
| SN-187 | IWDG, WWDG, CRC, RTC/BKP (`src/emu/stm32f1_system.*`, HAL example 24) | after the freeze | — | done 2026-10-19 |
| SN-203 | Digital devices on the board's nets, hybrid coupling (ADR 0102): `src/devices`, `DeviceBus`, device pins into the circuit and the logic lanes; first device 74HC595 (example 25, bit-banged) | after 0.5 | MCU-10 | done 2026-10-19 |
| SN-204 | SPI1–2 master (`src/emu/stm32f1_spi.*`), MAX7219, 8x8 LED matrix and 4-digit 7-segment display parts, LED glow averaged over 20 ms, device events inside the machine's run (example 26) | after 0.5 | — | done 2026-10-19 |
| SN-205 | I2C1–2 master (`src/emu/stm32f1_i2c.*`), 24C02, LM75 and PCF8574, chip pins read from the circuit on nets without a board pin (example 27) | after 0.5 | — | done 2026-10-19 |
| SN-207 | Owner's test of the 0.6 preview: halo repaint, MAX7219 rows at low intensity, live LM75 temperature | after 0.5 | — | done 2026-10-20 |
| SN-208 | Memory viewer: see, save and load the contents of memory chips (24C02 now; parallel RAM and ROM later) | after 0.5 | — | done |
| SN-209 | Adjustable voltage and current sources (lower and upper limit, turned while running) and controlled sources VCVS, VCCS, CCCS, CCVS (example 29) | after 0.6 | — | done 2026-10-20 |
| SN-210 | 4x4 matrix keypad: keys pressed with the mouse while running, rows and columns connected like the real keypad | after 0.6 | — | done 2026-10-20 (example 30) |
| SN-211 | A/D and D/A converters with 4, 8, 10 and 12 bits (ideal, behavioral, with a reference input) | after 0.6 | — | done 2026-10-20 (example 31) |
| SN-212 | Parallel ROM and RAM chips of several sizes in C++, working with or without a board, contents in the Memory Viewer (ROM from a .bin/.hex file) | after 0.6 | — | done 2026-10-20 (ADR 0103, examples 32, 33) |
| SN-213 | 555 timer, behavioral, with the chip's pins; astable and monostable example | after 0.7 | — | done 2026-10-25 (example 34; passed the owner's test) |
| SN-214 | Generic subcircuit part: any vendor `.subckt` from the model folders as a box with one pin per port, named from the file's comments; a warning that models with internal state may not carry it across segments | after 0.7 | — | done 2026-10-25 (example 35; the owner placed and ran a vendor 555 model) |
| SN-206 | HD44780 character LCD (rows and columns as properties, 8- and 4-bit, busy flag), its text on the schematic (`screen` in part definitions), behind a PCF8574 in example 28 | after 0.5 | — | done 2026-10-19 |
| SN-188 | Revisit the interactive segment length (ADR 0080): ngspice keeps about 0.7 KB (analog example) to 2 KB (Blue Pill circuit) per segment restart; example 07 for one hour grew 7.5 MB with 1 s segments and stayed flat with 10 s segments, which also ran 2.9x instead of 1.8x real time but used 24 MB more | G1 finding | SIM-02 | done 2026-10-16: re-measured, no change (segment length no longer affects speed; 1 s kept) |
| SN-180 | GDB server and whole-simulation pause | N4 / G4 | MCU-08 | done (owner's STM32CubeIDE test 2026-10-18; load like an ST-LINK; watchpoints) |
| SN-181 | Cortex-M3 cycle model validated on the owner's board | N5 / G5 | — | done 2026-10-25 (29 of 30 board measurements within 5 %; default on, setting in Simulate > Settings) |
| SN-182 | Chip component and board profiles that reference it | N6 | PRJ-06 | todo |
| SN-183 | ADR: keep or remove Renode (D4) | N7 | — | done 2026-10-18: removed (owner's decision, ADR 0094) |
| SN-184 | Cortex-M4F core variant (DSP, FPU) | N8 | — | todo |
| SN-185 | STM32F407 peripherals and board | N8 | — | todo |

## Phase 3 — ADC, PWM, components B, release 0.3 (until 2026-11-27)

| ID | Task | Requirements | Status |
|---|---|---|---|
| SN-140 | ADC through the owned F103 model with circuit voltages | MCU-06 | superseded by SN-178 (ADR 0090) |
| SN-141 | Timer/PWM audit of Renode STM32F1 model and support | MCU-07 | superseded by SN-177 (ADR 0090) |
| SN-142 | Component set B | SIM-07 | done 2026-10-18 (logic gates in SN-191) |
| SN-189 | Scope: vertical scale on the left for the selected trace, a 0 V marker per trace, and a vertical offset per trace to move it up and down (owner's request, 2026-10-18) | AN-02 | done 2026-10-18 |
| SN-190 | Export selected digital signals to VCD: *Export VCD...* in the Logic tab writes the checked lanes (MCU pins and probe lanes) as IEEE 1364 VCD, 1 ns timescale, initial values in `$dumpvars`, then only value changes, over the retained history. Owner's request 2026-10-18 | AN-10 | done 2026-10-18 (unit and live GUI tests; the owner decoded a USART capture in PulseView) |
| SN-143 | Lesson 3 example | — | done (example 16, `lesson3_adc_uart.md`) |
| SN-191 | Logic gates (rest of component set B): gates for digital circuits next to the Blue Pill; first in the owner's order 2026-10-18 | SIM-07 | done 2026-10-18: NOT, AND, NAND, OR, NOR, XOR as behavioral 74HC-style gates on a hidden supply VDD (5 V default), example 17 (half adder) |
| SN-192 | USART RX sampled from the circuit (start bit, data bits at the configured baud rate) so that any source driving the RX pin is received, not only another board's link; second in the owner's order 2026-10-18 | MCU-10 | done 2026-10-18: frames decoded from edge times at the bit centers, FE and PE; needs exact edges or bits of four steps; fixed exact edges with two boards (no convergence) |
| SN-193 | Text notes on the schematic: Place > Text Note (`T`), multi-line text, edit by double-click or in Properties, move, copy, undo; `notes` in `.snx`; not part of the netlist. Owner's request 2026-10-18 | UI-17 | done 2026-10-18 (example 17 has a note) |
| SN-194 | Model variants of basic parts: `model` parameter (NPN, PNP, NMOS, PMOS, diode), built-in approximations in `basic_models.lib`, user models folder (Tools > Open Models Folder), chosen user models copied into the project; KiCad-Spice-Library not bundled (per-file vendor terms). Owner's request 2026-10-18 | PRJ-07 | done 2026-10-18 (ADR 0095) |
| SN-195 | Potentiometer wiper position on the symbol: the arrow moves along the body with the position (parameter, or the live control while running) and the percentage is shown next to it; `interactive.wiper` in the library. Owner's request 2026-10-18 | UI-18 | done 2026-10-18 |
| SN-196 | Buses with splitters like hneemann's *Digital*: Bus (`B`) and Splitter (`S`) tools; bit pins are labels named after the bus (`D0`...); renaming a bus renames its splitters; presentation only, same netlist; example 18. Owner's request 2026-10-18 | UI-19 | done 2026-10-18 (ADR 0096) |
| SN-197 | Teaching models: *Diode (fixed drop)* with Vf, *NPN/PNP transistor (simple)* with beta, Vbe and Vce(sat), category *Simplified models*; beta shown as "β=100". Owner's request 2026-10-18 | SIM-10 | done 2026-10-18 |
| SN-198 | Diode kinds: *Schottky diode* (hooked bar) and *Germanium diode* (marked Ge) with their models (1N5819, BAT54, 1N5822; 1N34A, 1N60); models carry the file's `type=`, so vendor diode libraries sort themselves; example 19. Owner's request 2026-10-18 | SIM-11 | done 2026-10-18 |
| SN-199 | Digital storage parts: measured that XSPICE `d_dff` takes `ic` but sees an edge when a segment starts with the clock high (ADR 0099); behavioral D/SR latches, D/JK/T flip-flops, 4-bit counter and shift register with their state in capacitors; optional pins; example 21. Owner's request 2026-10-18 | SIM-12 | done 2026-10-19 |
| SN-200 | Blocks drawn by the user: *Block port* part (name, side), Place > Block copies a project into the project as `block:<name>` with a rectangle made from the ports; the netlist puts the circuit in place (`U1.R1`, nets around it keep their names, capacitors carried across segments); double-click opens the block's file, *Update* reads it again, opening a project offers to update changed copies; copy/paste carries blocks; format version 2; example 20. Owner's choice 2026-10-18 ("Arquivo próprio") | PRJ-06 | done 2026-10-19 |
| SN-201 | Regulators and references: *Voltage regulator (78xx)* (Vout, dropout, current limit, quiescent current), *Low-dropout regulator (LDO)* (3.3 V, 1117), *Adjustable regulator (LM317)*, *Shunt reference (TL431)*; behavioral, input current = load current; example 22; every analog example now runs in an interactive session test. Owner's request 2026-10-19 | SIM-07 | done 2026-10-19 |
| SN-202 | 7-segment display (common cathode and common anode, decimal point): seven LED segments drawn as bars that light with their own current (one glow per segment, not one per part as today); an example with a counter and a decoder or a Blue Pill driving it. Mentioned as a set-B candidate on 2026-10-16 but never started; owner's question 2026-10-19 | SIM-07 | done 2026-10-19 (displays CC/CA with real pinout, 4511/7447 with all pins and power, hex decoders, decade counter, example 23) |

## Phase 4 — Debugging and packaging, release 0.4 (until 2026-12-11)

| ID | Task | Requirements | Status |
|---|---|---|---|
| SN-150 | CubeIDE/GDB debugging with the cancellable Renode build | MCU-08 | dropped: debugging runs on the own emulator (SN-180); Renode removed (ADR 0094) |
| SN-151 | Engine in a child process: `simnodus-engine`, state mirrored by `RemoteSession`, crash test (ADR 0101) | SIM-08 | done 2026-10-19 |
| SN-152 | Windows installer (Inno Setup, ADR 0100): per user or all users, Start menu, `.snx` association, uninstaller, pt-BR dialogs; `package_windows.py --installer` checks a silent install. Tested by the owner in a clean VM | NF-02 | done 2026-10-19 |
| SN-153 | pt-BR translation: 650 texts of the interface and the component library, Tools > Language (system, English, Português), `tools/update_translations.py`, repository check for untranslated entries | UI-16 | done 2026-10-19 |
| SN-154 | User guide (`docs/user/USER_GUIDE.md`, Help > User Guide, packaged as USER-GUIDE.md) with known limitations; shorter quick start | MCU-09 | done 2026-10-19 |

## Connectivity — AI agents and external I/O (from 2026-10-25)

Owner's priority 2026-10-25: agents first, the virtual plant afterwards
([ADR 0104](../decisions/0104-external-control-and-io.md)).

| ID | Task | Status |
|---|---|---|
| SN-215 | JSON command vocabulary (`src/automation`) and `simnodus-cli` (one-shot commands, `serve`, `exec`); `Session::pause_at` (engine protocol 8); `docs/user/AUTOMATION.md`; packaged | done 2026-10-25 |
| SN-216 | Control channel in the desktop application: local endpoint off by default, the same commands, edits on the canvas and in the undo history, pacing and highlights for recorded tutorials (an agent builds a circuit step by step on screen); `simnodus-cli connect`, Tools > Allow External Control, `--control`, `view.*` commands | done 2026-10-25 |
| SN-217 | MCP server over the same commands (`simnodus-cli mcp [--window]`, stdio), for Claude Code, Codex and other agents | done 2026-10-25 |
| SN-218 | External I/O for the virtual plants: bit and word input/output parts with a literal address (`%IX0.10`), polarity, word scale 0–1000 ↔ 0–3.3 V by default (a parameter); TCP link with one JSON object per line (host, port, 20 ms period), active only in projects with such parts; safe outputs sent on stop and pause | done 2026-10-25 |

## Component library expansion (from 2026-10-26)

Owner's request of 2026-10-26: let students simulate almost every part of
their automation projects. Batches, each with parts, examples, guide and
translation; the order may change with the owner's lessons.

| ID | Task | Status |
|---|---|---|
| SN-219 | Save a project with its firmware: File > Save with Firmware copies each board's `.elf` and memory contents files into `<name>_files` next to the `.snx` with relative paths, so a student's project runs on the teacher's PC; `project.save` with `"with_files": true`; saving elsewhere keeps relative paths in the CLI too | done 2026-10-26 |
| SN-220 | Placement shortcuts: V voltage source, I current source, Shift+V voltmeter, Shift+I ammeter | done 2026-10-26 |
| SN-221 | Sensors and transducers in SPICE, the measured quantity dragged while running: LM35, NTC 10 kΩ, PT100, type K thermocouple, LDR, BPW34, ACS712, load cell (bridge), A3144, PC817, solenoid (current and plunger travel); `tools/generate_sensor_parts.py`, example 36; potentiometers on a quantity (°C, lux, mT; logarithmic for light) | done 2026-10-26 |
| SN-222 | Logic chips in DIP packages with VCC and GND pins (no supply, no output): 74HC00/02/04/08/14/32/86, 74HC138, 74HC157, 74HC245, 74HC74 (behavioral SPICE); 74HC161, 74HC193, 74HC165, CD4017 (digital devices); the 74HC595 already exists as a chip for microcontrollers; `tools/generate_logic_chip_parts.py`, example 37 | done 2026-10-26 |
| SN-223 | I2C chips: BMP280, MPU6050, DS3231, TCS34725, SSD1306 OLED (pixels on the schematic: pixel screens in the library, `screen.pixels`); firmware `hal_i2c_oled`, example 38 | done 2026-10-26 |
| SN-224 | SPI chips: MCP3208 (inputs read from the circuit: `device.analog_pins`), MCP41010 (a resistance in the circuit: `device.internal_pins`), W25Q32 (Memory Viewer, large memories copied at most every 0.2 s), microSD card (SPI mode, an image file), HX711 with the load cell; firmware `hal_spi_sensors`, example 39 | done 2026-10-26 |
| SN-225 | Timed one-wire protocols: DS18B20 (1-Wire, search ROM), DHT22/DHT11, HC-SR04 (distance set while running), WS2812B strip (colors on the schematic); device events scheduled from an input now stop the core on time; firmware `hal_onewire_sensors`, example 40 | done 2026-10-26 |
| SN-226 | Motion: hobby servo (angle from the pulse width, horn drawn), bipolar and 28BYJ-48 steppers, ULN2003, rotary encoder (the push switch stays a separate button), L298 dual H-bridge; `tools/generate_motion_parts.py`, firmware `hal_motion`, example 41 | done 2026-10-26 |
| SN-227 | Power and interface: LM2596 buck regulator (averaged; chip and adjustable module), TL494 PWM controller, MAX485, MAX232; `tools/generate_interface_parts.py` | done 2026-10-26 |
| SN-228 | Sound: active and passive buzzers heard through the computer's speakers (Windows, winmm; the owner's choice of 2026-10-26: no Qt Multimedia); firmware `hal_buzzer`, example 42 | done 2026-10-26 |
| SN-229 | Parts for automation lessons chosen by the owner on 2026-10-26: inductive proximity sensors NPN/PNP 24 V, 4–20 mA transmitter, HC-SR501 PIR, IRLZ44N; example 43 (the ULN2003 came with SN-226) | done 2026-10-26 |
| SN-230 | HC-05 Bluetooth serial module: a device with the AT mode and a port in the UART terminal standing for the phone, then two modules paired (design discussed 2026-10-26; postponed by the owner) | todo |
| SN-231 | Recorded videos: `view.fit` with a grid `area` and a canvas `region` (the owner's videos repository frames the circuit left of the Signal Analyzer) | done 2026-10-26 |
| SN-232 | New values of ngspice parts (a resistor) apply at once in an interactive run: a new segment from the present state when the netlist keeps its topology (`netlist::same_topology`); found in the owner's video test | done 2026-10-26 |
| SN-233 | Autoscale puts 0 V at the same height for the channels of one unit (owner's request from the video test: more didactic) | done 2026-10-26 |
| SN-234 | Signal Analyzer under external control (videos request 2026-10-27, item 1): `analyzer.set` (tab, timebase, mode, trigger, cursors, selected channel, per channel visibility/scale/offset, Logic lanes and threshold, side panel, stopped display, time window) and `analyzer.autoscale` | done 2026-10-27 |
| SN-235 | Automatic scale per channel (videos request, item 2): a channel without range takes its unit's scale (1 V/div by default), Auto scales follow a signal that leaves the screen, channel settings kept in the next run | done 2026-10-27 |
| SN-236 | Time zoom while paused (owner's request 2026-10-27): the wheel zooms and dragging pans the retained history on the scope and the Logic lanes while a run is paused or the display is stopped | done 2026-10-27 |
| SN-237 | Serial Port part: a real COM port of the computer on RX, TX and GND of the circuit (TTL 3.3 V or 5 V; baud, data bits, parity and stop bits in the properties; the port's name saved in the project, a message when it is missing; `loopback`; ADR 0105, example 44) | done 2026-10-27 |
| SN-238 | Tutorials show the hand (videos request, item 3): `view.pointer`, `view.keys`, `view.highlight`, `view.locate`, captions placed and sized, `ui.move`/`ui.click`/`ui.drag`/`ui.key`/`ui.type` acting through the real widgets (targets: grid points, pins, parts, toolbar buttons, Components entries, Properties fields, menus, tabs) | done 2026-10-27 |
| SN-239 | Camera and layout for recordings (videos request, item 4): `view.fit` and `view.show` with `ms` (smooth zoom and pan), `view.panels`, `view.font` and `--scale`, `view.dialog` (Keyboard Shortcuts, About, shown without blocking commands); the analyzer without its side panel came with SN-234 | done 2026-10-27 |
| SN-240 | Conveniences for recordings (videos request, item 5): `sim.control` with `over` (a smooth turn), `sim.control` for chips' live values, `project.new` with a `name`; the "Controlled by an agent" status stays in recordings (owner's decision of 2026-10-27) | done 2026-10-27 |
| SN-241 | YouTube channel https://www.youtube.com/@SimNodus in the README with the next release (owner's request 2026-10-27; also the package README and the user guides' help section, next to Discord) | done 2026-11-01 (release 0.13.0) |
| SN-303 | Digital 8x8 LED matrix (owner's request of 2026-11-18). Reason, measured on a student's project (ATmega328P at 1 MHz, two chained MAX7219, two matrices): about 0.35x real time, 1.8x without the matrices; ngspice took about 60 % of the run in Newton iterations (6.9 a step instead of 2.0: each 100 µs step averages a different mix of two 156 µs digit slots, so all 128 LEDs move every step) and 20 % in the matrices' size (128 diodes, 128 0 V sources); no step was cut. A separate part `led_matrix_8x8_digital`, labeled digital on its symbol, with nothing in ngspice: a Qt-free device on the board's nets (ADR 0102/0103); a dot is on while its column (anode) is driven high and its row (cathode) driven low, and shown lit when it was on for at least about 2 % of the last 20 ms (no brightness or intensity; microsecond ghosts while rows switch stay dark); its state as `text()` ("#" and "." per row) for the canvas and `sim.read`; the color parameter only paints. The analog matrix's symbol and pins (SN-304), so one replaces the other in place. Needs: devices without supply or ground pins (a fixed threshold for nets read from the circuit); the bus telling a device whether a net is driven or floating (a row released as an input goes dark; today a floating net keeps its level and devices hear only level changes); no drivers for nets that reach only digital matrices unless probed (SN-283's rule); check warnings for a pin on a net with no digital output (transistors, ULN2003, CD4511, 7447) and in transient runs; an update of ADR 0102. Expected 1.8x to 3x real time on that project; example 69 (0.4x) moves to the digital matrix; device, library, engine and GUI tests; guides and translations | done 2026-11-18: part `led_matrix_8x8_digital` (`tools/generate_display_parts.py`, square dots), device `led_matrix` (`device.powerless`, logic level 2 V), `lights.device`, `Device::wants_drive`/`set_driven`; the student's game 0.35x to 3.7x, example 69 0.35x to 2.1x (`simnodus-cli run`, 2 to 4 s at maximum speed); device, bus, attachment, netlist, check, session (example 69's smiley) and GUI tests; open: a digital 4-digit 7-segment display, the intensity as brightness |
| SN-304 | 8x8 LED matrices placed edge to edge (owner's request of 2026-11-18, with SN-303): pins on two opposite sides, R1-R8 moved from the left to the top, C1-C8 kept at the bottom (turned 90°, as in the student's project, rows on the right and columns on the left, matrices stacked vertically; at 0°, side by side); body 16 grid units, so neighbours keep the 2-unit dot pitch; designator and color on the right; examples 26 and 69 rewired | done 2026-11-18: `tools/generate_display_parts.py`; examples rewired with `simnodus-cli exec`, every pin on the same net as before (`inspect`), check clean; old projects get one "pin is not connected" warning per row pin; guide paragraph in English and pt-BR |
| SN-305 | Examples in folders by category (owner's request of 2026-11-24): `examples/<NN_Category>/` with the shared files (`firmware/`, `memories/`, `blocks/`, `models/`, `data/`, `lessons/`) left in `examples/`; File > Examples with a submenu per folder; tests, tools, packaging and guides follow | done 2026-11-24: seven folders (analog, digital logic, Blue Pill, motors and energy, ESP32-C3, AVR and Arduino, STM32F407), projects name `../firmware/...`, translated submenu titles, examples README grouped; GUI test of the menu |
| SN-306 | Digital input small enough to stack on a chip's pins (2 units apart) and a digital output like it (owner's request of 2026-11-24) | done 2026-11-24: input body 1.6 units high, name beside it, pin unchanged; part `digital_output` (Displays: 1 GΩ, half-level threshold, 0/1 state graphics, lit box); `hidden_ground` so that digital-only circuits need no ground symbol; library, netlist, engine and GUI tests |
| SN-307 | Optocoupler, a 4N25 or a more common one (owner's request of 2026-11-24) | done 2026-11-24: `opto_4n25` and `pc817` (moved from Sensors, same type and pins) in `tools/generate_interface_parts.py`: infrared LED and an NPN phototransistor fed CTR / (BF + 1) of the LED current; CTR 50 % / 100 %; example 74; netlist and engine tests; open: CTR against IF and temperature, the comparison with real chips |
| SN-308 | A small teaching memory of 4 address and 4 data bits (owner's request of 2026-11-24) | done 2026-11-24: part `ram16x4` (Memories, `tools/generate_device_parts.py`), device `ram16x4` (separate D and Q, write while WE is low once armed, words listed on the symbol: `screen.listing`), a level property without supply or ground pins; example 75; fixed the Memory Viewer for the first chip of a group without a board; device, session, library and GUI tests |
| SN-309 | Highlight a net to see everything connected to it (owner's request of 2026-11-24) | done 2026-11-24: View > Highlight Net (H), right-click menu, Esc; anchored on a pin, wire or label ID, so it follows edits; status bar lists the pins; `view.net`; GUI test |
| SN-310 | Export the diagram as SVG and PNG with a light or dark background (owner's request of 2026-11-24) | done 2026-11-24: File > Export Diagram (format, background, PNG size), `diagram_export.cpp` with Qt SVG, `theme::canvas_colors`, `view.export` (refreshes the canvas first); GUI test |
| SN-317 | The analyzer drew half the window at a 1 µs step (owner's report of 2026-12-03, example 02 at 50 ms/div) | done 2026-12-03: `SampleRing::keep_envelope` (lowest and highest of every 250 µs, back to 25 s) for plotted channels only, `Session::plot_samples_since`; measurements, lanes, differences and CSV on the full samples; history line from the run's step; ring and GUI tests; guides in English and pt-BR |

## ESP32-C3 track — own emulator (from 2026-10-28)

Owner's decision of 2026-10-28: unmodified ESP32-C3 firmware, MicroPython
included, on SimNodus's own emulator; Wi-Fi in a second step, Bluetooth not
planned. Plan, criteria and decisions DE0/DE1: [E-08-plan.md](../experiments/E-08-plan.md).
Decision DE1 taken provisionally on 2026-10-28 (ADR 0106): the ESP32-C3 is
integrated as an experimental board until the board comparison (G8b.1).

| ID | Task | Milestone / gate | Status |
|---|---|---|---|
| SN-242 | ROM source and licence for the ESP32-C3 (Espressif's ROM files, a ROM read from a board, or our own ROM functions); pinned ESP-IDF, Arduino-ESP32 and MicroPython versions; reference boards (DevKitM-1, SuperMini) | prerequisite / DE0 | doing: findings recorded and DE0 taken 2026-10-28 (vendor the ROM ELF with SN-244); waits for the owner's boards |
| SN-243 | E-08 core: RV32IMC, Zicsr, machine and user modes, PMP, `wfi`; `riscv-arch-test` and random differential against Espressif's QEMU in ctest; benchmark | G8a | done 2026-10-28: G8a met (90/90 architecture tests, 8 192 random blocks equal to QEMU, 164 and 126 MIPS) |
| SN-244 | E-08 SoC and boot: flash images, flash chip and controller, cache and MMU, ROM, interrupt matrix, SYSTIMER, TIMG and RTC watchdogs, clock calibration, eFuse, memprot, UART0/1, USB-Serial-JTAG, GPIO; ESP-IDF and Arduino images boot unmodified | G8b.1-3, G8b.5-9 | done 2026-10-28 (ESP-IDF examples, Arduino-ESP32 and the official MicroPython image unmodified; GPIO, UART, watchdogs, sleep; every criterion met but the board comparison of G8b.1) |
| SN-245 | E-08 MicroPython (REPL, files kept in the flash file, `main.py` at boot) and report `E-08-results.md` | G8b.4 / DE1 | doing: G8b.4 met 2026-10-28; DE1 taken provisionally 2026-10-28 (ADR 0106); the board comparison (G8b.1) and the report's conclusion wait for the owner's boards |
| SN-246 | Integration: `emu::Machine` interface, chip-independent `NativeMcuRunner`, generalized pin state and pin model, ESP32-C3 board profiles, flash images in projects and Save with Firmware, strapping pins from the circuit | after DE1 | done 2026-10-28: `mcu::McuMachine` with STM32F103 and ESP32-C3 adapters behind `NativeMcuRunner` and `DeviceBus`; ESP32-C3-DevKitM-1 part (experimental), engine protocol 10, ROM in the package, example 45; strapping pins from the circuit not modelled (the image always boots from flash) |
| SN-247 | Lesson peripherals: LEDC, ADC1 with GDMA, I2C0, SPI2, RMT (WS2812), temperature sensor; examples | after SN-246 | done 2026-11-01 (LEDC, one-shot ADC, I2C0, SPI2 with GDMA, RMT on 2026-10-28, examples 45-48; continuous ADC with GDMA and the temperature sensor with the board's Chip temperature, example 49) |
| SN-248 | MicroPython workflow: project files into the flash filesystem, console for Thonny and `mpremote`, user guide (English and pt-BR) | after SN-246 and SN-252 | done 2026-11-01 (console through SN-252; the flash the firmware writes is kept in `<designator>-flash.bin` like uploads, so files copied with Thonny or mpremote stay; guide section *MicroPython's files*; the owner checked it with Thonny on the preview) |
| SN-249 | GDB server for RISC-V | after SN-246 | done 2026-11-01 (riscv32-esp-elf-gdb 16.3 on ESP-IDF's blink: breakpoints, backtrace, next, watchpoint, detach; the session test halts the circuit with the firmware) |
| SN-250 | Experiment E-09, Wi-Fi: MAC model for the unmodified Wi-Fi libraries, virtual access point (SSID, open then WPA2-PSK), DHCP/DNS, NAT gateway on the computer's sockets (enabled per project), port forwarding; its own plan first | phase 2 | done 2026-11-06: E-09 SN-264..SN-269 ([results](../experiments/E-09-results.md)); the Wi-Fi ships experimental, decision DE9 and the board comparisons (G9b.2, G9b.3, G9c.3) wait for the owner |
| SN-264 | E-09 prerequisites: pinned Wi-Fi test images (ESP-IDF v5.5.2, Arduino-ESP32 3.3.12, MicroPython v1.29.0), licences of the reverse-engineering sources, crypto and TCP/IP library choices (DE9b), network policy (DE9c) | before code | done 2026-11-05: eight images (six ESP-IDF examples, two Arduino sketches) and three MicroPython scripts in `tests/experiments/esp32c3`; all stop in the PHY's full calibration; own crypto and lwIP (DE9b), gateway off by default with a first-run confirmation (DE9c) |
| SN-265 | E-09 PHY and RF start-up: analog I2C master, FE/FE2, BB/NRX, power detector, calibration read-backs | G9a | done 2026-11-05: the station starts on ESP-IDF, Arduino and MicroPython (full calibration, then the stored one on the next boot); scans find no AP yet; five status bits modelled ([results](../experiments/E-09-results.md)) |
| SN-266 | E-09 MAC core: TX slots, RX DMA, interrupts, TSF, ACK and retry, radio medium with channels, pcap export | G9a | done 2026-11-05: TX queues, RX descriptors, interrupts, the channel from the RF PLL, ACK timeout for frames nobody acknowledges; `WifiAir` with beacons and probe responses; the ESP-IDF and MicroPython scans find the AP; `simnodus-emu --wifi-ap/--wifi-log/--wifi-pcap`; TSF and power events left for SN-267 |
| SN-267 | E-09 virtual access point: open and WPA2-PSK (CCMP key slots), DHCP, DNS, reason codes, AP settings in the project | G9b | done 2026-11-06: open and WPA2-PSK networks (authentication, association, the 4-way handshake with our own crypto, hardware CCMP in the MAC model, the AES accelerator, reason 15 after a wrong passphrase); `WifiNetwork` with DHCP, ARP, ping and a DNS stub; ESP-IDF, Arduino and MicroPython get 192.168.4.2; the AP's settings in a project move to SN-269 |
| SN-268 | E-09 NAT gateway and port forwarding (off by default, per project), several boards on one AP | G9c, G9d | done 2026-11-06: `WifiGateway` with lwIP 2.2.1 (vendored, unmodified) behind a NAT, UDP and DNS through the computer, `host.simnodus` = 192.168.4.254 → 127.0.0.1, forwarded ports on 127.0.0.1; HTTP to the computer, NTP over the internet and curl to a board's server checked; `simnodus-emu --wifi-gateway/--wifi-forward`; several boards on one air move to SN-269 |
| SN-269 | E-09 integration and report: GUI and `wifi.*` commands, examples, user guides (English and pt-BR), `E-09-results.md`, decision DE9 | G9e / DE9 | done 2026-11-06: the network in the engine (project settings, shared air across runner threads, relay between stations, a MAC per board), Simulate > Wi-Fi Network..., the first-run confirmation of the gateway (DE9c), `settings.set wifi_*` and `allow_network`, example 60 (web server), guides in English and pt-BR, gate review; DE9 waits for the owner |
| SN-270 | ESP32-C3 uploads through UART0 slow and failing midway (owner's Arduino IDE test, 2026-11-08) | after SN-253 | done 2026-11-08: SYSCLK_CONF.CLK_XTAL_FREQ read 0, so the esptool stub's CHANGE_BAUDRATE left UART0 at 115200 baud; now 40 MHz and read-only; 921600 through a virtual pair: about 5 s per upload, 10 in a row; test in `emu-esp32c3` |
| SN-251 | ESP32 (Xtensa LX6, two cores, DevKit V1): revisit after the ESP32-C3 track | later | todo |
| SN-252 | Board USB connector to the computer, data (planned with the owner 2026-10-29): a board property "USB connector → computer" (none, COM port, TCP with RFC 2217) on the board's USB channel (DevKitM-1: UART0 through the USB-UART bridge; SuperMini: USB Serial/JTAG). COM port mode opens one end of a virtual port pair the user installs (com0com, VSPE), reusing SN-237's port code; TCP mode needs no driver (esptool and pyserial open `rfc2217://localhost:port`) and comes in this task too (owner 2026-10-29); the terminal shows the link and keeps the traffic. No USB protocol is simulated. Done when Arduino's Serial Monitor, Thonny, `mpremote` and PuTTY talk to the simulated board; the user guide (English and pt-BR) explains the setup | after SN-246 | done 2026-10-29 (ADR 0107; esptool over RFC 2217 checked; Arduino IDE and Thonny need a virtual port pair, not checked here) |
| SN-253 | Upload through the USB connector: DTR/RTS to EN and GPIO9 (the DevKit's auto-reset circuit) and USB Serial/JTAG's reset sequence; GPIO9 read at reset so the ROM enters download mode; the esptool stub erases and writes the simulated flash; the changed flash reaches the project (Save with Firmware). Done when the Arduino IDE's Upload and `esptool write-flash` work unmodified; risk: esptool timeouts when the simulation runs slower than real time | after SN-252 | done 2026-10-29 (`esptool write-flash` at 921600 baud: hash verified, the new firmware boots; the uploaded flash becomes `<designator>-flash.bin`) |
| SN-254 | ESP32-C3 UART0/UART1 at the pin level: frames bit by bit at the baud rate on the TX pin and sampled on RX (today bytes leave at once), so the Serial Port part (SN-237) and other boards' UARTs talk to the ESP32-C3's pins | after SN-252 | done 2026-10-29 (a Serial Port part in loopback on GPIO21/GPIO20 echoes through an Arduino sketch) |

## AVR track — own emulator (from 2026-11-02)

Owner's request of 2026-11-02: students build projects on Atmel/Microchip AVR
chips. [Feasibility study](../experiments/AVR-feasibility.md); plan, gates
G10a-G10c and decision DE10: [E-10-plan.md](../experiments/E-10-plan.md).
Owner's decisions: the ATmega8 first; Optiboot shipped with the UNO; the
ATmega8, 8A, 32, 32A, 328 and 328P as separate parts.

| ID | Task | Milestone / gate | Status |
|---|---|---|---|
| SN-255 | E-10 prerequisites: pin the datasheets and the instruction set manual, the avr-gcc/avr-libc versions, simavr as a test-only oracle in `build/tools`; collect the owner's course projects | before code | done 2026-11-02 (avr8js installed with the owner's permission; its H flag deviates from the manual in 10 instructions, recorded); results in the plan; owner has no course projects yet, so an owned firmware set covers I/O, ADC, PWM, serial and timers |
| SN-256 | AVRe+ core with exact cycle counts, instruction tests, differential against avr8js, benchmark | G10a | done 2026-11-02: gate G10a met ([results](../experiments/E-10-results.md)); 0 differences on 1 500 blocks, about 120-140 MIPS; five avr8js deviations from the manual found and corrected in the oracle |
| SN-257 | ATmega8 machine (chip table): GPIO, INT0/1, Timer0/1/2, USART (URSEL), EEPROM, WDT, resets, boot section and lock bits; fuses decoded; Intel HEX and ELF (`.fuse`, `.lock`, `.eeprom`); `simnodus-emu --avr atmega8` | G10b | done 2026-11-02: `src/emu/atmega.*`, owned firmware `examples/firmware/avr_*` (blink, button, pwm, serial), `emu-atmega8` covers G10b.1-G10b.7 from the command line ([results](../experiments/E-10-results.md)) |
| SN-258 | Integration: `AvrMachine`, ATmega8-PU and ATmega8A-PU parts (PDIP-28, 5 V pin model), Crystal part, Fuses… dialog (English and pt-BR), EEPROM kept in the project, examples and guides; experimental until the board comparison (G10b.9) | G10b → DE10 | done 2026-11-02: the parts, the Crystal, the EEPROM kept, examples 50 and 51, the guides, the Fuses… dialog and an ELF's fuses written into the project; G10b.9 met 2026-11-04, no longer experimental (DE10, ADR 0108) |
| SN-259 | ATmega8 complete: ADC, analog comparator, SPI, TWI, sleep, Timer2 asynchronous, brown-out from VCC | G10c | done 2026-11-02: ADC and analog comparator (example 52), SPI and TWI masters (example 53), sleep modes, Timer2 asynchronous, VCC/AVCC/AREF from the circuit and brown-out (example 54); gate G10c met except the comparisons with the owner's chip |
| SN-260 | ATmega328/328P: chip tables (registers and vectors mapped onto one machine), PCINT, CKDIV8 and CLKPR, Timer0/2 with two outputs, the watchdog's interrupt, 1.1 V reference and temperature sensor, ADC auto trigger, the extended fuse | after DE10 | done 2026-11-04: `emu-atmega328`, examples 55-57, the parts (experimental until compared with a chip), the Fuses… dialog and the guides |
| SN-263 | ATmega32/32A: port A, Timer0 with a compare output, INT2, the JTAG fuse taking PC2-PC5, the differential ADC with gain, the PDIP-40 part | after SN-260 | done 2026-11-04: `emu-atmega32`, example 59, the parts (experimental until compared with a chip), the Fuses… dialog and the guides |
| SN-261 | Arduino UNO: board, auto-reset from the host link's DTR, Optiboot shipped, upload with the Arduino IDE and avrdude, EEPROM kept | after SN-260 | done 2026-11-04 in the simulator: Optiboot takes an avrdude-style STK500 upload in the tests, the flash and EEPROM are kept, example 58; the Arduino IDE through a virtual port pair waits for the owner's test |
| SN-262 | GDB for AVR with avr-gdb (`AvrTarget`, flash/SRAM/EEPROM address spaces) | after SN-258 | done 2026-11-05 (checked with avr-gdb 7.8 from Microchip Studio 7) |

## Energy and motor control parts (from 2026-11-08)

Owner's request of 2026-11-08: parts for projects on power electronics and
motor control (MPPT, chargers, BLDC controllers). Every model is a labeled
teaching model: its guide section lists what it models and what it leaves
out, and no fidelity is claimed that was not measured. Suggested order: the
table's order; each task brings its parts, an example, the guide sections
(English and pt-BR) and tests.

| ID | Task | Status |
|---|---|---|
| SN-271 | DC motor with a load: a load torque (0-100 % of the stall torque) dragged while running, friction-like (`T·tanh(ω/ε)`, so a held load never turns the shaft backwards), plus an optional rotor inertia parameter; current rises and speed falls with the load; 0 % by default so existing projects keep their behavior; readout of speed and load | done 2026-11-08: **Load** and **Mechanical time constant** parameters; the readout stays the speed (the load shows on the part's control); test in `engine-ngspice` |
| SN-272 | Several live controls on one part: named controls (`{control:x}`) in the part format, one interactive source each, saved in the project, `sim.control` with a control name, the CLI and MCP descriptions; a 2D drag on the symbol and an optional return to a rest position on release. Needed by SN-273 and used by SN-274..SN-276 | done 2026-11-08: `interactive.controls` (toggles, buttons, potentiometers; a click area), `{control:NAME}`, `interactive.stick`, Shift with the wheel for the first further potentiometer; the starting values are parameters kept in the project; slots in the session API and engine protocol 13; `sim.control` and `sim.run` events with `"control"`, listed by `parts.describe` |
| SN-273 | Two-axis analog joystick module (KY-023 style): VRx, VRy (ratiometric potentiometers, 10 kΩ), SW (push switch to GND), +5V, GND; the stick dragged in 2D on the symbol, springs back to the center on release, the switch pressed with a click; example with a Blue Pill reading both axes | done 2026-11-08: `joystick_ky023` (Spring return can be turned off; the wheel moves X, Shift with the wheel Y), example 61 with `firmware/joystick`; tests in `model-unit`, `engine-ngspice`, `gui-editor` |
| SN-274 | Photovoltaic module, single-diode model (photocurrent, diode with n·Ns cells, Rs, Rsh) fitted from datasheet values at STC: Pmax, Voc, Isc, Vmp, Imp, cells in series, temperature coefficients of Voc and Isc; the fit (Rs, Rsh, I0) computed in C++ when the netlist is built, a message when the values cannot be fitted. Presets instead of a free "power" setting: a 1 W cell group, a 5 W 6 V panel, a 10 W and a 20 W 12 V-class panel (36 cells), with every value editable; live controls: irradiance (0-1200 W/m²) and cell temperature; readout of the operating point and its power as a fraction of the maximum at the present irradiance, so an MPPT can be graded. Example: a boost or buck converter with Perturb & Observe on a Blue Pill (switching frequency chosen for usable speed, documented). Partial shading and bypass diodes left out | done 2026-11-08: four presets from `tools/generate_solar_parts.py` (the fit is explicit for Rs and I0 in the template; the ideality factor n is fitted per preset in the generator, so no C++ fit was needed); irradiance and temperature as live controls (SN-272); the readout's maximum comes from a shadow copy of the model that relaxes to dP/dV = 0; example 62 tracks with an electronic load instead of a converter, which runs at about 1.2x real time without exact edges (a switching converter needs exact edges and runs much slower) |
| SN-275 | Lithium cell or pack, Thevenin model: open-circuit voltage from the state of charge (tables for Li-ion NMC/LCO 3.0-4.2 V and LiFePO4 2.5-3.65 V), series resistance and one or two RC pairs, the charge held as a capacitor voltage so it survives interactive segments; parameters: chemistry, capacity (mAh), cells in series (1S-4S), initial state of charge, a labeled time acceleration (the effective capacity divided by it, so a CC/CV charge fits in minutes); readout of state of charge, voltage and current; warnings above the maximum and below the minimum cell voltage. Optional protection (DW01-style cut-off) as a parameter. Example: a CC/CV charger from a converter or a TP4056-style linear stage. Temperature and aging left out | done 2026-11-08: `li_ion_battery`, `lifepo4_battery` and their `_protected` versions from `tools/generate_battery_parts.py` (the chemistry is a part, not a parameter, since a template cannot branch on a word); over- and under-voltage show on the curve and, with protection, cut the current, instead of messages; example 63 with an LM317 CC/CV charger; engine test of OCV, charge counting, 2S LiFePO4 and the cut-off |
| SN-276 | Experiment E-11, BLDC motor speed: a three-phase motor model in SPICE (three R+L windings in star with an internal neutral, back-EMF `ke·ω·f(θ)` trapezoidal or sinusoidal, torque from the phase currents, pole pairs, inertia, friction, the SN-271 load) and a behavioral three-phase bridge; measure the speed of a six-step and an FOC-style run with the Blue Pill (PWM at 5, 10 and 20 kHz, exact edges) before promising the part; short plan and results | done 2026-11-08: [plan](../experiments/E-11-plan.md), [results](../experiments/E-11-results.md); G11a met (2337 rpm at 80 % duty, the load slows it), G11b failed (0.03-0.21x real time); the parts (`bldc_motor`, `pmsm_motor`, `bridge_3phase`), `firmware/bldc_control` and example 64 stay experimental; found and fixed: the STM32's watched pins now start low, so a pull-up against a net held low reads low; DE11 waits for the owner |
| SN-277 | BLDC motor and three-phase driver parts (after E-11): the motor (Kv or ke, phase resistance and inductance, pole pairs, trapezoidal or sinusoidal back-EMF, inertia, live load torque), three Hall outputs at 120° electrical (open collector with pull-ups, or push-pull), readout of speed and direction; a three-phase half-bridge driver in the DRV8313/L6234 style (IN and EN per phase, on-resistance, supply pin) and current sense through shunts; the floating phase shows the back-EMF zero crossing, so sensorless control works later without changes. Examples: six-step commutation from the Halls, and sinusoidal/FOC control with phase current measurement; speed limits from E-11 in the guide | done 2026-11-08 (DE11, the owner: go on with the measured speeds): `bldc_motor`, `pmsm_motor`, `bridge_3phase` and `bridge_3phase_csa` (current sense in line, offset + gain x I) stay experimental; examples 64 (six-step, about 0.35x) and 65 (FOC in fixed point, about 0.3x) with device tests; the guide gives the measured speeds; sensorless control is possible from the open phase but has no example yet |
| SN-278 | Speed of a board driving a bridge that drives a motor (E-11 results): each piece runs at 2-12x real time alone, together 0.05x even with the motor at rest; profile the coupling of the firmware's pins to the circuit (external sources, step control) and fix it; then repeat the E-11 measurements | done 2026-11-08: profiled (6 µs steps, waits negligible); fixes: drives averaged over at least one maximum step without exact edges (ADR 0091 update), the bridge's EN as a conductance and straight-segment diodes, source names resolved once per circuit; six-step 0.05x → 0.35x, sinusoidal 0.12x → 1.16x at 10 kHz ([results](../experiments/E-11-results.md)); G11b still not met for six-step and 5 kHz |
| SN-279 | Owner's tests of the energy preview (2026-11-09): live values of parts with a node readout (the readout was shown as the current), the values set with the mouse next to the symbol, layouts of examples 61 and 63, example 65 at a 10 µs step and with exact edges | done 2026-11-09: library fields `live` and `more_values`; V and P only for two-pin parts; automation refuses potentiometer controls outside 0..1; example 65 stable in all four combinations (E-11 results) |
| SN-280 | Owner's tests of the examples (2026-11-09): sensors (LM75, DS18B20, DHT22, HC-SR04) worked with the mouse; initial voltage and current of capacitors and inductors; Pause in the Signal Analyzer; dragging a wire's segment; selecting a part while running (its text, Ctrl+click); an ESP32-C3 without firmware waits for an upload; the encoder's quadrature when turned with the wheel; the per-segment pulse of a floating base (example 4); kept EEPROM and flash files named after the project; tiny live values as 0; author in About; notes on examples 1-16, 24 and 45-49 | done 2026-11-09: library fields `rate` and `detents` (encoder), `V0` and `I0`; junction nodes held only by R, C, switches and semiconductors carry over between segments |

## Schematic instruments (from 2026-11-10)

Owner's request of 2026-11-10: a chart placed on the diagram, simpler than
the Signal Analyzer's oscilloscope, for slow experiments of seconds to
minutes (for example the charge of a capacitor) compared with measurements
from the bench (AN-11).

| ID | Task | Status |
|---|---|---|
| SN-281 | Chart recorder part (AN-11): two differential channels (pins CH1+, CH1−, CH2+, CH2−; a channel with no wire is off), a plot area drawn on the schematic and resized with handles (the size kept in the project with the part's stable ID); time axis from the run's start: a fixed window 0..T (the trace stops at the right edge) or a rolling last-T window, unit s, min or h; vertical axis auto or min/max per channel, ticks with values and units instead of divisions; the whole run kept in a bounded record (first/min/max/last per time bucket, a few thousand buckets, coarsened when the run outgrows them), so minutes at fine SPICE steps stay light and work at any speed factor; reference data: a CSV (time, value; header, `,` or `;` and decimal comma accepted, time offset and scale) imported per channel, stored in the project (no file read on open) and drawn over the simulated trace; export of the record to CSV and the chart to PNG; properties through `component.set`, the last value through `sim.read`, both listed by `parts.describe`; example (RC charge over a few minutes with a reference CSV); guide sections in English and pt-BR; tests in `model-unit`, `gui-editor` and the offscreen smoke test | done 2026-11-10: `chart_recorder`, example 66 with `examples/data/66_rc_charge_bench_example.csv` (illustrative data); one vertical axis shared by both channels instead of one per channel; `sim.read` reads the measured nets (no chart-specific signal); the speed box gained 10x and 100x; tests in `sim-unit`, `model-unit`, `engine-ngspice`, `gui-editor` |
| SN-282 | Code review with measurements (2026-11-11): profile the emulator cores and the engine, fix what the review finds (untrusted project content, crashes, leaks), speed up the board-circuit coupling | done 2026-11-11: kept subcircuit text checked outside its block, ELF bounds, kept file names, loader errors; source handler and sample slots without lookups, brief waits, GPIO update on change; analyzer autoscale recursion; open: engine waits on the GUI thread, halt timeout while a debugger holds the firmware (see CURRENT) |
| SN-283 | Board and chip pins connected to nothing are left out of the circuit (2026-11-11): no driver sources for them in the netlist, their levels from the emulator alone (pull-ups included), a probe or a net label keeps a pin in; tests stepped by simulated time; example 07 from 5.7x to 15.6x real time | done 2026-11-11 |
| SN-284 | A lighter window while running (2026-11-11): measure the window's thread with the profiler; the oscilloscope's trace painter without a font measurement a sample; the schematic paints only parts and wires whose live state changed; no new picture of a run that stands still | done 2026-11-11: window thread busy 28 to 49 % before, 11 to 20 % after (examples 38, 41, 07, 64 with the analyzer open) |
| SN-285 | Owner's requests of 2026-11-11: the Memory Viewer with a 4 MB flash (example 39) without freezing; a 1 µs maximum time step; expand and collapse all in the components tree; sent lines brought back with the arrows in the UART terminal | done 2026-11-11: table model over the bytes (opens in 23 ms), memory copies numbered in the engine, the four items with tests |
| SN-286 | Protocol decoders over the logic lanes (2026-11-11): I2C, SPI and UART read from the signals and shown as a lane of boxes with their bytes, as a logic analyzer does; Qt-free decoders in `src/sim/protocol_decode` | done 2026-11-11: three decoders with unit tests, the dialog, the lane, a GUI test on examples 27 and 09; 1-Wire: SN-318 (saving and `analyzer.set`: SN-288) |
| SN-287 | Chart recorder painted while its record grows (2026-11-11): it stood still since SN-284 painted only parts whose live state changed (owner's test of the 2026-11-11 preview) | done 2026-11-11: painted at 2 Hz while running and when the run pauses or stops, with a GUI test on example 66 |
| SN-288 | Protocol decoders kept and controlled (2026-11-11): saved with the window's settings; `analyzer.set` takes and lists them with what they read | done 2026-11-11: JSON form of a decoder shared by the settings and external control, with a GUI test; the 1-Wire decoder: SN-318 |
| SN-289 | Memory Viewer: go to an address, find text or bytes, edit bytes of a running chip (2026-11-11) | done 2026-11-11: with model and GUI tests (example 27's 24C02); open: editing while nothing runs (the contents file), undo |
| SN-290 | Register Viewer: peripheral registers and named fields of a running microcontroller (2026-11-11) | done 2026-11-11: STM32F103 and AVR maps checked against the emulators, side-effect-free reads, engine and GUI tests (examples 07 and 50); open: ESP32-C3 map, external control (editing and core registers: SN-291) |
| SN-301 | ESP32-C3 SuperMini board part (owner's request of 2026-11-16, his board's pinout drawing): the DevKitM-1's chip with the SuperMini's 16 pins, its LED on GPIO8 (lit while low), USB Serial/JTAG only | done 2026-11-16: part `esp32c3_supermini` (`tools/generate_esp32c3_supermini.py`), example 73, library and session tests, guides; open: the comparison of both ESP32-C3 boards with the owner's hardware (G8b.1, G9b.2, G9b.3), the pull-ups of GPIO8 and GPIO9 measured, the BOOT button on the symbol |
| SN-300 | Owner's requests of 2026-11-16, before 0.19: a digital input part (a click changes it between 0 and 1; 3.3 V or 5 V; a settable initial state) and keyboard keys for switches, push buttons and the digital input | done 2026-11-16: part `digital_input`, `interactive.key_parameter` with the **Keyboard key** property, example 72; library, engine and GUI tests; open: the key typed as text (not captured from a key press), keys for a keypad's keys and a part's further controls |
| SN-291 | Register Viewer: registers edited in the running chip, the CPU's core registers (2026-11-11) | done 2026-11-11: engine and GUI tests; open: ESP32-C3 map, external control, MSP/PSP/PRIMASK/CONTROL |
| SN-302 | Owner's findings while recording the promotional videos (2026-11-16): at Maximum the status bar showed 1.00x real time while example 43 ran at about 51x; the Logic tab's time axis read "2s 2s 2s" | done 2026-11-16: the factor's history cleared when the speed changes (engine test, fails without the fix: 69x measured, 0.99x shown); axis labels with the digits their spacing needs, fewer labels when they do not fit (model and GUI tests) |
| SN-318 | 1-Wire decoder in the Logic tab (2026-12-03; the first open item of the review of 2026-11-11) | done 2026-12-03: `decode_onewire` (standard speed: resets with presence, ROM commands named, bytes LSB first, Search ROM read three slots a bit, bits a pause ends shown as they came, a line low from the start of the part read taken as a reset), *Add decoder...* > 1-Wire, `{"protocol": "onewire"}` in the settings and `analyzer.set`; a unit test and a GUI test on example 40 (the DS18B20's scratchpad 68 01 at 22.5 C) |
| SN-319 | Simulate > Event-Driven Analog Engine (Experimental) (owner's request of 2026-12-03): the E-13 engine turned on and off from the menu instead of the environment variable | done 2026-12-03: a checkable action kept in the application's settings (`simulation/eventEngine`), never in the project, locked while running or while `SIMNODUS_ANALOG_ENGINE` chooses; the choice travels in the run request to the engine process and the status says which engine ran (engine protocol 16); the status bar names the engine; the settings dialog shows exact edges on and locked, keeping the project's value; user guide section; remote-session and GUI tests |

## STM32F4 track — own emulator (from 2026-11-11)

Owner's request of 2026-11-11: the STM32F407VET6 as a bare chip (LQFP-100,
its clock from the Crystal on the diagram), compared with the owner's test
board (3.3 V regulator, 25 MHz crystal, SWD). Plan, gates G12a-G12c and
decision DE12: [E-12-plan.md](../experiments/E-12-plan.md), approved by the
owner on 2026-11-11.

| ID | Task | Status |
|---|---|---|
| SN-292 | E-12 prerequisites: pinned references, toolchain, oracles, the owner's bench; the Cortex-M3/Cortex-M4F feature switch in the core with nothing changed for the M3 | done 2026-11-11 except the documents' revisions ([results](../experiments/E-12-results.md)) |
| SN-293 | Cortex-M4F core: DSP instructions, FPv4-SP-D16 FPU, FPSCR, CPACR, lazy stacking, cycle counts (gate G12a) | done 2026-11-11: G12a met on the host (`m4_tests`); open: cycle counts and semantics against the documents' text and the owner's chip, a PendSV context switch |
| SN-294 | STM32F407 machine: memory map, RCC with the Crystal's frequency, PWR, FLASH interface, GPIO with the alternate function table, SYSCFG, EXTI, NVIC, the six serial ports | done 2026-11-12: `stm32f407.*`, `simnodus-emu --stm32f407`, firmware `f4_blink`, `f4_clock`, `f4_float`, `f4_button`, tests `f4_tests`; the USART shared with the F103; open: only USART1 and USART2 exercised, HAL firmware (the STM32CubeF4 package is not installed) |
| SN-295 | Integration: the `stm32f407vet6_lqfp100` part with its pin model, the crystal from the diagram, NRST and BOOT0, GDB with the FPU registers, the Register Viewer's map, examples and guides | done 2026-11-12: the part, the adapter, example 67, the guide's section, engine and GUI tests; open: the supply voltage is not read, PH0/PH1 are not GPIO, STM32CubeIDE's debugger not tried yet, the pinout against the datasheet's text |
| SN-296 | Board comparison of `f4_blink`, `f4_clock`, `f4_float`, `f4_button` and the timing calibration (gate G12b, decision DE12) | done 2026-11-15: examples 67 to 71 on the board (2026-11-13); `f4_float`'s checksums equal; the Cortex-M4's timing calibrated with `f4_timing` (27 loops within 0.24 % with no wait state or the ART accelerator on, within 14 % with it off); `f4_blink`'s loop 12 cycles a turn on both; STM32CubeIDE's debugger in the circuit; open: the import of an ELF alone into STM32CubeIDE, the SFRs view |
| SN-297 | Timers TIM1-TIM14, ADC1-ADC3, the DAC as an analog output into the circuit | done 2026-11-12: the shared timer model with dead time, encoder and TRGO; the ADCs and the DAC; AF pins as inputs; the DAC as an analog source in the circuit; `f4_analog`, example 68, the Register Viewer's map; open: DMA (SN-298), center-aligned modes, break, slave modes 4-7, filters, the board comparison |
| SN-298 | SPI1-3, I2C1-3, DMA streams, the RTC calendar with backup registers, IWDG, WWDG, CRC, RNG (gate G12c) | done 2026-11-12: the F103's SPI and I2C models with the chip's pins, interrupts and DMA requests; DMA1 and DMA2 with the request tables; the RTC with alarms, wakeup and backup registers; the watchdogs, CRC, RNG (fixed sequence), the backup SRAM; ADC and DAC DMA; `f4_buses`, `f4_rtc`, `f4_station`, examples 69 to 71, the Register Viewer's map, `f4_hal_buses` with the STM32CubeF4 HAL, the timers' update and channel DMA requests; open: the board comparison of G12c.7 |
| SN-299 | E-12 report and the board comparison of the remaining firmware | report done 2026-11-15: every gate met ([review](../experiments/E-12-results.md#gate-review-sn-299)), [ADR 0110](../decisions/0110-stm32f4-on-the-own-emulator.md) accepted (DE12, owner, 2026-11-15): the part, the examples and the guides are no longer experimental; bench session of 2026-11-16 in the results (ADC, DAC, baud rate, RTC, watchdog, SFRs); VREF+ read from the diagram (2026-11-16); `f4_station`'s PWM confirmed with its serial line and the RTC run on the board's LSI (34.3 kHz) |

## Analog engine experiment (from 2026-12-02)

Owner's request of 2026-12-02: see in practice, inside SimNodus, the research
on accelerated analog simulation (exact events driven by the firmware,
Newton over the trajectory, GPU). Plan, gates G13a-G13c and decision DE13:
[E-13-plan.md](../experiments/E-13-plan.md), approved by the owner in the
terms of his request. In `main` since 2026-12-03 (pull request #351; DE13
decided by the owner the same day); `SIMNODUS_ANALOG_ENGINE=events`
selects it.

| ID | Task | Status |
|---|---|---|
| SN-311 | E-13 phase 0: the prototype as the Python reference (translated, rerun, golden data), the coverage inventory of the examples, the speed baseline on the owner's laptop | done |
| SN-312 | E-13 phase 1: `src/analog/` event engine (deck reader, MNA with modes, reduction per topology, exact flow, events, PWL diodes, PWL netlist exporter, `CircuitEngine`), tests `analog-unit` and `analog-ngspice`, the bench (gate G13a) | done (G13a met) |
| SN-313 | E-13 phase 2: the engine in the session with the own emulator, behind `SIMNODUS_ANALOG_ENGINE=events` (gate G13b) | done (G13b met: measured on Windows; Linux `ctest` 28/28 on the pull request's CI) |
| SN-314 | E-13 phase 3: trajectory Newton in C++ (sequential, scan, parallel CPU scan), mixed precision, OpenCL, ensembles (gate G13c) | done (G13c.1 met; G13c.2 met on the CPU and the RTX 3050, 1.31e-9 V against 1e-9 V for one case on the Iris Xe; G13c.3 measured) |
| SN-315 | E-13 phase 4: results report, evidence and the proposal for decision DE13 | done (ADR 0111 proposed) |
| SN-316 | DE13 (owner, 2026-12-03: A, B, C; ADR 0111 accepted): exact edges whenever the event engine is asked for (B) | done (`sim::uses_exact_edges`, the run's note, test `session-events`) |

## Analog engine beyond piecewise-linear parts (from 2026-12-03)

Owner's request of 2026-12-03: improve the event engine for bipolar and MOS
transistors and products of voltages and currents before the freeze, moved
to 2027-01-29. Plan, gates G14a-G14c and decision DE14:
[E-14-plan.md](../experiments/E-14-plan.md), approved by the owner on
2026-12-03 with his addition of comparison examples. ngspice stays the
default; a phase is merged at the owner's word once its gate is met.

| ID | Task | Status |
|---|---|---|
| SN-320 | E-14 phase 0: the 21 fallback examples assigned to phases, the logic event model's form, ngspice references, `tools/compare_engines.py` and its first report on the 75 examples | done 2026-12-03: `sim.run`/`sim.start` take `"engine"` and report `status.engine`; `tools/compare_engines.py` and its reports (53 on the engine, 21 fallbacks, 44 skipped: the computer's serial port; 42 within 1 % at the 95th percentile, 46 in the mean, the rest the PWL fit or ngspice's drawing of fast edges); the open points explained (ngspice draws fast exact edges as ramps: 68, 38, 40; 28 slower because each pin-drive change builds a whole-circuit topology); the 21 assigned (63 expected after phase 1, 68 after phase 2); phase 1's form: device kinds on the chips-only runner, a second netlist per logic part, references computed by the tests with the shipped ngspice |
| SN-321 | E-14 phase 1: logic gates and chips, the 555 and the digital parts as digital elements (threshold watches, push-pull outputs, inertial delay), with comparison examples (gate G14a) | planned (→ 12-19) |
| SN-322 | E-14 phase 2: bipolar and LEVEL 1 MOS transistors as PWL, flattened vendor subcircuits, with comparison examples (gate G14b) | planned (12-21 → 2027-01-12) |
| SN-323 | E-14 phase 3, research: products and smooth functions of unknowns (slow states as inputs, PWL of the functions), with comparison examples; stopping criterion on 2027-01-15 (gate G14c) | planned (2027-01-04 → 01-22) |
| SN-324 | E-14 phase 4: results report, evidence and the proposal for decision DE14 | planned (by 2027-01-26) |

## Later (after freeze or after classroom)

| ID | Task |
|---|---|
| SN-160 | Symbol Editor window (PRJ-05) |
| SN-161 | Subcircuits (PRJ-06): done — vendor `.subckt` models (#161, ADR 0097) and user blocks (SN-200, ADR 0098) |
| SN-162 | Dark theme (done 2026-10-19: View > Theme, system/light/dark, applied at once); ANSI symbol variant still open |
| SN-163 | Headless CLI over the same session API (ADR 0055 direction): done as SN-215 |
| SN-164 | Linux package |
