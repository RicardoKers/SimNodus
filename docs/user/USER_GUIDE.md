# SimNodus user guide

SimNodus is a classroom simulator: you draw a circuit, press F5 and it keeps
running while you press buttons, turn potentiometers and watch LEDs, meters
and the Signal Analyzer. A Blue Pill board (STM32F103C8) can run your own
firmware inside the circuit. This guide describes release 0.21. For a first circuit in five minutes, see the
[quick start](QUICK_START.md); for every detail of the simulated
microcontroller, see [MICROCONTROLLER.md](MICROCONTROLLER.md).

Contents: [Installing](#installing) · [The window](#the-window) ·
[Drawing a circuit](#drawing-a-circuit) · [Components](#components) ·
[Models](#device-models) · [Buses](#buses-and-splitters) ·
[Blocks](#blocks) · [Running](#running-a-simulation) ·
[Chart recorder](#chart-recorder) · [Signal Analyzer](#signal-analyzer) · [Microcontroller](#microcontroller) ·
[Files](#files-examples-and-lessons) · [Preferences](#preferences) ·
[Command line](#command-line) · [Troubleshooting](#troubleshooting) ·
[Known limitations](#known-limitations) ·
[Community and help](#community-and-help)

## Installing

SimNodus runs on 64-bit Windows 10 and 11 and works offline; nothing is
downloaded while you work.

- **Installer:** `SimNodus-<version>-windows-x64-setup.exe` installs for you
  alone (no administrator rights needed) or for all users. It adds a Start
  menu entry, an optional desktop icon and opens `.snx` files with a
  double-click. Uninstall from Windows Settings > Apps.
- **Portable:** unzip `SimNodus-<version>-windows-x64.zip` anywhere (a USB
  stick works) and run `simnodus.exe`.

Downloads are on the [releases page](https://github.com/RicardoKers/SimNodus/releases).
Your settings (theme, language, model folders, recent files, window layout)
are kept per Windows user; projects are ordinary files wherever you save
them.

## The window

| Area | What it does |
|---|---|
| **Components** (left, Ctrl+1) | The parts tree by category with a search box; the **+** and **−** buttons beside it (and the tree's context menu) open or close every category at once. The preview below shows the selected part's symbol, pins and a short description |
| **Schematic** (center) | The drawing. Mouse wheel zooms at the cursor, the middle button or Space+drag pans, F fits the circuit |
| **Properties** (right, Ctrl+2) | Values of the selected part; while running, its live voltages, currents and power, the voltage of a selected wire or label and the reading of a selected probe |
| **Messages** (bottom, Ctrl+3) | Circuit checks, engine and firmware messages. Double-click a message to show its part; Ctrl+C or the context menu copies the selected messages (Copy All, every one) |
| **Toolbar** | New, Open, Save, Undo, Redo, Wire, Probe, Run, Pause, Stop and the speed box |
| **Status bar** | Run state, simulated time and the actual speed relative to real time; its tooltip lists the approximations of the current run |

F11 hides all panels (focus on the canvas). **F1** (Help > Keyboard
Shortcuts) lists every shortcut and mouse gesture; Help > User Guide opens
this guide.

## Drawing a circuit

### Placing parts

Choose a part in the tree (double-click, Enter, or drag it onto the
schematic), then click to place it; each click places another copy, Esc
ends. Ctrl+R rotates and Ctrl+E mirrors, also before placing. Single-key
shortcuts: **R** resistor, **C** capacitor, **L** inductor, **D** diode,
**G** ground, **V** voltage source, **I** current source, **Shift+V**
voltmeter, **Shift+I** ammeter.

### Wires, labels and notes

| Tool | Key | How |
|---|---|---|
| Wire | W | Click a pin to start, click to add bends, click a pin or a wire to finish. Space changes the corner direction; a double-click ends at an open point; Esc cancels |
| Net label | N | Click a wire or pin and type a name. Labels with the same name are connected without a wire; `GND` or `0` is ground. Two different names on one net join both nets: the checks warn about it. Ctrl+E puts the name on the other side |
| Bus | B | See [Buses and splitters](#buses-and-splitters) |
| Splitter | S | See [Buses and splitters](#buses-and-splitters) |
| Text note | T | Click where the text starts and type, for example instructions for students. Double-click a note to edit it; an empty text deletes it |
| Probe | P | See [Signal Analyzer](#signal-analyzer) |

A **red circle** marks a pin or wire end that is not connected; a **dot**
marks a junction. Hovering a wire or pin shows its net name. Every circuit
needs a **ground** (except one of digital inputs and outputs, logic gates
and the RAM 16x4 alone).

**Highlight a net:** point at a wire, a pin or a net label and press **H**
(View > Highlight Net), or right-click it and choose Highlight Net: every
wire, pin and label of that net is marked in amber, and the status bar lists
its pins. H again, Esc or a right-click > Clear Net Highlight ends it; with
the mouse away from the canvas, H uses the selected wire.

### Editing

| Action | How |
|---|---|
| Select | Click, Ctrl+click to add, or drag a rectangle; Ctrl+A selects all |
| Move | Drag (wires stay attached) or arrow keys (one grid step). Dragging a single wire moves only the segment under the mouse; its ends stay where they are |
| Rotate, mirror | Ctrl+R, Ctrl+E |
| Delete | Del |
| Clipboard | Ctrl+C, Ctrl+X, Ctrl+V |
| Undo, redo | Ctrl+Z, Ctrl+Y (every edit, including probe moves) |
| Move a label | Drag a part's name or value text |

### Values

Values accept engineering notation: `4k7`, `100n`, `2.2u`, `1meg` (an
upper-case `M` also means mega; `m` is milli). Press Enter to apply. An
invalid value is outlined in red and not applied.

## Components

| Category | Parts |
|---|---|
| **Passive** | Resistor, capacitor, inductor (ideal); potentiometer; transformer (primary P1-P2, secondary S1-S2) |
| **Sources** | DC voltage source, battery (with internal resistance), DC current source (out of +), adjustable voltage and current sources (turned while running between a lower and an upper limit), voltage- and current-controlled voltage and current sources (VCVS, VCCS, CCVS, CCCS), pulse generator, sine generator, solar panels of 1 W, 5 W, 10 W and 20 W, lithium-ion and LiFePO4 batteries (with or without protection), ground |
| **Switches & Controls** | SPST switch, SPDT changeover switch, push buttons NO (closed while pressed) and NC (open while pressed) with optional contact bounce; digital input (one pin at 0 V or at 3.3 V or 5 V, changed with a click: a logic level without a supply, a switch and a resistor; small enough to stack on a chip's pins); a keyboard key for each of them; 4x4 matrix keypad; two-axis joystick module |
| **Instruments** | Voltmeter (1 GΩ input), ammeter (ideal; current into +), chart recorder (two channels plotted on the schematic over the whole run, see [Chart recorder](#chart-recorder)) |
| **Semiconductors** | Diode (silicon), Schottky, germanium, Zener, LED (glows with its current, color selectable), NPN and PNP transistors, N- and P-channel MOSFETs (body tied to source) |
| **Simplified models** | Teaching models: diode with a fixed forward voltage; NPN and PNP with fixed Vbe, a beta shown on the symbol and a saturation voltage |
| **Integrated circuits** | Op-amp (behavioral or a vendor model, powered by V+ and V-); 78xx regulator (set Vout); 3.3 V low-dropout regulator; LM317 (OUT 1.25 V above ADJ); TL431 shunt reference (2.495 V between REF and A); 555 timer |
| **Logic gates** | NOT, AND, OR, NAND, NOR, XOR (74HC-like, with a hidden supply) |
| **Logic chips (DIP)** | Real 74HC and CD4000 chips with every pin in its package position and VCC/GND to wire: 74HC00, 74HC02, 74HC04, 74HC08, 74HC14 (Schmitt), 74HC32, 74HC86, 74HC74, 74HC138, 74HC157, 74HC245, 74HC161, 74HC193, 74HC165, CD4017 (the 74HC595 is under Chips for microcontrollers) |
| **Flip-flops & counters** | D and SR latches; D, JK and T flip-flops (rising edge); 4-bit counter, decade counter, 4-bit shift register. Q̅ and CLR may stay unconnected |
| **Displays** | Digital output (shows the level on its pin, 0 or 1, and lights while it is 1; the counterpart of the digital input); 7-segment displays (common cathode, common anode) with the pins of a real display; a 4-digit 7-segment display and an 8x8 LED matrix for multiplexing, also as a much faster digital matrix (dots lit from logic levels, no LEDs in the circuit); a character LCD (HD44780, 1-4 rows of 8-40 characters) that shows its text on the schematic and works with a board; a 128x64 or 128x32 SSD1306 OLED (I2C) that shows its picture; a strip of WS2812B RGB LEDs; 4511 (CMOS, common cathode) and 7447 (TTL, common anode, open-collector) decoders with every pin of the chip; generic hex decoders 0-F |
| **Power & interface** | PC817 (4 pins) and 4N25 (6 pins, with the base) optocouplers, IRLZ44N logic-level power MOSFET, LM2596 buck regulator (chip and adjustable module), TL494 PWM controller, MAX485 RS-485 and MAX232 RS-232 transceivers |
| **Motors & motion** | L298 dual H-bridge, ULN2003 Darlington array, bipolar stepper motor, 28BYJ-48 unipolar stepper, rotary encoder, hobby servo (the steppers show their shaft angle, the servo its horn) |
| **Electromechanical** | Active and passive buzzers (heard on Windows), lamp (glows with its current), relay (coil and changeover contact; add a flyback diode), DC motor (shows its speed; its load is dragged while running, from 0 to 100 % of the stall torque, so the current rises and the speed falls) |
| **Memories** | Parallel ROM and static RAM of 16 bytes to 64 KB (A0-A15, D0-D7, CE, OE, WE), with or without a board; contents from `.bin` or Intel `.hex` files and in the Memory Viewer; RAM 16x4 for teaching (16 words of 4 bits listed on its symbol) |
| **Converters** | Ideal A/D and D/A converters with 4, 8, 10 or 12 bits; the reference is a pin (VREF), the logic levels follow a hidden supply like the gates |
| **Microcontrollers** | Blue Pill (STM32F103C8) running your ELF firmware; ESP32-C3-DevKitM-1 and ESP32-C3 SuperMini running a flash image (`.bin`), experimental (see [MICROCONTROLLER.md](MICROCONTROLLER.md#esp32-c3-board-experimental)); ATmega8-PU and ATmega8A-PU chips running `.hex` or `.elf` firmware with their fuses (see [MICROCONTROLLER.md](MICROCONTROLLER.md#atmega8-and-atmega8a)); ATmega328P-PU and ATmega328-PU, experimental (see [MICROCONTROLLER.md](MICROCONTROLLER.md#atmega328-and-atmega328p-experimental)); ATmega32-PU and ATmega32A-PU (PDIP-40), experimental (see [MICROCONTROLLER.md](MICROCONTROLLER.md#atmega32-and-atmega32a-experimental)); Arduino UNO R3 with Optiboot, uploads from the Arduino IDE, experimental (see [MICROCONTROLLER.md](MICROCONTROLLER.md#arduino-uno-experimental)) |
| **Chips for microcontrollers** | 74HC595 shift register, MAX7219 LED display driver, 24C02 EEPROM, LM75 temperature sensor, PCF8574 I/O expander, BMP280 pressure sensor, MPU6050 accelerometer and gyroscope, DS3231 real-time clock, TCS34725 color sensor (I2C); MCP3208 A/D converter, MCP41010 digital potentiometer, W25Q32 flash, microSD card (SPI); HX711 load cell amplifier; DS18B20 (1-Wire), DHT22/DHT11 and HC-SR04 sensors; they run with the board they are wired to, or on their own (see [MICROCONTROLLER.md](MICROCONTROLLER.md#chips-for-microcontrollers)) |
| **Sensors** | Inductive proximity sensors NPN and PNP (24 V), 4-20 mA two-wire transmitter, HC-SR501 PIR motion sensor, LM35 temperature sensor, NTC thermistor, PT100/PT1000, type K thermocouple, LDR, BPW34 photodiode, ACS712 current sensor, load cell (strain-gauge bridge), A3144 Hall switch, solenoid |
| **Blocks** | Block port, to turn a circuit into a block |
| **External I/O** | Bit and word inputs and outputs that exchange signals with another program, such as a virtual plant; Serial Port, a serial port of the computer in the circuit (see below) |

Notes on some parts:

- **Potentiometer:** the arrow on the body shows the wiper and the
  percentage beside it (0 % at pin 1). Set Properties > Position, or while
  running drag the potentiometer or turn the mouse wheel over it.
- **Adjustable sources:** drag them up (or turn the mouse wheel up) to raise
  the value, down to lower it, while running; the value goes from the lower limit (0 %)
  to the upper limit (100 %) and is shown on the symbol.
- **Sensors:** the quantity a sensor measures (temperature, light,
  magnetic field, load) is set in Properties and, while running, changed by
  dragging the sensor up or down or turning the wheel over it, across the
  sensor's range (light on a logarithmic scale, 0.1 lux to 100k lux); the
  symbol shows it. The models use the datasheets' typical values: LM35
  10 mV/°C (supply 4-30 V; 0 V below 0 °C as in the basic circuit), NTC
  beta model, PT100 by IEC 60751, type K by the NIST tables with the cold
  junction at the terminals, LDR like the GL5528 (no response time), BPW34
  about 50 µA per 1000 lux, ACS712 VCC/2 + sensitivity × current, load cell
  output = excitation × sensitivity × load / capacity, A3144 open collector
  with operate and release points (needs a pull-up). Self-heating, noise and response times are left out. The
  solenoid's plunger is drawn pulled in above 60 % of its rated current and
  out below 25 %; its current is shown. Example 36 shows four of them.
- **A/D and D/A converters:** ideal and continuous: the ADC's code is
  floor(2^N × VIN / VREF) at every moment (no clock, no sampling time), D0
  is the least significant bit; the DAC gives OUT = VREF × code / 2^N behind
  10 Ω. Inputs switch at VDD/2. Example 31 shows the staircase of 4 bits.
- **Keypad 4x4:** while running, hold the mouse on a key: it joins its row
  (R1-R4) to its column (C1-C4) until you release it. One key at a time.
  Example 30 scans it with a Blue Pill.
- **Joystick module:** like the KY-023, two 10 kΩ potentiometers between
  +5V and GND give VRx and VRy, and pushing the stick closes SW to GND (add
  a pull-up, or the board's internal one). While running, drag the stick:
  the knob follows the mouse on both axes (right and up raise VRx and VRy)
  and springs back to the center when you release it (Properties > Spring
  return turns that off); click the SW square to push it. The wheel moves X
  and Shift with the wheel moves Y. On a 3.3 V board power the module from
  3.3 V. Example 61 reads it with a Blue Pill.
- **Solar panels:** a single-diode model fitted from the datasheet values
  at STC (1000 W/m², 25 °C): open-circuit voltage, short-circuit current,
  the voltage and current at maximum power, cells in series and the
  temperature coefficients, all editable in Properties (the presets are 1 W
  and 5 W panels of 12 cells and 10 W and 20 W panels of 36 cells). The
  ideality factor is fitted for each preset so the maximum power falls at
  Vmp; after editing the datasheet values the curve still passes through
  them within about 1 %. While running, drag the panel or turn the wheel to
  change the irradiance (0 to 1200 W/m²) and use Shift with the wheel for
  the cell temperature (-20 to 85 °C); both values show next to the symbol,
  and the live values in Properties add the panel's current and power. The
  symbol shows the power taken as a
  share of the maximum power point at the present light and temperature
  (computed from the same model), so an MPPT can be graded: about 100 % at
  the maximum. Partial shading, bypass diodes, spectrum and the panel's
  thermal behavior are left out. Example 62 tracks the maximum with a Blue
  Pill and an electronic load.
- **Lithium batteries:** lithium-ion (NMC/LCO, 3.0-4.2 V per cell) and
  LiFePO4 (2.5-3.65 V), 1 to 4 cells in series, with a Thevenin model: the
  open-circuit voltage from the state of charge (typical curves at 25 °C),
  a series resistance and an RC pair. Set the capacity, the initial state of
  charge and the **time acceleration**, which divides the capacity and the
  RC time constant so a charge of hours runs in minutes with the same
  voltages and currents (120 = an hour in 30 s); the symbol shows the state
  of charge. The default resistances are those of a 2500 mAh (Li-ion) or
  1500 mAh (LiFePO4) cell; smaller cells have more. Past 100 % the voltage
  rises steeply, so an overcharge shows. The versions **with protection**
  act like a DW01 with two MOSFETs: charging stops above 4.25 V per cell
  (3.75 V for LiFePO4) until the cell falls to 4.15 V (3.6 V), discharging
  stops below 2.5 V (2.0 V) until it recovers to 3.0 V (2.5 V); the other
  direction still passes through a diode. Temperature, aging,
  self-discharge and the voltage hysteresis are left out. Example 63
  charges a cell with an LM317 CC/CV charger.
- **BLDC and PMSM motors, three-phase bridge (experimental):** three
  windings in star with trapezoidal (BLDC) or sinusoidal (PMSM) back-EMF,
  inertia, friction, a load dragged while running, and three open-collector
  Hall outputs (add pull-ups) with the codes A B C = 101, 100, 110, 010,
  011, 001 for the sectors that drive U+V-, U+W-, V+W-, V+U-, W+U-, W+V-.
  The bridge has IN (the PWM) and EN (on, or the output left open) per
  phase; the version **with current sense** also gives each phase current
  on SO1-SO3 as 1.65 V + 0.2 V/A (in-line, as its step average). Example 64
  runs six-step from the Hall sensors on a Blue Pill; example 65 runs
  field-oriented control (Clarke and Park transforms, PI loops for id and
  iq, space-vector duties) in fixed point with the current-sense outputs.
  Measured speed with a 10 kHz PWM (experiment E-11): six-step about 0.35x
  real time, sinusoidal commutation about 1x, field-oriented control about
  0.3x (an ADC conversion pair in every PWM period); a 5 kHz PWM, slower than the
  100 µs step, and exact microcontroller edges are much slower.
- **Controlled sources:** the control pins C+ and C- are on the left. A
  voltage-controlled source only senses the voltage between them (1 GΩ); a
  current-controlled source senses the current flowing from C+ to C-, so
  its control pins are a short circuit, like an ammeter: put them in series.
- **7-segment displays and decoders:** one resistor per segment; several
  displays side by side make a number (either COM pin may be used). For the
  4511 tie LT and BI high and LE low and wire VDD/VSS; for the 7447 wire VCC
  and GND, RBI/RBO blank leading zeros. Each segment lights with its own
  current, fully at 10 mA.
- **555 timer:** the NE555's pins and behavior: TRIG below 1/3 VCC starts a
  high output, THR above 2/3 VCC (CTRL) ends it and discharges DIS; wire
  RESET to VCC (it may stay open) and put 10 nF from CTRL to GND as in the
  datasheet. Astable and monostable circuits give the datasheet's times
  (example 34). The output high level is VCC minus 1.7 V (Properties: 0 for
  a CMOS 555).
- **Regulators:** the input current is the load current plus a few mA; with
  too little input voltage the output drops (dropout).
- **Logic chips (DIP):** drawn as the package seen from above, pin 1 at the
  top left beside the notch, so the wiring matches a breadboard. Without VCC
  and GND the chip does nothing; the outputs' current comes from the VCC pin.
  Gates, the 74HC138, 74HC157, 74HC245 and 74HC74 are behavioral SPICE
  (inputs switch at VCC/2, the 74HC14 at about 0.53 and 0.31 VCC, so an RC
  oscillator runs at its real frequency; 50 Ω outputs). The 74HC161, 74HC193,
  74HC165 and CD4017 run as digital chips, like the chips for
  microcontrollers: instant with a board or another chip, but inputs from
  the rest of the circuit arrive up to 0.1 ms late (clocks up to a few kHz).
  Unused gate pins may stay open; their inputs read low. Example 37 is an
  LED chaser with a 74HC14 and a CD4017.
- **Motors & motion:** the L298's outputs switch to VS or SENS through about
  1.3 Ω (2.6 V lost at 1 A) and float while their enable is low; like the
  chip it has no flyback diodes, so add four per motor (example 41). The
  steppers turn one step for each step of their coil currents, without back
  EMF or inertia (they never lose steps). The rotary encoder is dragged or
  wheeled while running, one detent per wheel step, 20 detents per turn;
  its push switch is a separate push button. The servo follows the pulse
  width on SIG (0.5-2.5 ms by default) at 600°/s.
- **Buzzers:** while running, the buzzers sound through the computer's
  speakers (Windows; Simulate > Sound turns it off) and show the frequency
  they sound at. The active one has its own tone (2.3 kHz by default) once
  it has its rated voltage; the passive one sounds at the frequency of the
  square wave across it (a timer's PWM, as with `tone()`), up to a few kHz,
  measured in interactive runs. With several buzzers the highest tone is
  heard. Example 42.
- **Automation sensors:** the inductive sensors (BN brown +24 V, BU blue
  0 V, BK output) switch below their switching distance with 10 % hysteresis
  while you drag the target; the 4-20 mA transmitter needs about 8 V of its
  loop; the PIR's output stays high for its delay after you release the
  mouse on it. Example 43.
- **Power & interface:** the LM2596 models are averaged: the output follows
  the regulation loop (FB at 1.23 V, or the module's trimmer dragged while
  running) up to 3 A and 1.5 V below the input, and the input draws the
  output power over 85 %; the 150 kHz switching and its ripple are left
  out. The TL494 oscillates at 1.1 / (RT × CT) on its CT pin and needs time
  steps well below its period: use transient mode or a low frequency. The
  MAX232's charge pump is not simulated (its ±8.5 V rails are inside), but a
  real board needs its four capacitors. The **optocouplers** have an infrared
  LED (about 1.2 V at 10 mA) and a real NPN phototransistor: the collector
  current is CTR × the LED current (a property: PC817 100 %, 4N25 50 %)
  until the transistor saturates, and it switches in microseconds. CTR does
  not change with the current or the temperature, as it does in the chips.
  The 4N25's base (pin 6) may stay open. Approximate models.
- **Logic gates and flip-flops** run on a hidden supply, so you wire only
  their logic pins. Their outputs are real voltages: an LED on an output
  needs a series resistor.
- **Digital inputs and outputs** fit a chip's pins 2 grid steps apart, so
  several stack on its inputs and outputs (example 75). The output reads 1
  above half of its level (1.65 V or 2.5 V) through 1 GΩ, shows 0 or 1 and
  lights in its color while it is 1. A circuit of digital inputs and
  outputs, logic gates and the RAM 16x4 alone needs no ground symbol: they
  all refer to the circuit's ground inside.
- **RAM 16x4:** a memory to learn how one works. A0-A3 select one of 16
  words of 4 bits and Q0-Q3 always show it; while WE is 0 the word takes
  D0-D3, and when WE goes back to 1 it keeps them. A write needs WE to have
  been 1 first (when a run starts, the levels rise one after the other). The
  symbol lists the 16 words, the selected one marked (blue while reading,
  red while writing); the Contents property sets them at the start (16
  hexadecimal digits, word 0 first). No supply pins: its level is a property.
- **Diode kinds** each have their own symbol and list the models of their
  kind.
- **External I/O:** bit and word inputs and outputs exchange their signals
  with another program while the simulation runs, for example a virtual
  industrial plant. Each part has an address, sent exactly as written
  (`%IX0.10`, `%QW2`). A bit input drives its pin with 0 V or its high level
  (3.3 V); a word input drives a voltage scaled from its word range (0–1000
  is 0–3.3 V by default; Properties changes both ranges). A bit output sends
  whether its pin is above the threshold, and a word output sends its pin's
  voltage scaled to the word range. Polarity *inverted* swaps true and false.
  Inputs can be clicked or dragged by hand while nothing is connected. The
  circuit needs a ground. **Simulate > External I/O** (shown only in projects
  with these parts) sets the server's host, port (127.0.0.1:8765 by default)
  and period (20 ms). Each period SimNodus sends one JSON object per line
  with every output (`{"%QX0.0": true, "%QW1": 512}`) and applies the inputs
  the server answers with. Pausing or stopping sends false and 0 to every
  output, because such programs keep the last command. The link runs in real
  time, so its results are not repeatable; agents' runs without the window
  do not use it.
- **Serial Port (computer):** a serial port of this computer in the circuit,
  like a USB-serial adapter at TTL levels. Connect its TX to the board's RX,
  its RX to the board's TX and its GND to ground. Choose the **Port** in
  Properties (the list shows the ports the computer has now; another name
  can be typed) and the baud rate, data bits, parity, stop bits and level
  (3.3 or 5 V, TX idle high). The port opens when the simulation starts and
  closes when it stops; a missing or busy port is a message in the Messages
  panel and the run goes on without it, so a project from another computer
  still opens and runs. Bytes the circuit sends to RX go out of the port;
  bytes arriving at the port come out on TX, one frame after the other.
  Open the same port in a terminal program (PuTTY, the Arduino Serial
  Monitor) or in your own program. Run at real-time speed (the default):
  the port is read every millisecond of simulated time, so a slower run
  passes the computer's bytes on later. `loopback` sends back what it
  receives, to try a circuit without an adapter. On a board's pins any baud
  rate works without *Exact microcontroller edges*; a circuit between the
  part and the board (a level shifter) sees the circuit's time step.
  Example 44.

## Device models

Select a transistor, MOSFET, diode or op-amp: **Properties > Model** lists
the built-in parts (2N2222A, BC547B, 1N4007, 1N5819, IRF540N, ...) and the
models in your model folders. Built-in models are SimNodus approximations of
typical datasheet values, made for teaching.

**Your own models (Tools > Model Folders):** list the folders that hold
`.lib` files, for example copied from a manufacturer's website. The default
is `Documents/SimNodus/models`; any number of folders can be added.

- `.model` lines appear on parts of the matching kind (diode models marked
  with `type=` appear on the matching diode kind; example 19).
- `.SUBCKT` blocks (for example an LM358, TL072 or TIP120 model) appear on
  op-amps, transistors, MOSFETs and diodes. **Pins...** sets which port of
  the subcircuit is which pin; the file's comments usually give the order.
- **Place > Subcircuit...** places any `.SUBCKT` of the folders as a part
  of its own (an LM555, a ULN2003, an audio amplifier...): a box with one
  pin per port, the first half down the left side and the rest up the
  right side as on the chip, named as in the file. Example 35 uses a
  four-channel Darlington driver from `examples/models/darlington_array.lib`.
  Subcircuits with switches or digital (XSPICE) models may not keep their
  internal state across the 1 s segments of an interactive run; the
  Messages panel says so, and a transient run is exact.
- A chosen model is copied into the project, so the project opens on other
  computers without the folder.
- Lines or parameters SimNodus cannot use are listed in the Messages panel.

## Buses and splitters

Press **B** and draw a bus like a wire; a double-click ends it. Name it
with a net label, for example `D`. Bit 3 of bus `D` is the net `D3`.

Press **S** to place a splitter and give the widths of its pins on each
side, as in the *Digital* simulator: `8` on the left and `8*1` on the right
splits an 8-bit bus into wires; `1,1,1,1` and `4` join four wires into a
bus; `4` and `2,2` split it into two buses. Splitters of the same bus join
equal bits. Example 18.

## Blocks

A block is a circuit you drew once and place many times, shown as a
rectangle with pins.

1. Draw the stage in its own project and mark its connections with **Block
   port** parts (Blocks in the tree): give each a name (IN, OUT, VCC, ...)
   and the side of the rectangle where its pin goes. Save it.
2. In another project choose **Place > Block...** and pick that file. Place
   it as often as needed.
3. The project keeps a copy of the block. Double-click a block to change its
   file; after editing the block's own project, click **Update** in
   Properties (or reopen the project) to use the new version.

Example 20 uses `examples/blocks/RC_lowpass.snx` twice.

## Running a simulation

| Key | Action |
|---|---|
| **F5** | Run |
| **F6** | Pause and resume (the Pause button stays pressed while paused) |
| **Shift+F5** | Stop |

Before a run SimNodus checks the circuit (ground, unconnected pins, invalid
values) and lists problems in the Messages panel.

While running:

- **Keys of the keyboard.** Switches, push buttons and digital inputs have
  a **Keyboard key** property: a letter, a digit, or `Up`, `Down`, `Left`,
  `Right`, `Space`. While running, the key works the part as the mouse
  does: a press changes a switch or a digital input over, and a push button
  stays pressed while the key is held. The key is shown next to the symbol,
  and several parts may share one. The diagram must have the keyboard:
  click it once after starting. A key given to a part does not do what it
  does in the editor while the simulation runs (example 72).
- Click a **switch** or a **digital input** to change it over; hold the
  mouse on a **push button**; drag
  or use the wheel on a **potentiometer**. Sensors work the same way: drag
  or turn the wheel over an LM75, DS18B20 or DHT22 (temperature; Shift with
  the wheel for the DHT22's humidity) or an HC-SR04 (distance); the value
  shows next to the symbol.
- A click on a part's name or value text, or Ctrl+click, selects it
  instead of working its control, to see its properties and live values. A
  potentiometer or a sensor is also selected by a click without dragging.
- LEDs, lamps and display segments glow with their current, averaged over
  the last 20 ms as the eye sees a multiplexed display, and as bright as the
  eye would see them (an LED at a few milliamperes looks clearly lit); meters show
  their reading; the relay contact moves; the motor shows its speed.
- Hover a wire for its voltage. **View > Show Voltages** colors the wires.
- Select a part to see its live voltages, current and power in Properties
  (values below a picovolt or picoampere show as 0).
- The **speed box** sets the speed relative to real time (0.001x to 100x,
  or Maximum); 10x and 100x suit slow experiments of minutes or hours. The status bar shows the speed actually reached.
- Changing the circuit asks to stop first. A new value of a part (a
  resistor, a capacitor, a source's voltage) applies at once in an interactive
  run: the simulation goes on from the present state with it, as at a segment
  boundary. A value that changes the circuit's structure (a model with other
  nodes), a board's firmware and transient runs apply at the next run.

### Simulation settings

**Simulate > Simulation Settings** chooses the mode. Both modes start with
discharged capacitors and inductors without current.

| Mode | Use | Settings |
|---|---|---|
| **Interactive** (default) | Continuous run you can interact with | Maximum time step: 100 µs (default), 10 µs (fast signals, more CPU), 1 µs (finest detail: about ten times slower than 10 µs; the analyzer then keeps the last 0.2 s at full resolution and older parts as the lowest and highest value of every 250 µs) or 1 ms (slow circuits). Segment length 0.5-2 s (the engine restarts each segment to keep memory bounded). *Exact microcontroller edges* (see below) |
| **Transient** | A fixed time span, computed completely, then opened in the analyzer | Stop time and maximum time step |

Edges of switches and generators are resolved to the time step. With a
microcontroller, **Exact microcontroller edges** gives the circuit a time
point at every firmware edge, so PWM and other square waves are exact on the
scope; runs are slower.

### Event-driven analog engine (experimental)

**Simulate > Event-Driven Analog Engine (Experimental)** solves the circuit
on SimNodus's own analog engine instead of ngspice. It is a setting of
SimNodus on this computer, not of the project: it stays on for the next
runs and projects until it is turned off, and it changes only while no
simulation runs.

- It solves circuits of resistors, capacitors, inductors, sources,
  switches, diodes, LEDs, bipolar transistors and MOSFETs, subcircuits
  made of these (a vendor's Darlington array), the motors (DC, steppers,
  BLDC and PMSM) with their drivers, and parts whose models are smooth
  functions of one voltage each, such as the examples' voltage regulators
  and reference, sensors (temperature, light, Hall, inductive, PIR, the
  4-20 mA transmitter) and Li-ion cell, with or without a microcontroller
  board, in both modes. A circuit with a part it cannot solve yet (among
  the examples, the solar panel and the passive buzzer) runs on ngspice as
  before.
- In interactive runs, the logic parts run on it as digital elements: the
  gates, the logic chips, the flip-flops, latches, counters and shift
  register, the 7-segment decoders, the 555, the A/D and D/A converters and
  the digital output. Each input switches exactly when its voltage crosses
  the part's threshold, and each output steps after the part's delay (about
  7 ns; 3 ns for the 555, none for the D/A converter and the digital
  output), from the same output resistance as on ngspice, instead of
  ramping over those few nanoseconds; a pulse shorter than the delay does
  not pass. Messages lists them: *Digital elements (outputs step after
  their delay): U1 (74HC00 quad NAND gate, 7 ns), ...*. A circuit with a
  block keeps the parts' ngspice models.
- The Messages panel names the engine of each run: *Analog engine: SimNodus
  events (experimental)* with what it approximates, or *Analog engine:
  ngspice* with the parts the event engine cannot run. While it runs, the
  status bar shows *Interactive, event engine, experimental*.
- The circuit is one continuous solution, without segments, with points on
  the maximum time step, on both sides of every input change (a firmware
  edge, a switch, a button) and of every switching instant (a diode that
  starts to conduct), and where a fast step has settled, so that a step
  is drawn as a step. Microcontroller edges are always exact, so
  *Exact microcontroller edges* shows on and locked in the settings while
  the option is on; the project keeps its own setting for ngspice.
- Diodes and LEDs are straight segments, an approximation listed in
  Messages. A transistor's currents are its ngspice model's at the points of
  a grid of its two control voltages and straight in between (within a few
  percent of ngspice in switches and DC); its capacitances keep their
  zero-bias values and its transit times are left out. In an amplifier this
  is a teaching approximation: the gain agrees within about 1 %, the
  distortion only in its order of magnitude.
- A motor's back-EMF, torque, load and Hall sensors depend on its speed
  and angle, which change slowly against its currents: they are computed
  exactly at every switching instant and at least every 20 µs, and follow a
  straight line in between. Messages lists them: *B_M1_eu, ...: sampled at
  every event and at least every 20 µs, a straight line (value and slope)
  in between*. On the motor examples the speed and the phase currents agree
  with ngspice within about 0.6 %; over seconds the rotor's angle drifts a
  little from ngspice's, as ngspice's own runs do at two time-step
  settings.
- A smooth function of a voltage inside a part (a regulator's or a
  sensor's `tanh`, a cell's voltage curve given as points, the TL431's
  product of two functions of its cathode voltage) is straight segments
  with a switching instant at each joint, as a diode is: `tanh` within
  0.001 of its ±1, a curve given as points exactly, a product within
  0.1 % of its largest value on each segment. Messages lists them:
  *B_U2_out: tanh of an unknown as 40 linear pieces (within 0.1 %)*. A
  sensor's switching state (the Hall and inductive sensors, with their
  hysteresis) is solved again at each input change, starting from the
  state it was in, so it keeps its hysteresis; the microsecond it takes to
  settle on ngspice is left out: *st_u2: a part's fast internal state,
  solved at each input change from where it was (its settling left out)*.
  On the examples with these parts the outputs agree with ngspice within
  0.1 % of full scale. One difference remains on the sensors example: with
  the Hall sensor off, its LED's cathode rests near 5 V instead of
  ngspice's 3.75 V, because the LED's straight segments are not fitted at
  the nanoamperes that then flow; the LED is off on both.
- It is experimental: it was measured against ngspice on a set of test
  circuits and on the examples (experiments E-13 and E-14), not on every
  circuit. Where a result matters,
  turn the option off and compare with ngspice.

## Chart recorder

The **Chart Recorder** (Instruments) is a plot placed on the schematic, for
slow experiments of seconds to hours, such as a capacitor charging over a few
minutes, compared with measurements from the bench. It is simpler than the
Signal Analyzer's scope: no trigger, no divisions, just the whole run from
its start with axes in seconds, minutes or hours and in volts.

- **Channels:** CH1 shows the voltage of its pin 1+ relative to 1-, CH2 that
  of 2+ relative to 2-. A channel whose + pin is not connected is off; one
  whose - pin is not connected is measured relative to ground. Each pin has
  1 GΩ to ground, like a voltmeter's input.
- **Size:** select the chart and drag its lower-right corner, or set
  **Width** and **Height** (grid units). It does not rotate.
- **Time axis:** **Time window** is the time across the plot. **Time axis**
  *fixed* shows 0 to the window (the trace stops at the right edge);
  *rolling* shows the last window. **Time unit** *auto* picks seconds,
  minutes or hours from the window.
- **Vertical scale:** *auto* fits the traces and references in view;
  *manual* goes from **Minimum** to **Maximum**.
- **Reference data:** in the Properties panel, **Import...** next to *CH1
  reference* or *CH2 reference* reads a CSV file of bench measurements: choose
  the time and value columns, the time unit (seconds, milliseconds, minutes,
  hours), a time offset so the bench's start matches the run's start, and
  volts or millivolts. Fields may be separated by commas, semicolons, tabs or
  spaces; with semicolons or tabs a decimal comma is fine (a spreadsheet saved
  in Portuguese). Lines without numbers (a header) are skipped. The data is
  kept in the project, so it opens on another computer without the file; it
  is drawn dashed in the channel's color (with a circle at each point when
  there are few). **Clear** removes it.
- **Record:** the chart keeps the whole run in bounded memory: up to 4096
  steps of time, each with the first, lowest, highest and last value, which
  merge in pairs when the run grows longer, so an hour costs as much as a
  minute. It stays after **Stop** and is cleared when the next run starts; it
  is not saved in the project. **Export CSV...** saves it (one row per step,
  each channel interpolated at that time) and **Export PNG...** saves the
  chart as an image.
- Long experiments run faster than real time with a higher speed
  (the speed box): example 66 charges a capacitor
  with τ = 100 s over ten minutes at 10x. Automation sets the chart's
  properties with `component.set`; the measured nets read with `sim.read`.

## Signal Analyzer

**Window > Signal Analyzer** (Ctrl+Shift+A) opens it as a separate window,
which can sit on another monitor. It has three tabs: Scope, Logic and UART.
Its **Pause / Resume** button (F6) pauses the simulation without going back
to the schematic.

### Probes

Press **P** and click:

| Click | Measures |
|---|---|
| A wire | Its voltage |
| A component pin | The current into that pin |
| Shift+click on a pin | The pin's voltage |
| Alt+click on a second net | The last voltage probe relative to that net (differential) |

Probes are saved with the project. To move one, drag its marker with the
select tool onto another wire or pin: it keeps its color and channel (a
current probe needs a pin). Ctrl+Z undoes the move.

### Scope

- **Time base**, **Roll** or **Triggered** mode. Triggered mode has a
  source, level and slope, and Auto, Normal or Single sweep. The trigger
  point is marked with a T flag and a dotted line; the display says
  *Triggered at ...*, *Waiting for trigger* or *Auto: no trigger, running
  free*.
- **Vertical:** per-channel scale or **Autoscale**, which puts 0 V at the
  same height for all channels of one unit (one division above the bottom
  when the signals are positive), so that they read against one reference.
  A channel's scale starts as **Auto**: fitted once data arrives, and fitted
  again when its signal leaves the screen; a channel still at 0 V takes the
  scale of the other channels of its unit. Choosing a scale or moving the
  channel by hand keeps it; **Autoscale** makes every channel Auto again.
  A channel keeps its settings in the next run. The left edge shows the
  selected channel's volts per division and a colored triangle at each
  channel's 0 V; drag a triangle (or turn the wheel over the scale) to move
  the channel, double-click it to center 0 V again.
- **Cursors** A and B show Δt, 1/Δt and the values. The row below the plot
  shows min, max, mean, RMS, peak-to-peak, frequency and duty cycle of the
  selected channel.
- **Transient results** open as a complete record: the wheel zooms the time
  axis, dragging pans. While an interactive run is paused, or the display is
  stopped, the same works on the retained history, on the scope and on the
  Logic lanes: zoom into a transition to see its detail. Running again
  returns to the live display.
- **Retained history**: the line under the trigger settings says how much
  each channel keeps: its last 200 000 samples at full resolution (20 s at
  the default 100 µs step, 0.2 s at 1 µs). With a short step the plot draws
  the older part, back to 25 s, from the lowest and highest value of every
  250 µs, as an oscilloscope's peak-detect mode does: the screen stays full
  and short spikes stay visible, but zooming into that part shows no more
  detail. Measurements, the Logic lanes, channels with a reference and
  **Export CSV** use the full-resolution samples only.
- **Export CSV** writes the visible channels (the first line says how the
  data was computed); **Export PNG** saves the plot.

### Logic

Microcontroller pins appear as lanes by themselves when they change. Check
or uncheck any pin or voltage channel in the list; voltage channels read 1
above the **Probe threshold**. The lanes follow the scope's time base, and
the cursors A and B (shared with the scope) show their positions, distance
and frequency. Hover an edge for its exact time; click a lane to list its
transitions. **Export VCD...** writes the checked lanes for PulseView or
GTKWave.

**Add decoder...** reads a protocol from the signals and shows what it finds
as a lane of its own under the others, as a logic analyzer does:

| Protocol | Signals | The lane shows |
|---|---|---|
| **I2C** | SCL and SDA | `S` (start), `Sr` (repeated start), `P` (stop); the address with its direction and acknowledge (`50 W A`), then each byte (`3C A`); a byte nobody acknowledged is red (`N`) |
| **SPI** | SCK and MOSI; MISO and the select line (active low) if you choose them | One box per word, `9F/EF` (MOSI/MISO). Mode 0 to 3, 8 to 32 bits, either bit order. With a select line, words start anew when it becomes active |
| **UART** | The TX or RX line | One box per frame, `41 'A'`; `frame error` and `parity error` in red. The baud rate is found from the shortest pulse, or typed; 5 to 9 data bits, parity, a line that idles low |
| **1-Wire** | The DQ line, as a board's pin | `Reset` for a reset and the devices' presence pulse (`Reset (no presence)` in red), then bytes, least significant bit first: the ROM command with its name (`CC Skip ROM`), the others in hex (`44`, `BE`). Read and write slots look alike on the wire, so a byte does not tell who sent it. After Search ROM, the next eight bytes are the ROM the master chose. Bits that a pause ends before they make a byte show as they came (`bit 0`: a master polling the end of a conversion). Standard speed only |

Choose the signals among the lanes (pins need not be shown as lanes). Zoom
in with the time base, or pause and use the wheel, until the text fits in
the boxes; a narrow box shows only its byte. Hover a box for its text and
time. **Remove decoders** takes them all away. Decoders read the pins'
levels as the simulation has them, so they also show what a chip answers.
A voltage probe's lane changes only once per time step, too coarse for
1-Wire's microsecond slots: decode a board's pin.
They are kept with the window's settings and come back the next time; one
whose signals the circuit on the screen does not have shows no lane.

### UART

Choose the port (USART1 on PA9/PA10, USART2 on PA2/PA3, USART3 on
PB10/PB11) to read what the firmware prints. Type a line and press Enter or
Send, with the line ending of your choice; the Up and Down arrows bring back
the lines sent before. **Time stamps** starts every line
with its simulated time.

## Microcontroller

1. Place **Blue Pill (STM32F103C8)** from Microcontrollers and connect one of
   its **G** pins to ground.
2. In Properties, **Browse...** chooses the firmware: an `.elf` built for the
   STM32F103C8, for example by STM32CubeIDE (HAL projects with the generated
   `SystemClock_Config()` run unchanged). The path is stored relative to the
   project. **Reload** takes a rebuilt file and restarts a running
   simulation.
3. **F5** starts the firmware in SimNodus's own STM32 emulator.

While running, each GPIO pin shows its state: red = output high, blue =
output low, dotted outline = alternate function, hollow = input (its border
turns red when it reads 1). The PC13 LED lights when PC13 is low; click
**RESET** to restart the firmware.

- Outputs drive the circuit like real pins: push-pull 3.3 V or 0 V behind
  about 40 Ω; open-drain only pulls low; pull-ups and pull-downs are 40 kΩ.
- Inputs read 1 above 1.83 V and 0 below 1.16 V (Schmitt trigger).
- Supported: GPIO, EXTI, USART1-3, SPI1/2 and I2C1/2 (master), TIM1-TIM4 (PWM, output
  compare, input capture), ADC1/2, DMA1, SysTick, the clock tree up to 72 MHz, the
  independent and window watchdogs, the RTC with its backup registers, and
  CRC. Two boards can talk over their serial pins.
- **Debugging:** check **Simulate > Debug Firmware with GDB (port 3333)**,
  press F5 and connect STM32CubeIDE or arm-none-eabi-gdb to `localhost:3333`.
  While the firmware is halted at a breakpoint, the circuit stands still.

**Window > Memory Viewer** (Ctrl+Shift+M) shows, loads and saves the contents
of memory chips (the 24C02 EEPROM, ROM and RAM), live while running
([details](MICROCONTROLLER.md#memory-viewer)). **Window > Register Viewer**
(Ctrl+Shift+R) shows the microcontroller's peripheral registers and their
fields by name while it runs ([details](MICROCONTROLLER.md#register-viewer)).

Step-by-step instructions, the full list of peripherals and every difference
from a real board are in [MICROCONTROLLER.md](MICROCONTROLLER.md).

## Files, examples and lessons

- Projects are `.snx` files: File > Save (Ctrl+S), Save As (Ctrl+Shift+S),
  Open (Ctrl+O), Open Recent. Saving keeps the previous version as
  `.snx.bak`.
- **File > Save with Firmware...** also copies the files the project names
  (each board's `.elf`, memory contents files) into a folder
  `<project>_files` next to the `.snx` and points the parts at the copies.
  Copy the project together with that folder, and it opens and runs on
  another computer (a student's project on the teacher's PC).
- Unsaved changes are written to a **recovery file** every minute. If
  SimNodus closes unexpectedly, the next start offers to restore them.
- **File > Export Diagram...** saves the schematic as a PNG image (at
  100 % to 400 %) or an SVG drawing, with a light or dark background
  whatever the window's theme, for documents and slides. The selection and
  the grid are left out; a running circuit is exported as it is shown (lit
  LEDs, values, displays).
- **File > Examples** opens the bundled circuits as untitled copies, so the
  originals stay unchanged. They are grouped in submenus: Analog circuits,
  Digital logic, Blue Pill (STM32F103), Motors and energy, ESP32-C3, AVR and
  Arduino, STM32F407 (folders of `examples/`). The [examples list](../../examples/README.md)
  says what each one shows and what to try: basic analog circuits (01-06),
  Blue Pill firmware (07-09, 12-15), logic and buses (17, 18), diode kinds
  (19), blocks (20), a counter (21), regulators (22), a 7-segment counter
  (23), the RTC with a watchdog (24), a 74HC595 shift register (25), an 8x8
  LED matrix on a MAX7219 over SPI (26), three I2C chips (27), a 16x2 LCD
  behind a PCF8574 (28), adjustable and controlled sources (29), a keypad
  (30), A/D and D/A converters (31), a ROM (32) and a RAM (33), a 555 timer
  (34), a vendor subcircuit (35), sensors (36), logic chips in DIP packages
  (37), an OLED with I2C sensors (38), SPI chips and the HX711 (39), timed
  one-wire sensors and a WS2812B strip (40), motors (41), buzzers (42),
  24 V automation parts (43), a Blue Pill on the computer's serial port (44)
  and the ESP32-C3 board (45, 46 with I2C chips, 47 with SPI chips and 48
  with a WS2812B strip; experimental), the ATmega8 (50 serial and EEPROM,
  51 a 16 MHz crystal, 52 ADC and PWM, 53 I2C and SPI chips, 54 a real-time
  clock in power-save) and the ATmega328P (55 serial and the temperature
  sensor, 56 four PWM outputs and the ADC's auto trigger, 57 power-down woken
  by the watchdog and a pin change; experimental), the Arduino UNO (58,
  serial and uploads; experimental) and the ATmega32 (59, JTAG, INT2 and the
  differential ADC; experimental), digital inputs and keys (72),
  optocouplers (74), the RAM 16x4 with digital inputs and outputs (75), and
  four circuits that compare the analog engines on logic: a gate chain
  driven by a fast edge (76), a flip-flop and a counter stepped by a button
  (77), two 555 timers, one with its control voltage and one a one-shot
  (78), and a 74HC245 bus transceiver (79).
- **Lessons** 1-3 (examples 10, 11 and 16) come with notes in
  `examples/lessons/`: goals, steps and the expected observations.
  Their firmware sources are in `examples/firmware/`.
- Projects that contain blocks are saved as format version 2, which
  SimNodus 0.3 cannot open; other projects stay readable by 0.3.

## Preferences

| Menu | Setting |
|---|---|
| View > Theme | System (follows Windows, default), Light or Dark; applied at once |
| Tools > Language | System language (default), English or Português (Brasil); takes effect at the next start |
| Tools > Model Folders... | Folders with your `.lib` model files |
| Tools > Check Simulation Engine | Loads the analog engine and solves a reference circuit |
| Tools > Allow External Control | AI agents and scripts on this computer may edit and run the circuit in this window (`simnodus-cli connect`, see AUTOMATION.md); off at every start |
| View > Components / Properties / Messages | Show or hide the panels (Ctrl+1/2/3); the layout is remembered |

## Command line

| Command | Effect |
|---|---|
| `simnodus.exe FILE.snx` | Open a project |
| `simnodus.exe FILE.snx --run` | Open and start the simulation |
| `simnodus.exe --control` | Start with external control on (Tools > Allow External Control) |
| `simnodus.exe --scale 1.5` | Enlarge the whole interface, icons included (for a recording shown on a phone) |
| `simnodus-cli.exe mcp [--window]` | MCP server for AI agents such as Claude Code or Codex (see AUTOMATION.md) |
| `simnodus.exe --check-engine` | Load ngspice and solve a reference circuit |
| `simnodus.exe --check-mcu-engine` | Run `blink.elf` in the microcontroller emulator |
| `simnodus.exe --smoke-test` | Open the windows, run built-in checks, exit |
| `simnodus.exe --settings FILE` | Use FILE instead of the user's settings |
| `simnodus-cli.exe ...` | SimNodus without a window, for AI agents and scripts: build, check, simulate and measure circuits with JSON commands (see AUTOMATION.md) |

## Troubleshooting

| Problem | What to do |
|---|---|
| The run does not start | Read the Messages panel: usually a missing ground, an unconnected pin or an invalid value. Double-click the message to find the part |
| The engine reports that the circuit did not converge | Look for floating nodes (a capacitor alone between two nets, a gate without a path to ground), ideal sources in parallel or a switch shorting a source. Try a smaller maximum time step |
| The status bar shows a speed below 1x | The circuit needs more computation than real time allows. Use a 100 µs step or longer, turn off *Exact microcontroller edges* if you do not need it, or lower the speed |
| A PWM looks like a ramp or a UART frame is not visible on the scope | The edges are averaged over the time step: turn on *Exact microcontroller edges*, use a 10 µs step, or look at the Logic tab |
| The firmware does nothing | Check that a G pin is grounded, that the ELF was built for the STM32F103C8, and the Messages panel for unsupported peripherals |
| The board waits forever | *Debug Firmware with GDB* is checked: connect a debugger or uncheck it |
| A model from my folder is missing | Check Tools > Model Folders and the Messages panel; the model must match the part kind (a diode model on a diode) |
| The engine cannot be found or "stopped unexpectedly" | Tools > Check Simulation Engine; reinstall if `simnodus-engine.exe` or the `ngspice` folder next to `simnodus.exe` is missing. If one circuit stops the engine every time, please report it with the project file |

## Known limitations

SimNodus is a teaching tool. These limits are known and stated so that
results are read correctly.

### Circuit simulation

- Device models are approximations of typical values, not datasheet
  matches. Open switches are 10^15 Ω, the voltmeter has a 1 GΩ input and
  the ammeter is ideal; LEDs have no current limit, so an LED without a
  resistor draws an unrealistic current.
- Interactive runs on ngspice are computed in segments (1 s by default).
  Capacitor voltages and inductor currents are carried over, and so are
  the voltages of nodes held only by semiconductors, resistors, capacitors
  and switches (a transistor's base behind an open switch). Junction charge
  on nodes with an inductor, a source or a subcircuit is not, so a tiny step
  may appear once per segment in circuits that depend on it.
- Events (a click, a switch, a firmware edge) are resolved to the maximum
  time step unless *Exact microcontroller edges* is on.
- On Windows, pacing to real time can lag by up to about 25 ms (timer
  granularity); simulated time itself is not affected.
- There is no AC (frequency sweep), noise or FFT analysis; use the
  transient and interactive modes.
- Logic gates, flip-flops and counters are behavioral models on a hidden
  supply, not transistor-level models of a 74HC chip.

### Microcontroller

- The Blue Pill (STM32F103C8), the ATmega8 and ATmega8A, and, experimental,
  the ATmega328P and ATmega328, the ATmega32 and ATmega32A, the Arduino UNO
  and the ESP32-C3-DevKitM-1 (not yet compared with a real chip or board; its
  Wi-Fi is experimental, see the microcontroller guide's *Wi-Fi* section).
  All of them can be debugged with GDB.
- Not simulated yet: SPI and I2C slave modes, CAN, USB; timer encoder and
  center-aligned modes, dead time and break; ADC conversions started by a
  timer or EXTI, dual and discontinuous modes. The Messages panel says when
  the firmware uses one of the partly supported features.
- One instruction per clock cycle: busy-wait loops run faster than on the
  board; code timed with SysTick, timers or `HAL_Delay()` is right.
  Peripherals work even if their clock enable was never set.
- Firmware and circuit are coupled every 100 µs: circuit changes reach the
  firmware up to 0.1 ms late, and the ADC reads the pin voltage of
  0.1-0.2 ms before the sample instant.
- Exact microcontroller edges cost speed (about 0.8x-2.9x real time at a
  100 µs step; about 0.2x at 10 µs with a 10 kHz PWM, on a 2026 laptop).
- At maximum speed on a 2026 laptop, most examples run 1.5x to 50x real
  time, but four are close to or below it: 26 (LED matrix, 64 multiplexed
  LEDs) about 0.4x, 24 (RTC and watchdog) and 15 (HAL ADC + DMA) about 1x
  (firmware busy at 72 MHz), 23 (7-segment counter) 1.2x; 44 with
  `loopback` about 0.7x, as the firmware echoes its own text without end
  (with a terminal program it does not). On slower PCs
  they show a speed below 1x: the results stay right, only slower.
- USART RX from the pin needs exact edges or a bit at least four time steps
  long (2400 baud or slower at 100 µs); a received byte reaches the firmware
  about 0.4 ms after its stop bit.
- Transient mode does not run microcontrollers: use interactive mode.
- Chips for microcontrollers work only together with a board and read levels
  digitally (a 5 V chip accepts 3.3 V highs; the Messages panel warns when
  the datasheet asks for more, as the MAX7219's and the WS2812B's 3.5 V at
  5 V); their pins on nets without a
  board pin read the circuit up to 0.1 ms late.

### Application

- Windows only for now; a Linux package is planned (the code builds on
  Linux).
- The simulation runs in a separate program (`simnodus-engine`): if it
  fails, the run stops with a message and SimNodus and your project stay
  open; press F5 to run again.
- Resistors use the IEC rectangle; an ANSI zigzag variant and a symbol
  editor are not available yet.

## Community and help

Questions, circuits to share, bug reports and ideas are welcome on the
[SimNodus Discord server](https://discord.gg/AsjGNtMnef), in English or Portuguese, and
video tutorials are on the [SimNodus YouTube channel](https://www.youtube.com/@SimNodus). Reproducible
bugs can also be reported as [GitHub issues](https://github.com/RicardoKers/SimNodus/issues); attach the `.snx`
project (File > Save with Firmware includes its firmware) and the messages.
