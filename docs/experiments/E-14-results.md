# E-14: the event engine beyond piecewise-linear parts — results

Plan and gates: [E-14-plan.md](E-14-plan.md). This report grows with the
work; a gate is marked met only with its numbers here.

## Status

Updated 2026-12-03. Branch `experiment/e14-phase0`.

- Done: phase 0 (SN-320): `tools/compare_engines.py` and its first report
  on the 75 examples; `sim.run` and `sim.start` take `"engine"` and report
  `status.engine`; the 21 fallback examples assigned to phases.
- Findings for the owner: ngspice draws and measures a fast exact edge as a
  ramp up to the next time point (example 68, a 20 kHz PWM: 59.6 % against
  the firmware's 68.8 %); example 28 is slower on the event engine.
- Next: phase 1 (SN-321), logic and timers as events (gate G14a), with its
  comparison examples; the open points of the first report (24, 25, 26,
  28, 44, 69).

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
interactive example, inputs at rest except example 01's button, on this branch ([evidence](evidence/E-14-compare-75.json),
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
    computer, not only on the engine; to be scripted for a fair comparison.
  - 25, 26, 69: a mean difference of a few % on a line that is almost always
    at one level (a serial or select line), or a frequency read on a burst
    (26: 22 %); to be looked at with the edge times in phase 1.
  - 24 (RTC and watchdog): 2.4 % in the mean, steady; to be looked at in
    phase 1.
- **Speed** (indicative, a RelWithDebInfo build): the 54 took 29.6 s of wall
  time on ngspice and 17.5 s on the event engine for 54 s of simulated time
  in all (startup included). One example was slower on the event engine:
  28 (the HD44780 LCD through an I2C backpack), 1.31 s against 0.48 s; to be
  profiled in phase 1.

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
