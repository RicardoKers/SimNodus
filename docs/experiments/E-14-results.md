# E-14: the event engine beyond piecewise-linear parts — results

Plan and gates: [E-14-plan.md](E-14-plan.md). This report grows with the
work; a gate is marked met only with its numbers here.

## Status

Updated 2026-12-06. Branch `experiment/e14-sn326` (phases 0 to 4 are in
`main`: pull requests #356 to #361).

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
- Done: phase 2 (SN-322), bipolar transistors and LEVEL 1 MOSFETs as
  tables of ngspice's own currents, flattened vendor subcircuits and
  current-controlled switches, with the comparison examples 80 and 81;
  72 of the 81 examples run on the event engine. Gate G14b:
  met, the speed on example 80 by 3 %. Found and fixed: memory held by
  remembered trials, the root search's speed.
- Done: phase 3 (SN-323, research), the plan's way 1 as sampled sources
  (the motors' back-EMF, torque, load and Hall sensors held as straight
  lines between exact evaluations at every event and at least every 20 µs)
  and nodes the inputs alone decide solved exactly; examples 41, 64 and 65
  run on the event engine, 74 of the 81. Gate G14c: G14c.1 met against
  ngspice converged (the speed within 0.55 %, the phase currents within
  0.63 %); G14c.2 met on 41 (3.3x), a tie on 64 (median 1.01) and not met
  on 65 (0.83); G14c.3 not reached. Found and fixed: switching instants
  inside a step drawn as ramps in the history, the topology build's
  speed (example 28 now faster than ngspice). Way 2 (PWL of the
  functions) not built: 22, 36, 42, 43, 62 and 63 stay on ngspice. In
  `main` since 2026-12-06 (pull request #360), 65's speed accepted by the
  owner.
- Built: phase 4 (SN-324), the [conclusions](#phase-4-sn-324-conclusions):
  the gates, 75 of the 81 examples on the event engine, 57 of the 74
  compared within 1 % at every point and the rest by named cause; speed
  on all 75 a median of 3.0 times the faster ngspice configuration (five
  below 1: 68, 44, 65, 38 and 64, where ngspice's averaged edges pay) and
  faster than ngspice with exact edges on all 75; the proposal for DE14
  with [ADR 0112](../decisions/0112-event-engine-coverage-after-e14.md).
- **DE14 decided** by the owner on 2026-12-06: (A), (B) and (C) as
  proposed, with (C1); ADR 0112 accepted. SN-326 (way 2 in one dimension
  for 22, 36 and 63, and 43 at the owner's word) under G14c, checkpoint
  2027-01-15.
- Done: [SN-326](#sn-326-de14-c1-way-2-in-one-dimension), `tanh` of an
  unknown as 40 segments within 0.001, `pwl` of an unknown exactly, tables
  of one voltage (the TL431) and settled latch nodes (the Hall and
  inductive sensors); 79 of the 81 examples on the event engine. Gate
  G14c: G14c.1 met on 22, 43 and 63 (within 0.09 % of ngspice converged)
  and on 36 except its LED's cathode at rest (33 %, the LEDs' fit at
  nanoamperes, DE14 (B)(6)), which the owner accepted on 2026-12-06;
  G14c.2 met, 3.2 to 13.5 times the faster ngspice configuration. In
  `main` since 2026-12-06 (pull request #362). E-14 is complete.
- Findings for the owner: ngspice draws and measures a fast exact edge as a
  ramp up to its next time point (example 68, a 20 kHz PWM: 59.6 % against
  the firmware's 68.8 %; examples 38 and 40, a 30 µs ramp on a 1-Wire
  line); example 28 is slower on the event engine because every change of
  a pin's drive builds a topology of the whole circuit (phase 3's faster
  topology build fixed it without splitting the circuit); a small-signal
  amplifier (81) runs slower than on ngspice at rest (2.5 times faster on
  its scripted run, phase 4).
- The owner's reading of 2026-12-06: 65 below ngspice's speed does not
  hold phase 3 back. G14c.1 is read on the quantities it names, not on
  the points of a motor's waveforms, which drift apart on both engines
  after a load step.
- The owner's reading of 2026-12-06: 36's LED at rest, off by the LEDs'
  fit, does not hold SN-326 back; the fit is DE14 (B)(6)'s question.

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

## Phase 3 (SN-323)

### What runs as events

- **Sampled sources.** A behavioral source that a part's file lists as
  `sampled` (its products and smooth functions of slow mechanical states)
  is evaluated exactly, with its time derivative (dual numbers along the
  state's derivative), at every mode event, every input change and at
  least every 20 µs, and held in between as a straight line: a time source
  of the engine, so the circuit stays piecewise linear and its flow exact
  between those instants. The error is of second order in the interval (a
  unit test: a `tanh` discharge 63 µV off at 20 µs, 4.0 µV at 5 µs). A
  source that steps (a comparison, `floor`) is held flat and sampled again
  where the straight lines of what it reads predict the step. Sampled
  voltage sources come before the sources that read their nodes, which see
  their value and slope. The parts: the DC motor's load (`tanh` of the
  speed), the steppers' angle, and the BLDC and PMSM motors' back-EMF
  shapes, back-EMF, torque, load and Hall sensors. Messages: *B_M1_fu,
  B_M1_fv, ...: sampled at every event and at least every 20 µs, a
  straight line (value and slope) in between*.
- **Solved nodes.** A node whose current paths are only resistors, DC
  current sources and behavioral current sources of its own voltage and
  the inputs is decided by the inputs alone: its voltage becomes a
  parameter, found by Newton on its current balance whenever an input
  changes, whatever function of it its loads are. This is what the L298's
  and the bridge's logic inputs need (`tanh` of a pin's voltage).
- This is the plan's way 1 in another form: the plan held the speed and
  angle as piecewise-constant inputs at every output step (an error of the
  order of the step); holding the sources that read them as straight lines,
  sampled at events too, makes the error of second order and keeps the
  instants of the firmware's edges. Way 2 (PWL of the functions) is not
  built: the remaining fallbacks need it (below).
- Examples 41, 64 and 65 now run on the engine: 74 of the 81, 44 skipped
  (its serial port), and 22, 36, 42, 43, 62 and 63 on ngspice.

### The hold interval

An adaptive interval (the next one from the difference between the exact
value at a sample and the straight line's prediction) was tried first. It
was slower and no more accurate: the interval collapsed to 4-8 µs, set by
the torque source and by the start, where the values' scale is near zero.
Against ngspice at 2 µs on 64 (points, 95th percentile): fixed 20 µs
1.21 %, fixed 5 µs 0.32 %, adaptive at a tolerance of 1e-4 1.75 % and of
3e-5 0.71 %. It was replaced by a fixed interval. On 64's scripted run
against ngspice at 1 µs, 20 µs and 10 µs give the speed within 0, 0 and
+0.55 % and within 0, −0.009 and +0.058 % in the three windows; the
default stays 20 µs, for the speed, and `SIMNODUS_EVENTS_HOLD_STEP` sets
another for measurements.

### Gate G14c

`tools/compare_engines.json` scripts the three examples: 41 turns the
encoder to detent 15 at 0.1 s (the DC motor forward at 50 %, the stepper
and the servo moving) and loads the DC motor at 50 % and 100 % (0.8 and
1.4 s); 64 raises the duty from 20 % to 50 % (0.6 s) and loads the motor
at 30 % (1.3 s); 65 lowers the torque setpoint from 60 % to 30 % of 2 A
(0.5 s). The reference is ngspice converged: at a 1 µs step (41 and 64;
on 64, 2 µs agrees within 0.08 %) and 0.5 µs (65; 1 µs agrees within
0.2 %). Per
window, the differences are in percent of the reference's full scale.

| ID | Measured | Met |
|---|---|---|
| G14c.1 | **41** (windows 0.05-0.7, 0.7-1.4, 1.4-2.0 s): the DC motor's current, mean −0.01/−0.02/−0.02 %, RMS within 0.02 %; the stepper's coil currents, mean within 0.01 %, RMS 0.00 %; the ADC pin PA0 0.00 %. **64** (0.05-0.6, 0.6-1.3, 1.3-2.0 s): the speed (Hall frequency) 0.000/0.000/+0.552 %; the phase currents' mean within 0.21 % and RMS within 0.09 %. **65** (0.05-0.5, 0.5-1.0 s): the speed +0.262/+0.489 %; the phase currents' mean within 0.17 % and RMS within 0.63 %; the current-sense ADC pin PA6, mean −0.04/−0.03 % | yes |
| G14c.2 | Speed 0, 2 s, median of 3 per round, the event engine's slower configuration against ngspice's faster one (table below): 41 at 3.3 and 3.6 times; 64 at 0.94 to 1.06 times in five rounds alternated with ngspice's, median 1.01; 65 at 0.83 and 0.84 times | 41 yes; 64 a tie within the machine's noise; 65 no, accepted by the owner on 2026-12-06 |
| G14c.3 | 41 and 64 meet G14c.1 and G14c.2 with way 1 before the checkpoint | not reached |

For comparison, ngspice at its default step against the same references:
64's speed +0.146/+0.116/−0.456 %, 65's −1.690/+0.792 %. The event engine
is as close to the converged run as ngspice's default on 64, and closer on
65.

**What the points show.** The criterion names quantities, and the points
of a motor's waveforms are not one of them: after the load step at 1.3 s
the rotor's angle on two runs drifts apart by a fraction of a turn while
its speed agrees, so the points of the currents differ at the 95th
percentile by 32-36 % on the event engine and by 62-70 % on ngspice's own
default against its converged run (64's third window; 65's second window:
52-54 % and 63-65 %). Before the drift the points agree too: 64's
currents within 0.47 % in its first window (ngspice's default: 2.3 %).

**41's L298 outputs.** Their mean is within 0.72 % (first window), but in
the bridge's off state (enable low, both switches open) both outputs sit
0.23 V higher than on ngspice, while their difference, the motor's
back-EMF, agrees within 1 mV. The floating pair's common mode is set by
the µA leakage of the example's four flyback diodes, 0.25 V forward on
ngspice, which the diodes' straight segments approximate (E-13's fit). The
motor's current is not affected.

**The scripts.** 41's encoder is not turned back: the firmware polls it
every millisecond and its contacts close up to one output step apart on
the two engines, which can shift the stepper by two half steps. On 65 a
load step nearly stalls the motor, and there ngspice at 1 µs and at
0.5 µs already differ by 4 % in speed, so the script steps the setpoint.

### Speed (G14c.2)

`tests/experiments/analog-engine/baseline.py --build-dir build/release
--script`, a Release build, speed 0, 2 s of each example's scripted run
(`tools/compare_engines.json`), median of 3, real-time ratio, the averaged
and exact edge configurations on each engine
([ngspice](evidence/E-14-speed-phase3-ngspice.json),
[events](evidence/E-14-speed-phase3-events.json)). The laptop's runs vary
by about 5 %, so the two engines' runs alternated, one round of each at a
time: two rounds on the three examples, then three more on 64.

| Example | ngspice, averaged | ngspice, exact | Event engine, slower configuration | Factor per round |
|---|---|---|---|---|
| 41 | 0.485x, 0.496x | 0.374x | 1.609x, 1.765x | 3.32, 3.56 |
| 64 | 0.976x, 0.969x, 1.011x, 1.053x, 1.062x | 0.068x | 0.917x, 1.024x, 1.072x, 1.057x, 1.075x | 0.94, 1.06, 1.06, 1.00, 1.01 |
| 65 | 0.834x, 0.814x | 0.109x | 0.694x, 0.681x | 0.83, 0.84 |

The factor divides the event engine's slower configuration by ngspice's
averaged one in the same round; ngspice's exact configuration (one run
before the rounds) is far slower on the motors, whose bridges switch on
every PWM edge. 41 meets G14c.2. 64 is a tie: before the recording fix
below it ran at 1.155x against ngspice's 1.077x in runs that were not
alternated; the fix costs about 2.5 % of its run (49 ms per 2 simulated
seconds, measured with timers in the loop), and the rest of that margin
was the machine's noise. 65 does not meet it: per simulated second its
analog side computes for about 1.13 s and waits for the firmware about
0.28 s (below), against ngspice's 1.2 s in all.

### Found and fixed on the way

- **A switching instant inside a step was drawn as a ramp.** In the
  co-simulation loop the history had points on the output step and on both
  sides of each input change, not at the engine's own mode events. On 64 a
  floating phase (the bridge's output with its 10 MΩ and the winding's
  0.5 mH: a 50 ps mode) swings within picoseconds of a PWM edge until its
  low diode conducts, 67 ps later; the history drew a 20 µs ramp from
  +2.9 V to −0.6 V where ngspice shows a step, and the output's mean
  differed by −1.34/+0.27/−3.05 %. Both sides of every mode event now go
  to the history, and after an event or an input change a topology with
  exact modes faster than 1e8/s adds a sample where they have settled (ten
  time constants), computed on the same flow without cutting the interval
  (if a guard fires first, its own samples show the step). The mean is now
  +0.20/−0.06/+0.33 %; the currents did not change. Two unit tests: the
  settled sample's value (−3 + 6e^−10 V at 0.5 ns) and none when the diode
  turns within the step. It costs about 2.5 % of 64's run; on 41 and 65 a
  settle sample is rare (65: 5 of the first 20 000 events and
  input changes). The full comparison
  ([evidence](evidence/E-14-compare-phase3.json),
  [table](evidence/E-14-compare-phase3.md)) changed beyond run-to-run
  variation only on 64 (the worst mean from 2.05 % to 0.54 %), 80 (from
  0.033 % to 0.003 %) and 38, whose 95th percentile went from 0.001 % to
  1.19 % with its mean unchanged: about 5 % of its points fall on I2C
  traffic, which ngspice draws as ramps between its sparse points. (Phase
  4 found that 38's 95th percentile varies from run to run, 0.0002 % to
  0.31 % on the merged build: the 1.19 % was most likely such a run.)
- **Building a topology.** 65's circuit has 173 unknowns and 5 states; its
  regular block A22 is 168 × 168. Products with the structure's mostly unit
  columns now cost a few columns instead of n³; a clearly regular block is
  factored with partial pivoting (the full-pivoting rank decision stays for
  the others) and only the columns of the sources' vector that can be
  nonzero are solved (56 of 173 on 65). The partial pivoting first trusted
  its condition estimate, which passed an exactly singular block (the
  inductors in series and a cut-off transistor's supply step stopped with
  values that are not finite): it now also needs every pivot finite and
  nonzero. The session reads only the unknowns it records and watches.
  The last two changes leave 64 and 65 the same to the last bit.
- **Example 28** (phase 2's open point) runs in 0.253 s against ngspice's
  0.595 s (phase 2's report: 1.70 s against 0.50 s): faster than ngspice
  without splitting the circuit at its fixed nodes.

### Approximations and what phase 3 leaves

- The sampled sources: second order in the 20 µs interval; over seconds
  the rotor's angle drifts from ngspice's as ngspice's own runs do at two
  time-step settings.
- G14c.2 is not met on 65 (the owner's reading of 2026-12-06: it does not
  hold the phase back), and on 64 only as a tie.
- Way 2 is not built. The fallbacks need it: 62 (the panel's `exp`, products
  and a division), 22, 36 and 43 (`tanh` of an unknown in the regulators',
  sensors' and comparators' outputs; 43 also products), 63 (the LM317's
  `tanh` and the cell's `pwl` of an unknown) and 42 (a buzzer's `ddt`).
- The coupling with the firmware: the board's emulator runs whole 1 ms
  windows and publishes its time at each window's end, so the analog side
  waits up to a window each time (on 65 about 0.28 s per simulated second,
  over 1.13 s of its own work). ngspice's path shares it.

## Phase 4 (SN-324): conclusions

Measured on `main` at the merge of phase 3 (ee36af3), Release build, on the
owner's laptop (Environment above).

### The gates

| Phase | Gate | Result | In `main` |
|---|---|---|---|
| 0 (SN-320) | none (tools and inventory) | `sim.run` and `sim.start` choose the engine; `tools/compare_engines.py` and its reports; the 21 fallback examples assigned to phases | pull requests #356, #357 |
| 1 (SN-321) | G14a | **met** (G14a.2 with an LED load by the owner's reading of 2026-12-03): 39 parts with the same settled levels as their SPICE models in every case compared; a gate's 50 % crossing about 0.6 ns after ngspice's, four in a chain within ngspice's spread; the 555's period within 0.09 %; 5.8x to 88x the faster ngspice configuration | #358, 2026-12-03 |
| 2 (SN-322) | G14b | **met** (80's speed by 3 %): Ic within 1.73 %, Vce(sat) within 5.5 mV, Id within 1.90 % of full scale, RDS(on) within 0.7 %; switching currents within 0.22 % and instants within 0.66 output steps; an amplifier's gain within 0.72 %; ten minutes of 74 flat; 1.03x to 3.7x the faster ngspice configuration | #359, 2026-12-04 |
| 3 (SN-323) | G14c | G14c.1 **met** (the motors' speed within 0.55 %, their phase currents within 0.63 % of full scale, against ngspice converged); G14c.2 met on 41 (3.3x), a tie on 64 (median 1.01), not met on 65 (0.83x), which the owner accepted on 2026-12-06; G14c.3 not reached (41 and 64 met way 1 before the checkpoint). Way 1 only; way 2 not built | #360, 2026-12-06 |

### Coverage of the 81 examples

`tools/compare_engines.py` on all 81 examples with their scripts
([evidence](evidence/E-14-compare-final.json),
[table](evidence/E-14-compare-final.md)) and `tools/examples_pass.py` on
each engine ([events](evidence/E-14-examples-pass-events.json),
[ngspice](evidence/E-14-examples-pass-ngspice.json)):

- **75 of the 81 run on the event engine** (54 of 75 before E-14): the
  comparison ran 74 of them; 44 is skipped there (its serial port) and runs
  on the engine in the examples pass.
- **6 fall back to ngspice**, each with the Info note naming why:

| Example | What the engine refuses |
|---|---|
| 22 Regulators and reference | `tanh` of an unknown (two regulators' outputs) |
| 36 Sensors (LM35, NTC, LDR, Hall) | `tanh` of an unknown (a sensor's state and output) |
| 63 Li-ion charger (LM317) | `tanh` of an unknown (the regulator) and `pwl` of an unknown (the cell) |
| 43 Automation (inductive, 4-20 mA) | `tanh` of an unknown and products of two unknowns (the sensors' gated outputs) |
| 42 Buzzers | `tanh` of an unknown and `ddt` (the buzzer's drive) |
| 62 Solar panel (MPPT) | `exp` of unknowns, products of two unknowns and a division by an unknown (the panel) |

- **Agreement** on the 74 compared: 57 within 1 % of full scale at the
  95th percentile and in the mean (58 at the 95th percentile, 66 in the
  mean). The others, by cause, all named in the phases above:
  - the diodes' and LEDs' PWL fit (E-13 G13a.4): 07, 10, 19, 24, 45, 60
    (1.6 % to 3.8 % at the 95th percentile);
  - ngspice drawing a fast exact edge as a ramp to its next point: the
    PWMs 13, 14, 16, 52 and 68 (36 % to 85 % at the 95th percentile, the
    points inside an edge on ngspice; 68's duty 21 points) and 40's 1-Wire
    line (1.05 % in the mean);
  - 04's floating base (the transistors' capacitances at zero bias, 7.2 %);
  - 78's capacitor phase (ngspice's step makes each period 0.05 % shorter,
    1.24 %);
  - the motors: 41's L298 outputs (1.62 % at the 95th percentile, the
    flyback diodes' leakage setting the floating pair's common mode), and
    the points of 64's and 65's waveforms, which drift apart with the
    rotor's angle after a load step while the quantities G14c.1 names
    agree (above).
- **Against phase 3's report** nothing changed beyond run-to-run
  variation except 38 (its I2C lines): 1.19 % at the 95th percentile
  there, 0.0002 % here, its mean 0.46 % in both. In four runs of the merged
  build its 95th percentile read 0.0005 %, 0.0003 %, 0.31 % and 0.0002 %:
  about 5 % of its points fall on I2C traffic, which starts at slightly
  different instants from run to run. Phase 3's 1.19 %, from the build
  before the engine's samples were batched, was most likely such a run;
  the settle samples it was attributed to are still there.
- **The examples pass**: on both engines every example opens, checks and
  runs 3 s, and the messages are the same on both apart from the engine's
  own note: 75 without a message on each engine, and the same notes on
  six (the 5 V parts driven from 3.3 V in 26, 40, 48 and 69, 57's BODS,
  59's differential ADC).

### Speed on all 75 examples

`tests/experiments/analog-engine/baseline.py --script` on the 75 examples
the event engine runs, speed 0, 2 s of each example's scripted run (at rest
where it has no script), median of 3, the averaged and exact edge
configurations on each engine
([events](evidence/E-14-speed-final-events.json),
[ngspice](evidence/E-14-speed-final-ngspice.json)). The engines' runs were
not alternated, so a factor within about 5 % of 1 is a tie.

- **Against ngspice's faster configuration** (the gates' measure): a median
  of 3.0 times; 70 of the 75 at 1.02 or more (24 and 39 the closest), from
  1.02 to 40 (23); the logic examples of phase 1 from 5.8 (75) to 40.
- **Against ngspice with exact edges**, the edges the event engine always
  takes (DE13 (B)): all 75 faster, from 1.02 (24) to 40 (23), a median of
  3.5.
**The five below 1** are those where ngspice's averaged edges pay most:

| Example | ngspice, averaged | ngspice, exact | Event engine, slower configuration | Factor | Against exact edges |
|---|---|---|---|---|---|
| 68 STM32F407 PWM, ADC, DAC (a 20 kHz PWM) | 1.39x | 0.21x | 0.69x | 0.50 | 3.2 |
| 44 Blue Pill and the computer's serial port | 0.77x | 0.22x | 0.45x | 0.58 | 2.0 |
| 65 PMSM, field-oriented control | 0.83x | 0.08x | 0.68x | 0.81 | 8.9 |
| 38 I2C OLED, BMP280, DS3231 | 3.91x | 1.39x | 3.25x | 0.83 | 2.3 |
| 64 BLDC, six-step | 1.06x | 0.05x | 1.03x | 0.97 | 23 |

On the event engine every edge of a PWM or a bus is an event, and a
bridge's or an output's change a new mode. With averaged edges ngspice
gives a step that contains edges the pin's average drive over it
([ADR 0091](../decisions/0091-step-averaged-pin-drive.md)), so it takes no
time point at an edge and draws it as a ramp (the comparisons of 68 and
the PWMs above). With exact edges ngspice is 2.0 to 23 times slower than
the event engine on these five.

81, the amplifier, slower than ngspice in phase 2's table (0.78x, at
rest), runs its scripted run at 2.5 times; the two runs differ in their
inputs, so they are not compared.

### Errors, by source

| Source | Where it shows | Size |
|---|---|---|
| Logic outputs as steps (phase 1) | an output steps after the SPICE model's delay instead of following its RC ramp (G14a.3) | the 50 % crossing about 0.6 ns after ngspice's per gate and within ngspice's own spread over four gates; the edge's shape is not ngspice's |
| Logic levels (phase 1) | settled outputs against the SPICE models (G14a.1, G14a.2) | 1.8 × 10⁻¹² mV unloaded; 1.8 mV with an LED, all of it the LED's fit |
| Transistor tables (phase 2) | DC curves against the same models in ngspice (G14b.1, G14b.2) | Ic within 1.73 %, Vce(sat) within 5.5 mV, Id within 1.90 % of full scale, RDS(on) within 0.7 % |
| Transistor charges (phase 2) | capacitances at zero bias, at the terminals, no transit times | a saturated transistor turns off faster than on ngspice; 04's floating base 7.2 % at the 95th percentile; an amplifier's gain within 0.72 %, its distortion 0.04 % against 0.08 % |
| Sampled sources (phase 3) | the motors' functions held as straight lines between exact evaluations (at least every 20 µs) | second order in the interval (a `tanh` discharge 63 µV off at 20 µs); the motors' speed within 0.55 % and phase currents within 0.63 % of full scale; over seconds the rotor's angle drifts from ngspice's as ngspice's own runs do at two time-step settings |
| Diodes and LEDs (E-13) | the PWL fit against the exponential diodes | currents tens of percent off between the fit's knots; on the examples 1.6 % to 3.8 % at the 95th percentile |
| Recording | points on the output step, on both sides of every mode event and where a fast step has settled | an edge is a step at its instant on the event engine; ngspice's points inside an edge are where the comparisons of the PWMs differ (above) |

### Reproduction

From a developer shell at the repository root, with the ngspice runtime
staged by `python tools/fetch_backends.py` and a Release build in
`build/release`:

| What | Command |
|---|---|
| The unit tests of the phases | `ctest --test-dir build/dev` (`sim-unit`: `logic_events_tests.cpp`, `transistor_events_tests.cpp`, `session_events_tests.cpp`; `analog-unit`: `transistor_tests.cpp`, `held_events_tests.cpp`) |
| The comparison | `python tools/compare_engines.py --build-dir build/release --examples all --seconds 1 --points 2000 --script tools/compare_engines.json --json out.json --markdown out.md` |
| The speed | `python tests/experiments/analog-engine/baseline.py --build-dir build/release --examples <list> --configs averaged,exact --seconds 2 --repeat 3 --script --json out.json`, with `SIMNODUS_ANALOG_ENGINE=events` or `ngspice` |
| The examples pass | `python tools/examples_pass.py --build-dir build/release --json out.json`, once with `SIMNODUS_ANALOG_ENGINE=events` |
| A finer hold step | `SIMNODUS_EVENTS_HOLD_STEP=<seconds>` (phase 3's measurements) |

### Limitations and what was not tested

- **Linux.** The pull requests' CI (Ubuntu 24.04, GCC, its ngspice
  package) built every phase with warnings as errors and passed `ctest`;
  the comparisons, the speeds, the examples pass and the soak ran only on
  Windows, on the owner's laptop.
- **The examples, not students' circuits.** Every measurement is on the 81
  examples and the unit tests' circuits. A student's circuit can combine
  parts in ways the examples do not (two transistors switching
  independently multiply the topologies, bounded by the cache; a
  transistor at the edge of saturation in a feedback loop).
- **Speed** on this laptop varies by about 5 % between runs; the gates'
  speeds are medians of three runs, 64's of five alternating rounds.
- **The references.** Phases 1 and 2 compare the examples with ngspice at
  their own step settings, with exact edges, and the unit tests with ngspice's reference
  settings; phase 3 with ngspice converged (1 µs; 0.5 µs on 65).
- **Not built:** way 2 (PWL of the functions) and way 3 (a local implicit
  step) of phase 3 (way 2 in one dimension came after, in SN-326); `pwl`
  and `ddt` of an unknown (`pwl` came in SN-326); splitting a circuit at
  its fixed nodes (no longer needed by example 28). SN-325, the ngspice
  segment restart that adds a clock edge to example 37 on ngspice, is in
  the backlog.
- **No manual test** of the phases in the application was recorded here;
  the GUI tests and the offscreen smoke test ran on every phase.

### Decision DE14: the proposal

The owner accepted (A), (B) and (C), with (C1), on 2026-12-06;
[ADR 0112](../decisions/0112-event-engine-coverage-after-e14.md) records
the decision.

- **(A) Keep phases 1, 2 and 3 in the experimental option: yes.** Their
  gates are met (G14c.2 on 65 by the owner's reading), and they are in
  `main` already, each merged at the owner's word. The option stays
  experimental through 1.0, ngspice stays the default and the fallback, and
  the run's note names every approximation.
- **(B) The event engine as the default after the classroom release: not
  yet; decide after the first term.** No change before 1.0, as the plan
  says. The evidence that would justify it, recorded now so
  that it is not chosen after the fact:
  1. **Agreement.** Every example runs on the engine or falls back with its
     note; on each, the quantities a lesson reads (levels, currents,
     frequencies, duty cycles, speeds, codes) within 1 % of ngspice
     converged, the rest explained by a named approximation. Today 75 of
     81 run on it and 57 of the 74 compared are within 1 % at every point.
  2. **Speed.** At least ngspice with exact edges on every example it runs
     (met today on all 75), and the examples where ngspice's averaged edges
     are faster (today 68, 44, 38 and the motors) either caught up or
     accepted as the price of exact edges.
  3. **Students' circuits.** The circuits of the first term's lab sessions
     (about twenty, chosen by the owner) through `tools/compare_engines.py`:
     no difference beyond the named approximations, and no run stopped by
     the chattering or Zeno diagnostics.
  4. **Use.** A term with the option offered, and no difference reported
     that matters to a lesson.
  5. **Linux.** The comparison and the examples pass run on Linux too.
  6. **The LEDs' fit.** Whether an LED's current off by up to 2.4 % (24, a
     meter's reading) is acceptable by default, or the fit needs more
     segments.
- **(C) Phase 3's remaining ways.** Recommended:
  - **(C1) Way 2 in one dimension, before the freeze.** `tanh` of an
    unknown and `pwl` of an unknown as linear segments with events at
    their boundaries, as the diodes are, the count chosen for a stated
    error, under G14c as recorded (G14c.1 and G14c.2) on 22, 36 and 63,
    whose only refusals they are; the plan's checkpoint (2027-01-15) and
    end (01-22) for phase 3 kept; merged at the owner's word (SN-326). It
    would bring the coverage to 78 of the 81. `tanh` also appears in 42 and
    43, which need more.
  - **(C2) Products of two unknowns, `exp` and `ddt` after 1.0, as
    research** (43 and 62; 42's buzzer): a product is a two-dimensional
    table like a transistor's (phase 2: about 2000 triangles each) and the
    panel has several, so the topologies would multiply as 74's did.
  - **(C3) Way 3, a local implicit step: not built**, as the plan said: it
    would make the engine a stepping solver for those elements.
  - The alternative to (C1) is to stop here: the six stay on ngspice, as
    they run today, until after 1.0.

## SN-326 (DE14 (C1)): way 2 in one dimension

Built after DE14 on branch `experiment/e14-sn326` and merged at the
owner's word on 2026-12-06 (pull request #362). On 2026-12-06 the owner
added 43 to the examples of (C1) and kept 36 in it, once building it showed
that both needed more than `tanh` and `pwl` (below).

### What runs as events

- **`tanh` of an unknown** is straight segments between knots in its
  argument, one mode slot with a state per segment, and a crossing of a
  knot is a switching instant, as a diode's segment is. The knots are
  chosen from the middle outwards so that each chord is within 0.001 of
  `tanh` (the largest gap at which the chord's slope equals `tanh`'s), odd,
  and exact at the knots; the last knot on each side is at
  ±atanh(1 − 0.001) = ±3.80 with the value ±1 exactly, flat beyond, so a
  gated output at rest is 0 and not 0.001 of its swing. 40 states. A run's
  note says *B_U2_a: tanh of an unknown as 40 linear pieces (within
  0.1 %)*. `CircuitOptions::tanh_error` sets the error (0 refuses `tanh`
  of an unknown, as before).
- **`pwl` of an unknown** whose points are numbers is exact: a state per
  segment and the two flat ends (63's cell: 13 points, 14 states). Points
  that depend on an unknown are refused.
- **A table of one voltage.** A part of an expression that has an obstacle
  of its own (a product, quotient, power or function of unknowns) and
  reads one unknown and no parameter becomes segments in that unknown: the
  TL431's `max(10*(V(REF,A)-Vref),0)*tanh(max(V(K,A),0)/0.5)` with its
  reference and cathode joined (22's shunt reference). The kinks of `max`,
  `min`, `abs`, `uramp`, `limit` and `pwl` inside it are found first (a
  logarithmic grid and bisection), then each segment is halved until 16
  samples on it are within 0.1 % of its largest value; ±1 kV, with the end
  segments' lines beyond. 22's table has 5 pieces: *B_U3_c: a product of
  V(n004) as 5 linear pieces (within 0.1 %)*. The classification runs
  again with the table, up to 8 rounds, so that a larger such part replaces
  a smaller one.
- **Settled nodes** (library key `settled`, documented in
  [COMPONENT_LIBRARY.md](../architecture/COMPONENT_LIBRARY.md)). The Hall
  sensor's and the inductive sensors' switching state `st` is a node with
  1 nF to ground driven by a 1 mA source with hysteresis: it settles in
  about 1 µs. The netlist names it in a `* settled st_U1` comment line,
  which ngspice ignores, so ngspice integrates it as before. On the event
  engine, when everything it reads is an input, it is a parameter solved at
  each input change: from the value it had, it follows the sign of its
  current (its capacitor left out) in steps of 10⁻³·max(1, |v|) to the
  first change of sign, then bisects, so the latch stays in the state it
  was in until a field or a target crosses the other threshold. Its row of
  the system says V = that value and its capacitor drops out; the caches
  that remember a solution for a set of inputs key on the settled values
  too, since the same inputs give both states. The note says *st_u2: a
  part's fast internal state, solved at each input change from where it
  was (its settling left out)*. A settled node that reads a voltage of the
  circuit stays an unknown.

**Why 36, 43 and 22 needed more than `tanh`.** Phase 4's inventory listed
the first obstacle of each expression, and an obstacle inside another
hides the outer one: the Hall sensor's output is `V(st)` times a `tanh` of
its supply times a `tanh` of its own output voltage, a product of two
unknowns while `st` is one (and `st` would be a stiff 1 µs node); the
inductive sensors' outputs are the same; the TL431's product of two
functions of its cathode voltage was behind its `tanh`. With `st` settled,
the products are of a parameter and a function of one voltage, and the
TL431 is a table. DE14's "whose only refusals they are" held for 63 only.

### Gate G14c

`tools/compare_engines.json` scripts the four examples: 22 turns the
LM317's adjustment from 50 % to 20 % (0.3 s) and to 80 % (0.6 s); 36 sets
the Hall sensor's field to 25 mT (on), 18 mT (stays on), 10 mT (off) and
18 mT (stays off), then the LM35 and the NTC to 60 °C and the LDR to
1000 lx; 43 triggers the PIR sensor for 0.4 s, brings the PNP and NPN
sensors' targets to 2 mm and back to 10 mm and sets the transmitter to
80 % and 20 %; 63 charges the cell at constant current for 2 s. The
reference is ngspice converged, at a 1 µs maximum step; at 2 µs it agrees
within 0.001 % everywhere. Per window between the inputs, the differences
are in percent of the reference's full scale: the difference of the
window's means and the 95th percentile of the differences of 10000 points
([evidence](evidence/E-14-sn326-g14c.json)).

| ID | Measured | Met |
|---|---|---|
| G14c.1 | **22** (0.05-0.3, 0.3-0.6, 0.6-1.0 s): the 7805's, the LM317's and the TL431's outputs 0.000 % in the mean and at the 95th percentile in every window. **36** (eight windows): the LM35's output and the NTC's and LDR's dividers 0.000 %; the Hall sensor switches on, stays on, switches off and stays off in the same windows as on ngspice; the LED's current 0.955 % while on (the LED's fit at 3 mA, E-13) and 0.000 % while off; the LED's cathode 0.012 % while on and **33.2 %** while off (below). **43** (eight windows): the inductive sensors' outputs and the transmitter's loop within 0.001 %, the PIR sensor's output within 0.031 % at the 95th percentile (its rise). **63**: the LM317's output −0.027 % in the mean (0.029 % at the 95th percentile), the cell's current −0.076 % (0.086 %) | 22, 43 and 63 yes; 36 on every quantity but its LED's cathode at rest, by the LEDs' fit, accepted by the owner on 2026-12-06 |
| G14c.2 | Speed 0, the scripted run, median of 3 per round, three rounds alternated with ngspice's, the event engine's slower configuration against ngspice's faster one: 22 at 11.4 to 12.1 times, 36 at 11.7 to 13.5, 43 at 4.5 to 5.4, 63 at 3.2 to 3.3 | yes |

For comparison, ngspice at its default step against the same references
is within 0.13 % in the windows' means and 0.083 % at the 95th percentile
(43's PIR output at its rise). The event engine is closer than that on 22,
43 and 36's sensors, and further on 63 (0.08 % against 0.000 %) and on
36's LED.

**36's LED at rest.** With the Hall sensor off, its output is its 100 MΩ
leakage, which draws about 40 nA through the LED and its 1 kΩ resistor. At
that current ngspice's exponential LED drops 1.25 V, so the cathode rests
at 3.75 V; the LED's straight segments (E-13's fit, 8 segments) drop 8 mV
there, so it rests at 4.99 V. The LED is dark on both (37 nA and 50 nA),
and the switching instants and the levels while on agree. The difference
is DE14 (B)(6)'s, the LEDs' fit, not this task's: a fit with a segment at
nanoamperes would remove it.

### Speed (G14c.2)

`tests/experiments/analog-engine/baseline.py --build-dir build/release
--examples 22,36,43,63 --configs averaged,exact --script`, a Release
build, speed 0, median of 3, real-time ratio, three rounds of each engine
alternated ([ngspice](evidence/E-14-speed-sn326-ngspice.json),
[events](evidence/E-14-speed-sn326-events.json)). None of the four has a
microcontroller, so the averaged and exact configurations run the same
circuit.

| Example | ngspice, faster configuration | Event engine, slower configuration | Factor per round |
|---|---|---|---|
| 22 (1 s) | 3.60x, 3.58x, 3.58x | 43.1x, 40.8x, 43.2x | 11.98, 11.41, 12.07 |
| 36 (1 s) | 3.23x, 3.23x, 3.22x | 43.7x, 41.7x, 37.7x | 13.53, 12.89, 11.71 |
| 43 (1.5 s) | 4.09x, 4.07x, 4.04x | 22.1x, 21.5x, 18.2x | 5.40, 5.28, 4.50 |
| 63 (2 s) | 6.27x, 6.24x, 6.32x | 20.4x, 20.6x, 20.5x | 3.26, 3.30, 3.24 |

### Coverage of the 81 examples

`tools/compare_engines.py` on all 81 examples with their scripts
([evidence](evidence/E-14-compare-sn326.json),
[table](evidence/E-14-compare-sn326.md)) and `tools/examples_pass.py` on
each engine ([events](evidence/E-14-examples-pass-sn326-events.json),
[ngspice](evidence/E-14-examples-pass-sn326-ngspice.json)):

- **79 of the 81 run on the event engine** (75 before SN-326): 22, 36, 43
  and 63 now. 42 (the passive buzzer's `ddt`) and 62 (the solar panel's
  `exp`, products of two unknowns and a division by one) fall back to
  ngspice with their notes.
- **Agreement** on the 78 compared (44 is skipped there, its serial port):
  60 within 1 % of full scale at the 95th percentile and in the mean (57
  before; 22, 43 and 63 now). 36 is at 12.2 % at the 95th percentile, its
  LED's cathode at rest (above; there the reference is ngspice at the
  project's settings, whose run starts with the cathode at 10.2 V, so the
  full scale is larger than G14c's). No other example moved by more than
  0.05 points.
- **The examples pass:** no new failure and no new message on either
  engine against phase 4's runs; on the event engine the four examples
  carry the engine's note with their approximations.

### Found and fixed on the way

- **`tanh`'s flat ends.** With the ends at 1 − 0.001, the PIR sensor's
  output at rest was 0.5 · 0.001 · 3.3 V = 1.65 mV instead of 0 (165 % of
  the 1 mV floor of a signal at rest); the ends are now ±1 exactly, and
  every segment stays within 0.001.
- **43's script.** A PIR press of 0.1 s did not trigger the sensor (its
  input's time constant is 0.1 s); the script holds it for 0.4 s.
- **The tests that expected a refusal.** Three unit tests asserted that
  `tanh` of an unknown falls back (`analog_tests`, `held_events_tests`,
  `session_events_tests`): two now use `ddt` and `exp`, the third expects
  the segments. New tests cover the segments, the tables, the settled
  latch and example 22 on the engine (`segments_tests.cpp`,
  `session_events_tests.cpp`).

### Approximations and what SN-326 leaves

- `tanh` within 0.001 of its ±1 everywhere, `pwl` exact, a table within
  0.1 % of its largest value on each segment (lines beyond ±1 kV).
- A settled node's settling (about 1 µs on the sensors) is left out, and
  it changes only at an input change.
- Not built: products of two unknowns, `exp` and `ddt` (42's passive
  buzzer, 62's solar panel), after 1.0 as DE14 (C2) says.
