# Changelog

All entries describe actual repository changes, not promised simulator capabilities.

## Unreleased

## 0.21.0 — 2026-12-06

### Fixed (2026-12-06, found while preparing 0.21.0)

- **`sim.advance` right after a pause could wait until its timeout**: a run takes a pause (`sim.pause`, or an advance that timed out) at its next time point, and an advance asked before that point saw the run still running, did not resume it, and the run then stopped short of the advance's time. An advance now always resumes the run towards its time. `tools/examples_gui_pass.py` found it on example 76, which runs at a thousandth of real time, where the next point is up to a second away; the pass now limits each advance to about 20 s of wall time at the project's speed.

### Added (2026-12-06, SN-326: experiment E-14, way 2 in one dimension)

- **Regulators, sensors and the Li-ion cell run on the event-driven analog engine (experimental)**: `tanh` of a circuit voltage is 40 straight segments within 0.001 of it, with a switching instant at each joint as a diode's segments have; `pwl` of a circuit voltage with numbers as its points is exact; a part of an expression that reads one voltage and nothing else (the TL431's product of two functions of its cathode voltage) is a table of segments in that voltage, within 0.1 % of its largest value on each. Messages lists each one (*B_U2_a: tanh of an unknown as 40 linear pieces (within 0.1 %)*). Examples 22, 36, 43 and 63 now run on the engine: 79 of the 81 ([results](docs/experiments/E-14-results.md#sn-326-de14-c1-way-2-in-one-dimension)). Their outputs agree with ngspice converged within 0.09 % of full scale, except example 36's LED cathode with the Hall sensor off, which rests near 5 V instead of 3.75 V because the LED's segments are not fitted at nanoamperes; on the four examples the engine runs 3.2 to 13.5 times faster than ngspice
- **A part can name settled nodes** (library key `settled`, [COMPONENT_LIBRARY.md](docs/architecture/COMPONENT_LIBRARY.md)): internal nodes whose fast settling no lesson reads, such as the latch of the A3144 Hall sensor and the inductive sensors. ngspice integrates them as before (the netlist names them in a `* settled` comment line); the event engine solves each one at every input change from the state it was in, so the sensors keep their hysteresis, and Messages lists them (*st_u2: a part's fast internal state, solved at each input change from where it was (its settling left out)*)
- **`tools/compare_engines.json` scripts examples 22, 36, 43 and 63** (the LM317's adjustment; the Hall sensor's field across its hysteresis, the temperature and the light; the PIR, inductive and 4-20 mA sensors; a charge at constant current)

### Added (2026-12-06, SN-324: experiment E-14, phase 4)

- **E-14's conclusions** ([E-14-results.md](docs/experiments/E-14-results.md#phase-4-sn-324-conclusions)): the gates of the four phases, measured again on `main`: 75 of the 81 examples run on the event engine, 57 of the 74 compared agree with ngspice within 1 % of full scale at every point and the rest by named cause; on all 75 the engine runs a median of 3.0 times the faster ngspice configuration (68, 44, 65, 38 and 64 below it, where ngspice's averaged edges take no time point at an edge) and faster than ngspice with exact edges on every one. Decision DE14, by the owner, with [ADR 0112](docs/decisions/0112-event-engine-coverage-after-e14.md): phases 1-3 stay in the experimental option; the default is decided after the first term on six recorded points; `tanh` and `pwl` of an unknown as segments (examples 22, 36, 63) before the freeze (SN-326), products, `exp` and `ddt` after 1.0. Example 38's comparison varies from run to run (0.0002 % to 0.31 % at the 95th percentile); phase 3's report had attributed a 1.19 % run to the new samples.

### Added (2026-12-06, SN-323: experiment E-14, phase 3)

- **Motors run on the event-driven analog engine (experimental)**: the DC motor's load, the steppers' angle, and the BLDC and PMSM motors' back-EMF, torque, load and Hall sensors (products and smooth functions of a slow speed and angle) are *sampled*: the engine evaluates each such source's exact expression at every event and input change and at least every 20 µs, and holds it as a straight line (its value and slope) in between, so the circuit stays piecewise linear. A source that steps (a comparison, `floor`) is held flat and sampled again where the straight lines of what it reads predict the step. A node that only the inputs decide, such as a board pin driving the L298's or the bridge's logic inputs, is solved exactly whatever function of its voltage its loads are. Examples 41, 64 and 65 now run on the engine (74 of the 81 examples). Against ngspice at 1 µs and 0.5 µs: the motors' speed within 0.55 % and their phase currents' mean and RMS within 0.63 % of full scale over the scripted runs; a speed of 1.6x to 1.8x real time on 41 against ngspice's 0.49x, 0.92x to 1.08x on 64 against ngspice's 0.97x to 1.06x (a tie), and 0.69x on 65 against ngspice's 0.82x. Library format: a part's optional `sampled` list ([COMPONENT_LIBRARY.md](docs/architecture/COMPONENT_LIBRARY.md#fields)); the Messages panel names the sampled sources and the step. Measurements in [E-14-results.md](docs/experiments/E-14-results.md#phase-3-sn-323).
- **`tools/compare_engines.json` scripts the motors** (41: the encoder, the servo and the DC motor's load; 64 and 65: the speed setting and the load), and `tests/experiments/analog-engine/baseline.py --script` times an example's scripted run instead of the example at rest.

### Changed (2026-12-06, SN-323)

- **The event engine builds a topology faster**: products with the structure's mostly unit columns cost a few columns instead of n³, a clearly regular block is factored with partial pivoting (the full-pivoting rank decision stays for the others), and only the columns of the sources' vector that can be nonzero are solved (56 of 173 on example 65). The session reads only the unknowns it records and watches. The unit and engine tests pass unchanged; the last two changes leave examples 64 and 65 the same to the last bit.
- **The GUI tests keep each run's log in a file under ctest** (`tests/gui/gui-smoke.txt` and `gui-editor.txt` in the build tree), and Windows CI prints them after a failure: a test process that ctest starts on Windows has no console, so QtTest's output did not reach ctest's log and a failing case went unnamed.

### Fixed (2026-12-06, SN-323)

- **The event engine draws a switching instant inside a step as a step**: in interactive runs its history had points on the maximum time step and on both sides of each input change, but not at the engine's own switching instants, so a diode that started to conduct a few picoseconds after a PWM edge (a BLDC bridge's floating phase, example 64) was drawn as a 20 µs ramp, and that output's mean differed from ngspice's by up to 3 %. Both sides of every switching instant now go to the history, and so does the point where a step through a fast mode (a coil with a 10 MΩ path, a 50 ps time constant) has settled, computed on the same solution; the mean is now within 0.33 %. The engine's samples are written in batches with the loop's own points.

### Added (2026-12-03, SN-322: experiment E-14, phase 2)

- **Transistors run on the event-driven analog engine (experimental)**: bipolar transistors (ngspice's Gummel-Poon DC equations, the fall of β at high current and the Early effect included) and LEVEL 1 MOSFETs are tabulated exactly as ngspice computes them on a grid of their junction voltages and interpolated over the grid's triangles, each triangle a linear piece of the engine; vendor subcircuits are flattened when every element inside is supported (example 35's Darlington), and current-controlled switches (the relays' contacts) change at the exact crossing of their coil's current. Measured against ngspice with the library's models: collector current within 1.73 % in the active region, saturation voltage within 5.5 mV, drain current within 1.90 % of full scale, on-resistance within 0.7 %; the switching examples 04, 74 and 80 within 0.22 % at both levels and within 0.66 output steps; the common-emitter amplifier's gain within 0.72 %. The Messages panel lists each table and what it approximates: the junction capacitances at their zero-bias value, at the terminals, and no transit times (a saturated transistor turns off faster than on ngspice). Examples 04, 35 and 74 now run on the engine (72 of the 81 examples). User guide: *Event-driven analog engine (experimental)*; measurements in [E-14-results.md](docs/experiments/E-14-results.md#phase-2-sn-322).
- **Two examples compare the engines on transistors** (`examples/01_Analog_circuits`): an IRLZ44N switching a 24 Ω load at 1 kHz from a 5 V PWM (80) and a BC547B common-emitter amplifier (81). `tools/compare_engines.py` measures the switching instants and levels on the scripts marked `switching` (04, 74, 80), and an amplifier's gain and distortion on a script's `gain`.

### Fixed (2026-12-03, SN-322)

- **The event engine's memory grew with circuits that switch in many combinations**: a remembered trial kept the topology it was built on after the cache had evicted it, so example 74 (two optocouplers switching independently) grew 40 MB in three minutes. A topology's trials now leave with it; ten minutes of example 74 stay within 0.13 MB.
- **The event engine's search for the next event is faster** (example 80, a MOSFET switching at 1 kHz: from 0.68 to 2.29 times real time, ngspice 2.22): the longest step a bound allows, real exponentials for real eigenvalues, Newton aimed inside the guard's tolerance, and a search that reaches past the output samples to the next breakpoint. No result changes.

### Added (2026-12-03, SN-321: experiment E-14, phase 1)

- **Logic parts run on the event-driven analog engine (experimental)**: in interactive runs with Simulate > Event-Driven Analog Engine on, the gates, the 74HC chips (00, 02, 04, 08, 14, 32, 74, 86, 138, 157, 245), the latches, flip-flops, counters and shift register, the 4511, 7447 and hex 7-segment decoders, the 555, the A/D and D/A converters and the digital output run as digital elements: each input switches exactly when its voltage crosses the part's threshold (the 555's against its CTRL pin), and each output steps after the delay of the part's SPICE model (about 7 ns; 3 ns for the 555) through the same output resistance, instead of ramping over those nanoseconds; a pulse shorter than the delay does not pass. Examples 17, 21, 23, 31, 32, 34, 37, 72 and 75 now run on the engine, and a CD4017 on no board pin counts on it as on ngspice. The 74HC14's switch points are those its SPICE model shows, fitted from 2 to 6 V (its output's feedback pulls them 0.03-0.05 V towards each other); an input exactly on an A/D converter's code boundary reads the code above it. The Messages panel lists the digital elements and their delays. On ngspice, and in circuits with a block, the parts keep their SPICE models. Library format: a part's optional `events` block ([COMPONENT_LIBRARY.md](docs/architecture/COMPONENT_LIBRARY.md#event-models)); measurements against ngspice in [E-14-results.md](docs/experiments/E-14-results.md).

- **Four examples compare the engines on logic** (`examples/02_Digital_logic`): a chain of four 74HC04 inverters driven by a 1 ns edge (76), a D flip-flop and a 4-bit counter stepped by a push button (77), a 555 astable with its CTRL pin on an adjustable source and a 555 one-shot (78), and a 74HC245 between two sides of digital inputs, with DIR and OEN (79). `tools/compare_engines.json` scripts their inputs.

### Fixed (2026-12-03, SN-321)

- **The 4511 decoder followed its inputs after about a second with LE high**: its latch leaked 2 × 10⁻⁹ of the input per nanosecond while holding (a held 1 showed the inputs' 8 within a second on ngspice). The hold now leaks about 4 × 10⁻¹⁸, so a code stays latched for as long as LE is high.

### Added (2026-12-03, SN-320: experiment E-14, phase 0)

- **External control chooses the analog engine**: `sim.run` and `sim.start` take `"engine": "ngspice"` or `"events"` (experimental), and the reply's `status.engine` says which engine ran; a circuit the event engine cannot solve runs on ngspice, with the reason in `messages`. Without the argument a run takes the window's Simulate > Event-Driven Analog Engine choice, or `SIMNODUS_ANALOG_ENGINE` without a window. AI agents reach it through the MCP server's `sim_run` and `sim_start`.
- **`tools/compare_engines.py`** runs the examples on both engines with the same inputs and reports, per probe, the differences of the points, the mean, the duty cycle and the frequency, and the wall time of each engine ([reports](docs/experiments/E-14-results.md): 53 of the 75 examples on the event engine, 42 of them within 1 % of ngspice at the 95th percentile and 46 in the mean; the rest is the diodes' piecewise-linear fit, or ngspice drawing a fast exact edge as a ramp to its next time point). An example its script marks `skip` (44, which depends on the computer's serial port) is listed with the reason.

### Added (2026-12-03, SN-319: owner's request)

- **Simulate > Event-Driven Analog Engine (Experimental)** turns SimNodus's own analog engine (E-13) on and off without the environment variable. It is a setting of the application on this computer, not of the project, and changes only while nothing runs. The next run, interactive or transient, solves circuits of resistors, capacitors, inductors, sources, switches, diodes and LEDs on it; other circuits run on ngspice, and the Messages panel says which engine ran and why. While it runs, the status bar shows *Interactive, event engine, experimental* and its tooltip what the engine approximates; the simulation settings show *Exact microcontroller edges* on and locked, and the project keeps its own value for ngspice. `SIMNODUS_ANALOG_ENGINE=events` still chooses for the command line and scripts, and then checks and locks the menu item. The choice reaches the engine process in the run request (engine protocol 16), not through its environment. User guide: *Event-driven analog engine (experimental)*.

### Added (2026-12-03, SN-318)

- **1-Wire decoder** in the Signal Analyzer's Logic tab (*Add decoder...* > 1-Wire, the DQ line as a board's pin): `Reset` for a reset with the devices' presence pulse (red without one), then the bytes, least significant bit first, with the ROM command named (`CC Skip ROM`, `55 Match ROM`, `F0 Search ROM`); after Search ROM, the ROM the master chose. A master polling one bit at a time while a device converts shows `bit 0` per poll. Read and write slots look alike on the wire, so a byte does not say who sent it; standard speed only. Checked on example 40: Skip ROM, Convert T, then the DS18B20's scratchpad (`68 01` for 22.5 °C). External control takes it as `{"protocol": "onewire", "signals": ["U1.PB5"]}`.

### Added (2026-12-03, E-13: owner's request, experimental)

- **An own event-driven analog engine, experimental** (`src/analog/`, [ADR 0111](docs/decisions/0111-own-event-driven-analog-engine.md), decision DE13 by the owner): with the environment variable `SIMNODUS_ANALOG_ENGINE=events`, interactive runs of piecewise-linear circuits (resistors, capacitors, inductors, sources, switches, diodes as linear segments) step from event to event instead of through ngspice, and microcontroller edges are always exact (the "Exact microcontroller edges" setting no longer changes a run while the variable is set). Measured on Windows: 54 of the 75 examples run on it; examples 10, 13 and 14 run with exact edges at 14.6x to 20.8x real time (ngspice: 3.6x to 4.6x); a synchronous buck converter stays within 0.06 % of ngspice on the same model. A circuit the engine cannot run goes to ngspice; the Messages panel names the engine, what it approximates (for example a diode's capacitance left out) and why it fell back. Without the variable nothing changes. Eigen 3.4.0 (MPL-2.0, header-only) is a new dependency. The GPU study of the experiment stays as research code and is not part of the application.

### Fixed (2026-12-03, SN-317: owner's report)

- **The Signal Analyzer drew only part of the window at short time steps** (example 02 at 1 µs and 50 ms/div showed its last 0.2 s): each channel keeps its last 200 000 samples, which is 0.2 s at 1 µs. Now the samples that fall out are kept for the plot as the lowest and highest value of every 250 µs, back to 25 s, like an oscilloscope's peak-detect mode (AN-09), so the screen stays full and short spikes stay visible; zooming into that older part shows no more detail. The trigger finds its edges there too. Measurements, the Logic lanes, channels with a reference and Export CSV keep using the full-resolution samples; when a window holds none, the measurement row says from when they begin. The envelope is kept only by the editor's copy of a plotted channel (at most 3.2 MB each).
- The history line under the trigger settings always gave the span at a 100 µs step ("about 20 s"); it now uses the run's maximum step and mentions the envelope.

## 0.20.0 — 2026-11-24

### Added (2026-11-24, SN-305 to SN-310: owner's requests)

- **Examples in folders by category** (SN-305): `examples/01_Analog_circuits`, `02_Digital_logic`, `03_Blue_Pill_STM32F103`, `04_Motors_and_energy`, `05_ESP32-C3`, `06_AVR_and_Arduino` and `07_STM32F407`, shown as submenus of **File > Examples** (Analog circuits, Digital logic, ...). The numbers stay; the files the projects use (`firmware/`, `memories/`, `blocks/`, `models/`, `data/`, `lessons/`) stay in `examples/` and are named `../firmware/...` in the projects. The examples list is grouped the same way.
- **Digital output** in Displays (SN-306), the digital input's counterpart: one pin, read through 1 GΩ, 1 above half of its level (1.65 V or 2.5 V); the box shows 0 or 1 and lights in its color (red, yellow, green, blue) while it is 1.
- **Optocoupler 4N25** (DIP-6, with the base on pin 6) in Power & interface, and the **PC817** moved there from Sensors (SN-307): an infrared LED (about 1.2 V at 10 mA) and a real NPN phototransistor whose base gets CTR / (β + 1) of the LED current, so the collector current is CTR × the LED current (a property: 50 % and 100 %) until the transistor saturates, and the output switches in microseconds (a 4N25 with 1 kΩ to 3.3 V: about 5 µs down, 11 µs up at 10 µs steps). The PC817 keeps its type and pins, so projects with it open as before; it was a behavioral current source with no switching time. Approximate models: CTR does not change with the current or the temperature. **Example 74**.
- **RAM 16x4** in Memories (SN-308), a memory for teaching: A0-A3 select one of 16 words of 4 bits, Q0-Q3 always show it, and while WE is 0 the word takes D0-D3 (written through to Q), kept when WE returns to 1. A write needs WE to have been 1 first: when a run starts the levels rise one after the other, and a WE still at 0 would write the words the address passes through. The symbol lists the 16 words with the selected one on a blue band (red while written), and before a run the starting words, set by the Contents property (16 hexadecimal digits). No supply pins: its level (3.3 or 5 V) is a property. The Memory Viewer shows and edits it while running. **Example 75**: four digital inputs on the address, four on the data, one on WE (keys 1-4, Q, W, E, R and Space) and four digital outputs.
- **Highlight a net** (SN-309): View > Highlight Net (**H**) with the mouse on a wire, a pin or a net label, or a right-click > Highlight Net, marks every wire, pin and label of the net in amber and lists its pins in the status bar; H again, Esc or Clear Net Highlight ends it. The highlight follows edits and ends when its wire, pin or label goes away. `view.net` does it through external control.
- **File > Export Diagram...** (SN-310): the schematic as a PNG image (100 % to 400 %) or an SVG drawing, with a light or dark background whatever the window's theme; the grid and the selection are left out, a running circuit is exported as shown. `view.export` does it through external control (the image is taken after the canvas shows the last step). The application now uses the Qt SVG module (LGPL, like the rest of Qt): `qt6-svg-dev` on Linux, `Qt6Svg.dll` in the Windows package.

### Changed (2026-11-24)

- **The digital input is smaller** (SN-306): its box is 1.6 grid units high instead of 3, with its name beside it instead of above, so inputs stack on a chip's pins 2 units apart without overlapping (the owner's request). Its pin is where it was: projects keep their wires.
- A circuit of digital inputs and outputs, logic gates and the RAM 16x4 alone needs **no ground symbol**: these parts refer to the circuit's ground inside (library field `hidden_ground`).

### Fixed (2026-11-24)

- The Memory Viewer did not find the contents of a memory chip that runs without a board when it was the first chip of its group (example 32's ROM): the group was named after it and its memory was taken for a board's flash.

### Added (2026-11-18, SN-303: digital 8x8 LED matrix)

- **8x8 LED matrix (digital)** in Displays: the analog matrix's pins and size, with square dots, but no LEDs in the circuit. A dot is on while a board or a chip (directly or through a resistor) drives its column high and its row low, and it shows lit when it was on for at least 2 % of the last 20 ms, so a scanned matrix looks as the eye sees it and the microsecond overlaps while rows switch stay dark. No brightness and no currents: lit or dark. A row set as an input, or held only by an internal pull-up, floats and its dots stay dark. `sim.read` gives what it shows as eight rows of `#` and `.`.
- It is much faster with a MAX7219 or a board that multiplexes: a student's game with two MAX7219 and two matrices went from 0.35x to 3.7x real time, **example 69** (now with the digital matrix) from 0.35x to about 2x. The analog matrix spent most of the run in ngspice's iterations on its 64 LEDs per matrix, which change every 156 µs. Nets that reach only boards, chips and a digital matrix get no drivers in the circuit (a probe keeps them), as pins connected to nothing (SN-283).
- The pre-run check warns when a digital matrix shares a net with a part simulated in the circuit (a transistor, a ULN2003, a decoder): its dots may differ from real LEDs there; the analog matrix simulates them.
- For library parts: `device.powerless` (a chip without supply and ground pins that only reads levels) and `lights.device` (lights set by the part's chip). The bus tells a device that asks whether each net is driven or floating (ADR 0102, update).

### Changed (2026-11-18, SN-304: 8x8 LED matrices placed edge to edge)

- **The 8x8 LED matrix's row pins (R1-R8) moved from the left side to the top**; the column pins (C1-C8) stay at the bottom, where they were. Nothing is on the sides now, and the body is 16 grid units wide with a dot every 2 units: matrices placed side by side make one wider screen with an even dot spacing, and turned 90° they stack into a taller one (a student's game with two matrices, owner's request). The designator and the color moved to the right side.
- **Projects made before this change**: the wires and labels of R1-R8 no longer reach the pins; the pre-run check lists each one ("DS1: pin R1 is not connected"). Connect them at the top of the matrix (with the matrix turned 90°, on its right side). Examples 26 and 69 are rewired; their connections are unchanged (`simnodus-cli inspect` before and after).

### Fixed (2026-11-16, SN-302: found while recording the videos)

- The status bar's speed froze after the speed box changed during a run: switched from 1x to **Maximum**, it went on showing *1.00x real time* (for as long as the run had lasted before) while example 43 ran at about 51x. It now follows the new speed within a moment.
- The Logic tab's time axis read the same label at every grid line ("2s 2s 2s") when a short window lay late in a run. Each label now has the digits that tell it from its neighbours (2.0002s, 2.0004s); when the labels are too long for the width, fewer grid lines are labelled instead of texts running over one another.

### Added (2026-11-16, SN-301: ESP32-C3 SuperMini)

- **ESP32-C3 SuperMini** board in Microcontrollers, **experimental** like the DevKitM-1 (the same chip and emulator): its 16 pins (GPIO0 to GPIO10, GPIO20, GPIO21, 5V, G, 3V3) drawn with the USB connector at the top, its LED on GPIO8 drawn on the symbol (lit while the pin is low), RESET on the symbol, and the chip's USB Serial/JTAG as the board's only USB (UART0 on GPIO21 and GPIO20). The 10 kΩ pull-ups of GPIO9 and GPIO8 are from the board's published schematic, not yet measured. `tools/generate_esp32c3_supermini.py` writes the part.
- **Example 73**: the SuperMini alone blinking its own LED with ESP-IDF's blink example.

## 0.19.0 — 2026-11-16

### Added (2026-11-16, SN-300: digital input and keyboard keys)

- **Digital input** part (Switches & Controls): one pin at 0 V or at its high level (3.3 V or 5 V, 50 Ω inside), changed over with a click while running, with a settable initial state. It shows its level, 0 or 1. A logic level for a gate or a chip's pin without a supply, a switch and a resistor.
- **Keyboard keys for switches, push buttons and digital inputs**: the new **Keyboard key** property (a letter, a digit, Up, Down, Left, Right or Space) works the part while running, as the mouse does: a press changes a switch or an input over, a push button stays pressed while the key is held. The key is shown next to the symbol; the diagram must have the keyboard (click it once). A library part declares it with `interactive.key_parameter`.
- **Example 72**: the half adder with two digital inputs on the keys A and B.
- Fixed: a **Keyboard key** could not be removed, because the Properties panel refused an empty text. A text property that starts empty may be emptied again.
- Fixed: closing the window with a part selected could crash (seen on Linux): the Properties panel was refreshed while the window was being destroyed, after the component library was gone.

### Changed (2026-11-16, the last bench session of E-12)

- The STM32F407's ADC and DAC were compared with measured voltages: the chip gives the ideal code for its reference within 0.5 % (with up to 15 codes of noise) and the DAC its voltage within 13 mV. The guide no longer calls the ADC approximate.
- **The STM32F407's ADCs and DAC take their reference from the VREF+ pin on the diagram** (it was a fixed 3.3 V): with a 3.25 V supply, as on the board measured, codes and DAC voltages are of 3.25 V. With VREF+ not wired the reference stays 3.3 V and the Messages panel says what a real chip needs.
- Fixed: a chip's pin on a net named like a number ("3V3", "5V") did not read that net's voltage.
- The STM32F407 guide says how to debug an ELF without its project in STM32CubeIDE (the examples' firmware): the ELF in a *GDB Hardware Debugging* configuration and a path mapping for its sources. Tried by the owner with `f4_clock.elf`.
- The STM32F407 on the bench: example 71's PWM is 230 us high with `pwm 230` printed in the same capture, as simulated; on the LSI the board's RTC counts a minute in 56 s (an LSI of 34.3 kHz, inside the chip's 17 to 47 kHz), where the simulator's LSI is 32 kHz exactly. The guide says so.
- Firmware `f4_rtc` and `f4_station`: when the 32.768 kHz crystal the backup domain remembers is gone, the RTC starts again on the LSI after a second instead of waiting for ever (seen on the board).

### Changed (2026-11-15, E-12 / SN-296, the timing of the STM32F407)

- **The STM32F407's instruction timing is calibrated on a real chip.** The owner ran `f4_timing` on an STM32F407VET6; the simulator now gives its cycle counts within 0.24 % on all 27 loops when the flash needs no wait state or its ART accelerator is on (as STM32CubeMX sets it), and within 14 % with wait states and the accelerator off. What changed, for the Cortex-M4 only: the FPU works on while the core goes on (a divide's 14 cycles overlap the instructions after it; dependent add and multiply chains take two cycles each), `VLDR`/`VSTR` pipeline, a load right after a store to the SRAM waits two cycles (a `for` loop over a `volatile` counter takes 12 cycles a turn, not 8: `f4_blink`'s loop is 751.8 ms, 751.7 ms on the board), exceptions with a floating-point frame take their measured cycles (lazy save 20, restore 19), and the flash has a model of the accelerator (prefetch, a 64-line instruction cache, the line the flash holds). Firmware that times itself with busy loops runs slower than before, as on the chip. The Blue Pill's timing is unchanged.
- On the chip, `f4_float` prints the simulator's five checksums (the FPU, the DSP instructions and lazy stacking), and STM32CubeIDE debugs a CubeMX project at 168 MHz in the circuit; the guide describes the *GDB Hardware Debugging* configuration that was used.
- **The STM32F407VET6 is no longer experimental** (decision DE12, ADR 0110): every gate of experiment E-12 is met. The part, examples 67 to 71, the run's status text and the guides lost the label; the part's description and the status text now list what is simulated. The ADC stays labeled approximate.

### Added (2026-11-13, E-12 / SN-299)

- Firmware `f4_timing` for the STM32F407's timing calibration: it counts the core cycles of 27 loops (integer, memory, divides, DSP, FPU, a loop larger than the flash cache, C code, interrupts) at 16 MHz and at 168 MHz in three ART accelerator setups and prints them on USART1, to be run on a real board as `cycle_loops` was for the Blue Pill. The E-12 report has the review of every gate.

### Added (2026-11-13, the owner's board tests of E-12)

- **A warning for 5 V chips on 3.3 V boards.** A 74HC595, MAX7219, 24C02, LM75 or WS2812B on 5 V wants 3.5 V as a high input (0.7 of its supply, from its datasheet); when a 3.3 V board drives its inputs directly, the Messages panel says so when the run starts. The simulator still reads those levels as high, as many real chips do. Examples 26, 40, 48 and 69 show it. Library parts declare the level with `input_high_ratio`.

### Fixed (2026-11-13, the owner's board tests of E-12)

- While running, an LM75, a potentiometer or another part turned by dragging could not be selected by clicking its symbol: every click went to its value. A click without dragging now selects the part; dragging and the wheel still turn it.
- Examples 67 and 69 sent you to "Simulate > Serial Terminal", which does not exist: the serial output is in Window > Signal Analyzer, UART tab. Example 69 also says that its SPI clocks are faster than the circuit's step, so the scope shows their average and the logic lanes show the frames.
- Firmware `f4_buses` and `f4_hal_buses` send the MAX7219's setup again every second, so a matrix that missed it at power-up recovers; the bench notes say how to catch the SPI bursts on a scope and which input levels 5 V chips need.

### Added (2026-11-12, E-12 / SN-298, experimental)

- **STM32F407VET6: SPI, I2C, DMA, the RTC and the system peripherals.** SPI1 to SPI3 and I2C1 to I2C3 as masters on the pins of their alternate function, talking to the chips on the diagram (the Blue Pill's models, now shared). DMA1 and DMA2: eight streams each, serving the serial ports, the SPIs, the I2Cs, the ADCs and the DAC and the timers (update and channel events) on the channel the firmware selects, in normal, circular and double-buffer modes, and memory to memory. The RTC: a BCD calendar on a 32.768 kHz crystal between PC14 and PC15, on the LSI or on the HSE, with alarms, the wakeup timer and twenty backup registers that keep their values through a reset; the backup SRAM. The independent and window watchdogs, the CRC unit, and the random number generator (a fixed sequence, the same on every run). The ADCs and the DAC use DMA (a DAC underrun is flagged). Not simulated, and said once: I2S, slave modes, the RTC's tamper and calibration, the timers' trigger DMA request. Not yet compared with a real chip.
  - **Example 69**: SPI to a 74HC595 and a MAX7219, I2C to a 24C02 and an LM75, USART1 through DMA (firmware `f4_buses`).
  - **Example 70**: the RTC on its crystal, an alarm, a backup register counting the starts, and the watchdog (firmware `f4_rtc`).
  - **Example 71**: the station at 168 MHz that sleeps between the RTC's seconds: temperature over I2C, PWM, DAC and serial output through DMA (firmware `f4_station`, for the board comparison of gate G12c).
  - The Register Viewer has the new peripherals.
  - Firmware `f4_hal_buses`: example 69's circuit through the STM32CubeF4 HAL (SPI, I2C, UART with DMA), built like an STM32CubeIDE project.

### Added (2026-11-12, E-12 / SN-297, experimental)

- **STM32F407VET6: timers, ADC and DAC.** TIM1 to TIM14 with PWM, the complementary outputs of TIM1 and TIM8 with dead time, input capture on one or both edges, the encoder interface, one-pulse mode, 32 bits on TIM2 and TIM5, and trigger outputs that start the ADC and the DAC. ADC1 to ADC3 read the circuit's voltage with 12 to 6 bits, single, continuous or scan, injected channels, timer triggers, the temperature sensor, VREFINT and VBAT. The DAC drives PA4 and PA5 in the circuit (through its buffer, or behind 15 kΩ without it), from the firmware, a timer or its triangle wave. Not simulated yet, and said once: DMA, center-aligned modes, the break input, other slave modes, input filters, the noise wave. Not yet compared with a real chip.
  - **Example 68**: a potentiometer on PA1 sets the duty cycle of TIM1's PWM on PA8 and PB13; the DAC gives the voltage back on PA4 and draws a triangle on PA5. Firmware `f4_analog`.
  - The Register Viewer has the timers, the ADCs and the DAC.

### Fixed (2026-11-12, SN-297)

- STM32F407: a pin in alternate function mode always drove its level, so an input function (a USART's RX, a timer's capture channel) on such a pin never saw the circuit. It is an input now while no peripheral drives it.

### Changed (2026-11-12, SN-297)

- The STM32F103 and the STM32F407 share one timer model; the F103 gains the dead time of TIM1's complementary outputs, the encoder interface, TRGO and capture on both edges (its existing behaviour and tests are unchanged).

### Added (2026-11-12, E-12 / SN-295, experimental)

- **STM32F407VET6 (LQFP-100)** in Microcontrollers: the bare chip with its 100 pins, a Cortex-M4 with FPU running the ELF file STM32CubeIDE builds. So far the clocks, GPIO with alternate function numbers, external interrupts and the six serial ports; timers, ADC, DAC, SPI, I2C, DMA and RTC are not simulated yet and say so. Not yet compared with a real chip.
  - A **Crystal** between PH0 and PH1 is the HSE (none: the HSE never starts, and the Messages panel says why); one between PC14 and PC15 is the 32.768 kHz crystal. The Crystal part takes up to 50 MHz (it stopped at 20 MHz).
  - **NRST** from the circuit resets the chip (it has the chip's pull-up); **BOOT0** high keeps the chip from starting, with a message.
  - Debugging with GDB as on the Blue Pill, with the FPU's registers; the Register Viewer has the chip's map with the FPU.
  - **Example 67**: the chip with a 25 MHz crystal, the PLL at 168 MHz, USART1 at 115200 baud, an LED and a reset button. The guide has a section *STM32F407VET6 (experimental)*.

### Fixed (2026-11-12, SN-295)

- The window's pin list of a chip read past the end of a pin name without a number (an ATmega32's `RESET`).

### Added (2026-11-12, E-12 / SN-294, experimental, no part yet)

- **STM32F407 machine** (`simnodus-emu --stm32f407 firmware.elf [--crystal 25000000]`): the memory map, the clock tree with the HSE at the crystal's frequency and the PLL up to 168 MHz, GPIO in the F4's form with alternate function numbers, SYSCFG, EXTI and the six serial ports. Without a crystal the HSE never becomes ready and the log says why; the wrong crystal for a firmware gives the wrong baud rate, as on the bench. The other peripherals are stubs that say once that they are not simulated. Not a part on the diagram yet.
- Test firmware `examples/firmware/f4_blink`, `f4_clock`, `f4_float` and `f4_button` (no HAL; `tools/build_f4_firmware.py`), with a README on running them on a real chip: `f4_float` prints checksums of floating-point and DSP work that the owner's chip must repeat.

### Changed (2026-11-12, SN-294)

- The STM32's USART is shared by the F103 and the F407 (`stm32_usart.hpp`, with the F4's oversampling by 8); the F103 behaves as before (its tests pass unchanged).
- The Cortex-M core has room for 96 interrupts (the chip sets how many it has) and a decoded-code cache of the flash's size; pending exceptions are a bit set, so a sleeping core checks them with one comparison.

### Added (2026-11-11, E-12 / SN-292 and SN-293, experimental, no part yet)

- **Cortex-M4F core** beside the Cortex-M3 (`Cpu::set_architecture`), the first step of the STM32F407VET6 ([plan](docs/experiments/E-12-plan.md), [results](docs/experiments/E-12-results.md)): the DSP extension (saturating and parallel arithmetic with the GE flags, the halfword and dual multiplies, `UMAAL`) and the single-precision FPU (FPv4-SP-D16) with FPSCR, CPACR, lazy stacking of the floating-point context and the Cortex-M4's cycle counts. No chip uses it yet: the STM32F407 machine and its part come next.
- Single precision is computed in integer arithmetic from ARM's pseudocode (`softfloat32`), not with the computer's `float`: NaN results, the default NaN, flush-to-zero and underflow follow ARM. Compared with the computer's IEEE arithmetic in the four rounding modes: 6 000 000 results and 3.4 million conversions, no difference.
- Gate G12a met on the host: every DSP form against an independent reference, the FPU's special cases, seven lazy stacking scenarios, 393 376 shared encodings equal on both cores, 10 million encodings decoded, 70 MIPS with a third of FPU instructions. The Cortex-M3 is unchanged (its 53 tests, speed within 1 %). Still to do: the comparison with the owner's chip.

### Added (2026-11-11, SN-291, Register Viewer: editing and the CPU's registers)

- **Registers edited in the running chip**: a double-click on a Value in the Register Viewer (or F2) takes a number in decimal, `0x` hexadecimal or `0b` binary and writes it to the chip, with the effects of a write by the firmware, also while the run is paused or the firmware is halted by a debugger. A field's edit writes its register with the other fields as shown. A value that does not fit its bits is refused with the reason. The editor keeps what is typed while the value behind it changes.
- **The CPU's own registers** in the tree: R0-R12, SP, LR, PC and xPSR (with its flags) on the STM32F103; the PC and R0-R31 on the AVRs.
- Engine protocol 15 (`WriteRegister`); `McuMachine::poke` writes a 16-bit AVR register high byte first, as firmware does.

### Added (2026-11-11, SN-290, Register Viewer)

- **Register Viewer** (Window menu, Ctrl+Shift+R): the peripheral registers of a board's or chip's microcontroller while it runs, as a tree of peripherals, registers and named fields (the names of RM0008, PM0056 and the AVR datasheets), with the value in hexadecimal and bits, each field's own value, a mark on what changed and a filter by name. The values also show while the run is paused or the firmware is halted by a debugger, and stay when the run stops.
- The registers are looked at without the side effects of a read by the firmware: `USART_DR` keeps its byte and RXNE, `ADC_DR` keeps EOC, the SPI and I2C status sequences are not advanced, SysTick's COUNTFLAG stays (a new `Bus::peek`; the AVRs already had `debug_read`).
- Maps for the STM32F103 (GPIO, AFIO, EXTI, RCC, FLASH, PWR, TIM1-4, USART1-3, SPI1-2, I2C1-2, ADC1-2, DMA1, RTC, BKP, IWDG, WWDG, CRC, SysTick, NVIC, SCB), the ATmega8/8A, ATmega32/32A and ATmega328/328P (the Arduino UNO); a test reads every register of every map from its emulator. The ESP32-C3 has no map yet.
- Engine protocol 14: the window asks for ranges of a board's memory (`WatchRegisters`); they come as one more of the board's memories, sent only when a byte changed.

## 0.18.0 — 2026-11-11

### Added (2026-11-11, SN-289, Memory Viewer)

- **Go to** an address and **Find** a text or bytes in hex (`53 69 6D`) in the Memory Viewer, from the current cell on and round to the start.
- **Bytes edited in the running chip**: a double-click on a byte, or typing over the current one, changes it in the chip while a simulation runs (paused or not). The byte stays as typed until the chip's copy shows it. An AVR's EEPROM, which the chip reads when it starts, is not edited this way.

### Added (2026-11-11, SN-288)

- The protocol decoders of the Logic tab are kept with the window's settings and come back with the next session; a decoder whose signals the circuit on the screen does not have shows no lane.
- External control: `analyzer.set` takes `decoders` (all at once, `[]` removes them) and its reply lists each decoder with what it reads in the window on display (`items` with `time` and `text`), so an agent can read a bus without a screenshot.

### Fixed (2026-11-11, SN-287)

- The chart recorder on the schematic stood still for tens of seconds and then drew a stretch at once: since SN-284 only parts whose live state changed are painted again, and a chart's record is not part of that state (unreleased, found by the owner in the 2026-11-11 preview). A chart is now painted twice a second while its record grows, and at once when the run pauses or stops.

### Added (2026-11-11, SN-286, protocol decoders)

- **Protocol decoders in the Signal Analyzer's Logic tab**: *Add decoder...* reads I2C, SPI or UART from the lanes and shows what it finds as a lane of its own, as a logic analyzer does. I2C: start, repeated start, stop, the address with its direction and acknowledge, each byte; bytes nobody acknowledged in red. SPI: one box per word with MOSI and MISO, modes 0 to 3, 8 to 32 bits, either bit order, an optional select line. UART: one box per frame with its character, framing and parity errors in red, 5 to 9 data bits, parity, an inverted line; the baud rate is found from the shortest pulse seen more than once, or typed. Each decoder reads one window before the one on display, so a frame begun before it is read whole. Checked on example 27 (the bytes of "SimNodus" written to the 24C02 at 0x50, then the address not acknowledged while the chip writes) and example 09 (the text on USART1's TX at a rate found by itself).

### Fixed (2026-11-11, SN-285)

- The Memory Viewer froze the window for several seconds when a large memory was opened (example 39's W25Q32, 4 MB) and kept it busy afterwards: it made a table item for every byte (4.4 million) and went through all of them four times a second. The table is now a model over the bytes, of which only the rows on screen are formatted: it opens in 23 ms (offscreen test). The highlight of bytes that just changed remembers runs of bytes, so a chip erase is one entry; the contents file of a chip is read again only when it changed.
- The engine no longer copies every memory chip at each update of the window to see whether it changed: the microcontroller runner numbers its copies, and a memory is copied and sent only when its number changed.

### Added (2026-11-11, SN-285)

- **Maximum time step of 1 µs** in Simulate > Settings, for the finest detail (PWM edges, switching converters, serial bits). Measured against 10 µs (`simnodus-cli`, owner's laptop): example 01 from 6.2x to 0.6x real time, 07 from 1.6x to 0.14x, 13 from 1.35x to 0.15x, 34 from 0.16x to 0.01x; example 13's PWM RMS reads 1.458 V at 100 µs, 1.630 V at 10 µs and 1.643 V at 1 µs. The analyzer's history of 200 000 samples covers 0.2 s at this step.
- **Components panel**: buttons beside the search field (and the tree's context menu) expand or collapse every category.
- **UART terminal**: the Up and Down arrows in the input line bring back the lines sent before (the last 100).

### Changed (2026-11-11, SN-284, a lighter window while running)

- The Signal Analyzer's oscilloscope paints a frame in a fraction of the time: the trace painter asked for the plot's rectangle once a sample, which measures a text with the font each time (7 ms a frame with example 38's channels, 13 ms with example 64's, 30 times a second). With the analyzer open, the window's thread was busy 28 % of the time with example 38, 45 % with 41, 29 % with 07 and 49 % with 64; now 11 %, 14 %, 12 % and 20 % (owner's laptop, sampling profiler, 10 s runs). The picture is the same.
- The schematic paints again only the parts whose live state changed (brightness, readout, contact, display, pin levels) and, with voltage colors on, only the wires whose voltage changed.
- The oscilloscope does not collect and paint the same picture again while a run that ended stands still, nor a paused or stopped display whose scales did not change.

### Changed (2026-11-11, SN-283, speed)

- Board and chip pins connected to nothing are no longer part of the circuit: their drivers (two external sources and a behavioral source a pin) are left out of the netlist and their levels come from the emulator alone. Circuits with a board run about 2 to 3 times faster again at maximum speed (owner's laptop, `simnodus-cli`, 3 s: example 07 from 5.7x to 15.6x real time, 09 from 5.9x to 17.1x, 13 from 5.5x to 12.9x, 25 from 4.0x to 7.2x, 50 from 7.7x to 17.8x, 58 from 4.8x to 8.2x, 61 from 4.9x to 10.0x). Signals of the examples agree to the third or fourth digit (other time points). Circuits limited by ngspice gain little (23: 1.2x, 26: 0.44x to 0.66x, 64: 0.35x to 0.54x).
- An input connected to nothing reads the chip's own pull-up or pull-down (as before through the circuit), 0 without one, and 0 V on the ADC. A probe or a net label on such a pin keeps it in the circuit; the values shown for a selected board list only the pins in the circuit, and automation explains a `V(U1.PA5)` asked of a pin connected to nothing.
- An AVR board or chip whose RESET pin is connected to nothing starts from power-on alone: the extra external reset at 0 s is gone, so the Arduino UNO's Optiboot starts the sketch at once instead of waiting a second for an upload first (example 58; DTR and avrdude still reset it into Optiboot).
- Tests that watched a run by the clock now step it by its own time (`pause_at`) or run it at a set speed.

### Security (2026-11-11, SN-282, code review)

- A vendor subcircuit kept in a project could carry commands for ngspice outside its `.subckt` block (a `.control` section, `.include`, `.lib`) or as `*#` lines; the text went into the netlist whole and ngspice ran them when the simulation started. Kept text may now hold only its blocks, `.MODEL` statements and comments; anything else makes the part an unknown model. Subcircuits of model folders with a `*#` line are skipped.
- A firmware ELF whose segment is larger than the chip's memory could write past it (STM32F103): the block is now refused.
- The flash and EEPROM files kept beside a project take only letters, digits, `_` and `-` from the designator, which could name another folder.
- A project file with a `format` or `version` of the wrong type, splitter widths whose sum wraps, or a block that contains itself is reported as an error instead of ending the program; a GDB `M`/`X` packet with a length its data does not have is refused.

### Changed (2026-11-11, SN-282, speed)

- Circuits with a board run about 1.4 to 2 times faster at maximum speed with the same results (owner's laptop, `simnodus-cli`, 3 s: example 07 from 3.6x to 5.1x real time, 09 from 3.6x to 5.3x, 25 from 2.6x to 3.5x, 50 from 2.6x to 6.9x, 58 from 2.5x to 4.7x): the pin driver sources ngspice asks for at every iteration (about 400 calls per time point) are found without a lookup by name and their times converted once per step, sampled values go to their rings without a lookup, and the circuit and the firmware look for each other's time for up to 50 µs before they sleep (`src/mcu/brief_wait.hpp`, only with a spare processor).
- STM32 GPIO ports recompute their pins only when a register or input changed (a firmware polling a USART's status did so at every read): the emulator benchmark went from 72 to 99 MIPS.
- Not faster: circuits limited by ngspice itself (examples 23, 26, 64, 65). ngspice's KLU solver was tried and gave no gain on them.

### Fixed (2026-11-11, SN-282)

- The Signal Analyzer's automatic scales could call themselves without end (a freeze, then a crash) with two automatic channels of one unit when one was a small signal around 0 V and the other positive only.
- A UART that had printed more than 1 MiB slowed the run down (the log was trimmed one byte at a time); the level log of a board input driven by the circuit grew without limit; boards kept running after a start that failed for lack of the analog engine; a Resume right after a Pause could be lost.

### Added (2026-11-10, SN-281, chart recorder)

- **Chart Recorder** (Instruments): a two-channel plot placed on the schematic for slow experiments of seconds to hours. Each channel shows the voltage of its + pin relative to its - pin over the whole run from its start; an unconnected + pin turns the channel off, an unconnected - pin measures against ground (1 GΩ to ground per pin). Resized by dragging its corner (or **Width** and **Height**); a **Time window** with a *fixed* (0 to the window) or *rolling* axis in seconds, minutes or hours; an *auto* or *manual* vertical scale.
- Reference data from the bench: **Import...** in the Properties panel reads a CSV (commas, semicolons, tabs or spaces; decimal commas with semicolons or tabs; a header is skipped), with the time and value columns, the time unit and offset and volts or millivolts; the data is kept in the project and drawn dashed over the channel.
- The record keeps the whole run in bounded memory (4096 time steps with first, lowest, highest and last values, merged in pairs as the run grows), stays after Stop and is exported with **Export CSV...** and **Export PNG...**.
- The speed box offers 10x and 100x for slow experiments.
- Example 66: a capacitor charging with τ = 100 s on a chart recorder over ten minutes at 10x, with illustrative (not measured) reference data and the same data as a CSV in `examples/data`.
- Library format: a `chart` section and `"hidden"` parameters (kept in the project and set by `component.set`, not listed in the Properties panel); `parts.describe` marks them.

## 0.17.0 — 2026-11-09

### Added (2026-11-09, SN-280, owner's tests of the examples)

- Sensors worked with the mouse while running, like a potentiometer: the LM75's and DS18B20's temperature, the HC-SR04's distance, the DHT22's temperature (Shift with the wheel: its humidity); the value shows next to the symbol and goes to the chip at once. `sim.control` still sets the quantity in the project, takes the control's parameter (`"control": "humidity"`), a knob position as `"80%"`, and refuses values outside the parameter's range.
- **Initial voltage** of a capacitor and **initial current** of an inductor (default 0), used when a run starts.
- The Signal Analyzer has the **Pause / Resume** button (F6), so a signal can be studied without going back to the schematic.
- Dragging a single wire moves only the segment under the mouse; the wire's ends stay on their pins, and wires and labels on the segment follow it.
- While running, a click on a part's designator or value text, or Ctrl+click, selects the part (its properties and live values) instead of working its control.
- A new ESP32-C3 board runs without a firmware: its flash is erased, the ROM reports `invalid header` and waits for an upload from the Arduino IDE or esptool, which the board keeps.
- The About box names the author.
- Notes on the diagrams of examples 1 to 16, 24 and 45 to 49: every example now explains itself on the canvas.

### Fixed (2026-11-09, SN-280)

- The rotary encoder gave no pulses when turned with the wheel (one step is a whole detent, so A and B never changed) and skipped states when dragged. Its knob now turns through every contact state of each detent at one detent per 20 ms and rests only on whole detents (library fields `rate` and `detents`); example 41 counts each step.
- A transistor's base behind an open switch jumped to 0.5 V at the start of every 1 s segment and settled again (example 4). The voltages of nodes held only by semiconductors, resistors, capacitors and switches now carry over between segments.
- What a run writes to a chip's EEPROM or a board's flash is kept as `<project>-<designator>-eeprom.bin` (or `-flash.bin`): examples 50, 55 and 58 share a folder and all wrote `U1-eeprom.bin`.
- Live values below a picovolt or picoampere show as 0 instead of "0.5fV".
- Example 43: a probe on a short loose wire (an open wire end in the checks) is back on TT1's pin; examples 27 and 40 keep their sensors' original values; example 44's note explains why loopback mixes the greeting with its own echoes.
- A device test read the latest value instead of the one at the asked time and failed when the run got ahead.

### Fixed (2026-11-09, SN-279, owner's tests of the energy preview)

- **Live values** in the Properties panel: a part whose symbol shows an internal quantity (a solar panel's % MPP, a motor's rpm, a battery's % SOC, a sensor's lux) showed that number as its current ("I = 100A"). The current now comes from the part's own measuring source: a solar panel's and a battery's terminal current (negative while a battery charges), the DC motor's current, each phase current of the BLDC and PMSM motors, with speed, load, irradiance, temperature and state of charge as further lines. V and P are given only for two-pin parts (a motor's "V" was the difference of two phases).
- The values set with the mouse while running show next to the symbol: a solar panel's irradiance and temperature, the load of the DC, BLDC and PMSM motors (library field `more_values`).
- Automation: a potentiometer control above 1 or below 0 is refused (`sim.control` with `"5"` on a motor was a load of 500 %); give `"5%"` or `0.05`.
- Example 65 checked at a 10 µs step and with exact edges, in all four combinations: stable, the same speed under a 5 % load ([E-11 results](docs/experiments/E-11-results.md)).
- Examples 61 and 63 laid out again: the note no longer covers the board and the joystick's supply reaches it by a label (61); Q1 mirrored, so its base faces R3, and the labels clear the values (63).

### Added (2026-11-08, SN-277, experimental)

- **Three-phase half-bridge driver with current sense** (Electromechanical): the bridge of E-11 with SO1-SO3 giving each phase current as offset + gain x I (1.65 V + 0.2 V/A by default, DRV8323 style).
- Example 65: field-oriented control of a PMSM motor on a Blue Pill (`firmware/bldc_foc`, fixed point): Clarke and Park transforms, PI loops holding id at 0 and iq at the potentiometer's setpoint, space-vector duties, the angle interpolated between Hall edges. About 0.3x real time.

### Added (2026-11-08, E-11 / SN-276, experimental)

- **BLDC motor**, **PMSM motor (sinusoidal)** and **Three-phase half-bridge driver** (Electromechanical), experimental: three windings in star with trapezoidal or sinusoidal back-EMF, open-collector Hall outputs, inertia, friction and a live load; the bridge has IN and EN per phase and gives the average voltage with the microcontroller's step averages. `tools/generate_bldc_parts.py` writes them.
- Example 64: six-step commutation from the Hall sensors on a Blue Pill (`firmware/bldc_control`, which also does sinusoidal commutation with PB12 to GND and 5 or 20 kHz PWM with PB13 or PB14). It runs at about 0.35x real time; sinusoidal commutation at 10 kHz about in real time ([E-11 results](docs/experiments/E-11-results.md)).

### Changed (2026-11-08, SN-278)

- Faster runs with a board: without exact edges, the firmware's outputs are averaged over at least one maximum step (100 µs), so a step ngspice shortened no longer sees a fast PWM as real switching and the run returns to long steps (ADR 0091 update); ngspice's requests for the boards' pin drivers are resolved once per circuit instead of at every call. Example 64 went from 0.05x to about 0.35x real time, sinusoidal commutation at 10 kHz from 0.12x to 1.16x.
- The three-phase bridge's EN is a conductance in proportion to its average level and its body diodes are straight segments (fewer steps at each commutation).

### Fixed (2026-11-08, found in E-11)

- Blue Pill: a pin with the internal pull-up read high while the circuit held it low from the start (an open-collector output that is on, such as a Hall sensor), until the net changed. Each watched pin now starts at the circuit's low level, as on the AVR chips and the ESP32-C3.

### Added (2026-11-08, SN-275)

- **Lithium batteries** (Sources): lithium-ion (NMC/LCO) and LiFePO4, 1 to 4 cells in series, each with or without protection. Thevenin model: open-circuit voltage from the state of charge (typical curves at 25 °C), series resistance and an RC pair; capacity, initial state of charge and a **time acceleration** that divides the capacity and the RC time constant so a CC/CV charge runs in minutes. The symbol shows the state of charge; past 100 % the voltage rises steeply. The protected versions cut charging above 4.25 V per cell (3.75 V for LiFePO4) and discharging below 2.5 V (2.0 V), with hysteresis, like a DW01. `tools/generate_battery_parts.py` writes them.
- Example 63: an LM317 CC/CV charger for one Li-ion cell (about 0.52 A, then 4.195 V while the current falls).

### Added (2026-11-08, SN-274)

- **Solar panels** (Sources): 1 W and 5 W panels of 12 cells, 10 W and 20 W panels of 36 cells, with a single-diode model fitted from the datasheet values at STC (Voc, Isc, Vmp, Imp, cells, temperature coefficients; all editable; the ideality factor is fitted per preset so the maximum power falls at Vmp). Irradiance (0-1200 W/m², drag or wheel) and cell temperature (-20 to 85 °C, Shift with the wheel) change while running; the symbol shows the power taken as a share of the maximum power point at the present conditions, computed from the same model. `tools/generate_solar_parts.py` writes them.
- Example 62: maximum power point tracking by Perturb & Observe on a Blue Pill (`firmware/mppt_po`, bare metal) with an electronic load (op-amp, IRLZ44N, 1 Ω shunt); it reaches about 99.5 % of the 10 W panel's maximum within 2 s.

### Added (2026-11-08, SN-272 and SN-273)

- **Joystick module** (Switches & Controls), like the KY-023: VRx and VRy from two 10 kΩ potentiometers between +5V and GND, SW closed to GND while the stick is pushed. While running, drag the stick: the knob follows the mouse on both axes and springs back to the center on release (**Spring return** turns that off); click the SW square to push it; the wheel moves X, Shift with the wheel moves Y.
- Example 61: the joystick on a Blue Pill (`firmware/joystick`, bare metal): ADC1 reads both axes, PB0 the switch with the internal pull-up; the UART prints the codes and the direction.
- Several live controls on one part: `interactive.controls` in the part format, `{control:NAME}` in templates, a control area worked by a click and a two-axis `stick`; `sim.control` and `sim.run` events take `"control"` to name one, and `parts.describe` lists them. The engine protocol is now version 13.

### Added (2026-11-08, SN-271)

- DC motor with a load: a **Load** parameter (0-100 % of the stall torque) dragged on the part or turned with the wheel while running, so the current rises and the speed falls as on a real motor; a held load stops the shaft without turning it backwards. A **Mechanical time constant** parameter (50 ms by default, as before) sets the inertia of the rotor and what it drives. Projects saved before keep their behavior (load 0 %).

## 0.16.0 — 2026-11-08

### Fixed (2026-11-08, SN-270, owner's test of uploads through UART0)

- ESP32-C3: Arduino IDE uploads through the DevKit's UART0 (`uart0_link`) were slow and often failed midway, while USB Serial/JTAG uploads worked. The chip's SYSCLK_CONF register read its crystal frequency (CLK_XTAL_FREQ) as 0, so esptool's flasher stub, which divides by it for CHANGE_BAUDRATE, set UART0's divider to 0 and the port stayed at 115200 baud while esptool sent at 921600. Each 16 KB block then took 1.4 s instead of 0.18 s, and passed esptool's 3 s timeout whenever the board ran slower than half of real time. The register now reports 40 MHz and cannot be written. Measured with the Arduino IDE's esptool 5.3.1 and Eterlogic's virtual port pair, a 300 KB sketch at real-time speed: about 5 s in all at 921600 baud (app at about 1 Mbit/s, was 18 s at 161 kbit/s), 10 uploads in a row without a failure; at 40 % of real time it now succeeds where it failed before; USB Serial/JTAG about 2 s.

### Added (2026-11-08, owner's test of the Wi-Fi preview)

- ESP32-C3 Wi-Fi: ping through the gateway. An echo request from a board to the internet or to `host.simnodus` is sent by the computer (Windows `IcmpSendEcho`, Linux ICMP datagram sockets; no administrator rights) and the answer comes back to the board; without an answer the ping times out on the board. Arduino's `ConsoleWiFi` ping only resolved the name before.

### Fixed (2026-11-06, owner's test of the Wi-Fi preview)

- ESP32-C3 Wi-Fi: a board with a fixed address (Arduino's `WiFi.config`, MicroPython's `ifconfig`) got no answers through the gateway, so an NTP clock with a fixed IP never set its time: the gateway sent answers only to addresses the DHCP server had leased. The network now learns each board's address from its packets (IP source, ARP), as an access point does.

### Added (2026-11-06, SN-269, application)

- **Simulate > Wi-Fi Network...** (experimental, ESP32-C3): the project's network (SimNodus's access point on or off; name, WPA2-PSK or open, password, channel), the gateway to this computer's network and the ports of this computer forwarded to boards. The first time a project with the gateway runs on a computer, SimNodus asks before connecting the boards to that computer's network; the answer stays on the computer, not in the project.
- Example 60: an ESP32-C3 web server on the Wi-Fi network; with the gateway allowed, http://127.0.0.1:8080/ shows the board's LED and chip temperature and switches the LED.
- The microcontroller guide's *Wi-Fi* section (English and pt-BR) and the `wifi_*` settings in the automation reference.

### Fixed (2026-11-06)

- The pt-BR translation of the debugger's waiting message (#282) now survives `tools/update_translations.py` (`MainWindow::tr` instead of a local lambda).

### Added (2026-11-06, SN-269, engine)

- A project's ESP32-C3 boards share a Wi-Fi network in a run (E-09): SimNodus's access point is on by default (`SimNodus` / `simnodus-wifi`, WPA2, channel 6), its gateway to this computer off; the settings are in the project (`settings.wifi`, written only when changed) and in `settings.get` / `settings.set` (`wifi_*`). Boards in different runner threads share the air, the access point relays frames between them, and each board has its own MAC address. A board joins the network only when its firmware starts the Wi-Fi. Runs started from the CLI or MCP keep the gateway off unless they pass `"allow_network": true`. The application's dialog comes next.

### Added (2026-11-06, SN-268)

- The Wi-Fi gateway to the computer's network (E-09), off by default: TCP from the boards ends in **lwIP 2.2.1** (vendored unmodified in `third_party/lwip`, BSD-3-Clause, notice in the package) and continues on the computer's sockets; UDP and DNS go through the computer; `host.simnodus` (192.168.4.254) is the computer itself; forwarded ports listen on 127.0.0.1 and reach a board's server. Checked: an Arduino sketch fetching a page from the computer, ESP-IDF's SNTP example over the internet, curl to an Arduino web server on the board. `simnodus-emu --wifi-gateway` and `--wifi-forward HOSTPORT=STATIONIP:PORT`. Not in the application yet (SN-269).

### Added (2026-11-06, SN-267, WPA2)

- WPA2-PSK on SimNodus's virtual access point (E-09): the 4-way handshake with our own cryptography (`wifi_crypto`: SHA-1, HMAC, PBKDF2, the 802.11 PRF, AES-128/256, key wrap, CCM/CCMP, checked against the published vectors), CCMP data frames, and a deauthentication with reason 15 after a wrong passphrase. The ESP32-C3 model gains the MAC's hardware CCMP (the key entries the driver installs) and the **AES accelerator** (typical and DMA modes through GDMA: ECB, CBC, OFB, CTR, CFB8, CFB128). The unmodified ESP-IDF station example, Arduino's `WiFi.begin()` and MicroPython's `WLAN.connect()` join with the passphrase and get 192.168.4.2. `simnodus-emu --wifi-ap SSID[@channel],wpa2[=passphrase]`.

### Fixed (2026-11-06, SN-267)

- ESP32-C3 Wi-Fi: the frames the MAC sent carried the driver's 4-byte FCS placeholder (0xDEADBEEF) at their end.

### Added (2026-11-06, SN-267, open network)

- SimNodus's virtual access point lets ESP32-C3 stations join an open network (E-09): open-system authentication, association, and an IP network behind it (`WifiNetwork`: 192.168.4.1, DHCP for 192.168.4.2-20, ARP, ping; DNS answers "no such name" until the gateway). The unmodified ESP-IDF station example and MicroPython's `WLAN.connect()` get 192.168.4.2. Still only in `simnodus-emu --wifi-ap` and the tests.

### Added (2026-11-05, SN-266)

- ESP32-C3 Wi-Fi MAC model (E-09): TX queues, RX descriptors and interrupts as the unmodified Wi-Fi libraries drive them, the channel read from the RF PLL, ACK timeouts for frames nobody acknowledges. A virtual access point on the air (`WifiAir`: beacons, probe responses, open or WPA2 announced) is found by the ESP-IDF scan and by MicroPython's `WLAN.scan()`. `simnodus-emu --esp32c3` takes `--wifi-ap SSID[@channel][,wpa2]`, `--wifi-log` and `--wifi-pcap file` (frames for Wireshark). Not in the application yet; association, WPA2 and DHCP come next (SN-267).

### Changed (2026-11-05, SN-265)

- ESP32-C3: the Wi-Fi starts instead of hanging (E-09). The PHY's calibration runs, and the station mode starts in ESP-IDF, Arduino and MicroPython: `WLAN.active(True)` returns, and `esp_wifi_start` reaches `WIFI_EVENT_STA_START`. The next boot loads the calibration that the firmware saved. Scans find no network yet, as a board in a room without access points; the virtual access point comes with SN-266 and SN-267. The radio's register blocks are named in the trace.

### Added (2026-11-05, SN-264)

- Wi-Fi test material for experiment E-09 in `tests/experiments/esp32c3`: six unmodified ESP-IDF v5.5.2 examples (scan, station open and WPA2-PSK, HTTP server, SNTP, UDP server), two Arduino-ESP32 sketches (`WiFiClient`, `WebServer`) and three MicroPython scripts, with their SHA-256 and build settings. The E-09 plan records the owner's decisions (station first; our own WPA2 crypto; lwIP for the gateway; the gateway off by default and confirmed on a project's first run on a computer), the licences of the sources and the baseline: every image stops in the PHY's full calibration. Nothing changes in the application.

### Added (2026-11-05, SN-250 plan)

- Plan of experiment E-09, Wi-Fi for the ESP32-C3 (`docs/experiments/E-09-plan.md`): the question, a probe of the official MicroPython image (its `WLAN.active(True)` waits in the ROM's analog I2C set-up, before any MAC register), the oracles and sources, the predeclared gates G9a-G9e, the owner's decisions DE9a-DE9c and tasks SN-264..SN-269. No emulator code yet.

## 0.15.0 — 2026-11-05

### Changed (2026-11-05, owner's test of SN-262)

- The *Waiting for the debugger* message of a debug run names only the debugger for the circuit's chip (`avr-gdb`, `riscv32-esp-elf-gdb`, or STM32CubeIDE / `arm-none-eabi-gdb`) instead of all of them; with several boards it lists each board's debugger and port (3333, 3334, ...).

### Added (2026-11-05, SN-262)

- **GDB for the AVR chips** (ATmega8/8A, ATmega328/328P, ATmega32/32A and the Arduino UNO): Simulate > Debug Firmware with GDB works with `avr-gdb` (Microchip Studio, Microchip's AVR toolchain, MPLAB XC8, Linux's `gdb-avr`). The server speaks avr-gdb's registers (r0-r31, SREG, SP, PC as a byte address) and address spaces (flash from 0, the data space from 0x800000, the EEPROM from 0x810000): breakpoints, watchpoints on the SRAM and the I/O registers (`watch`, `rwatch`, `awatch`), `stepi`/`next`, Ctrl-C, `monitor reset` (as at power-on, so the UNO's Optiboot starts the sketch at once), detach. `load` writes the ELF's flash and EEPROM as a programmer does and the next run starts from reset, as on the Blue Pill; the board's firmware may stay empty while debugging; the ELF's fuses are accepted but the part's stay. Reading an I/O register in the debugger has no side effects (UDR, ADCL, SPDR, TCNT1's TEMP); with a debugger attached, `BREAK` halts the firmware. Breakpoints outside the code and watchpoints on the EEPROM are refused (gdb reports the first, watches the second by stepping). `simnodus-emu --avr` takes `--gdb PORT` and the ATmega32/32A. Checked with avr-gdb 7.8 from Microchip Studio 7 on the AVR examples' firmware and an Arduino sketch.

### Added (2026-11-04, check for joined net labels)

- The pre-run checks (window and `circuit.check`) warn with `label-conflict` when one net carries two different names: two labels on one point, labels joined through a wire or pin, a label on the ground net, or a power symbol beside a label of another name. The message names both nets and the item points at the place. Before, the nets were joined in silence (a VCC label touching an SCL label tied the I2C clock to the supply).

## 0.14.0 — 2026-11-04

### Fixed (2026-11-04, owner's test of the Arduino UNO)

- An upload from the Arduino IDE through Eterlogic's virtual port pair failed with "not in sync: resp=0x30": the pair does not pass avrdude's DTR on, so the board never restarted into Optiboot and the sketch echoed avrdude's bytes. The UNO's USB bridge now also restarts the board when avrdude asks a running sketch for the bootloader twice (STK_GET_SYNC); checked with avrdude 8.0 from the Arduino IDE on COM1/COM2.
- The UNO's L LED sits clear of the pin labels and shows as a faint circle while it is off; the reset button no longer touches AREF's label.

### Added (2026-11-04, SN-263)

- **ATmega32-PU** and **ATmega32A-PU** parts (Microcontrollers, PDIP-40), experimental: ports A to D, RESET, XTAL1 and XTAL2 as pins of their own, Timer0 with OC0, INT2 (asynchronous), the factory JTAGEN holding PC2-PC5 until JTD is written twice, the differential ADC channels with gain, the 1.22 V bandgap, ADC auto triggering from SFIOR, Timer2's crystal on TOSC1/TOSC2 (PC6, PC7); the Fuses... dialog shows JTAGEN and OCDEN. Example 59 and the owned firmware `avr32_demo`.

### Added (2026-11-04, SN-261)

- **Arduino UNO R3** part (Microcontrollers), experimental: an ATmega328P at 16 MHz with the Arduino fuses and **Optiboot** in its boot section (GPL-2.0-or-later, shipped with its source in `third_party/optiboot`). Its pins carry the header names (D0-D13, A0-A5); 5V and 3V3 are outputs; the L LED on D13 and the reset button work on the board. Its USB connector links the USART to the computer (virtual port pair or `tcp:PORT`), and DTR resets the board as the Arduino IDE and avrdude do before an upload; Optiboot writes the sketch with SPM.
- A run keeps an AVR's flash once a bootloader wrote it (`<designator>-flash.bin`, the board's next firmware) and its EEPROM (`<designator>-eeprom.bin`) as two memories of the board; a `.bin` firmware loads as the whole flash.
- Example 58 (the UNO with the serial example built for 16 MHz).

### Added (2026-11-04, SN-260)

- **ATmega328P-PU** and **ATmega328-PU** parts (Microcontrollers, PDIP-28), experimental until compared with a real chip (ADR 0108). They run in the ATmega8's emulator, which now maps each chip's registers and interrupt vectors onto one machine: 32 KB of flash, 2 KB of SRAM, 1 KB of EEPROM, two-word vectors; the extended fuse (BODLEVEL), CKDIV8 and CLKPR with the clock changing at run time; Timer0 and Timer2 with two outputs each in eight waveform modes; the pin change interrupts PCINT0-23; EICRA/EIMSK; the watchdog's interrupt mode, its 128 kHz oscillator and the reset WDRF keeps on; the 1.1 V reference, the temperature sensor (read as at 25 °C) and the ADC's auto trigger; USART0's UCSR0C/UBRR0H; the EEPROM's EEPM modes; DIDR0/1, GPIOR0-2, PINx toggling, extended standby; signature and fuse reads. The **Fuses...** dialog shows the 328's fields and the extended fuse; the Memory Viewer shows its 1 KB EEPROM; `simnodus-emu --avr atmega328p` runs it on the command line.
- Examples 55 (serial after CLKPR, the temperature sensor, a counter in the EEPROM), 56 (four PWM outputs and an ADC triggered by Timer0's overflow) and 57 (power-down woken by the watchdog, a pin change and INT0), with their owned firmware in `examples/firmware/avr328_*`.

### Changed (2026-11-04, decision DE10)

- The **ATmega8-PU** and **ATmega8A-PU** are no longer experimental (ADR 0108). The owner ran examples 50, 51, 52 and 54 on a real ATmega8 and saw the same serial output, PWM, crystal clock, EEPROM and sleep timing as in the simulation (E-10, G10b.9). The ADC, the analog comparator and the brown-out levels stay labeled approximate until they are measured on a chip.

### Fixed (2026-11-02, owner's test of the ATmega8 preview)

- The ATmega8's EEPROM in the **Memory Viewer**: **View...** beside the EEPROM property showed "no memory chip"; it now shows the chip's 512 bytes, live while running, and **Load...** (stopped) makes a file the chip's EEPROM.
- What a run wrote to a chip's memory (the ATmega8's EEPROM, the ESP32-C3's flash) in an example's copy was lost when the project was saved afterwards; saving now keeps it, and the message after the run says so.

### Added (2026-11-02, ATmega8 sleep, Timer2 asynchronous, power)

- The ATmega8's **sleep modes** (SN-259): Idle, ADC Noise Reduction, Power-down, Power-save and Standby with their wake-up sources, the timers standing still without the I/O clock, the oscillator's start-up on waking. **Timer2 asynchronous** on a 32.768 kHz Crystal between TOSC1 and TOSC2, running in Power-save, with its update-busy flags.
- A bare ATmega8 reads **VCC, AVCC and AREF** from the circuit: no power below about 1.4 V (and a power-on reset when it returns), **brown-out** with BODEN and BODLEVEL, a warning below the datasheet's minimum supply for the clock, and the ADC's AVCC and AREF references as the circuit has them.
- Example 54 (a real-time clock on a watch crystal, sleeping in Power-save) and the owned firmware `avr_sleep`. The ATmega8 is complete for E-10's gate G10c; it stays experimental until it is compared with the owner's chip.

### Added (2026-11-02, ATmega8 SPI and TWI)

- The ATmega8's **SPI** master (SN-259): SCK, MOSI and MISO bit by bit on the pins in the four modes and both bit orders, SPIF with its interrupt, WCOL, and SS ending master mode. The **TWI** (I2C) master: SDA and SCL open drain at the TWBR/TWPS bit rate, START, repeated START, address, data, ACK/NACK and STOP with the TWSR status codes, and clock stretching. Example 53 (an LM75 and a 24C02 over TWI, a 74HC595 over SPI) and the owned firmware `avr_bus`.

### Added (2026-11-02, ATmega8 ADC and analog comparator)

- The ATmega8's **ADC** (SN-259): ADC0-ADC5, the bandgap and GND, the AVCC and internal 2.56 V references, single and free-running conversions with their timing; each reads the circuit's voltage at its sampling instant. The **analog comparator** with its interrupt and Timer1's input capture, sampled every 10 µs. Example 52 (a potentiometer on the ADC setting a PWM, a student project in small) and the owned firmware `avr_adc` and `avr_station`.

### Added (2026-11-02, ATmega8 in the circuit, experimental)

- **ATmega8-PU and ATmega8A-PU** parts (Microcontrollers, PDIP-28, experimental; SN-258, experiment E-10): the bare AVR chips run `.hex` or `.elf` firmware in the circuit, with their pins at 5 V, the USART in the terminal (and **USART to the computer**), and the fuses as properties (**Low fuse**, **High fuse**, **Lock bits**; the factory values give the internal 1 MHz). An ELF's fuses apply as a production programmer writes them.
- **Crystal** part (Passive): between a chip's XTAL1 and XTAL2 its frequency is the clock when the fuses select a crystal; without one, the chip does not start, as on a breadboard.
- What the firmware writes to the EEPROM is kept beside a saved project as `<designator>-eeprom.bin`, the chip's **EEPROM** property for the next run.
- **Fuses...** in an ATmega8's properties: the fuse and lock bytes decoded field by field (clock source and start-up time, brown-out, CKOPT, RSTDISBL, WDTON, EESAVE, boot section, lock modes), in step with the hex bytes, with the factory values one click away. When a run starts, an ELF's fuses become the chip's properties in one undoable step.
- Examples 50 (the USART at 9600 baud with a counter in the EEPROM) and 51 (a blink at 16 MHz with a crystal); user guide section *ATmega8 and ATmega8A* in English and pt-BR.

### Added (2026-11-02, AVR core, not yet in the application)

- The ATmega8 machine (`src/emu/atmega.*`, SN-257): ports, INT0/INT1, Timer0/1/2 with every waveform mode exact in cycles, the USART bit by bit on its pins, the EEPROM with its write time, the watchdog, the resets, self-programming, and the fuses (clock source, start-up time, boot section, RSTDISBL, EESAVE, WDTON). Firmware from Intel HEX or avr-gcc ELF files (their EEPROM, fuse and lock sections applied). Owned example firmware in `examples/firmware/avr_*` (`tools/build_avr_firmware.py`), and `simnodus-emu --avr atmega8` runs them from the command line. The parts for the circuit come next (SN-258).
- The AVRe+ core of the ATmega8, ATmega32 and ATmega328 family (`src/emu/avr_cpu.*`, SN-256, experiment E-10): every instruction with the cycle counts of the AVR Instruction Set Manual, interrupts with their timing, and hooks for the machine. Gate G10a met: directed tests from the manual, 0 differences against avr8js on 1 500 random instruction blocks (`tests/experiments/avr-differential`), and about 120-140 MIPS on the owner's laptop (10-13x real time at 16 MHz). No part uses it yet; the ATmega8 machine comes next (SN-257).

### Fixed (2026-11-02, GDB with an IDE)

- GDB server: a client that connects while another is attached now replaces it once it sends its first packet. Before, it waited unanswered and failed with "Remote replied unexpectedly to 'vMustReplyEmpty': timeout", as when Espressif-IDE relaunched its debug session while the previous one was still connected. Connections that gdb opens and closes without a word do not take over.
- ESP32-C3: a single step (`stepi`) did not move when the machine's timers had just asked the core to stop (at the reset vector, for example), nor from a core asleep in WFI. It now runs one instruction; WFI steps as a NOP, as with halting debug.
- Guide: Espressif-IDE setup, and why the halt at 0x40000000 shows no debug information (the ROM; its symbols can be loaded from `roms/esp32c3_rev3_rom.elf`).

### Fixed (2026-11-01)

- The ESP32-C3's **Firmware** may be an application image (ESP-IDF's or Espressif-IDE's `build/app.bin`, the Arduino IDE's `.ino.bin`) when the build's `flash_args` is beside it: SimNodus places the bootloader, the partition table and the application as `esptool write-flash @flash_args` does. Without `flash_args` a message says to choose the merged image; before, the ROM faulted loading the application as a bootloader ("Exception 7 ... in ets_run_flash_bootloader", the owner's test of 2026-11-02 with an Espressif-IDE build).
- `simnodus-cli`: `sim.control` with a chip's or board's new value during a run (an LM75's temperature, the ESP32-C3's Chip temperature) could crash the CLI: the project edit replaced the component library that the run still read. The replaced library now stays alive until the run ends, as in the window. Found while checking the preview package (about half the runs of example 49 with a temperature change crashed).

### Added (2026-11-01, GDB for the ESP32-C3)

- Simulate > Debug Firmware with GDB works with the ESP32-C3 (SN-249): `riscv32-esp-elf-gdb` connects to the board's port, with the RISC-V registers (x0-x31, pc, the machine CSRs), breakpoints, watchpoints, stepping, Ctrl-C, `monitor reset halt` and detach; the circuit stands still while the firmware is halted. The firmware starts halted at the ROM's reset vector; gdb reads the ELF's symbols (no `load`: the flash comes from the board's Firmware or esptool). Checked with `riscv32-esp-elf-gdb` 16.3 on ESP-IDF's blink: a breakpoint at `app_main`, a backtrace through FreeRTOS, `next`, a watchpoint, detach.
- The RISC-V core stops at breakpoints and watchpoints and, with a debugger attached, at `ebreak`; the GDB server works through a chip-independent target (the Blue Pill's behaviour is unchanged). `simnodus-emu --esp32c3 ... --gdb PORT` for developers.

### Added (2026-11-01, ESP32-C3 continuous ADC and temperature sensor)

- The ESP32-C3's ADC converts continuously with DMA (SN-247): the digital controller's timer, pattern table and EOF count, each conversion taking the circuit's voltage at its own time, results through the GDMA in link as ESP-IDF's `adc_continuous` driver reads them. Example 49 samples a 50 Hz sine on GPIO0 and a potentiometer on GPIO1 at 20 kHz (10 000 samples per second each, calibrated within 2 %).
- The ESP32-C3's temperature sensor measures the board's new **Chip temperature** property (25 °C, changeable while running, also with `sim.control`), in the range ESP-IDF's driver selects through the analog blocks' internal I2C bus (now modelled as stored registers); ESP-IDF's driver, MicroPython's `esp32.mcu_temperature()` and Arduino's `temperatureRead()` checked. Engine protocol 12 (a board's live parameters).
- Fixed: the ESP32-C3's GDMA raised interrupt sources 47-49 instead of 44-46 (ETS_DMA_CH0..2); drivers that wait for the GDMA's own interrupt (the continuous ADC) now get it. The GDMA in link continues after an EOF, as the ADC's descriptor ring needs.

### Added (2026-11-01, MicroPython's files kept)

- What an ESP32-C3's firmware writes to its own flash is kept between runs as uploads are (SN-248): MicroPython's files (copied with Thonny or `mpremote fs cp`), ESP-IDF's NVS and Arduino's `Preferences` are saved in `<designator>-flash.bin` beside the project when the run stops, which becomes the board's firmware, so the next run starts with them and runs `main.py` at boot. Before, only a flash written after a download boot was kept. Nothing is written beside an example copy that was not saved under a name (before, an upload into such a copy was saved in the examples folder). The MicroPython workflow is in the microcontroller guide (English and pt-BR).
- Fixed: the flash kept when a run stops now has the last writes; it was the copy of up to 0.2 s of simulated time earlier, so a run stopped right after an upload or a file write could keep it incomplete.
## 0.13.0 — 2026-11-01

### Added (2026-11-01, links)

- The README, the user guides (English and pt-BR) and the package README point to the SimNodus YouTube channel (https://www.youtube.com/@SimNodus) next to Discord (SN-241).

### Added (2026-10-29, ESP32-C3 serial to the computer)

- The ESP32-C3 board's USB connector reaches programs on the computer (SN-252, ADR 0107): the parameters **UART0 to the computer** and **USB Serial/JTAG to the computer** take a serial port (one end of a virtual port pair such as com0com, for the Arduino IDE and Thonny) or `tcp:PORT`, a server on 127.0.0.1 speaking RFC 2217 (`rfc2217://localhost:PORT` in esptool and mpremote) or raw bytes. Engine protocol 11.
- Upload through the link (SN-253): DTR and RTS reach EN and GPIO9 through the DevKit's auto-reset circuit on UART0, and the USB Serial/JTAG's reset logic on the chip's USB, so esptool and the Arduino IDE put the chip in download mode and the unmodified ROM loader and flasher stub write the flash (`esptool write-flash` at 921600 baud checked: hash verified, the new firmware boots). When the run stops the uploaded flash is saved as `<designator>-flash.bin` beside the project and becomes the board's firmware.
- UART0 and UART1 at the pin level (SN-254): frames leave bit by bit on the TX signal (GPIO21 by IO_MUX, or any pad through the matrix) at the baud rate and format, and frames on the RX signal (GPIO20) are decoded, so the Serial Port part and other boards talk to the ESP32-C3's pins; bytes from the terminal or a link arrive one frame apart. The boot log now takes its real time at 115200 baud (an application starts some 0.2 s later than before).
- Fixed after the owner's test of the preview: the USB Serial/JTAG port also starts download mode on the classic DTR/RTS sequence (esptool and the Arduino IDE use it through a virtual pair or RFC 2217, where they cannot tell the port is the chip's USB); an ESP32-C3 input starts at the circuit's low level, so a pull-up enabled against a resistor to ground reads 0 from the first read (it read 1 until the first change). The Messages panel says when new firmware is being written through the USB connector (it becomes the board's firmware when the run stops).
- Emulator details found on the way: UART autobaud (the ROM's download mode), interrupts taken three instructions after their line rises, `UART_FSM_STATUS`, a receive FIFO overflow message, SPI1 user reads without `USR_COMMAND` (the ROM's reads), and the data bus past SRAM1 reading 0. `simnodus-emu` has `--strap`, `--link uart0=tcp:4000` and hexadecimal bytes (backslash, x, two digits) in `--uart0`/`--usb` text.

### Added (2026-10-28, ESP32-C3 board)

- **ESP32-C3-DevKitM-1** board in Microcontrollers, **experimental** until it is compared with a real board (decision DE1, ADR 0106; SN-246): it runs a flash image (`.bin` from address 0: ESP-IDF, Arduino or MicroPython) in SimNodus's own emulator next to the circuit, with GPIO0-10 and 18-21 on its headers (33 Ω outputs, 0.825 V / 2.475 V input thresholds), UART0 and USB Serial/JTAG in the terminal, GPIO lanes in the Logic tab, LEDC PWM and one-shot ADC readings of the circuit's voltages. Example 45 runs ESP-IDF's blink. The package contains Espressif's ROM ELF (`roms/`, Apache-2.0). Not yet: I2C, SPI, RMT, Wi-Fi, GDB.
- The microcontroller runner and the chips' bus (`DeviceBus`) work through an emulator machine interface (`mcu::McuMachine`) instead of the STM32F103 directly; part files name their chip (`mcu.chip`); engine protocol 10. The Simulation settings text gives the board's own pin model.

### Added (2026-10-28, ESP32-C3 RMT)

- The ESP32-C3 board's RMT transmit channels send pulse trains with their exact timing (SN-247): symbols in the RMT memory with wrap-around refills, threshold and end interrupts, loops and the idle level. WS2812B strips light from ESP-IDF's RMT driver, Arduino's `rgbLedWrite` and MicroPython's `neopixel` (bits measured at 0.8 µs / 0.4 µs high). Example 48 runs a light along a strip.

### Added (2026-10-28, ESP32-C3 SPI)

- The ESP32-C3 board's SPI2 works as a master with SimNodus's SPI chips at the pin level (SN-247): modes 0-3, hardware CS0-CS5, command, address and dummy phases, data from the W0-W15 buffer or through the GDMA controller (descriptors in SRAM), pins through the GPIO matrix or IO_MUX. ESP-IDF's SPI master driver with DMA, Arduino's `SPI` and MicroPython's `machine.SPI` run unchanged (1 MHz SCK measured at 1.000 µs). Example 47 reads an MCP3208 and programs a W25Q32.

### Fixed (2026-10-28, automation)

- A relative file parameter given to `component.add` or `component.set` (a firmware) starts from `hello`'s `directory`, as the command's description says, and is kept relative to the project's folder; before, a new project saved it relative to the program's current folder.

### Added (2026-10-28, ESP32-C3 I2C)

- The ESP32-C3 board's I2C0 works as a master with SimNodus's I2C chips at the pin level (SN-247): ESP-IDF's I2C master driver, Arduino's `Wire` and MicroPython's `machine.I2C` run unchanged (100 kHz SCL measured at 10.00 µs; clock stretching; a missing chip answers NACK). The GPIO matrix now routes input signals (`FUNCn_IN_SEL_CFG`). Example 46 reads an LM75 and writes a 24C02 with ESP-IDF.

### Fixed (2026-10-28)

- ESP32-C3: a chip answering at once on a pin's net (an I2C ACK) no longer loses its level to the pad's earlier value.

- `view.pace` waits its full time even when its wait ends early (the `gui-editor` test failed now and then).

### Added (2026-10-28, experiment E-08)

- ESP32-C3 machine: LEDC PWM with edges at their exact times on the pins (MicroPython's `machine.PWM`, ESP-IDF's LEDC driver) and one-shot ADC readings of a voltage set on a pin, consistent with ESP-IDF's calibration (MicroPython's `ADC.read_uv`) (SN-247). `simnodus-emu --esp32c3 --input GPIO=1.2V@ms`.

- The ESP32-C3 machine gets GPIO (outputs, inputs from outside, pin interrupts), UART receive, the timer-group and RTC watchdogs, light and deep sleep with timer wake-up, and the reset button (SN-244, second part): ESP-IDF's blink, esp_timer and FreeRTOS examples and an Arduino-ESP32 sketch run unmodified; from MicroPython, `machine.Pin`, `Pin.irq`, `machine.UART`, `time.sleep_ms`, `machine.WDT` and `machine.deepsleep` behave as on the board. `simnodus-emu --esp32c3` takes `--uart1` and `--input GPIO=level@ms` and prints pin changes.
- An ESP32-C3 machine in the emulator (SN-244, first part): unmodified ESP-IDF and official MicroPython flash images boot from the chip's ROM, rebuilt from Espressif's ROM ELF (`third_party/esp-rom-elfs`), through the second-stage bootloader to the application; the MicroPython REPL works over USB-Serial-JTAG and its files stay in the flash. `simnodus-emu --esp32c3 image.bin` runs one. Not yet available in the application.

- A RISC-V core for the coming ESP32-C3 (experiment E-08, SN-243): RV32IMC with Zicsr and Zifencei, machine and user modes, physical memory protection, traps and interrupts, in `src/emu/riscv_cpu.*`, with a bare test machine at QEMU virt's addresses. It passes the 90 applicable riscv-arch-test 2.7.4 tests and matches QEMU on 8 192 random instruction blocks; `simnodus-emu` runs RISC-V ELF files on the test machine. Not yet available in the application.

## 0.12.0 — 2026-10-27

### Added (2026-10-27, conveniences)

- `sim.control` takes `"over": "2s"` to turn a potentiometer, an adjustable source or a sensor smoothly from where it is, and also sets a chip's value that changes while running (an LM75's temperature, an HC-SR04's distance), so scripts use one command for every knob; `project.new` takes a `"name"` that the window's title shows until the project is saved (SN-240).

### Added (2026-10-27, recording layout)

- Camera and layout for recordings (SN-239): `view.fit` and `view.show` take `ms` for a smooth zoom and pan instead of a jump; `view.panels` shows or hides Components, Properties and Messages or leaves the canvas alone; `view.font` scales the interface's text and `simnodus.exe --scale 1.5` the whole interface; `view.dialog` opens and closes the Keyboard Shortcuts and About dialogs without holding the commands that follow. `ui.click` and `ui.key` answer before their click or key is handled, so one that opens a dialog does not hold the command.

### Added (2026-10-27, tutorials)

- Recorded tutorials show the hand (SN-238): `view.pointer` (a drawn pointer that glides to a target and shows clicks), `view.keys` (a key badge), `view.highlight` (a pulsing outline around a panel, a button or a part, without selecting it), `view.locate` (screen positions in logical and physical pixels), and `ui.move`, `ui.click`, `ui.drag`, `ui.key` and `ui.type`, which act through the real widgets: the Components search filters as letters are typed, a part follows the pointer before a click drops it, a wire goes from pin to pin, a value is typed into Properties. Targets are grid points, pins, parts, toolbar buttons, Components entries, Properties fields, menus and analyzer tabs. `view.caption` takes a `position` (top, center, bottom, corners) and a `size`.

### Added (2026-10-27, serial port)

- Serial Port (computer), category External I/O: a serial port of this computer (a USB-serial adapter, a virtual port) on RX, TX and GND of the circuit at TTL levels. Port, baud rate (300 to 921600), data bits, parity, stop bits and level (3.3 or 5 V) in Properties; the Port lists the computer's ports and takes a typed name; `loopback` sends back what it receives. The port opens when a run starts; a missing or busy port is a message and the run goes on. A board's USART receiving from the part decodes any baud rate without exact edges. Example 44; ADR 0105 (SN-237).

### Added (2026-10-27)

- `analyzer.set` and `analyzer.autoscale` control the Signal Analyzer from `simnodus-cli connect` and MCP: tab, timebase, roll or triggered mode, trigger source, level, slope and sweep, cursors and their positions, the selected channel, per channel visibility, scale and offset, the Logic tab's lanes (voltage probes included, without ticking them by hand) and threshold, the side panel (hidden, the plot fills the window), a stopped display and the time window; the reply lists every setting (SN-234).
- While an interactive run is paused or the display is stopped, the mouse wheel zooms the time axis around the pointer and dragging pans it, on the scope and on the Logic lanes, over the retained history (SN-236).

### Changed (2026-10-27)

- A channel's scale starts as Auto: fitted once data arrives and again when its signal leaves the screen. A channel without range (a logic output still at 0 V) takes the scale of the other channels of its unit, or 1 V/div, instead of a tiny one. Choosing a scale or moving the channel by hand keeps it; Autoscale makes every channel Auto again. Channels keep their settings in the next run (SN-235).

### Changed (2026-10-26)

- A new value of a part simulated by ngspice (a resistor, a capacitor, a source's voltage) applies at once in an interactive run: the run ends its segment there and continues from the present state with the value, as at a segment boundary. Values that change the circuit's elements or nodes, boards and transient runs still apply at the next run (SN-232).
- Autoscale puts 0 V at the same height for all channels of one unit (one division above the bottom when all are positive, below the top when all are negative, the center otherwise); each channel keeps its own scale (SN-233).

### Added (2026-10-26)

- `view.fit` takes an `area` of grid points to frame a circuit before it is built and a `region` of the canvas to fit it in, so that a recorded tutorial keeps one zoom from the first part and leaves room for the Signal Analyzer (SN-231).

### Documentation (2026-10-26)

- The README, the roadmap status, the product architecture (device analog and internal pins, pixel screens, sound) and the user guides (English and pt-BR: release 0.11, examples 29-43) describe release 0.11.

## 0.11.0 — 2026-10-26

### Documentation (2026-10-26)

- The README, the user guide (English and pt-BR) and the package README point to the SimNodus Discord server (https://discord.gg/AsjGNtMnef) for questions, shared circuits and bug reports, next to GitHub Issues.

### Added (2026-10-26)

- File > Save with Firmware copies the files a project names (each board's `.elf`, memory contents files) into `<name>_files` next to the `.snx` and points the parts at the copies, so a student's project opens and runs on another computer (SN-219). `project.save` takes `"with_files": true` for the same in `simnodus-cli` and MCP.
- Placement shortcuts V (voltage source), I (current source), Shift+V (voltmeter) and Shift+I (ammeter) (SN-220).

- Sensors and transducers (SN-221, category Sensors, `tools/generate_sensor_parts.py`): LM35, NTC thermistor, PT100/PT1000, type K thermocouple (NIST tables), LDR, BPW34 photodiode, ACS712 current sensor, load cell, A3144 Hall switch, PC817 optocoupler and solenoid. The measured quantity is dragged or wheeled while running across the sensor's range and shown on the symbol; `sim.control` also takes it with its unit (`"35 °C"`). Example 36.

- Logic chips in DIP packages (SN-222, category Logic chips (DIP), `tools/generate_logic_chip_parts.py`): 74HC00, 02, 04, 08, 14, 32, 86, 74, 138, 157 and 245 as behavioral SPICE with VCC and GND pins (outputs draw their current from VCC; the 74HC14 RC oscillator runs at its real frequency), 74HC161, 74HC193, 74HC165 and CD4017 as digital devices. Example 37 (LED chaser).

- I2C chips (SN-223): BMP280 pressure sensor (the datasheet's compensation gives the set values), MPU6050 accelerometer and gyroscope, DS3231 real-time clock (runs from `now` or a start date; alarms and the SQW output), TCS34725 color sensor, and the SSD1306 OLED, 128x64 or 128x32, whose picture appears on the schematic (white, blue or yellow-blue). Firmware `hal_i2c_oled` and example 38.

- SPI chips and the load cell amplifier (SN-224): MCP3208 A/D converter reading the circuit's voltages, MCP41010 digital potentiometer setting a resistance in the circuit, W25Q32 4 MB flash with the datasheet's busy times, microSD card in SPI mode with an image file, HX711. Chips can now read analog pins (`device.analog_pins`) and drive a value inside their part (`device.internal_pins`). Firmware `hal_spi_sensors` and example 39.

- Timed one-wire chips (SN-225): DS18B20 1-Wire thermometer (ROM commands with search, conversions with the datasheet's times), DHT22/DHT11 humidity sensor, HC-SR04 ultrasonic sensor and a strip of WS2812B RGB LEDs whose colors appear on the schematic. Firmware `hal_onewire_sensors` and example 40.

- Motors and motion (SN-226, category Motors & motion, `tools/generate_motion_parts.py`): L298 dual H-bridge, ULN2003, bipolar and 28BYJ-48 stepper motors showing their shaft angle, a rotary encoder turned by dragging or the wheel, and a hobby servo whose horn is drawn on the schematic. Firmware `hal_motion` and example 41.

- Power and interface parts (SN-227, category Power & interface, `tools/generate_interface_parts.py`): LM2596 buck regulator, averaged, as the chip and as the adjustable module (trimmer dragged while running), TL494 PWM controller, MAX485 RS-485 and MAX232 RS-232 transceivers.

- Buzzers with sound (SN-228): active and passive buzzers heard through the computer's speakers while running (Windows; Simulate > Sound), showing their frequency. Firmware `hal_buzzer` and example 42.
- Parts for automation lessons (SN-229): inductive proximity sensors NPN and PNP (24 V), a two-wire 4-20 mA transmitter, the HC-SR501 PIR and the IRLZ44N power MOSFET. Example 43.

### Fixed (2026-10-27, the owner's test of the 0.11.0 package)

- Buzzers were silent while running and went on sounding after Stop: each new note restarted the system sound, which takes 0.1-0.3 s to start. The tone now streams from an open audio device, follows a new frequency within about 50 ms and stops with Pause and Stop.
- Example 38 showed a higher pressure than the BMP280 was set to: its firmware put the calibration words dig_P2-dig_P9 one place off. It also rounds the pressure now; the example's test reads the values on the OLED.
- The A3144 drew its supply current like a 1 kOhm resistor (24 mA at 24 V) and its output had no limit; it now draws about 4 mA at any supply and its output sinks at most about 25 mA.

### Fixed (2026-10-26)

- Readouts of a part at rest no longer show numerical dust (a DC motor's "7.9e-14 rpm" is 0).
- A chip event scheduled by an input (a 1-Wire presence pulse 30 µs after a reset, an echo after a trigger) happened only at the next 100 µs window; the core now stops for it at its time.
- `simnodus-cli` no longer stops when a board sends bytes that are not UTF-8 (an erased memory's 0xFF on a serial port): they are replaced in the JSON answer.
- `project.save` to another folder from `simnodus-cli` now keeps relative firmware and contents paths pointing at the same files, as the window already did.

## 0.10.0 — 2026-10-25

### Summary

- The user guides in Brazilian Portuguese; Help > User Guide follows the interface language.
- Classroom robustness pass: all 35 examples checked from the command line and driven in the window like a student; counters, flip-flops and decoders run 2-3x faster; one message per floating group of nets.

### Changed (2026-10-25, classroom robustness pass)

- Counters, flip-flops, latches, the shift register and the 4511/7447 decoders compute each input threshold once instead of repeating it in every equation (`tools/spice_levels.py`); results are identical and runs faster: example 21 from 2.2x to 6.0x real time, 23 from 0.54x to 1.2x, 32 from 1.3x to 2.2x. The 555 keeps its model (its self-holding latch flipped at an interactive segment boundary with shared thresholds).

### Fixed (2026-10-25, classroom robustness pass)

- A group of floating nets joined by resistors is reported once instead of once per net (a resistor between two floating nets gave two identical messages).

### Added (2026-10-25, classroom robustness pass)

- `tools/examples_pass.py` runs every example through `simnodus-cli` (check, run, speed, messages) and `tools/examples_gui_pass.py` drives every example in the real window like a student (run, operate every control, pause, stop, save a copy, reopen and check it). Both passed on all 35 examples; the user guide lists the four examples that run close to or below real time.

### Added (2026-10-25)

- The quick start, the user guide and the microcontroller guide in Brazilian Portuguese (`docs/user/pt-BR`, folder `pt-BR` in the packages); Help > User Guide opens the Portuguese guide when the interface is in Portuguese. `check_repository.py` fails when an English guide changes until its translation follows (each translation records its source's SHA-256).

## 0.9.0 — 2026-10-25

### Summary

- The Blue Pill's firmware runs at the speed of the real chip: Cortex-M3 instruction timing with flash wait states, calibrated on the owner's board (29 of 30 measurements within 5 %; SN-181). The owner's own CubeMX ADC+DMA project matched the board.
- Fixes and polish from the owner's test: adjustable sources drag the right way, the simple transistors converge, messages can be copied, meters show their polarity, and selected wires and probes show their values while running.

### Fixed (2026-10-25, owner's test)

- Adjustable voltage and current sources: dragging up raises the value, as the mouse wheel does (it lowered it).
- The simple (teaching) NPN and PNP transistors converge: a run starts from 0 V, and their sharp-cornered equations failed at t = 0 even in a plain circuit. The corners are now smooth and the models have small junction capacitances (10 pF base-emitter, 2 pF base-collector); the DC behavior is the same.

### Added (2026-10-25, owner's test)

- Messages can be copied: select them and press Ctrl+C, or use Copy / Copy All in the context menu.
- The voltmeter and ammeter show + and - beside their terminals.
- While running, a selected wire or net label shows its net's voltage, and a selected probe its reading, in the Properties panel.

### Added (2026-10-25, SN-181)

- Cortex-M3 instruction timing for the STM32F103 emulator: instructions take the core's cycles (loads, divisions, LDM/STM, branch refills, interrupt entry and return) and the flash wait states set in `FLASH_ACR` through the prefetch buffer, so busy loops and code run about as fast as on a real Blue Pill. Calibrated with DWT `CYCCNT` on the owner's board using the new measurement firmware `examples/firmware/cycle_loops`: 29 of 30 values within 5 %. On by default; Simulate > Settings > *Cortex-M3 instruction timing* (and `cortex_m3_timing` in project files and `settings.set`) turns it off for one instruction per cycle. Engine protocol 9.

## 0.8.0 — 2026-10-25

### Summary

- AI agents and scripts control SimNodus (ADR 0104): `simnodus-cli` builds, checks, simulates and measures circuits with JSON commands (SN-215); the same commands drive the open window, so an agent builds a circuit step by step on screen with captions for video tutorials (SN-216); `simnodus-cli mcp` offers them as MCP tools to Claude Code, Codex and other agents (SN-217).
- External I/O parts and a TCP link exchange signals with a virtual industrial plant (SN-218).
- A behavioral 555 timer (SN-213, example 34) and any vendor `.SUBCKT` as a part of its own (SN-214, example 35).

### Added (2026-10-25, SN-218)

- External I/O parts (*External I/O*): bit and word inputs and outputs with a free-text address sent as written (`%IX0.10`), polarity, and a word scale of 0–1000 to 0–3.3 V by default (both ranges are parameters). Inputs can be operated by hand while nothing is connected.
- External I/O link: while a project with these parts runs, SimNodus exchanges their signals with a server such as a virtual industrial plant over TCP, one JSON object per line every period (127.0.0.1:8765 and 20 ms by default, set in Simulate > External I/O, which appears only for such projects). Pausing, stopping and closing send false and 0 to every output. The link runs in real time and is labeled as not repeatable.

### Fixed (2026-10-25, SN-218)

- Text parameters (a block port's name, an external I/O address) no longer fail the circuit check as "not a number".

### Added (2026-10-25, SN-217)

- `simnodus-cli mcp`: the automation commands as an MCP server on standard input and output, so Claude Code, Codex and other agents list them as tools (`component_add`, `sim_run`, ...). With `--window` the calls act on the SimNodus window and the `view_*` tools are added. AUTOMATION.md shows how to register it.

### Added (2026-10-25, SN-216)

- External control of the window (ADR 0104): with Tools > Allow External Control (or `simnodus --control`), AI agents and scripts of the same user send the automation commands to the open window through `simnodus-cli connect` (a named pipe; a local socket on Linux; off at every start). Edits are steps of the undo history and are selected and scrolled into view; runs show live on the canvas and in the Signal Analyzer at the project's speed; unsaved changes are kept unless a request says `discard`. Window commands for recorded tutorials: `view.pace` (a pause after each edit), `view.caption` (a caption on the canvas), `view.show`, `view.fit`, `view.wait`, `view.analyzer`.
- `hello` accepts `directory`, where relative paths start.

### Added (2026-10-25, SN-215)

- `simnodus-cli`: SimNodus without a window for AI agents (Claude Code, Codex), scripts and CI (ADR 0104). JSON commands list and describe parts, open, build, check, inspect and save projects (`component.add` with a pin attached to another pin, `wire.connect` with an orthogonal route that refuses to touch other pins, labels, probes, undo), and run simulations: transient analyses, interactive runs with timed control changes, step-by-step runs, measurements (min, max, mean, RMS, frequency, duty), evenly spaced points, CSV, serial text of boards. One-shot commands (`run`, `check`, `inspect`, `parts`, `describe`), `serve` (JSON lines on standard input) and `exec` (a file of requests). Packaged next to the application with `AUTOMATION.md`; the packaging script runs it.
- Interactive runs can pause at a simulated time (`Session::pause_at`, engine protocol 8): automation stops at the asked time within one step.

### Added (2026-10-25, SN-214)

- Place > Subcircuit: any `.SUBCKT` of the model folders becomes a part of its own, a box with one pin per port in DIP order (first half down the left side, the rest up the right side), named as in the file; Pins... and the model list work as for op-amps. The text is kept in the project, so it opens without the folder. Interactive runs note subcircuits with switches or XSPICE devices, whose state may not survive a segment start.
- Example 35 and `examples/models/darlington_array.lib`: a four-channel Darlington driver written in SPICE for the examples, driving LEDs from 12 V.

### Added (2026-10-25, SN-213)

- 555 timer (*Integrated circuits*), behavioral NE555/LM555 with the chip's pins: comparators at 1/3 and 2/3 VCC (or CTRL), a master-slave flip-flop on capacitors, output 1.7 V below VCC (a property; 0 for a CMOS 555) behind 10 Ω, discharge transistor, RESET. Astable and monostable circuits match the datasheet formulas (686 Hz and 52 % in the test circuit, 1.1 R C pulses). Part from `tools/generate_timer_parts.py`; example 34 (an astable blinking an LED at 1 Hz and a monostable started by a push button).
- Interactive segments start from the carried capacitor node voltages (`.ic` besides the capacitors' IC), and the 555's decisions wait for its supply: a latch with positive feedback otherwise lost its state at every segment start.

## 0.7.0 — 2026-10-20

### Summary

- Adjustable voltage and current sources, turned while running between a lower and an upper limit, and controlled sources (VCVS, VCCS, CCCS, CCVS) (SN-209, example 29).
- 4x4 matrix keypad, keys held with the mouse while running; a Blue Pill HAL project scans it (SN-210, example 30).
- Ideal A/D and D/A converters with 4, 8, 10 and 12 bits (SN-211, example 31).
- Parallel ROM and static RAM of 16 bytes to 64 KB with contents files and the Memory Viewer; chips now also run without a microcontroller (SN-212, ADR 0103, examples 32 and 33).

### Added (2026-10-20, SN-212)

- Parallel ROM and static RAM (new category *Memories*): 16 bytes to 64 KB (a property), A0-A15, D0-D7, active-low CE, OE and WE; the address pins beyond the size are ignored; the ROM's contents come from a `.bin` or Intel `.hex` file (0xFF without one), the RAM starts with zeros or its file; ideal timing. Both appear in the Memory Viewer, which now follows the size and the starting value of each chip.
- Chips work without a microcontroller (ADR 0103): chips on no board pin run in groups of their own, with an idle core that keeps time and inputs read from the circuit (up to 0.1 ms late); the message that a chip needs a board is gone. Engine protocol version 7.
- Example 32: a counter addresses a ROM holding the segments of the hex digits (`examples/memories/hex_digits.hex`), without a board. Example 33: a Blue Pill (HAL project `firmware/hal_parallel_ram`) fills a RAM, checks it, writes a text and counts in it. Tests: the memory model, both examples in a session, example 32 and its ROM in the Memory Viewer through the engine process.

### Added (2026-10-20, SN-211)

- A/D and D/A converters (new category *Converters*) with 4, 8, 10 and 12 bits: ideal and continuous (the ADC's code is floor(2^N x VIN / VREF), limited to the range; the DAC gives VREF x code / 2^N behind 10 Ω), reference on a pin, logic levels from a hidden supply like the gates. Parts from `tools/generate_converter_parts.py`.
- Example 31: a sine through 4-bit converters (the staircase on the scope) and an adjustable voltage through 8 bits; it runs in real time. Tests: codes and round trips at every width in ngspice, the 8-bit steps and the 4-bit staircase while running.

### Added (2026-10-20, SN-210)

- 4x4 matrix keypad (*Switches & Controls*): hold the mouse on a key while running and it joins its row to its column, like the membrane keypad (pins R1-R4, C1-C4); the held key is drawn pushed in. Part definitions get the interactive kind `keypad` with the keys' rectangles. Parts from `tools/generate_keypad_part.py`.
- Example 30: a Blue Pill running an STM32CubeIDE-style HAL project (`firmware/hal_keypad`) scans the keypad (open-drain rows, columns with pull-ups) and prints each key on USART1. Tests: the keys through the session's control and a mouse click on the canvas through the engine process.

### Added (2026-10-20, SN-209)

- Adjustable voltage and current sources: turned while running like a potentiometer (drag or mouse wheel) between a lower and an upper limit set in Properties; the symbol shows the present value.
- Controlled sources: voltage-controlled voltage source (gain), voltage-controlled current source (transconductance), current-controlled current source (gain) and current-controlled voltage source (transresistance), ngspice's linear E, G, F and H elements; a current-controlled source senses the current from C+ to C- through its control pins. Parts from `tools/generate_source_parts.py`.
- Example 29: both adjustable sources, a VCVS and a CCCS with meters and an LED.

## 0.6.0 — 2026-10-20

### Summary

- More STM32F103 peripherals: SPI1/2 and I2C1/2 in master mode, CRC, the independent and window watchdogs, and the RTC with its backup registers (SN-187, SN-204, SN-205).
- Chips for microcontrollers that run in step with the firmware (SN-203, ADR 0102): 74HC595 shift register, MAX7219 display driver with an 8x8 LED matrix and a 4-digit 7-segment display, 24C02 EEPROM, LM75 temperature sensor, PCF8574 I/O expander, and an HD44780 character LCD with its text on the schematic (SN-206).
- Memory Viewer (SN-208): see, load and save the EEPROM's contents (`.bin`, Intel `.hex`), live while running.
- The LM75's temperature can be changed while running (SN-207); brighter LEDs, lamps and display dots.
- Examples 24-28: RTC and watchdogs, 74HC595, MAX7219 matrix, three I2C chips, 16x2 LCD on an I2C backpack.

### Added (2026-10-20, SN-208)

- Memory Viewer (**Window > Memory Viewer**, Ctrl+Shift+M, or **View...** in the 24C02's properties): the chip's bytes as a hex and text table, live while running with the bytes that just changed marked, and the last run's contents afterwards. **Load...** puts a `.bin` or Intel `.hex` file into the running chip, or makes it the chip's contents file when nothing runs; **Save as...** writes `.bin` or `.hex`. The 24C02 gets a *Contents file* property it starts each run with (erased without one; an unreadable file is a warning). Memory parts declare `memory_size` and `contents_parameter`, ready for parallel RAM and ROM. Engine protocol version 6 carries the contents (only when they change) and new contents for a running chip.

### Fixed (2026-10-20, owner's test)

- The glow of a lit LED or lamp was cut by a straight line on one side and sometimes stayed on or off there, depending on the zoom: the halo reached beyond the part's drawing area, so the canvas neither repainted nor cleared that strip. The area now includes the halo.
- The 8x8 matrix showed only some rows of the first picture (at the MAX7219's lowest intensity): segment pulses of 5 µs were averaged into the circuit's 100 µs steps together with the neighbouring row. The MAX7219 now keeps a segment on for its whole digit slot at the intensity's fraction of the drive, the same average current; the editor test now requires the full heart in the first picture.

### Added (2026-10-20, owner's request)

- Live chip parameters (SN-207): the LM75's temperature can be changed in Properties while the simulation runs, and the sensor reports the new value at once (parameters marked `live` in a part go to the running chip through the engine protocol, version 5).

### Changed (2026-10-20, owner's test)

- LEDs, lamps, display segments and matrix dots are much brighter on the schematic: brightness now follows the eye instead of the current (40 % as soon as a tenth of a milliampere flows through a 10 mA LED, growing with the square root of the current to full), the halo is larger and stronger, a lamp's bulb fills with its light, and lit segments get more color. A multiplexed matrix at the MAX7219's lowest intensity is clearly visible; before, its dots were almost invisible and LEDs at a few milliamperes looked off.
- Examples 25 and 26: tidier layouts (notes above the circuit, labels apart).

### Added (2026-10-19, SN-206)

- Character LCD (HD44780) under *Displays*: 1, 2 or 4 rows of 8 to 40 characters (properties), 8- and 4-bit interfaces with the usual start-up sequence, the instruction set with display and cursor shift, entry modes, CGRAM, reads of the busy flag and data; instructions take 37 µs (clear and home 1.52 ms) and a byte written while busy is ignored with a message, as on the chip. Its text appears on the schematic while running (part definitions get a `screen` area; the engine sends the display texts to the editor, protocol version 4). A and K are the backlight LED.
- A net between two chips (a PCF8574 driving an LCD) stays purely digital: only nets with other parts on them (buttons, LEDs) are read from the circuit, so a released PCF8574 pin no longer waits for the circuit's late view. Nets with an output that always drives (the MAX7219's rows and columns, listed as `driven_pins` in its part) are not read from the circuit either, which keeps example 26 as fast as before SN-205.
- Example 28: an STM32CubeIDE-style HAL project drives a 16x2 LCD through a PCF8574 wired like an I2C LCD backpack. Tests: the controller in 8-bit mode with busy flag and 20x4 row mapping, the HAL project through the backpack, and the text on the canvas through the engine process.

### Added (2026-10-19, SN-205)

- I2C1 and I2C2 in master mode (`src/emu/stm32f1_i2c.*`): open-drain SCL and SDA at the configured standard or fast-mode timing, clock stretching (and a message when SCL stays low without a pull-up resistor), START, repeated START, STOP, 7-bit addressing, acknowledge and AF, TXE/RXNE/BTF with ACK and POS exactly as STM32CubeF1's HAL sequences need them, interrupts, DMA requests, I2C1 remap; slave mode, 10-bit addresses, SMBus and PEC are reported.
- I2C chips for microcontrollers: 24C02 EEPROM (page writes, 5 ms write cycle without acknowledge, sequential and random reads, WP), LM75 temperature sensor (temperature from its properties, THYST/TOS, OS output) and PCF8574 I/O expander (quasi-bidirectional pins with weak pull-ups, INT, PCF8574A variant).
- Chip pins on nets without a board pin are read from the circuit (a push button on a PCF8574 input) when no output drives the net.
- Example 27: an STM32CubeIDE-style HAL project writes and reads the EEPROM with acknowledge polling, reports the temperature and mirrors four push buttons on four LEDs through the PCF8574. Tests: the HAL project against the three chips, a missing pull-up, and example 27 as a whole run.

### Added (2026-10-19, SN-204)

- SPI1 and SPI2 in master mode (`src/emu/stm32f1_spi.*`): 8/16-bit frames, MSB or LSB first, all four clock modes, PCLK / 2..256 with exact SCK edges, MOSI and MISO on the pins (chips on the board's nets answer within the frame), back-to-back frames, TXE/RXNE/BSY/OVR, interrupts, DMA requests, NSS output, SPI1 remap; slave, bidirectional and CRC modes are reported.
- MAX7219 LED display driver (chip for microcontrollers) with Code B decoding, intensity, scan limit, shutdown and display test, scanning its digits about 800 times a second; new displays for multiplexing: a 4-digit 7-segment display (common cathode per digit) and an 8x8 LED matrix (row cathodes, column anodes). Their LED models break down at 10 V, since unused rows are reverse biased by the full supply.
- LEDs and display segments glow with their current averaged over the last 20 ms, as the eye sees a multiplexed display.
- Chips' own events (the MAX7219's scan) run inside the emulator at their exact times, like its timers.
- Example 26: an STM32CubeIDE-style HAL project sends a heart and a smiley over SPI1 to a MAX7219 driving the matrix; its delay sleeps with WFI, which made the run 1.7 times faster than busy waiting. Tests: SPI timing, bits and flags; the MAX7219 model; the HAL project drawing the heart row by row; the example in the editor.

### Added (2026-10-19, SN-203)

- Chips for microcontrollers (ADR 0102, the owner's hybrid coupling): parts whose logic runs in step with the firmware in the board's runner (`src/devices`). The nets between a board and its chips are resolved at once on every edge (driven low, driven high, internal pull, a resistor to a supply or ground from the circuit), so chips can answer within a bus cycle; their outputs drive the circuit like board pins and have logic lanes (`U2.Q0`). A chip without supply or ground, an open input, a chip on no board pin and two outputs fighting are reported in the Messages panel. First chip: the 74HC595 shift register (new category *Chips for microcontrollers*). Example 25 bit-bangs bytes into it to drive eight LEDs. Tests: the device model, the bus with the emulator, the attachment rules, a whole run, and the example in the editor through the engine process.

### Added (2026-10-19, SN-187)

- Microcontroller: CRC, independent watchdog (IWDG), window watchdog (WWDG), real-time clock (RTC) and backup registers (BKP) in the STM32F103 emulator (`src/emu/stm32f1_system.*`). Watchdog resets set IWDGRSTF or WWDGRSTF in RCC_CSR and are reported once in the Messages panel; the WWDG resets on a refresh above the window or with T6 cleared and raises its early wakeup interrupt at 0x40. The RTC counts at LSE, LSI or HSE / 128 with its alarm (also on EXTI line 17), second and overflow interrupts. The backup domain keeps the time and BKP_DR1–DR10 through resets, is cleared at power-on and by BDRST, and ignores writes without PWR_CR.DBP (with a message). Example 24 (an STM32CubeIDE-style HAL project) keeps its clock and start count through a watchdog reset caused by holding a button. Tests: every register behavior, exact timeouts, and the HAL project.

## 0.5.0 — 2026-10-19

### Summary

- Simulations run in a separate engine process (SN-151, ADR 0101): a crash of ngspice or of the emulator ends only the run; SimNodus and the open project stay open, and F5 starts a new engine.
- Windows installer (SN-152, ADR 0100) beside the portable zip: for the current user without administrator rights, or for all users; Start menu, `.snx` association, uninstaller.
- Brazilian Portuguese interface (SN-153): Tools > Language; the system's language by default.
- Dark theme (SN-162): View > Theme (System, Light, Dark).
- User guide with known limitations (SN-154): Help > User Guide; shorter quick start.
- Polish from the owner's test: short part descriptions, scrolling live values, a pressed Pause button.

### Changed (2026-10-19, SN-151)

- Simulations run in a separate program, `simnodus-engine` (SIM-08, ADR 0101): a crash of ngspice or of the microcontroller emulator now ends only the run, with the message "The simulation engine stopped unexpectedly"; SimNodus and the open project stay, and the next F5 starts a new engine. The editor mirrors the run's state (values, samples, boards, serial bytes, pin changes, transient result), so the canvas and the Signal Analyzer behave as before; the heaviest case measured (40 vectors, exact edges at 10 µs) runs at the same speed. `--check-engine` also runs example 01 in the engine process, so the package and installer checks cover it. Tests: protocol, mirrored interactive and transient runs, a lost engine, a Blue Pill's pins and serial output, and a GUI test that kills the engine during a run.

### Added (2026-10-19, SN-154)

- User guide `docs/user/USER_GUIDE.md`: installing, the window, drawing, every component category, device models and model folders, buses, blocks, running and simulation settings, the Signal Analyzer, the microcontroller, files and examples, preferences, command line, troubleshooting and the known limitations (circuit, microcontroller, application). *Help > User Guide* opens it (packaged next to `simnodus.exe` as `USER-GUIDE.md`; a build tree opens the GitHub page). The quick start is now a five-minute walk-through, and its stale "known limits of 0.1" are replaced by the guide's chapter.

### Changed (2026-10-19, owner's test)

- Shorter component descriptions (33 parts) so the preview box beside the parts tree keeps its size; details belong in the user guide. The part generators read them from `tools/part_descriptions.json`.
- The live values in the properties panel scroll: a Blue Pill with many pins no longer makes the window taller than the screen.
- The Pause button stays pressed (highlighted) while the simulation is paused, in the light and the dark theme.

### Added (2026-10-19, owner's choice)

- Windows installer (SN-152, ADR 0100): `SimNodus-<version>-windows-x64-setup.exe`, built with Inno Setup by `tools/package_windows.py --installer` from the same files as the zip. Installs for the current user without administrator rights, or for all users when an administrator chooses so; Start menu entry, optional desktop icon, `.snx` files open with a double-click, uninstaller, English and Portuguese dialogs. Each build installs the setup silently into a temporary folder, runs the installed program's engine check and smoke test, and uninstalls it.
- Dark theme (SN-162): *View > Theme* chooses System (follows the Windows light or dark setting, the default), Light or Dark. The schematic, symbols, panels and the Signal Analyzer change at once; the choice is kept for the next start. The live-values hint now wraps.

### Added (2026-10-19, owner's request)

- Brazilian Portuguese interface (SN-153, UI-16): menus, panels, messages, the Signal Analyzer and the component library (names, categories, descriptions, parameters and choices), 650 texts in all. SimNodus follows the system language; *Tools > Language* chooses English or Português (Brasil) explicitly, at the next start. Translators run `tools/update_translations.py`; the repository check fails on untranslated entries or mismatched placeholders. The About box no longer mentions release 0.1, and descriptions point to *Tools > Model Folders*.

## 0.4.0 — 2026-10-19

### Summary

- Blocks drawn by the user: a project with *Block port* parts is placed into other projects as a block (Place > Block); the project keeps a copy; double-click opens its file (example 20).
- Vendor `.subckt` models on op-amps, transistors, MOSFETs and diodes, from any number of model folders (Tools > Model Folders); invalid models and parameters are reported.
- Latches, flip-flops, decade and 4-bit counters and a shift register (example 21); 7-segment displays with the real pinout, the 4511 and 7447 decoders with all their pins and power, generic hex decoders (example 23).
- Regulators and references: 78xx, LDO, LM317, TL431 (example 22); teaching models (fixed-drop diode, simple transistors with beta); Schottky and germanium diodes (example 19).
- Splitters split and join buses like hneemann's *Digital*; mirrored net labels; the relay's contact moves; meter values beside vertical meters; upright text in symbols.
- Signal Analyzer: responsive with long timebases (about 16 ms per refresh instead of 130 ms at 1 s/div), no trembling while scrolling, trigger point marked and Auto sweep running free without triggers, logic cursors with period and frequency.
- Projects with blocks are written as format version 2, which 0.3 does not open; other projects stay readable by 0.3.

### Fixed (2026-10-19, owner's report)

- Triggered scope: the trigger point is marked (a T flag on the top edge and a dotted line) and the display says "Triggered at ...", "Waiting for trigger" or "Auto: no trigger, running free". In Auto sweep the display stays triggered while new crossings arrive and runs free (rolls) after a whole window without one; before, it stood on an old frame for up to one and a half windows and looked frozen with long timebases.
- Scrolling traces no longer tremble (example 03 at 1 s/div while the potentiometer moves, and logic lanes): the window scrolled by fractions of a pixel, so each frame grouped the samples of every pixel column differently and edges jumped back and forth. The window now moves in whole pixels and samples are thinned in buckets fixed in absolute time; a GUI test checks that two frames show the shared stretch identically.
- The Signal Analyzer stays responsive with long timebases: at 1 s/div with 10 s of history a refresh took about 130 ms (the whole window slowed down); now about 16 ms on the Scope tab and 5 ms on the Logic tab. Traces are drawn as segments (Qt stroked the dense polyline very slowly), samples are thinned for display while they are copied, roll mode copies one window, the logic lanes find their edges without copying and are refreshed only while their tab is shown, measurements of the selected channel run on the full data a few times a second, and the refresh rate slows down when a refresh is expensive.
- The Logic tab shows only the cursors under the lanes: positions of A and B, their distance (a period) and its inverse (a frequency); lanes are no longer selected or measured (owner's choice; more can come later).

### Changed (2026-10-19, owner's review)

- The 4511 and 7447 decoders have all the pins of the real chips, power included, so students wire them as on the bench: 4511 with LT, BI, LE (latch), VDD and VSS, outputs sourcing current from VDD, 6 and 9 without tails; 7447 with LT, RBI, BI/RBO (leading-zero blanking over several digits), open-collector outputs that sink the segment current, VCC and GND, TTL inputs that float high, the chip's symbols for 10-14 and about 40 mA supply current. New generic *Hex to 7-segment decoders* (0-9, A-F) for common cathode and common anode. Engine tests: every code of the four decoders, lamp test, blanking and ripple blanking.
- 7-segment displays have their pins on the top and bottom edges as on a real display (g f COM a b above, e d COM c dp below), so several stand side by side; either common pin may be used. Example 23 wires the 4511's supply and control pins.

### Added (2026-10-19, owner's request)

- 7-segment displays and decoders (SN-202) in a new *Displays* category: *7-segment display* with a common cathode or a common anode (segments a-g and the decimal point as LEDs; each drawn segment lights with its own current, fully at 10 mA, in the chosen color), *BCD to 7-segment decoder (4511)* with active-high outputs and *(7447)* with active-low outputs (0-9 shown, 10-15 blank), and a *Decade counter* (0-9). Parts may light several drawn shapes with their own currents (`"lights"`). Engine tests: every input code of both decoders, 9.28 mA through a segment from 5 V and 330 ohm, the decade counter wrapping from 9 to 0. Example 23: a 2 Hz clock counting on a display.

### Changed (2026-10-19, owner's ergonomics requests)

- Live values of vertical parts (a voltmeter or ammeter standing upright) appear on the right of the symbol; of horizontal parts, below it as before. Texts inside symbols (the V and A of the meters, gate and IC pin names) stay upright and unmirrored whatever the part's rotation.
- Net labels can be mirrored (Ctrl+E): the name then sits left of the connection point, for wires that arrive from the right. Saved as `"mirrored": true`.
- The relay's contact moves: it rests on NC and switches to NO while the coil current is above pull-in (released below drop-out, as the part's switches do); the line from the coil to the contacts is gone.
- A *Block port*'s side turns the port: it points left, right, up or down as the pin will on the block, with its wire coming from the circuit. A choice parameter may set the part's orientation (`"orientations"`).
- Logic analyzer cursors work like the scope's: drag A and B on the lanes (they are shared with the scope).
- Model folders are the user's choice: *Tools > Model Folders...* lists any number of folders (add, remove, open, back to the default Documents/SimNodus/models); all of them are read for the Model lists. The list is kept in the settings.

### Changed (2026-10-19, owner's request)

- Splitters split and join buses like hneemann's Digital: each side has a list of pin widths (`1,1,1,1` → `4` joins four wires into a bus, `4` → `2,2` splits a bus in two, `3,1` → `4` adds a wire). Bit k of the left side is bit k of the right side; a wider pin takes the bits of the bus drawn through it. Bit ranges are shown at each pin; unequal widths and a bus pin on no bus are warned. Projects from 0.3 open unchanged and are still written so that 0.3 reads their splitters (ADR 0096, revised).

### Added (2026-10-19, owner's request)

- Regulators and references (SN-201) in *Integrated circuits*: *Voltage regulator (78xx)* with output voltage, dropout, current limit and quiescent current; *Low-dropout regulator (LDO)* (3.3 V, like the 1117); *Adjustable regulator (LM317)* (1.25 V between OUT and ADJ, 50 µA out of ADJ); *Shunt reference (TL431)*. Behavioral; the input current is the load current plus the quiescent current. Engine tests: 7805 4.9995 V at 50 mA, 4.000 V from 6 V (dropout), 1.000 V into 1 Ω (1 A limit), LDO 3.299 V, LM317 5.036 V with 240 Ω/720 Ω, TL431 2.495 V and 4.99 V with a 1:1 divider. Example 22. A new engine test runs every analog example in an interactive session: the first version of the regulators passed the DC checks but could not start a run from 0 V, so each regulator now has an error amplifier with a 1 µs dominant pole.

### Added (2026-10-19, owner's request)

- Latches, flip-flops and counters (SN-199, SIM-12, ADR 0099) in a new *Flip-flops & counters* category: D latch, SR latch, D, JK and T flip-flops (rising edge), a synchronous 4-bit counter and a 4-bit shift register with asynchronous clear, on a hidden supply like the logic gates. They are behavioral master-slave parts whose state is in capacitors, so it survives interactive segments: measured, ngspice's XSPICE `d_dff` sees a false edge when a segment starts with the clock high. Engine tests: all parts in an 18 ms transient; a counter over 17 segments with no wrong count in 6257 samples. Pins may be marked optional (Q̅, CLR stay unconnected without a warning). Example 21: a push button clocks the counter, LEDs show the count.

### Added (2026-10-19, owner's priority)

- Blocks drawn by the user (SN-200, PRJ-06, ADR 0098): a project with *Block port* parts (name and side, category *Blocks*) can be placed into other projects with *Place > Block...*; it appears as a rectangle with the ports as pins, in the order they have on the block's schematic, and in the parts tree. The project keeps a copy of the block file (`"blocks"`, format version 2; projects without blocks stay at version 1). The netlist puts the block's circuit in its place: parts are named `U1.R1`, nets around the block keep the names the editor shows, capacitors inside keep their charge across interactive segments (engine test: 4.7511 V at 300 ms against 4.7511 V expected), findings inside point at the block. A double-click opens the block's file, *Update* in Properties reads it again, and opening a project offers to update blocks whose files changed. Copy and paste carry the blocks of the copied parts; blocks may hold blocks. Example 20: a square wave through two RC low-pass blocks.

### Added (2026-10-18, owner's requests)

- Teaching models in a new *Simplified models* category (SN-197): *Diode (fixed drop)* conducts above an adjustable forward voltage (0.7 V by default, 0.3 V for germanium lessons); *NPN/PNP transistor (simple)* have a fixed Vbe, an adjustable beta shown on the symbol (β=100) and a saturation voltage (0.2 V). Engine tests: Vbe 0.700 V, Vc 7.70 V in the active region and 0.185 V saturated.
- Diode kinds (SN-198): *Schottky diode* (hooked bar) with 1N5819, BAT54, 1N5822 and *Germanium diode* (marked Ge) with 1N34A, 1N60; the plain diode lists silicon models. A model file's `type=` (as in LTspice's diode library: silicon, schottky, germanium, zener, led...) decides which part lists it. A named default model now shows on the symbol. Example 19 compares the four kinds (0.58, 0.18, 0.27 and 0.70 V at about 1 mA).

### Added (2026-10-18, owner's priority)

- Vendor subcircuits as part models (PRJ-06 first part, ADR 0097): the models folder now gives `.subckt` blocks too, each with the models and helper blocks of its file that it uses. Op-amps (IN+, IN-, V+, V-, OUT), NPN/PNP (C, B, E), MOSFETs (D, G, S) and diodes (A, K) offer the subcircuits with one port per pin in Properties > Model; *Pins...* assigns ports to pins with the file's comments in view. The text is kept in the project. Blocks with `.include`, `.lib`, `.control` or other commands are skipped and reported. The package ships ngspice's `spice2poly.cm` code model, loaded at start, so `POLY` sources of vendor models work. Checked with real files: LM358, TL072, OP07 (gain-2 amplifier within 0.2 %), TIP120 and AO3400; tests use SimNodus's own subcircuits.

### Fixed (2026-10-18)

- After an error ngspice cannot recover from (for example a malformed model or subcircuit), every later run failed until SimNodus was restarted. ngspice asks to be detached in that case (its ControlledExit callback); SimNodus now unloads the library and loads a fresh copy before the next run. Engine test: a broken model, then 39 more engine cases on the reloaded engine.

### Fixed (2026-10-18, owner's question about invalid models)

- Imported SPICE models are checked parameter by parameter (ADR 0095): a value that is not a number (for example `IS=abc`) stopped ngspice until SimNodus was restarted, and a name unknown to the model type was ignored without a word; both are now left out of the model and reported. The Messages panel lists every skipped statement and left-out parameter of the models folder with file and line; a part whose kept model has such a parameter gets a pre-run warning. Descriptive vendor fields (`mfg`, `Vceo`, `Iave`...) are left out silently. If ngspice still stops after an error, the message says that SimNodus must be restarted.

## 0.3.0 — 2026-10-18

### Summary

- Logic gates (NOT, AND, NAND, OR, NOR, XOR) and buses with splitters, like hneemann's *Digital*; examples 17 (half adder) and 18 (4-bit bus).
- Text notes on the schematic, for instructions to students.
- Model variants of transistors, MOSFETs and diodes (2N2222A, BC547B, 1N4007, 1N5819, IRF540N...), and the user's own `.model` files from a models folder; a chosen model is saved in the project.
- The potentiometer shows its wiper position (arrow and percentage); dragging follows the mouse whatever the part's rotation.
- USART RX decoded from the circuit (any source on the RX pin, with exact edges or slow baud rates); *Exact microcontroller edges* works with two boards.
- *Export VCD...* in the Logic tab for PulseView and GTKWave.
- Renode removed: the own emulator is the only microcontroller engine; the package is 27 MB instead of 145 MB.

### Fixed (2026-10-18, owner's test of the 0.3 preview)

- Boards seemed dead (no pin colors, flat waveforms) after a debugging session: *Simulate > Debug Firmware with GDB* was remembered between sessions, so every later run waited for a debugger, with only a short status-bar hint. The option now always starts off, and a run in debug mode also says so in the Messages panel.
- Dragging a potentiometer moved its wiper against the mouse when the part was turned (examples 14-16 have it upside down): the drag now follows the wiper's track on screen whatever the rotation, and starts from the clicked point.

### Added (2026-10-18)

- Buses with splitters (SN-196, UI-19, ADR 0096), like hneemann's *Digital*: *Place > Bus* (`B`) draws a thick named line (`D`); *Place > Splitter* (`S`) puts a splitter on it with a first bit and a number of bits, and each numbered bit pin acts as the net label `D0`, `D1`, ...; splitters of the same bus join equal bits. Renaming a bus in Properties renames the splitters on it; splitters rotate and mirror, and wires on their pins stay attached. The netlist is the same as with single wires. Example 18 (four switches to four LEDs over a 4-bit bus). Tests: connectivity and net names, rename, rotation, paste, file round trip, Properties.

### Added (2026-10-18)

- The potentiometer shows where its wiper is (SN-195, UI-18): the arrow moves along the body with the position (0 % at pin 1) and the percentage is written next to it, from the Position property while editing and from the control while running. The tree's preview shows the arrow too. Library: `interactive.wiper` with the arrow's track and pin.

### Added (2026-10-18)

- Model variants of basic parts (SN-194, PRJ-07, ADR 0095): NPN, PNP, N- and P-channel MOSFETs and diodes have a *Model* in Properties. Built in: 2N2222A, 2N3904, BC547B, BD139, 2N2907A, 2N3906, BC557B, BD140, 1N4148, 1N4007, 1N5408, 1N5819, 2N7000, BS170, IRF540N, IRLZ44N, BS250, IRF9540N and the former generic models (the default, so existing projects simulate as before); they are SimNodus's own approximations from typical datasheet values. *Tools > Open Models Folder* opens a folder for the user's `.lib` files with `.model` statements (for example from manufacturers); a model chosen from it is saved inside the component, so the project opens the same elsewhere. Models from the KiCad-Spice-Library are not bundled: each file has its own vendor terms. Tests: model file reading, netlists, file round trip, undo, simulations (diode forward drops, MOSFET on-resistance: IRF540N 0.045 ohm, 2N7000 1.8 ohm at 10 V) and the Properties list.

### Added (2026-10-18)

- Text notes on the schematic (SN-193, UI-17): *Place > Text Note* (`T`) puts free text, for example instructions for the simulation, where you click; double-click a note or use the Properties panel to edit it, an empty text deletes it. Notes move, copy, paste and undo like other elements, are saved in the project file (`notes`) and never change the circuit. Example 17 carries one. Tests: file round trip, editing operations, and a GUI case (drag, edit in Properties, undo).

### Removed (2026-10-18, owner's decision)

- Renode (SN-183, ADR 0094). SimNodus's own STM32F103 emulator, the default since 0.2, is the only microcontroller engine: the Simulate menu option *Use Renode for Microcontrollers (Legacy)*, the Renode engine and runner, the Renode client in `third_party/`, the platform description and C# models in `resources/renode/`, the Renode bundle in the Windows package, `tools/fetch_backends.py --renode`, the CMake options `SIMNODUS_RENODE` and `SIMNODUS_REQUIRE_RENODE`, the Renode test suites and comparisons (`engine-renode`, `engine-renode-session`, `emu-firmware`, `emu-differential`, `gui-editor-renode`) and the experiment workflows that downloaded Renode. Board profiles lose the Renode-only fields (`engine`, `platform`, `extensions`, `before_firmware`, `after_firmware`). The test suite runs in about 20 s instead of about 3 minutes. `--check-mcu-engine` now runs the blink example's firmware in the emulator for 1.1 s of virtual time. The *Microcontroller quantum* choice leaves the Simulation Settings dialog: the emulator always couples in windows of 100 µs (projects keep the stored value). The Windows zip shrinks from 145 MB (0.2.0) to about 27 MB.

### Added (2026-10-18)

- USART RX from the circuit (SN-192, own emulator): the receiver decodes frames on its RX pin from the times the pin voltage crossed the input thresholds, sampling at the bit centers like the chip; a low stop bit sets FE, a wrong parity PE (PEIE raises the interrupt). Any source works, for example another board's TX through a resistor or gates. The circuit must resolve the bits: with *Exact microcontroller edges* any baud rate, otherwise bits of at least four time steps; faster frames are not decoded and the Messages panel says why. A frame is decided after a fixed lag (about 0.4 ms) so that every edge has arrived; boards on one net keep the byte link. Tests: emulator cases (in time, late, FE, PE, glitch, disabled) and a session where one board's output reaches the other through 1 kΩ at 115200 baud.

### Fixed (2026-10-18)

- *Exact microcontroller edges* with two or more boards stopped at once ("did not converge ... time step too small"): the boards' edge breakpoints were queued unsorted, so a past edge of the second board made a negative step. They are kept in time order now.

### Added (2026-10-18)

- Logic gates (SN-191, rest of component set B): NOT, AND, NAND, OR, NOR and XOR in a new *Logic gates* category. They are behavioral models like a 74HC gate on a hidden supply VDD (parameter, 5 V by default; 3.3 V next to a Blue Pill): inputs switch at VDD/2, the output goes to 0 or VDD through 50 Ω after about 10 ns, and no supply current is drawn. Engine tests check every truth table at 5 V and 3.3 V and a three-inverter ring oscillator; example 17 is a half adder with switches and LEDs.
- Backlog entries for the owner's requests of 2026-10-18 (not urgent): text notes on the schematic (SN-193, UI-17), model variants for basic components with user-added models (SN-194, PRJ-07), the potentiometer's wiper position on its symbol (SN-195, UI-18), buses with splitters (SN-196, UI-19). Next in order: logic gates (done), then USART RX sampled from the circuit (SN-192).

### Added (2026-10-18, owner's request)

- Signal Analyzer, Logic tab: *Export VCD...* writes the checked lanes (microcontroller pins and probe lanes) to an IEEE 1364 Value Change Dump with a 1 ns timescale, for PulseView or GTKWave (SN-190, AN-10). It covers the retained history from the point where every chosen lane has data (probe lanes are limited by the sample buffer); the initial levels go in `$dumpvars`, then only the value changes. Lane names become VCD identifiers (`U1.PA0` → `U1_PA0`, `V(OUT)` → `V_OUT`). The writer is a Qt-free module (`src/sim/vcd.*`) with a unit test; a live GUI test exports the blinking pins of example 07.

### Changed (2026-10-18)

- `CURRENT.md` rewritten short for resuming in a new session.

## 0.2.0 — 2026-10-18

### Summary

- Microcontrollers run in SimNodus's own STM32F103 emulator (starts at once; Renode stays as a legacy option): GPIO, EXTI, USART with frames on the TX pin and board-to-board links, timers with PWM and input capture, ADC, DMA; STM32CubeIDE HAL projects at 72 MHz.
- Firmware edges reach the circuit as step averages (exact PWM averages) or, with *Exact microcontroller edges*, as exact edges.
- Debugging from STM32CubeIDE or arm-none-eabi-gdb (breakpoints, stepping, watchpoints, `load`); the circuit pauses with the firmware.
- Scope: vertical scale, 0 V markers and offsets.
- Component set B: PNP, P-channel MOSFET, Zener, op-amp, lamp, relay, DC motor, transformer.
- Examples 13–16, among them lesson 3 (ADC and UART); lessons 1–3 with notes.
- Fixed: interactive potentiometers and closed switches started offset by their initial value (since 0.1.0).

### Fixed (2026-10-18, owner's test)

- Scope: the 0 V marker of a channel could not be moved in the Signal Analyzer: the analyzer connected to the scope's marker signals before the scope existed, so each live refresh put the old offset back and clicking a marker did not select its channel in the list. The connections are now made after the scope is created; a live GUI test drags a marker during a run. Where markers overlap, the selected channel's marker now wins.

### Added (2026-10-18, SN-175, serial frames)

- **USART frames on the TX pin:** with BRR set, each byte goes out bit by bit at PCLK / BRR (start, 8 or 9 data bits with even/odd parity, 0.5–2 stop bits); TXE, TC and the byte's time follow the frame, and DMA moves one byte per frame. Bytes from the terminal arrive one frame apart. Measured: 0x55 at 115200 baud gives an edge every 8.625 µs; the HAL example's first line takes 1.74 ms.
- **Board-to-board serial:** a board's UART TX pin on the same net as another board's RX pin passes its bytes on (byte level, one frame apart). Session test: the HAL example on one board, `uart_echo` on the other, echoing what it receives.

### Added (2026-10-18, SN-189, owner's request)

- **Scope vertical scale and offset:** the left edge shows the selected channel's value at each grid line and its 0 V as a dashed line; every channel has a colored 0 V marker (an arrow at the edge when 0 V is off screen). Dragging a marker moves its channel up or down (in fifths of a division), the wheel over the scale moves the selected channel by half a division, and a double-click puts 0 V back at the center. Clicking a marker selects the channel in the list.

### Added (2026-10-18, SN-142, component set B)

- **New components:** PNP transistor (2N2907-like), P-channel MOSFET (BS250-like), Zener diode (Vz parameter), behavioral op-amp (gain 100 000, 1 MHz gain-bandwidth, output within 0.1 V of its supply pins, 50 ohm output), lamp (rated voltage and current; glows), relay (coil voltage, inductive coil, changeover contact with pull-in at 74 % and drop-out at 10 % of the coil current), DC motor (resistance, inductance, back-EMF, inertia, friction; shows its speed in rpm), transformer (turns ratio, primary inductance, coupling 0.999). New categories *Integrated circuits* and *Electromechanical*.
- Library format: readouts may glow (`glow`, used by the LED and the lamp) or show a scaled internal node (`"kind": "node"`, the motor's rpm).
- Tests: each new part in a reference circuit (switching, regulation, gain and clipping, contact change, motor speed, transformer ratio).

### Added (2026-10-18, SN-180)

- **Watchpoints** in the GDB server (Z2 write, Z3 read, Z4 access, any number and length): the core halts after the accessing instruction and reports `watch`/`rwatch`/`awatch` with the address. Checked with arm-none-eabi-gdb: `watch uwTick` stops at each change (old 0, new 1; old 1, new 2), `rwatch` at the read in `main`. While a watchpoint is set the emulator leaves its fast path.

### Changed (2026-10-18, SN-180, owner's test)

- **The debugger loads the firmware, as with an ST-LINK:** with Simulate > Debug Firmware with GDB, a board may start without a firmware file, and the debugger's `load` (STM32CubeIDE's *Download*) writes the image; the first run or step after a download resets the chip so it starts from the new vector table. Checked with arm-none-eabi-gdb loading `hal_clock.elf` over a running blink firmware.
- The owner debugged a firmware from STM32CubeIDE 2.1.1 (gate G4 test); the guide's STM32CubeIDE steps now keep *Download* on.

### Added (2026-10-16, SN-180 part 2)

- **Simulate > Debug Firmware with GDB (port 3333)**: the next run gives each board on the own emulator a GDB server (3333, 3334, ...); the firmware waits at its reset handler for STM32CubeIDE or arm-none-eabi-gdb. While a debugger halts the firmware, the circuit stands still; the status bar shows *Waiting for the debugger* or *Halted by the debugger*, and after a resume the run continues at its pace instead of catching up. User guide: MICROCONTROLLER.md, "Debugging with STM32CubeIDE or GDB".
- Session test: waiting at 0 s, Ctrl-C, a breakpoint in the SysTick handler with the circuit standing still (no drift over 300 ms), detach and both run on.

### Added (2026-10-16, SN-180 part 1)

- **GDB server in the own emulator** (`src/emu/gdb_server.*`, `gdb_socket.*`): GDB remote serial protocol on 127.0.0.1 only. Supported: a Cortex-M target description (r0–pc, xpsr, msp, psp, primask, control), register and memory reads and writes (flash through the loader, so `load` works), any number of breakpoints, continue, step, Ctrl-C, `monitor reset` / `monitor reset halt`, detach and kill. A client that connects halts the firmware where it is; after detach it runs on. With a debugger attached, `BKPT` halts the core instead of raising a HardFault. Watchpoints are not supported yet.
- `simnodus-emu firmware.elf --gdb PORT` waits for a GDB client and runs under its control. Checked with arm-none-eabi-gdb from STM32CubeIDE 2.1.1 on the HAL example: breakpoints in `main`, the SysTick handler and `HAL_GPIO_TogglePin`, a backtrace through the interrupt, variables, `next`, `monitor reset`, detach.
- Breakpoints cost almost nothing: the core checks them before each instruction and keeps its fast path (181 MIPS without, the HAL example at about real time with one).

### Measured (2026-10-16, SN-188)

- Segment length re-measured with the current emulator coupling (30 s of circuit time at maximum speed): lesson 1 1.97x / 1.74x / 1.72x, example 13 1.71x / 1.78x / 1.77x, example 14 1.05x / 1.06x / 1.04x real time with 1 s / 5 s / 10 s segments, memory within a few MB in every case. The earlier 2.9x-vs-1.8x difference no longer appears, so the 1 s default stays; the one-hour growth of 7.5 MB with 1 s segments is within the G1 limit.

### Added (2026-10-16, SN-143)

- **Lesson 3 — ADC and UART** (`examples/16_Lesson3_ADC_and_UART.snx`, notes `examples/lessons/lesson3_adc_uart.md`, firmware `lesson3_adc`): potentiometer on ADC1 IN2, single conversions with EOC polling, millivolts over USART1, PWM duty from the code into a 10 kΩ / 1 µF filter read back on IN1. Measured: code 2048 at 1.65 V and 1024 at 0.825 V; the RC reading sits 25–30 mV under duty × 3.3 V because the 200 ms sampling always meets the same phase of the ripple (a question in the lesson).

### Added (2026-10-16, ADR 0093, owner's request)

- **Simulate > Simulation Settings > Exact microcontroller edges (slower)**, saved in the project (`exact_edges`, off by default): the circuit takes a time point at every firmware edge of a wired pin (ngspice breakpoints, steps capped at the firmware's time), so square waves stay square at the 100 µs step. Lesson 1: no points between the levels and a ripple of 0.806 V (formula 0.805 V) instead of 0.58 V read from the points; 1.2x instead of 2.9x real time. Other examples 0.8x–2.9x (table in ADR 0093); a 10 µs step gave the owner the same waveforms at 0.25x.
- The status bar's description of the approximations describes the own emulator (it still described Renode).

### Added (2026-10-16, SN-179)

- **DMA1 in the own emulator** (`src/emu/stm32f1_dma.*`): seven channels with increments, 8/16/32-bit sizes, circular and memory-to-memory modes, half-transfer, transfer-complete and transfer-error flags and interrupts (IRQ 11–17). ADC1 requests channel 1 after each regular conversion; USART1–3 request their TX and RX channels (CR3.DMAT/DMAR). Transfers take no time.
- Example 15 (`15_Blue_Pill_HAL_ADC_DMA.snx`, firmware `hal_adc_dma`): an STM32CubeIDE-style HAL project at 72 MHz with `HAL_ADCEx_Calibration_Start`, `HAL_ADC_Start_DMA` (scan of PA1 and VREFINT, circular), `HAL_TIM_PWM_Start` and `HAL_UART_Transmit_DMA`. Measured: 23 808 scans per second (42 µs each, as the sample times give), VREFINT code 1489, PWM high time 605 µs for code 2482; 2.3x real time without a circuit.
- `simnodus-emu --info` prints the final PC and its function.

### Fixed (2026-10-16)

- ADC: setting RSTCAL or CAL with a read-modify-write (as HAL does, ADON still 1) started a conversion, so HAL's calibration timed out. Only a write that changes no other bit starts one (RM0008 11.12.3).

### Added (2026-10-16, SN-178, ADR 0092)

- **ADC1 and ADC2 in the own emulator** (`src/emu/stm32f1_adc.*`): power-on, calibration, single, continuous and scan conversion, injected channels with offsets and JAUTO, per-channel sample times and the conversion time from PCLK2 and ADCPRE, alignment, analog watchdog, EOC/JEOC/AWD interrupt (IRQ 18), temperature sensor and VREFINT. Pins IN0–IN9 read the circuit: the session sends the wired pins' voltages at every accepted point, and a sample reads the voltage at a circuit time the circuit has always passed (0.1–0.2 ms before the sample), so codes repeat exactly. DMA, timer/EXTI triggers, discontinuous and dual modes are reported once.
- The machine's scheduler runs timers and ADCs as timed devices (`timed_device.hpp`).
- Example 14 (`14_Blue_Pill_ADC_to_PWM.snx`, firmware `adc_pwm`): potentiometer → ADC → PWM duty on an LED and an RC filter, code on USART1. Measured: code 2048 at 1.65 V, 819 at 0.66 V (the codes of the voltages ngspice computed); 1.26x real time with 16 000 conversions per second.
- Tests: ADC codes, conversion and sample times, calibration, scan with per-channel sample times, injected group with offsets and alignment, watchdog, diagnostics; session cases for example 14 and for controls (below).

### Fixed (2026-10-16)

- **Potentiometers, closed switches and normally-closed buttons started at the wrong value in interactive runs** (since 0.1.0): ngspice adds an external source's DC value to the value SimNodus supplies, so a potentiometer at 25 % behaved as 50 % (example 03 at 50 % showed the wiper near the top) and a switch that started closed could not be opened. Interactive control sources are now DC 0.
- After Stop, ngspice's last trial steps no longer let the firmware run ahead.

### Changed (2026-10-16, SN-176, ADR 0091)

- **PWM averages are exact in the circuit.** Each circuit step gets the pin's drive averaged over the step (own emulator), instead of the level at the step's end. A 1 kHz, 25 % PWM into an RC filter: 0.8251 V (ideal 0.825 V) at the default 100 µs step, where it was 0.66–0.99 V; speed unchanged (example 13 and lesson 1 at about 2x real time). An edge is spread over the step that contains it; the logic lanes keep the exact edges.
- Example 13 runs its PWM at 1 kHz again (1 µF filter, capture window 0.9–1.1 ms).
- Tests: the runner's averaged drive over windows with exact edges; example 13 checked within 5 mV past a segment boundary; lesson 1's ripple tolerance is 0.03 V (0.784 V measured from the time points).

### Measured (2026-10-16, SN-176)

- ngspice breakpoints at every firmware edge (`ngSpice_SetBkpt`) with steps capped at the firmware's time (GetSyncData): exact edges and ripple, but about 11 extra time points per edge and no overlap between circuit and firmware: lesson 1 at 0.85x real time (1.84x before), example 13 at 1.0–1.4x. Not taken; numbers in ADR 0091.

### Added (2026-10-16, emulator track N3: SN-177)

- **Timers TIM1–TIM4 in the own emulator** (`src/emu/stm32f1_timer.*`): up/down counting with prescaler, auto-reload preload, one-pulse mode, update disable and request source, TIM1 repetition counter; output compare and PWM modes 1/2 with CCR preload, polarity, TIM1 main output enable and complementary outputs; input capture with edge selection, capture prescaler and overcapture; update and capture/compare interrupts; channel pins with the AFIO remaps; timer clock from the APB prescalers (x2 when divided). Edges come at the exact timer-clock cycle: the machine stops the core at the next timer event. A pin driven by two peripherals (TIM1_CH2 and USART1_TX on PA9) is high while either drives it high. Center-aligned counting, slave modes, input filters, dead time, break and timer DMA are reported once in the Messages panel.
- Example 13 (`13_Blue_Pill_timer_PWM.snx`, firmware `timer_pwm`): 100 Hz PWM into an RC filter (0.823 V measured, 0.825 V ideal), input capture of the period, update interrupt, complementary output.
- Tests: five emulator cases with exact edge times (PWM, complementary output, toggle on match, down-counting PWM, APB divider, one-pulse, URS, preload, remap, input capture with overcapture, diagnostics) and a session case for example 13.

### Measured (2026-10-16, SN-177)

- 1 kHz PWM (25 %) into the circuit at the default 100 µs maximum step: the RC filter averaged 0.66–0.99 V instead of 0.825 V, because an edge acts at the circuit's next time point. With a 10 µs step: 0.825 V, but 0.3x real time. Exact edges in the circuit are SN-176 (ngspice breakpoints).

### Changed (2026-10-16, decisions D1 and D2, ADR 0090)

- **Microcontrollers run in SimNodus's own emulator by default.** Renode is the legacy engine: **Simulate > Use Renode for Microcontrollers (Legacy)** (or `SIMNODUS_MCU_ENGINE=renode`). New MCU features (ADC, timers/PWM, serial frames, debugging) are built only on the emulator; Renode is frozen and stays in the package until decision D4.
- Tests: the default suites run the MCU cases on the emulator; `engine-renode-session` and `gui-editor-renode` keep the Renode path tested.

### Measured (2026-10-16, gate G1 evidence)

- One hour of example 07 on the own emulator: memory grew 7.5 MB with the default 1 s segments and stayed flat (+0.9 MB) with 10 s segments. The growth comes from ngspice at each segment restart (also without a microcontroller: +0.9 MB per 20 minutes with 1 s segments, +0.2 MB with 10 s), not from the emulator. Segment length to be revisited (SN-188). Soak cases: `engine_tests ... "soak:" native [segment]`.

### Changed (2026-10-16)

- Pin histories of pins without a wire stay bounded in both microcontroller runners (they were only trimmed when the circuit read the pin).
- User guide: the quick start and MICROCONTROLLER.md describe both engines (start time, timing, AFIO with the own emulator).

### Changed (2026-10-15, emulator track N1: SN-173)

- The own emulator couples to the circuit deterministically: firmware time advances in windows of 100 µs, and an input from the circuit reaches the firmware at the next window boundary. Two runs with the same circuit repeat exactly; inputs are late by less than 0.1 ms (button-to-LED response 100 µs instead of 1.1 ms with Renode). Measured cost of the smaller window: 2.40x instead of 2.48x real time at maximum speed. Tests: tighter timing assertions on the emulator, a repeatability case and the window measurement.

### Added (2026-10-15, emulator track N1: SN-172, SN-173)

- **Simulate > Use the SimNodus Emulator for Microcontrollers (Experimental):** boards run their firmware in SimNodus's own STM32F103 emulator instead of Renode (`NativeMcuRunner`). The board starts at once; pin changes, inputs from the circuit and UART bytes carry nanosecond times; faults and unsimulated peripherals appear in the Messages panel with the board's name. Board profiles may set `"engine": "native"`; the environment variable `SIMNODUS_MCU_ENGINE` overrides both (for tests).
- The session's microcontroller tests and the GUI editor tests also run on the emulator (`engine-native`, `gui-editor-native`): 7 s instead of 50 s, and 7 s instead of 41 s.
- The emulator reports pin configuration changes as events, so the pin history needs no register polling.

### Decided (2026-10-15)

- Decision D0: SimNodus continues with its own STM32 emulator; [ADR 0089](docs/decisions/0089-own-stm32-emulator.md) accepted after experiment E-07 met its gates ([report](docs/experiments/E-07-results.md)).

### Changed (2026-10-15, emulator track, SN-171)

- The session talks to microcontrollers through an engine-independent interface (`McuBackend`, times in nanoseconds); the Renode runner implements it as `RenodeMcuRunner`. No change in behavior; the logic lanes and the UART time stamps read nanoseconds.

### Added (2026-10-15, emulator track E-07)

- Exception-model scenarios (`tests/experiments/emu-exceptions`): preemption, priority grouping, BASEPRI, pending order, PSP, invalid EXC_RETURN, stack alignment, FAULTMASK with NMI, WFI under PRIMASK, SVC escalation; logs worked out from the ARMv7-M manual and checked in `emu-unit`. Renode deviates in three of them (documented in the scenarios' README).
- CI prints the emulator's speed on Linux and Windows (step "Emulator speed"); `tests/experiments/emu-benchmark/bench.elf` is committed for it.

### Fixed (2026-10-15, found by experiment E-07)

- GPIO: a BSRR write that resets some pins and sets others now changes them in one step, as on the chip. The pins used to go low and high again at the same instant (zero-width glitches in the Logic tab, for example on PA0-PA3 of example 07).

### Added (2026-10-15, emulator track E-07, SN-170: gate G0b work)

- Example firmware with FreeRTOS (`examples/firmware/freertos_tasks`, FreeRTOS 10.3.1 from STM32CubeF1): three tasks and a queue; every task switch writes the task's number to PB0-PB2. No example project yet.
- Emulator: explicit reset kinds (power-on, NRST pin, software) with RCC_CSR flags; every fault exception is reported with its cause, PC and function name. `emu-firmware` compares every example firmware between Renode and the emulator; `emu-unit` adds resets, repeatability, fault diagnostics and a decoder robustness case. Gate status in `docs/experiments/E-07-results.md`.

### Added (2026-10-15, emulator track E-07, SN-170)

- Differential test of the emulator against Renode: `tests/experiments/emu-differential` generates random Thumb-2 blocks covering every encoding group (no UNPREDICTABLE forms) and compares all registers, flags, PRIMASK and scratch memory after each block; ctest `emu-differential` runs a committed 512-block corpus when Renode is present. 20 480 blocks compared with zero differences.
- Emulator speed: frequent instruction forms execute inline in the run loop (2.3x faster); 168-185 MIPS on the HAL example's busy loop and 119-141 MIPS on the benchmark mix in `tests/experiments/emu-benchmark` (Windows, owner's laptop).
- First version of SimNodus's own STM32 emulator, not yet used by the application: `src/emu` (system bus with bit-band aliases, ELF loader, Cortex-M3 core with the ARMv7-M Thumb-2 instruction set, exception model with NVIC priorities, SysTick, SCB, faults and lockup; STM32F103 machine with RCC, flash interface, PWR, GPIO A-E, AFIO, EXTI, USART1-3 at byte level, DWT cycle counter and register stubs that report unsimulated peripherals). `simnodus-emu` runs an ELF from the command line and prints pin changes, UART text, diagnostics and the speed reached. Test suite `emu-unit`: instruction vectors from the ARMv7-M pseudocode and the example firmware (exact 500 ms SysTick periods, the HAL example at 72 MHz, EXTI).

### Planned (2026-10-15, owner decision)

- Own STM32 emulator track: design [MCU_EMULATOR.md](docs/architecture/MCU_EMULATOR.md), plan with gates and decision points [MCU_EMULATOR_PLAN.md](docs/planning/MCU_EMULATOR_PLAN.md), [ADR 0089](docs/decisions/0089-own-stm32-emulator.md) (proposed), experiment E-07 with predeclared criteria, backlog SN-170..SN-187, requirements MCU-10 (serial frames on pins) and MCU-11 (own emulator), risks R-110..R-117. The plan was reviewed by an independent agent review before publication; its findings are folded in (revision 2).

### Fixed (2026-10-15, owner question)

- A USART TX pin (PA9, PA2, PB10) in alternate-function mode now rests at 3.3 V while the USART and its transmitter are enabled, as on the board; before it read 0 V. The bits themselves are still not drawn on the pin (Renode moves whole bytes). Renode test `a USART TX pin rests high while the transmitter is enabled`.

### Added (2026-10-15, phase 2: SN-137)

- Clock model for the Blue Pill ([ADR 0088](docs/decisions/0088-clock-model.md)): RCC ready flags (HSE, PLL, LSE, LSI) come on when enabled, SWS follows SW, and the CPU speed and SysTick follow HCLK, so the `SystemClock_Config()` that STM32CubeIDE generates runs and HAL projects work at 72 MHz. The Cortex-M3 bit-band aliases are mapped (the F1 HAL uses them), and `FLASH_ACR`/`PWR` keep what is written. RESET returns to 8 MHz.
- Example 12 (`examples/12_Blue_Pill_HAL_72MHz.snx`): firmware written like an STM32CubeIDE project with the STM32CubeF1 HAL; prints the clock frequencies on USART1, blinks PC13 every 500 ms and shows a 1 ms pulse of 72000 instructions on PA1. `tools/build_firmware.py` builds such projects from the local STM32Cube repository (`cube.json`); notices for the HAL, CMSIS and newlib in THIRD-PARTY-NOTICES.txt.
- Renode tests: the clock model (ready flags, SWS, SysTick nine times faster after a switch to PLL x9, back to 8 MHz after reset) and the HAL example (UART report, 500 ms ticks, 1000 µs pulse).

### Added (2026-10-15, owner request)

- Application icon (provided by the owner): `simnodus.exe` carries the multi-resolution Windows icon, the windows use it through a Qt resource, and Linux installs it under `share/icons/hicolor` with a `simnodus.desktop` file. Files in `resources/icons/` ([origin and use](resources/icons/README.md)). The app's `--smoke-test` checks the icon.

### Added (2026-10-15)

- User page [MICROCONTROLLER.md](docs/user/MICROCONTROLLER.md): supported STM32F103C8 peripherals, what is not simulated yet, and the differences from a real board (MCU-09, release 0.2 state).

### Added (2026-10-15, phase 2: SN-136)

- Lessons 1 and 2 (`examples/10_Lesson1_GPIO_output.snx`, `examples/11_Lesson2_button_and_EXTI.snx`) with firmware sources and notes in `examples/lessons/` (goals, circuit, firmware, steps, expected observations, questions, limits). Tests check them against theory: lesson 1's RC ripple matches 3.3·tanh(T/4τ) within 2.5 %; lesson 2 counts 9 falling edges per press and release without the RC filter and exactly one with it. Input changes from the circuit are now queued and replayed in order with their spacing, so pulses shorter than the coupling quantum (bounces) reach the firmware.
- Push buttons have a **Contact bounce** parameter: a fixed bounce pattern for about 3 ms after each press and release.

### Changed (2026-10-15)

- No GPIO event is lost or late any more: the loopback server holds events Renode raises after a RunFor returned and sends them with the next one, and the runner reports a chunk as complete only after the next chunk (ADR 0085 update). This removes intermittent late or missing edges (a whole 2 ms chunk of PA1 edges in about one run of seven, seen on Linux CI and reproduced on Windows). The firmware now leads by up to two quanta and inputs arrive up to two quanta late (2 ms at the default 1 ms quantum); runs stay at 1.00x real time.
- After Stop, the circuit no longer records the few milliseconds that the analog engine computes after the firmware has stopped (they showed frozen pin levels; on a loaded computer up to 2.5 ms, which made the lesson 1 test fail on CI). Events of an earlier chunk keep their own time instead of being moved to the chunk start, and an output pin's own level seen by the circuit no longer runs extra firmware time.
- Interactive runs use Gear integration ([ADR 0087](docs/decisions/0087-gear-integration-interactive.md)): the trapezoidal default rang on abrupt switching (a bouncing button over 1 µF swung to −2.4 V). Transient mode is unchanged.

### Added (2026-10-15, owner request)

- Probes can be moved: drag the probe marker with the select tool onto another wire or pin; the probe keeps its color and analyzer channel (a current probe needs a pin); undoable. GUI test `probes_are_dragged_to_another_wire_or_pin`.

### Added (2026-10-15, phase 2: SN-135)

- Logic lanes in the Signal Analyzer (AN-07): every board GPIO pin and a digital view of every voltage channel (adjustable threshold); pins appear by themselves when they change; the lanes follow the scope's time window and cursors; edge times on hover and a transition list for the selected lane. The runner keeps the newest 50 000 level changes per pin.

### Added (2026-10-15, phase 2: SN-134)

- UART terminal in the Signal Analyzer ([ADR 0086](docs/decisions/0086-uart-terminal.md)): choose a board's USART1–3, read what the firmware transmits, send text with a selectable line ending, optional time stamps per line. New `UART` command of the loopback control protocol (server and client); USART1–3 in the platform; the board's `uarts` list in the library.
- Example 09 with `firmware/uart_echo` (USART1 at 115200 baud on a real board): "tick N" every second, echo, `1` / `0` switch the LED on PA0.

### Added (2026-10-15, phase 2: SN-133)

- GPIO inputs read the circuit ([ADR 0085](docs/decisions/0085-gpio-inputs-and-quantum.md)): Schmitt thresholds 1.16 V / 1.83 V on each pin voltage; levels reach the firmware within the coupling quantum, new project setting `mcu_quantum` (default 1 ms, 0.1–20 ms) in Simulation Settings. EXTI lines 0–15 from ports A–C routed to the NVIC as on the chip; a push button on the schematic fires the firmware's interrupt (measured response 1.1 ms).
- Own STM32F1 GPIO model `resources/renode/SimNodusGpio.cs` (from Renode's MIT model): correct CRL/CRH reset value and a real ODR register, so internal pull-up/down work; board `extensions`, `ground_pin` and input thresholds in `pin_model`.
- Renode skips the CPU's idle time (`SetGlobalAdvanceImmediately`): idle firmware runs 2–4x faster with unchanged timing.
- Example 08 with `firmware/button_irq` (EXTI1 toggles an LED at each press); input pins show their level on the board symbol.

### Added (2026-10-15, phase 2: SN-132)

- GPIO outputs drive the circuit ([ADR 0084](docs/decisions/0084-gpio-output-coupling.md)): each Blue Pill GPIO pin is a behavioral source set from the firmware's pin history (push-pull 3.3 V / 0 V behind 40 Ω, open drain, 40 kΩ pull-up/down for inputs); the circuit never runs ahead of the firmware. New template token `{ext:NAME}` and board `pin_model`.
- Example 07 drives a red LED through 330 Ω from PA0 (2 Hz, about 3.8 mA) with V(PA0) and the LED current in the analyzer. Test: blink firmware into 1 kΩ gives 3.1731 V and edges within 0.1 ms of 250/500/750/1000 ms.

### Added (2026-10-15, phase 2: SN-131)

- Blue Pill (STM32F103C8) component (`resources/library/mcu/bluepill.json`): the 40 header pins in board order, 3.3 V regulator, PC13 LED and reset button; board profile as library data (`mcu` section, [format](docs/architecture/COMPONENT_LIBRARY.md)). File parameters (`"kind": "file"`) with Browse and Reload in Properties; paths are stored relative to the project and rewritten when the project is saved elsewhere; example copies resolve them against their source folder.
- Interactive runs with a board start Renode first and keep firmware and circuit within 20 ms of simulated time in both directions ([ADR 0083](docs/decisions/0083-microcontroller-lockstep.md)). While running, each GPIO pin shows output high/low, alternate function or input; the PC13 LED lights; clicking RESET restarts the firmware.
- Example `07_Blue_Pill_blink.snx` with `examples/firmware/blink` (C without libraries, committed ELF, `tools/build_firmware.py`, compiled with the GNU Tools for STM32 14.3.rel1 of STM32CubeIDE); the platform description now has GPIO ports B and C.
- `--screenshot-delay` for checks of runs that start slowly.
- Measured Renode deviations recorded in ADR 0083: SysTick 125 ppm fast (RVR instead of RVR + 1 cycles), GPIO configuration reads as analog after reset.

### Added (2026-10-14, phase 2)

- The Windows package contains the microcontroller engine: the unmodified Renode 1.16.1 portable bundle in `renode/` (license texts in `renode/licenses/`, reviewed in ADR 0082) and the support files in `mcu/`. New `simnodus.exe --check-mcu-engine` starts Renode, runs 1 ms of virtual time and stops it; the package script runs it. The zip grows to about 137 MB.
- SN-130: microcontroller engine `src/mcu` ([ADR 0082](docs/decisions/0082-renode-engine-integration.md)). `RenodeEngine` starts one Renode 1.16.1 process per run (Windows Job Object, Linux parent-death signal), loads the loopback-only control server and the STM32F103C8 platform from a per-run folder, and offers exact virtual-time `run_for`, GPIO set/get, GPIO change events with virtual timestamps, 32-bit bus access, and `quit` with a kill fallback. Startup failures report the last lines of the Renode log.
- Vendored Renode external control client (`third_party/renode_external_control`, MIT) with a Winsock/POSIX loopback transport; its callback table now belongs to the connection, and long `RunFor` requests get a longer deadline.
- `tools/fetch_backends.py --renode` also fetches the pinned Linux portable Renode; both CI jobs run the new `engine-renode` test against the real Renode (start, exact time steps, GPIO input, CPU-driven GPIO events from a hand-assembled Thumb loop, failed commands, broken platform, killed backend).

## 0.1.0 — 2026-10-14

First release: analog interactive editor for Windows (portable zip; Linux builds from source).

### Added (2026-10-14, after the owner's retest)

- Help > Keyboard Shortcuts (F1): the shortcut list is read from the menu actions, so it cannot drift from the real keys, followed by the canvas keys and mouse gestures. File > Exit now has Ctrl+Q (Qt's standard Quit key has no binding on Windows). GUI test `shortcut_list_follows_the_menus`.

### Added (2026-10-14, 0.1 polish)

- Crash recovery (NF-04): unsaved changes are written to a recovery file next to the settings every minute; a clean exit or a save removes it, and the next start after a crash offers to restore it.
- Net names on hover while editing (UI-07); differential voltage probes by Alt+click in the Probe tool (AN-02).
- The approximations of interactive mode are stated in the status bar tooltip and as the first line of exported CSV files (SIM-09).

### Fixed (2026-10-14, owner test of the 0.1 build)

- Two more places could delete a widget inside its own signal: the recent-files menu (opening a recent file) and the analyzer's channel scale and visibility controls. Both now rebuild after the event.

- An open switch or push button leaked current (1 GOhm off resistance), so a capacitor behind it slowly charged (0.9 V in 20 s in a 5 V circuit). Off resistance is now 1e15 Ohm; the voltmeter input is 1 GOhm so it does not form a divider with an open switch. Regression test: `session: an open push button does not charge a capacitor` (now about 1 uV after 20 s).
- The application could crash when leaving a value field in the Properties panel by clicking the schematic: applying the value rebuilt the form and deleted the field inside its own focus-out handler. The form is now rebuilt after the event, and old editors are deleted later. Regression test: `leaving_a_value_field_by_clicking_the_schematic_applies_it` (crashed 2 of 3 runs before, 0 of 20 after).

### Added (2026-10-14, phase 1)

- SN-110: Qt-free document model (`src/model`) with stable 64-bit IDs, components, wires, net labels, probes and simulation settings; engineering-notation parser/formatter (`4k7`, `100n`, `1meg`, units); undoable edits computed as the difference between two document states.
- SN-111 (library part): JSON component library format and loader with template validation (`src/library`, [format](docs/architecture/COMPONENT_LIBRARY.md)); the 20 types of component set A in `resources/library`.
- SN-115 (file part): `.snx` project format with atomic save and `.bak` backup, version check and clear errors (`src/io`, [format](docs/architecture/PROJECT_FORMAT.md)).
- Editor operations (`src/editing`): place with automatic designators, orthogonal wires, move/rotate/mirror with attached wires that stay orthogonal, delete, parameters, designators, text offsets, copy/paste with new IDs.
- nlohmann/json 3.11.3 vendored in `third_party/` (MIT).
- SN-116: connectivity from geometry (T junctions, labels, ground, junction dots, open ends), SPICE generation from library templates with control sources for interactive parts, phase-continuous periodic sources (`t0`), and pre-run checks: no ground, no DC path to ground, voltage-source/inductor loops, shorted sources, invalid or out-of-range values, duplicate designators, unknown types, unconnected pins, open wire ends, invalid probes.
- SN-117/118/121 (engine side): `SimulationSession` runs interactive simulations in 1 s segments restarted with capacitor voltages and inductor currents as initial conditions, paced to wall clock x speed (live speed changes, pause/resume, prompt stop), with controls through external sources and bounded ring buffers; transient mode keeps the complete result. Engine failures are explained in plain language. One process-wide engine host shared by the engine check and the session. Tests against the real engine: button charging a capacitor, continuity across segments, pulse phase across segments, 1x pacing, pause, stop, transient accuracy.
- The LED measures its current with a series 0 V source (live brightness).
- Current probes: the netlist inserts a 0 V source in series with a probed pin, giving the exact current into any component pin.
- SN-112/113: schematic editing on the canvas: placement with a ghost symbol (rotate/mirror before placing, repeat until Esc, drag from the tree), selection (click, Ctrl, rubber band), dragging with attached wires that stay orthogonal (one undo step), arrow-key moves, rotate, mirror, delete, cut/copy/paste, select all, movable designator and value texts, orthogonal wire tool (bends, corner toggle, finish on pins/wires), net labels, ground, junction dots and open-end markers. Symbols are drawn from the library data.
- SN-114: Properties panel with engineering-notation validation, apply on Enter/focus-out as one undoable change, common parameters of a multi-selection, designator and label renaming, live values (pin voltages, V, I, P).
- SN-115: New, Open, Save, Save As, recent files, unsaved-changes prompt, examples as untitled copies, project file on the command line.
- SN-118/119: run controls (Run/Pause/Stop/Reset, live speed factor), status bar with simulated time and achieved real-time factor; interactive switches, push buttons (held while the mouse is down) and potentiometers (drag or wheel); LED glow from current, meter readouts on symbols, voltage tooltips, optional wire coloring by voltage; structural edits ask to stop the run first.
- SN-120: Signal Analyzer scope with probe channels, roll and triggered modes (source, level, slope, auto/normal/single), per-channel scale and autoscale, cursors with Δt and values, min/max/mean/RMS/p-p/frequency/duty, CSV and PNG export, transient records with zoom and pan.
- SN-121: Simulation Settings dialog (interactive or transient, steps, segment length).
- SN-122: pre-run diagnostics in the Messages panel; double-click selects and centers the related items; engine failures explained in plain language.
- SN-123 (part): six example projects, quick-start guide (`docs/user/QUICK_START.md`), package with library, examples and guide.
- SN-111: every component of set A is simulated with the real engine in `engine-ngspice` (divider, battery, current source, potentiometer, all switches and buttons, diode, LED colors, NPN, NMOS, instruments, RL/RC transient, pulse and sine generators).

### Added (2026-10-14, phase 0)

- SN-102: Qt 6 Widgets application skeleton `apps/simnodus`: Circuit Editor with component tree (search, preview), schematic canvas (dot grid, zoom at cursor, middle-button and Space+drag pan, fit) and properties columns in adjustable splitters; collapsible panels that reopen at their previous size (Ctrl+1/2/3, F11 focus canvas); collapsible messages panel; status bar; full menu/toolbar with planned actions disabled; separate Signal Analyzer window with scope graticule, timebase and Logic/UART placeholders; window/panel/analyzer settings persisted and restored only onto an available monitor; light Fusion theme; all strings through `tr()`.
- `src/sim`: run-time loading of ngspice (Windows DLL and Linux shared library) with callbacks, external sources and background runs; explicit engine check (Tools > Check Simulation Engine, `--check-engine`); bounded sample ring; process memory query.
- SN-103 spike S1 (continuous run) and SN-104 spike S2 (Windows/Linux ngspice comparison) with reports, reference netlists, the committed Windows ngspice-47 reference result and ADR 0080 recommendation.
- Tests: Qt-free unit tests, real-engine tests, S1/S2 checks and offscreen GUI tests in ctest.
- Tools: `fetch_backends.py` (download, SHA-256 check and staging of the pinned ngspice runtime), `package_windows.py` (portable zip with Qt runtime, ngspice, MSVC runtime, licenses; checks the packaged executable).
- CI workflow building and testing on Ubuntu 24.04 and Windows, uploading the Windows zip.

### Changed (2026-10-14, phase 0)

- SN-101: previous product code (`src/`, `apps/`, `tests/headless`, `tests/schema`, `tests/resources`, root CMake project, editor demo tool) moved to `legacy/`; it still builds on its own (`cmake -S legacy`). Documentation links and experiment scripts point to the new locations. The root CMake project builds only the rebuilt application.

### Changed (2026-10-14, product rebuild)

- Revised requirements (revision 2), QSpice-like desktop UI design with continuous interactive simulation and a separate Signal Analyzer, new product architecture, roadmap with two-week releases (0.1 on 2026-10-30), backlog restarted at SN-100, risks and questions.
- ADR 0079 (product rebuild, lightweight process), ADR 0080 (continuous interactive simulation), ADR 0081 (desktop UI technology).
- Planning documents of the first development line moved to `docs/archive/2026-10-legacy/`; `NEXT_CONVERSATION.md` retired.
- Local SN-045 documentation (automation-first direction, ADR 0055) integrated from the handoff snapshot.

### Added

- E-04 focused STM32F103 ADC extension, owned firmware and native verifier, pinned Renode/ST source audit, repeated 363-conversion local profile, compact evidence, result report, ADR 0012, and Windows workflow.
- Verified integer-microvolt input, one 12-bit quantization, static/boundary/saturation points, two-channel mapping, 101-point ramp, all eight fixed-clock timing selections, start-time sampling, and adverse cases.
- E-03 real Renode/ngspice GPIO/RC/EXTI coupling host, owned firmware, 54-case repeated matrix, compact evidence, result report, ADR 0011, and Windows workflow.
- Measured known-schedule replay and bounded sampled feedback at 1000 us, 100 us, and 20 us, including boundary, pulse, late-input, forced-failure, and fresh-recovery cases.
- SN-013 temporal capability profile and ADR 0010: checked time conversion, measured backend semantics, supported replay, explicitly approximate sampled exchange, unsupported live-feedback operations, and predeclared E-03 gates.
- Owned STM32F103C8 firmware, offline exact-memory profile, real GPIO/input/EXTI experiment, coverage audit, evidence report, ADR 0009, and repeated Windows workflow.
- Native Windows Renode control/time experiment, generated loopback-only server, 20-case suite, pinned source provenance, and a dedicated Windows workflow.
- SN-019 report and ADR 0008: measured timing/reconnection, bounded failures, safe error ownership, and explicit network exposure restrictions; E-02 is now ready.
- Real ngspice RC/lifecycle experiment with eight cases, three recorded local runs, analytical checks, a reference chart, and an opt-in Windows CI workflow.
- ADR 0007 records measured trial/callback, pause, reset, error, and worker-lifetime semantics; no coupled simulation is claimed.
- Pinned Windows backend packages, SHA-256 verifier, C++20 ngspice startup probe, reproducible setup guide, and SN-010 execution report.
- ADR 0006 and SN-019 for the verified native Windows Renode client incompatibility; E-02 external control requires that adaptation.
- English product requirements, architecture, backend/time contracts, and component/subcircuit design.
- Architecture decisions and a Windows-first roadmap targeting classroom use in February 2027.
- Backlog, risk register, open questions, and reproducible experiment specifications.
- MIT license for original project material and third-party review guidance.
- Development scaffolding, repository checks, and GitHub issue/PR/CI templates.
- Public repository under RicardoKers, with Ricardo Kerschbaumer as the initial author.
- Nine initial issues, four dated milestones, private vulnerability reporting, and main-branch protection requiring Windows/Ubuntu checks.

### Not implemented

Production simulation kernel/adapters, general causal feedback, electrical ADC coupling, complete STM32F103 ADC support, circuit editor, project loader, component runtime, and synchronized debugging.
