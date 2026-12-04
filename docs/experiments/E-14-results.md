# E-14: the event engine beyond piecewise-linear parts — results

Plan and gates: [E-14-plan.md](E-14-plan.md). This report grows with the
work; a gate is marked met only with its numbers here.

## Status

Updated 2026-12-03. Branch `experiment/e14-phase2` (phases 0 and 1 are in
`main`: pull requests #356, #357 and #358).

- Done: phase 0 (SN-320): `tools/compare_engines.py` and its reports on the
  75 examples; `sim.run` and `sim.start` take `"engine"` and report
  `status.engine`; the 21 fallback examples assigned to phases; the open
  points of the first report explained; the form of phase 1's logic model
  and of its ngspice references decided.
- Done: phase 1 (SN-321), 39 logic parts as events and the comparison
  examples 76-79. Gate G14a met (G14a.2 by the owner's reading of
  2026-12-03: with an LED load the output differs by 1.8 mV, all of it the
  LED's PWL fit, and the output's own law agrees within 1 mV). Found: the
  4511's SPICE latch leaked (fixed); SN-325, an ngspice segment restart
  adds a clock edge to a 74HC14 oscillator.
- Built: phase 2 (SN-322), bipolar transistors and LEVEL 1 MOSFETs as
  tables of ngspice's own currents, flattened vendor subcircuits and
  current-controlled switches, with the comparison examples 80 and 81;
  72 of the 81 examples run on the event engine. Gate G14b:
  met, the speed on example 80 by 3 %. Found and fixed: memory held by
  remembered trials, the root search's speed.
- Findings for the owner: ngspice draws and measures a fast exact edge as a
  ramp up to its next time point (example 68, a 20 kHz PWM: 59.6 % against
  the firmware's 68.8 %; examples 38 and 40, a 30 µs ramp on a 1-Wire
  line); example 28 is slower on the event engine because every change of
  a pin's drive builds a topology of the whole circuit: splitting a circuit
  at its fixed nodes, left by phase 1 for phase 2, is not built and is
  proposed for phase 3; a small-signal amplifier (81) runs slower than on
  ngspice.
- Next: phase 2's merge at the owner's word; then phase 3 (SN-323,
  research, gate G14c).

## Environment

The owner's laptop (as in E-13): Intel Core i7-11370H, 31.8 GB RAM,
Windows 11; MSVC 14.51, Ninja, Qt 6.11.1, ngspice-47. Phase 0 numbers come
from the debug-information build `build/dev` (RelWithDebInfo), so wall
times are indicative only; gate speeds are measured on Release builds.

## Phase 0 (SN-320)

### The engine in a run's request and reply

`sim.run` and `sim.start` take `"engine": "ngspice"` or `"events"`; without
it a run takes the window's Simulate > Event-Driven Analog Engine choice, or
`SIMNODUS_ANALOG_ENGINE` without a window. The reply's `status.engine` says
which engine ran, and a fallback's reason is in `messages`. In the window,
external control's choice wins over the menu for that run. Test:
`automation: a run names its analog engine and may choose it (SN-320)`.

### The comparison tool

`tools/compare_engines.py` runs every example (or a list) once on each
engine with the same scripted inputs (`tools/compare_engines.json`) and
compares the probes (or up to eight named nets), with exact microcontroller
edges on both engines. Per signal: the largest and RMS difference of 2000
evenly spaced points, and the differences of the mean, minimum, maximum,
frequency and duty cycle, in % of the signal's full scale on ngspice.

One finding while building it: the largest point difference says nothing on
a square wave. On example 13 (a 1 kHz PWM at 25 %), ngspice's edges take a
few microseconds while the event engine's are steps, so a point that falls
inside an edge differs by the full step (99.5 %), while the means of the RC
behind it agree within 0.03 % and the pin's duty reads 25.53 % on ngspice
and 25.00 % (the firmware's value) on the event engine. The summary
therefore uses the RMS, mean, duty and frequency differences.

### First report on the 75 examples

`python tools/compare_engines.py --build-dir build/dev`, 1 s of each
interactive example, inputs at rest except example 01's button, pull request #356 ([evidence](evidence/E-14-compare-75.json),
[table](evidence/E-14-compare-75.md)):

- **54 examples ran on the event engine, 21 fell back** to ngspice with the
  reason in `messages`: exactly E-13's list (04, 17, 21, 22, 23, 31, 32, 34,
  35, 36, 37, 41, 42, 43, 62, 63, 64, 65, 72, 74, 75).
- **Agreement.** On 42 of the 54 the worst 95th percentile of the point
  differences is at most 1 % of full scale, and on 43 the worst mean
  difference is. Analog circuits without diodes agree to 0.000 % (02, 03,
  05, 18, 29); with diodes and LEDs the PWL fit shows, as G13a.4 measured:
  01 0.27 %, 06 0.36 %, 19 1.6 %, the blinking LEDs of 07, 10 and 45 about
  1.1 % in the mean.
- **What the larger numbers are**, examined one by one:
  - 68 (STM32F407, a 20 kHz complementary PWM with dead time): both
    engines are deterministic (two runs each, identical). The outputs read
    59.6 % and 8.1 % on ngspice, 68.8 % and 29.2 % on the event engine,
    which add up to 98 %, the 2 % dead time. The RC behind PA8 agrees within
    0.15 %. The difference is in the recorded waveform: with exact edges,
    ngspice records one point at each edge and the next point up to 15 µs
    later, so an edge is drawn and measured as a ramp across that gap; the
    event engine records both sides of each edge at its instant. The same
    effect, smaller, gives 13's 25.53 % against 25.00 % and the large 95th
    percentiles of the fast PWMs (14, 16, 52, 56, 59). The circuit's
    solution agrees; ngspice's drawing of fast edges does not.
  - 44 talks to the computer's serial port: its runs depend on the
    computer, not only on the engine.
  - 25, 26, 69: a mean difference of a few % on a line that is almost always
    at one level (a serial or select line), or a frequency read on a burst
    (26: 22 %).
  - 24 (RTC and watchdog): 2.4 % in the mean, steady.
- **Speed** (indicative, a RelWithDebInfo build): the 54 took 29.6 s of wall
  time on ngspice and 17.5 s on the event engine for 54 s of simulated time
  in all (startup included). One example was slower on the event engine:
  28 (the HD44780 LCD through an I2C backpack), 1.31 s against 0.48 s.

### The open points, examined

- **28 is slower on the event engine** because of topologies. A temporary
  count of the engine's statistics over 1 s: 416 topologies built for a
  circuit of 137 unknowns (and 331 found again), against 6 for example 13
  (56 unknowns). The PCF8574's quasi-bidirectional pins and the I2C lines
  change between strong and weak drive, so their conductance changes, and
  every combination is a new topology of the whole circuit. Most of the
  circuit is pins and their loads, joined only through the supply and
  ground. To study in phase 1, where tri-state and open-drain logic outputs
  do the same: split the circuit into the parts joined only through fixed
  nodes, each with its own topologies, so a pin's change rebuilds only its
  own part.
- **38 and 40 (I2C and 1-Wire lines)**: the same recording effect as 68. At
  a rising edge of 40's PB5, ngspice records 0.028 V at the edge and its next
  point 30 µs later at 3.287 V, so the scope and the duty see a 30 µs ramp;
  the event engine records 0.028 V and 3.3 V at the edge's instant.
- **25, 26, 69**: clock lines in short bursts, at rest at every one of the
  2000 points; the full scale then fell to its 1 mV floor and turned 0.1 mV
  into 13 %. The tool now takes the full scale from all the samples (their
  minimum and maximum), not only from the points. A frequency read on an
  irregular burst (26's LOAD) is not a meaningful comparison.
- **24**: the LED's current at 3.4 mA differs by 2.4 %, the PWL fit's error
  at that current (G13a.4 reports it per current range).
- **44** is marked "skip" in `tools/compare_engines.json`: it depends on the
  computer's serial port.

### Second report on the 75 examples

The same run with the full scale taken from all the samples and 44 skipped
([evidence](evidence/E-14-compare-75b.json),
[table](evidence/E-14-compare-75b.md)):

- **53 examples ran on the event engine, 21 fell back** (the same list), 44
  skipped.
- **Agreement.** On 42 of the 53 the worst 95th percentile is at most 1 %
  of full scale, on 46 the worst mean difference is, and on 41 both are.
  25, 26 and 69 now read 0.13 %, 0.00 % and 0.00 % at the 95th percentile
  (their means 0.04 %, 0.002 % and 0.03 %).
- **The rest, by cause.**
  - The PWL fit of diodes and LEDs (G13a.4): 19 1.6 %; the blinking LEDs
    of 07, 10 and 45 2.1 % at the 95th percentile, about 1.1 % in the
    mean; 24 2.4 %; 60 3.8 % and 1.1 %, an LED at 37 µA, in the range where
    E-13 measured the fit's largest relative error.
  - ngspice's drawing of fast exact edges: the 95th percentiles of the
    PWMs 13, 14, 16, 52 and 68 (36 % to 85 %, points that fall inside an
    edge on ngspice), 68's duty (21 points) and 40's 1-Wire line (1.05 % in
    the mean, 2.1 points of duty).
  - 26's frequency of LOAD (22 %), read on an irregular burst.
- **Speed** (indicative, RelWithDebInfo): 27.2 s on ngspice and 15.7 s on
  the event engine for the 53; 28 still the one slower on events (1.31 s
  against 0.49 s).

No difference left in the report is the event engine solving a circuit
differently from ngspice beyond the PWL fit E-13 measured; phase 1 starts
from this baseline.

### Inventory: the 21 fallback examples by phase

From the E-13 inventory's blocking elements (evidence
`E-13-inventory.json`) and the netlists the session builds:

| Example | What blocks it | Phase |
|---|---|---|
| 17, 72 | gate expressions: products of input sigmoids | 1 |
| 21, 23, 32 | counter, decoder and ROM states (latch products) | 1 |
| 34 | the 555: comparators, latch and discharge | 1 |
| 37 | 74HC14 and CD4017 output stages (state × voltage) | 1 |
| 75 | `tanh` of inputs in the RAM 16x4's logic | 1 |
| 31 | `floor` of an unknown (the ADC and DAC codes) | 1 (exact: a staircase) |
| 04, 74 | bipolar transistors | 2 |
| 35 | a vendor subcircuit of bipolar transistors | 2 |
| 63 | a bipolar transistor; `pwl` of an unknown (the cell's voltage curve) | 2 (the `pwl` is exact) |
| 43 | gated outputs of the inductive sensors (1); the relay's current-controlled switches and a MOSFET (2) | 1 + 2 |
| 42 | a MOSFET (2); the buzzer's `abs(ddt(...))` (3) | 2 + 3 |
| 62 | a MOSFET (2); the solar cell's `exp` and products (3) | 2 + 3 |
| 22 | the TL431: `max(...)·tanh(...)` of one node | 3 (a function of one unknown) |
| 36 | the Hall switch: state × `tanh` of its output | 1 + 3 |
| 41 | gated outputs of the ULN2003 and L298 (1); the stepper's torque, currents × `cos`/`sin` of the angle (3) | 1 + 3 |
| 64, 65 | the BLDC and PMSM motors: back-EMF and torque, products and `sin` of the angle | 3 |

Scope refinements this brings (the criteria do not change):

- Many "products" are **digital gating**: a state that is 0 or 1, set by
  input thresholds, times an analog conduction (the ULN2003's and the
  L298's outputs, the inductive and Hall sensors' switches). With the state
  a discrete event, the output is a switch; phase 1 takes them with the
  logic.
- `floor` and `pwl` of one unknown are piecewise linear already: a
  staircase with events at its steps, and segments with events at their
  breakpoints. They are exact, not approximations, and join phase 1.
- The relay's current-controlled switches (W) are events on a branch
  current, as S is on a voltage; they join phase 2 with the transistors.
- Expected coverage: 54 of 75 now; 63 after phase 1 (17, 21, 23, 31, 32,
  34, 37, 72, 75); 68 after phase 2 (04, 35, 43, 63, 74); the other seven
  (22, 36, 41, 42, 62, 64, 65) depend on phase 3.

### The logic event model's form

The digital devices (the 74HC595, the memories, the sensors' chips) already
run on both engines through the session: their outputs are the pin-driver
sources the event engine supports, and their input pins are watches of the
event engine like the boards' Schmitt inputs (SN-205, SN-224; exact
crossings, E-13 G13b.3). But they run inside a board's runner
(`m.options.devices` in `simulation_session.cpp`): a circuit of logic chips
without a board has no runner. Recommended for phase 1: the logic parts
become event elements of the session in the devices' pattern, with a runner
of their own when no board is present, their inputs as watches, and an
optional event model in the part's library file; the SPICE models stay for
ngspice.

### Phase 1's design, from what phase 0 found

- **Chips without a board already have a runner.** Since SN-212, the chips
  on no board pin run as groups of their own with an idle core that keeps
  their time (`chips_only` in `simulation_session.cpp`), and their input
  pins are watches of the event engine (SN-205, SN-224). The logic parts
  join that path as device kinds (`src/devices/`), with no new runner.
- **One part, two netlists.** A logic part keeps its SPICE model for ngspice
  and gains an event model in its library file: the device kind, the
  threshold, the output resistance and the propagation delay, and the
  pin-driver lines the event engine supports. The session builds the event
  model's netlist only when the event engine is asked for; if the circuit
  then still has an element the engine cannot run, it builds the SPICE
  models' netlist for ngspice, as a fallback does today.
- **The 555's thresholds** (one and two thirds of its supply) are watches
  against a fraction of the supply's voltage, which is affine in the
  unknowns, so their crossings are exact like the boards' Schmitt inputs.
- **References.** The gate tests compute their ngspice references
  themselves, with the ngspice SimNodus ships (as `analog-ngspice` does in
  E-13), so a reference cannot drift from the models it checks; the numbers
  each test measures are recorded here.

## Phase 1 (SN-321)

### What runs as events

39 library parts have an event model (`events` in their file,
[COMPONENT_LIBRARY.md](../architecture/COMPONENT_LIBRARY.md#event-models)):
the six gates, the 74HC00, 02, 04, 08, 14, 32, 74, 86, 138, 157 and 245, the
latches, flip-flops, counters and the shift register, the 4511, 7447 and
hex decoders, the 555, the 4-, 8-, 10- and 12-bit A/D and D/A converters and
the digital output. Their logic runs in C++ (`src/devices/logic.cpp`) as
synchronous elements of the session's event loop. In an interactive run on
the event engine, the session builds the event models' lines when the whole
circuit then compiles for the engine and has no block; otherwise the SPICE
models run on ngspice, as before.

- **Inputs** are watches of the engine: at a fraction of the supply (or of
  another pin, the 555's CTRL), at a Schmitt pair, at fixed volts, at an
  A/D converter's codes, or at a fraction of the supply plus volts (the
  74HC14). A watch fires 1 nV past its threshold. Inputs that cross at the
  same instant reach their part together (an SR latch whose S and R are
  released by one edge).
- **Outputs** step after the SPICE model's delay (about 7 ns; 3 ns for the
  555), as an inertial delay, through the same output resistance; a pulse
  shorter than the delay does not pass. They start low and take their first
  values one delay later, as the SPICE models do from UIC.

### Gate G14a

Tests in `tests/unit/logic_events_tests.cpp` compute their references with
the ngspice SimNodus ships; `tools/compare_engines.py` runs the examples.

| ID | Measured | Met |
|---|---|---|
| G14a.1 | Every one of the 39 parts compared with its SPICE model on ngspice, at the middle of each input combination or clock window: 0 different levels (gates over 11, 10, 01, 00 with three loads; storage over 16-31 clock windows; the 74HC74, 138, 157 and 245; the decoders; the 555; the converters inside, below and above their range and on code boundaries; the digital output; a CD4017 on the chips-only runner). A library test fails when a part gains an event model that no test compares | yes |
| G14a.2 | Gate outputs with 10 kΩ or no load: 1.8 × 10⁻¹² mV; chips and decoders within 5.2 × 10⁻⁵ mV (the 4511's segments). With 330 Ω and an LED: 1.8 mV, all of it the LED's PWL fit (E-13 G13a.4: its current differs, and so the drop across the output's 50 Ω); once that current difference is accounted for, the outputs' own law agrees to 1.8 × 10⁻⁹ µV | yes, by the owner's reading (below) |
| G14a.3 | A gate's 50 % crossing 7.50 ns after its input's, ngspice 6.87-6.90 ns; four in a chain 28.50 ns, ngspice 28.34-29.47 ns. Clock to output 8.5 ns, ngspice 7.75 ns. 555 astable: period 147.16 µs against 147.03 µs (0.09 %), duty 51.82 % against 51.81 %; monostable 109.77 µs against 109.69 µs (0.07 %). A 74HC14 RC oscillator: 869.35 µs against 868.81 µs (0.06 %) at 5 V, 846.85 µs against 845.49 µs (0.16 %) at 3.3 V | yes |
| G14a.4 | Examples 17, 21, 23, 31, 32, 34, 37, 72, 75 and the new 76-79 run on the engine with the same LED states, digits and counts as on ngspice over their scripts (table below); `tools/examples_pass.py` with the option on: no new failure on either engine against phase 0's runs (every example opens, checks and runs 3 s; the only messages are those phase 0's runs had and the engine's own note), and 76-79 pass clean on both; 67 run on the event engine | yes |
| G14a.5 | Speed 0, 2 s, median of 3 (table below): the event engine runs 5.8 (75) to 88 (76) times as fast as the faster ngspice configuration | yes |

**G14a.2 with the LED, the owner's reading.** Read literally, the criterion
compares the output's voltage with an LED as its load, and that differs by
1.8 mV. The difference is not the logic model's: the LED's PWL fit
(E-13) draws a slightly different current, and the output's 50 Ω turns it
into that voltage; the same output with the same current agrees to
1.8 × 10⁻⁹ µV. The tests check the outputs' own law within 1 mV and report the
raw difference. The owner accepted this reading on 2026-12-03: with an LED
load, G14a.2 checks the output's own law within 1 mV, and the LED's share is
the PWL fit E-13 measured (G13a.4). The criterion's text is unchanged.

### The phase's examples on both engines

`python tools/compare_engines.py --build-dir build/release` on all 79
examples with the scripts of `tools/compare_engines.json`
([evidence](evidence/E-14-compare-phase1.json),
[table](evidence/E-14-compare-phase1.md)): 66 ran on the event engine (53
before the phase), 12 fell back, the list left for phases 2 and 3 (04, 22,
35, 36, 41, 42, 43, 62, 63, 64, 65, 74), and 44 was skipped; it runs on the
engine too, so 67 of the 79 do, 63 of the first 75 as phase 0 expected. The
others did not change beyond run-to-run variation (38's SDA frequency reads
0.30 %, 0.68 % and 0.44 % in three runs: its data changes).

| Example | P95 | Mean | Duty (points) | Frequency |
|---|---|---|---|---|
| 17 Half adder (switch script) | 0.048 % | 0.010 % | 0.01 | 0.021 % |
| 21 Counter with a push button | 0.000 % | 0.000 % | 0.00 | 0.000 % |
| 23 Seven-segment counter | 0.000 % | 0.006 % | 0.02 | 0.000 % |
| 31 A/D and D/A converters | 0.001 % | 0.003 % | 0.08 | 0.000 % |
| 32 ROM lookup | 0.000 % | 0.006 % | 0.02 | 0.000 % |
| 34 555 astable and monostable | 0.006 % | 0.001 % | 0.00 | 0.000 % |
| 37 74HC14 and CD4017 (3 s, one segment) | 0.264 % | 0.081 % | 0.01 | 0.018 % |
| 72 Digital inputs (key script) | 0.048 % | 0.010 % | 0.01 | 0.021 % |
| 75 RAM 16x4 | 0.000 % | 0.000 % | 0.00 | 0.000 % |
| 76 Gate chain, 1 ns edge | 0.000 % | 0.001 % | 0.00 | 0.000 % |
| 77 Flip-flop and counter, four presses | 0.048 % | 0.026 % | 0.01 | 0.008 % |
| 78 555 with CTRL, one-shot | 1.244 % | 0.061 % | 0.05 | 0.090 % |
| 79 74HC245, DIR and OEN script | 0.000 % | 0.016 % | 0.02 | 0.007 % |

37's 95th percentile is its LEDs' PWL fit. 78's is the capacitor's phase:
ngspice's 100 µs step makes each period about 0.05 % shorter (161.64 ms
against 161.73 ms at CTRL = 3.6 V, 132.59 ms against 132.63 ms at 3 V; a
10 µs step gives 161.68 ms; the event engine's crossings are exact), and
after ten periods the ramps are 0.9 ms apart.

### Speed (G14a.5)

`tests/experiments/analog-engine/baseline.py --build-dir build/release`, a
Release build, speed 0, 2 s, median of 3, real-time ratio, the faster of
the averaged and exact edge configurations on each engine
([ngspice](evidence/E-14-speed-phase1-ngspice.json),
[events](evidence/E-14-speed-phase1-events.json)):

| Example | ngspice, averaged | ngspice, exact | Event engine, slower configuration | Factor |
|---|---|---|---|---|
| 17 | 7.04x | 7.04x | 106.06x | 15.1 |
| 21 | 3.94x | 3.93x | 80.87x | 20.5 |
| 23 | 1.02x | 1.02x | 39.13x | 38.3 |
| 31 | 2.27x | 2.28x | 31.13x | 13.6 |
| 32 | 2.86x | 2.88x | 19.96x | 6.9 |
| 34 | 1.27x | 1.28x | 44.74x | 35.0 |
| 37 | 2.26x | 2.23x | 19.65x | 8.7 |
| 72 | 7.08x | 7.07x | 117.83x | 16.6 |
| 75 | 5.51x | 5.73x | 33.31x | 5.8 |
| 76 | 0.02x | 0.02x | 2.07x | 87.8 |
| 77 | 3.30x | 3.26x | 74.51x | 22.6 |
| 78 | 1.21x | 1.23x | 46.32x | 37.7 |
| 79 | 1.15x | 1.15x | 32.11x | 27.8 |

The factor divides the event engine's slower configuration by ngspice's
faster one. 76 is the extreme: ngspice takes about 2 × 10⁶ steps of at most
1 µs across 40 000 edges of 1 ns, the event engine one event per crossing.

### Found and fixed on the way

- **The 4511's latch leaked** in its SPICE model: 2 × 10⁻⁹ of the input
  per nanosecond while LE was high, so a held code followed the inputs
  within a second on ngspice. It now leaks about 4 × 10⁻¹⁸.
- **The 74HC14's switch points** are not its comparator's: the output's
  feedback in its SPICE model pulls them 0.03-0.05 V towards each other,
  more at a lower supply (example 37's clock ran 4 % fast with the
  comparator's). The event model takes, for each, a fraction of the supply
  plus volts, fitted to the SPICE model from 2 to 6 V
  (`tools/generate_logic_chip_parts.py`).
- **A CD4017 on no board pin never counted** on the event engine: the
  chips-only runner answers at the end of the window it was given, and the
  session read its changes after that instant. It now reads from the
  window's last nanosecond.
- **An input exactly on an A/D converter's code boundary hung the engine**
  (example 31 at rest, 2.5 V into an 8-bit converter): the watch fired at
  the threshold, the code read the step below it and the watch was set
  again at the same voltage. Watches fire 1 nV past their thresholds, a
  voltage within rounding of a boundary reads the code above it, and a run
  whose logic inputs cross more than 100 000 times without time passing
  stops with a message.
- **SN-325, an ngspice bug in interactive runs**: a segment restart pulls a
  74HC14 output that is high to low for a moment, although the carried
  `.ic` values are right, so example 37's CD4017 takes an extra step at
  each 1 s segment boundary while 1Y is high. The comparison of 37 runs one
  10 s segment on both engines; the bug is in the backlog.

### Approximations and what phase 1 leaves

- Outputs step after the delay instead of following the SPICE model's RC
  ramp: the 50 % crossing is where ngspice's is (G14a.3), the shape of the
  edge is not.
- Start-up: outputs start low on both engines; the event engine records
  its first values at t = 0, ngspice from its first step (about 1 µs), so a
  glitch at the start (example 76's chain, 78's OUT) is drawn only on the
  event engine. The comparison scripts of 76 and 78 start after it.
- Not covered: the digital gating of the sensors, the ULN2003 and the L298
  (examples 36, 41, 43), which wait for their other blockers in phases 2
  and 3; the 74HC245's enable takes effect after the delay, not at once; the
  74HC74 with PRE and CLR released together from both low (undefined in its
  SPICE model too); transient runs keep the SPICE models.
- Example 28's topologies (a whole-circuit topology per change of a pin's
  drive) are unchanged: 1.31 s against 0.48 s on ngspice. Splitting the
  circuit at fixed nodes is left for phase 2, where transistors add regions.

## Phase 2 (SN-322)

### What runs as events

- **Bipolar transistors (Q).** ngspice's DC model (Gummel-Poon, IS, BF,
  NF, VAF, IKF, ISE, NE, BR, NR, VAR, IKR, ISC, NC, NKF) is tabulated,
  exactly as ngspice computes it, at the knots of a grid of vbe and vbc,
  and interpolated over the grid's triangles (`src/analog/transistor.cpp`;
  the Generic NPN: 2160 triangles). In a triangle the collector, base and
  emitter currents are affine in the two voltages: one mode of the engine,
  whose edges are its guards. The knots follow the junctions' exponentials
  at constant current ratios and are sparse where the currents are nearly
  linear. RB, RE and RC are resistors to internal nodes; CJE, CJC and CJS
  are capacitors at their zero-bias values between the external terminals;
  TF and TR (the transit times) are left out. This replaces the plan's
  region model (a PWL base-emitter diode, β·Ib and a saturation segment):
  the table follows ngspice's equations in every region, the fall of β at
  high current and the Early effect included, and the MOSFET uses the same
  mechanism.
- **MOSFETs (M), LEVEL 1.** Id(vgs, vds) of ngspice's LEVEL 1 tabulated the
  same way (the IRLZ44N: 68 × 59 knots, 7772 triangles): geometric knots
  from 20 mV above VTO (each step under 2 % of the square law), every
  0.25 V up to 3 V of overdrive and every 0.5 V to 20 V; on the drain 10 mV
  to 100 V, both signs; the usual gate drives (1.8, 2.5, 3.3, 5, 10, 12 and
  15 V) are knots, so an on-resistance at those drives is the model's. The
  overlap capacitances (CGSO, CGDO, CGBO) are constant, so exact; the bulk
  junctions are PWL diodes (E-13's fit) with their capacitances at zero
  bias. The body effect is modeled with the bulk on the source (the
  library's parts); other levels and a threshold from NSUB fall back to
  ngspice with the reason.
- **Vendor subcircuits (X)** are flattened when every element inside is
  supported, with their nodes and elements named per instance as ngspice
  names them (`x1.x2.node`), local models and nested definitions, and the
  references of behavioral expressions renamed: example 35's DARLINGTON4
  runs on the engine.
- **Current-controlled switches (W)**, the relays' contacts, which phase
  0's inventory moved into this phase: as the voltage-controlled switch S,
  with IT and IH on the current through the controlling source, so a
  contact changes at the exact crossing of its coil's current (a unit test:
  closed at 7.000000000 ms and open at 17.000000000 ms on a ramp, as
  computed). Example 43 still falls back for its sensors' gated outputs
  (`tanh`, products), which wait for phase 3.
- Messages lists each table once: *Q_Q1: bipolar model bm_npn_generic as a
  piecewise-linear table (2160 triangles, exact at the grid points),
  capacitances at zero bias, at the terminals, left out: TF TR*.

### Gate G14b

Tests `tests/unit/transistor_events_tests.cpp` (G14b.1 and G14b.2) compute
their references with the ngspice SimNodus ships, from the library's own
models (`basic_models.lib`); `tools/compare_engines.py` runs the examples
(G14b.3 and G14b.4); the soak is in `tests/unit/session_events_tests.cpp`.

| ID | Measured | Met |
|---|---|---|
| G14b.1 | Generic NPN, 2N2222A, 2N3904, BC547B and their PNPs (Generic PNP, 2N2907A, 2N3906, BC557B), against ngspice with the same model: cutoff (the base at 0 and 0.3 V through 10 kΩ, Vce 1, 5 and 10 V) at most 79 nA (the Generic PNP, IS = 650 fA; the others below 2.5 nA); saturation at a forced β of 10 (1 mA, 10 mA and IKF/4): Vce within 5.5 mV; active region (Ib in steps of 2 from 10 nA, Ic from 10 µA to IKF/4, Vce 1, 2, 5 and 10 V, 39 to 56 points per part): Ic within 1.73 % | yes |
| G14b.2 | Generic NMOS, 2N7000, BS170, IRF540N, IRLZ44N, Generic PMOS, BS250, IRF9540N: Id within 1.90 % of each curve's full scale (Vgs from VTO to 10 V in 0.25 V steps, on the knots and between them, Vds 0 to 12 V in 0.5 V steps; 725 to 875 points per part); RDS(on) at 3.3, 5 and 10 V where the channel is linear at the part's load: within 0.7 % (BS250 at 3.3 V: 61.01 Ω against 60.59 Ω; the others within 0.2 %) | yes |
| G14b.3 | Example 04 (SW1 on and off twice), 74 (IN1 and ten periods of the 200 Hz pulse) and the new 80 (an IRLZ44N switching 0.5 A at 1 kHz): LED and load currents within 0.22 % of ngspice's at both levels (04's LED 0.22 %, 74's 0.14 %, 80's load 0.0001 %), their switching instants within 0.46, 0.66 and 0.63 output steps | yes |
| G14b.4 | Example 81, a BC547B common-emitter stage (50 mV, 1 kHz): gain −9.585 against ngspice's −9.517 (0.72 %); distortion 0.04 % against 0.08 % (reported) | yes |
| G14b.5 | Ten minutes of example 74 at speed 1, its 200 Hz pulse running and IN1 toggled every 30 s: no chattering diagnostic, real time kept (0.998x to 1.001x per minute), resident memory within +0.00 to +0.13 MB of the first minute's 23.9 MB. Speed (table below): 04 at 3.7, 74 at 2.1 and 80 at 1.03 times the faster ngspice configuration | yes (80 by 3 %) |

**G14b.3, what the columns of 04 show.** The comparison also lists 04's
base voltage: 7.2 % at the 95th percentile and its 50 % crossing 1.61 steps
(161 µs) apart. With SW1 open the base floats, held only by the junctions'
capacitances and leakage, and decays over milliseconds: at zero bias on the
engine, voltage-dependent on ngspice. That decay is not a switching instant
of the load; the LED current, which the criterion names, switches within
0.46 steps.

### The examples on both engines

`python tools/compare_engines.py --build-dir build/release` on all 81
examples ([evidence](evidence/E-14-compare-phase2.json),
[table](evidence/E-14-compare-phase2.md)): 71 ran on the event engine (66
after phase 1: 04, 35 and 74 joined, with the new 80 and 81), 9 fell back
(22, 36, 41, 42, 43, 62, 63, 64, 65) and 44 was skipped; it runs on the
engine too, so 72 of the 81 do. 58 of the 71 are within 1 % at the 95th
percentile and 63 in the mean; the rest are the causes phase 0 found (the
diodes' PWL fit: 07, 10, 19, 24, 45, 60; ngspice drawing a fast exact
edge as a ramp: 13, 14, 16, 40, 52, 68; 78's capacitor phase) and 04's
floating base. The others did not change beyond run-to-run variation. The
switching instants and levels are measured on the examples whose script
marks them `switching` (04, 74, 80): on a program's serial line or a
signal that is not two-level they would not mean anything.

Expected after phase 2 by phase 0's inventory: 68 of the first 75; 66 run
(04, 35 and 74 joined; 43 and 63 did not). 43 waits for its sensors' gated
outputs (`tanh` and products: phase 3) besides its relay, which now runs;
63 for the LM317's `tanh` (phase 3) and the cell's `pwl` of an unknown,
which phase 0 counted as exact for phase 1 and is not built yet.

### Speed (G14b.5)

`tests/experiments/analog-engine/baseline.py --build-dir build/release`, a
Release build, speed 0, 2 s, median of 3, real-time ratio, the averaged and
exact edge configurations on each engine
([ngspice](evidence/E-14-speed-phase2-ngspice.json),
[events](evidence/E-14-speed-phase2-events.json)):

| Example | ngspice, averaged | ngspice, exact | Event engine, slower configuration | Factor |
|---|---|---|---|---|
| 04 | 21.98x | 22.38x | 83.46x | 3.7 |
| 74 | 2.07x | 1.99x | 4.28x | 2.1 |
| 80 | 2.20x | 2.22x | 2.29x | 1.03 |
| 81 | 4.68x | 4.68x | 3.64x | 0.78 |

The factor divides the event engine's slower configuration by ngspice's
faster one. The gate names 04, 74 and the switch (80): met, 80 by 3 %.
Five more runs of 80 on each engine gave the same order (2.30x and 2.31x
against 2.22x and 2.20x). 80 is close because each of its 4000 gate edges
in 2 s crosses about a hundred triangles of the IRLZ44N's table while its
gate charges through 100 Ω, an event each, where ngspice takes a few
steps per edge. 81, outside the gate, is slower than ngspice: its sine
input moves the transistor across the table's triangles all the time, and
with a sine source the search keeps to the output step (its longer reach
needs a mode without sines).

### Found and fixed on the way

- **Chattering at a capacitance behind a series resistance.** With a
  junction capacitance on the internal node behind RB or RC, a picosecond
  mode's rate crossed the engine's fast-mode threshold from one triangle to
  the next: quasi-static on one side, dynamic on the other, and the engine
  stopped with its Zeno diagnostic at an NPN's turn-off. The capacitances
  sit at the external terminals (a difference of a picosecond time
  constant), and a test steps a supply on a cut-off NPN and PNP.
- **Slivers beyond the grid.** Each knot's own extrapolation slope on the
  outer cells left thin triangles whose guards were a few microvolts apart
  (a 2N3906 chattered). The far knots now take one slope per current and
  side, the mean of the outer segments.
- **Speed of the root search.** Example 80 ran at 0.68 times real time
  at first (ngspice about 2.2): about 100 mesh events per edge, each searching every guard
  with a second evaluation per bound. Five changes, none to a result: the
  longest step a bound allows instead of halving towards it; the
  exponentials of a real eigenvalue in real arithmetic; the
  second-derivative bound from the evaluation the search makes anyway
  (without sines, a mode's second derivative is its value at the start of
  the step times e^{λτ}); Newton aimed at the middle of the guard's
  tolerance band (two or three evaluations instead of seven); and a search
  that reaches past the output samples to the next breakpoint, kept until
  something changes. All the unit tests and the engine tests pass
  unchanged.
- **Memory held by remembered trials.** A trial remembers its topology, so
  topologies the cache had evicted stayed in memory as long as their
  trials did (up to 4096): example 74's two optocouplers switch
  independently, every combination of their triangles is a topology of the
  whole circuit, and the soak grew 40 MB in three minutes. A topology's
  trials now leave with it, so memory is bounded by the cache (256
  topologies); 74's working set fits, so the speed did not change (240 s
  of 74 in 21.2 s with the fix, 20.7 s without).

### Approximations and what phase 2 leaves

- Capacitances at their zero-bias values, at the external terminals, and
  no transit times: switching that depends on stored charge (a saturated
  bipolar's storage time) is faster than on ngspice; the base of a floating
  transistor decays differently (04).
- Start-up: both engines start from zero (UIC), but the event engine's
  t = 0 has the junction capacitances uncharged where ngspice computes its
  first point; the scripts of 04, 80 and 81 compare after the start-up.
- An amplifier is a teaching approximation: the gain agrees within 1 %;
  the distortion of a PWL table at a small signal is not ngspice's (0.04 %
  against 0.08 %).
- Splitting a circuit at its fixed nodes, left by phase 1 for this phase,
  is not built: a topology is still the whole circuit's, so two transistors
  that switch independently multiply their topologies (74: about 3100 in
  four minutes). The cache bounds the memory; example 28 is unchanged
  (1.70 s against 0.50 s in this report). It moves to phase 3's list.
- `pwl` of an unknown (63's cell) is not built.
