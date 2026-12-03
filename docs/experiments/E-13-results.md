# E-13: own analog engine — results

Plan and gates: [E-13-plan.md](E-13-plan.md). This report grows with the
work; a gate is marked met only with its numbers here.

## Status

Updated 2026-12-03. Branch `experiment/e13-analog-engine`.

- Done: the plan (gates recorded before any engine code); the owner's
  prototype translated to English; phase 0 (SN-311); phase 1 (SN-312):
  `src/analog/`, `analog-unit`, `analog-ngspice`, `analog-bench`; phase 2
  (SN-313): `src/sim/events_session.cpp`; phase 3 (SN-314): the trajectory
  library and its OpenCL bench; phase 4 (SN-315): this report, the
  evidence and the proposal for DE13 with
  [ADR 0111](../decisions/0111-own-event-driven-analog-engine.md)
  (proposed).
- **G13a met**: every item with a limit passes (G13a.1-G13a.3, G13a.5,
  G13a.6); G13a.4 and G13a.7 are reported. Numbers below.
- **G13b met** (G13b.1-G13b.5): the engine in the session behind
  `SIMNODUS_ANALOG_ENGINE=events`, measured on Windows; the Linux half of
  G13b.1 passed on the pull request's CI (`ctest` 28/28, GCC 13.3,
  ngspice 42).
- **G13c**: G13c.1 met; G13c.2 met on the CPU and the RTX 3050, and
  exceeded on the Intel Iris Xe for one case (1.31e-9 V against 1e-9 V);
  G13c.3 measured.
- **DE13 decided** by the owner on 2026-12-03, after his manual test of the
  draft pull request: (A), (B) and (C) as proposed below;
  [ADR 0111](../decisions/0111-own-event-driven-analog-engine.md) accepted.
  (B) is built (SN-316): with the variable, runs take exact edges whatever
  the project's setting says. Merged into `main` on 2026-12-03 at the
  owner's word (pull request #351); not released yet.

## Environment

The owner's laptop: Intel Core i7-11370H (4 cores, 8 threads, 3.3 GHz),
31.8 GB RAM, Windows 11 Home 10.0.26300; NVIDIA GeForce RTX 3050 Laptop
(4 GB, driver 32.0.16.2140) and Intel Iris Xe (driver 31.0.101.4502), with
`OpenCL.dll` present. OpenCL (phase 3): platform "NVIDIA CUDA", OpenCL 3.0
CUDA 13.5.49, device OpenCL 3.0, OpenCL C 1.2, driver 621.40, 16 compute
units at 1500 MHz, 4.29 GB, cl_khr_fp64; platform "Intel(R) OpenCL
Graphics", OpenCL 3.0 NEO, OpenCL C 1.2, driver 31.0.101.4502, 96 compute
units at 1350 MHz, 13.65 GB shared, no FP64. The kernels are built for
OpenCL C 1.2. MSVC 14.51 (Visual Studio 18 Build Tools), Ninja,
Release, Qt 6.11.1; ngspice-47 (the shared library SimNodus ships). The
Python reference: Python 3.11.9, NumPy 2.4.6, numba 0.68.1, in a venv in
`build/` (nothing installed on the system). Code measured: phase 0
`c9e099f`, phase 1 `631c76b`, phase 2 `41a828f`, phase 3 `5f1854e` (each
phase's numbers from its own commit's tree).

## Phase 0 (SN-311)

### The reference rerun

The translated prototype ran unchanged from a copy in `build/`; its
numbers on this laptop against the cloud Xeon of the plan:

| Case | Plan (Xeon, ngspice-42) | This laptop (ngspice-47) |
|---|---|---|
| Rectifier, trajectory Newton, N = 20 000 | 32 iterations (31 SPICE tol.) | 32 (31) |
| Synchronous buck, N = 1e5 | 3; FP32 8 | 3; FP32 8 |
| Buck with diode, BDF2 + homotopy | 86 (2/27/31/24/2) | 86 (2/27/31/24/2) |
| Ring, N = 2 500 | 32, period 1.804 ns | 32, period 1.804 ns (ngspice 1.8040 ns) |
| Chua | 4-6 up to 2 ms, 94 at 10 ms, diverges at 20 ms | 4/6/26/93 at 1/2/5/10 ms, diverges at 20 ms |
| Ensemble B = 32 | — | 32 iterations, 6.1e-13 from the individual runs |
| Event engine, synchronous buck, 1 s | 40x | 30.8x (0.16 µs per interval) |
| Event engine, PWL diode, 12 / 48 samples | 3.1x / 0.77x | 2.6x / 0.7x |
| Compiled step-by-step, TRAP 20 ns | 0.31-0.37 µs per step | 0.44-0.52 µs per step |
| ngspice vs ours: rectifier | 0.05 mV at 9.25 V | 0.05 mV |
| ngspice vs ours: buck with diode | 3.2 mV, 3.4 mA; Vout 5.3864 / 5.3852 V | 2.3 mV, 3.0 mA; Vout 5.3864 / 5.3851 V |
| ngspice (shared library), buck with diode, 2 ms | 230 ms, 104 610 points | 319 ms, 105 705 points, 217 865 iterations |
| ngspice, rectifier 0.1 s / ring 5 ns | — | 65 ms / 13 ms |

The laptop is about 25 % slower than the Xeon in the compiled Python code.
`test_scale` also shows lesson 3 again: without the homotopy the buck with
diode converges up to N = 10 000 (22 iterations) and stops converging from
N = 25 000 (300 iterations). `test_warm` repeats lesson 5: the cold
homotopy took 88 iterations there (2/27/31/24/4; 86 in the other scripts),
warm starts 18-32 for Vin, duty and RL + 10 %, 121 for C − 20 %, no
convergence in 300 for RL − 20 % and L + 10 %; windows of 500 steps cost
5.2 iterations on average (up to 26).

### Golden data

`tests/experiments/analog-engine/golden/` (316 kB), written by
`reference/make_golden.py`: the event engine's states at every edge of the
synchronous buck and the buck with the PWL diode (2 ms, duty 0.5; 400
intervals, 0 and 27 natural events), the compiled event engine over 1 s
with the duty of `bench_events.py` (every 500th edge), and the trajectory
Newton solutions of the four circuits (strided) with their iteration counts
in `golden.json`.

### Coverage inventory

`analog-netlist-dump` (bench option) writes the netlist the session builds
for each of the 75 examples (interactive mode, segment start 0);
`inventory.py` classifies every element against the slice-1 scope.

- **21 exact**, **33 exact except the diodes and LEDs** (approximate PWL),
  **2 need the optional tanh ramp** (31 and 75), **19 not supported** (04,
  17, 21, 22, 23, 32, 34, 35, 36, 37, 41, 42, 43, 62, 63, 64, 65, 72, 74).
- Slice 1 therefore covers 54 of 75 examples (56 with the ramp), among them
  every baseline example (02, 05, 06, 10, 13, 14).

Element kinds outside the scope, by coverage gain (examples a kind alone
blocks, then examples it blocks at all):

| Kind | Elements | Examples using it | Alone blocks | Blocks |
|---|---|---|---|---|
| B product of two unknowns (logic gates, motors) | 110 | 14 | 2 (17, 72) | 14 |
| B tanh (optional ramp) | 62 | 14 | 2 (31, 75) | 14 |
| Q (bipolar) | 12 | 4 | 1 (04) | 4 |
| B other nonlinear (exp, sin, `?` of unknowns) | 12 | 5 | 0 | 5 |
| M (MOSFET) | 3 | 3 | 0 | 3 |
| X (vendor subcircuit) | 2 | 1 | 0 | 1 |
| W (current-controlled switch) | 2 | 1 | 0 | 1 |
| B floor, B ddt | 1 + 1 | 2 | 0 | 2 |

In scope: R 2 875, external V (pin drivers) 751, affine B 519, DC V 276,
D 181 (49 examples), C 140, S 61, PWL B 48, L 12, PULSE 5, SIN 3, F 3, E 2.

### Speed baseline (ngspice)

`baseline.py`, Release `simnodus-cli serve`, speed 0, 2 s simulated
(example 05 in transient mode: its own stop time), median of 3 with the
range, ratio of simulated to wall-clock time:

| Example | Averaged edges | Exact edges | Board alone |
|---|---|---|---|
| 02 RC filter with pulse | 37.1x (19.3-40.7) | 39.0x (37.0-41.8) | — |
| 05 RC charging transient | 2.56x (2.45-2.68) | 2.85x (2.50-2.86) | — |
| 06 Half-wave rectifier | 29.0x (28.9-29.2) | 28.8x (28.4-29.3) | — |
| 10 Lesson 1 GPIO output | 5.95x (5.94-5.97) | 3.63x (3.63-3.64) | 9.94x (9.83-9.94) |
| 13 Blue Pill timer PWM | 5.89x (5.87-8.38) | 4.57x (4.51-4.69) | 8.98x (8.88-9.13) |
| 14 Blue Pill ADC to PWM | 4.42x (3.96-4.46) | 3.71x (3.69-3.77) | 8.59x (8.50-8.62) |

Examples 02-06 have no board. Measured on an idle machine (a first run
that overlapped the Python reference gave numbers 0-15 % lower). For
G13b.4 this means: with exact edges the new engine must reach at least
7.95x on example 10, 7.18x on 13 and 6.87x on 14 (0.8 of the board alone,
which is above the faster ngspice configuration in all three).

## Phase 1 (SN-312): gate G13a

`src/analog/` (Qt-free, C++20, Eigen 3.4.0 under `EIGEN_MPL2_ONLY`): the
deck reader, the expression classifier, MNA with modes, the reduction per
topology, the exact modal flow, events, the PWL diode fit, the PWL netlist
exporter and `CircuitEngine`. Tests: `analog-unit` (27 cases, always
built) and `analog-ngspice` (8 cases, registered when the build has the
ngspice library). `analog-bench` (behind `SIMNODUS_BUILD_ANALOG_BENCH`)
measures speed and redoes the inventory. All runs: Release, MSVC, the
owner's laptop, one thread.

| Item | Limit | Result | |
|---|---|---|---|
| G13a.1 RC step | 1e-9 V; crossing 1 ps | 1.35e-13 V over 10 001 samples; crossing error -3.2e-17 s | met |
| G13a.1 RLC | 1e-9 | 3.0e-15 V, 1.4e-16 A | met |
| G13a.2 structural | analytic or ngspice reference | all cases (below) | met |
| G13a.3 same model in ngspice | 0.1 % of full scale outside windows | worst 0.052 % (potentiometer); all others 0.021 % or less | met |
| G13a.4 model error | reported | tables below | — |
| G13a.5 golden, synchronous buck | 1e-9 | 2.75e-14 (2 ms), 5.65e-11 (1 s) | met |
| G13a.5 golden, buck with diode | 1e-6 | 1.42e-14 (2 ms, 27 events as the prototype), 6.16e-11 (1 s, 26 events) | met |
| G13a.6 speed, synchronous buck 1 s | 20x | **26.9x** (best of 7; median 26.8x) | met |
| G13a.6 speed, buck with PWL diode 1 s | 3x | **9.7x** (best of 7; median 9.7x) | met |
| G13a.7 inventory | reported | 55 of 75 examples run 10 ms (below) | — |

### G13a.2: structural cases

| Case | Reference | Result |
|---|---|---|
| Capacitor across an ideal PULSE source | i = C dV/dt | 1.3e-15 V, 1.1e-16 A |
| Capacitors in parallel | charge shared at the start | within 1e-9 V over 10 ms |
| Capacitor loop with a source | charge conserved across the jump | 6.4e-16 V |
| Three capacitors in a loop | analytic | within 1e-9 V over 10 ms |
| Inductors in series (flux jump) | flux conserved | 1.1e-15 A |
| Inductor driven by a current source | V = L dI/dt | 0 V, 1.9e-15 A |
| Switch opening an inductor's path onto a freewheeling diode | consistent mode at the same instant, the open switch's leak included | iL 0.998956 A kept, v(sw) -0.8337 V right after; against ngspice in G13a.3 |
| Simultaneous events in two identical branches | equal branches | 17 events, difference 0 |
| Extreme values (1 mohm to 1e15 ohm, a 1 fF fast mode) | analytic | 3.3e-16 V; source current 2.5e-13 A off at 11 nA (the rounding of (1 - v) / 1 mohm) |

Also covered: a mode cycle at one instant ends with the tie break, never
a loop; chattering without hysteresis stops with the Zeno diagnostic
(more than 1000 events each less than 1 ps after the previous one; the
message names the element); a small topology cache and a value change
while running give the same result; the exported PWL deck read back by
the engine differs by 0 V.

### G13a.3: the same model in ngspice

ngspice-47 (the shared library SimNodus ships) runs the exported PWL
netlist (Gear, reltol 1e-6, vntol 1e-9, abstol 1e-12, maximum step at
most T/1000; inputs as PWL with 1 ns transitions); the engine is read at
ngspice's own time points.

"The discontinuities" of the criterion are taken as: input edges, source
corners, and the engine's mode events where a compared vector jumps or
moves, right after the event, at a rate that would cross its whole full
scale within the window width. The last kind is a jump carried by a fast
mode: when the diode of the buck turns off, the switching node rises 9 V
in about 0.4 ns through the 100 µH / 1 Mohm mode. There the engine turns
the diode off 0.6 ns before ngspice, which gives a 9 V difference for
about a nanosecond. A change of diode segment is continuous and gets no
window. The share of points inside windows is printed. It is near 50 % for
the bucks because ngspice concentrates its points at the edges. In time,
the ±1 µs windows around two edges per 10 µs period cover 40 %, as the
predeclared criterion implies.

| Case | ngspice points | Worst outside windows (% of full scale) | Inside windows |
|---|---|---|---|
| RC with PULSE | 3 074 | out 0.0021 %; V1 current 0.0012 % | 0.002 % |
| Half-wave rectifier, PWL diode | 6 097 | out 0.0033 % | 0 |
| Synchronous buck, 2 ms | 46 022 | out 0.0009 %; iL 0.0019 %; sw 0.0000 % | sw 99 % (edge timing) |
| Buck with PWL diode, 2 ms | 49 734 | out 0.0007 %; iL 0.0016 %; sw 0.0002 % | sw 107 % |
| Freewheeling diode | 3 235 | sw 0.0064 %; out 0.0012 %; iL 0.0012 % | sw 108 % |
| Saturating op-amp (B with max/min, gain 1e5) | 6 079 | o 0.021 %; x 0.021 % | x 0.83 % |
| Potentiometer with control changes | 5 139 | wiper 0.041 %; battery current 0.052 % | current 99.9 % (the step) |
| Pin driver with edges into an LED and an RC | 5 121 | pa0 0.0000 %; rc 0.0001 %; LED current 0.0000 % | 99.8 % (the edges) |

ngspice took 4-179 ms per case; the engine at the same points 0.3-13 ms.
The comparison found one engine bug, now fixed with a unit test: for a
mode faster than about 1e9 1/s driven by a sine, the term
tau e^(l tau) phi1((s - l) tau) became 0 times infinity on long steps
(the op-amp case). It is now (e^(s tau) - e^(l tau)) / (s - l) wherever
(s - l) tau is not small.

### G13a.4: model error against exponential diodes

The same circuits with ngspice's exponential diodes and LEDs (the decks
as written, inputs as PWL), against the engine with the PWL fit; outside
the same windows (taken from the engine's events), by diode current. The
fit is exact at 10 µA, 1 mA, 10 mA, 100 mA, 1 A and the origin; between
the knots its chords carry more current than the exponential. So the
relative current error is large where the curve is steepest, while the
node voltages stay within tens of millivolts.

| Circuit | Diode current | Points | Node voltages within | Diode current within |
|---|---|---|---|---|
| Rectifier | < 1 µA | 4 735 | 17 mV | 5.8 µA |
| | 1-10 µA | 115 | 17 mV | 5.9 µA |
| | 10 µA-1 mA | 280 | 17 mV | 0.45 mA |
| | 1-10 mA | 221 | 16 mV | 2.3 mA (83 %) |
| | 10-100 mA | 631 | 29 mV | 18 mA (70 %) |
| | ≥ 100 mA | 248 | 14 mV | 17 mA (15 %) |
| Buck with diode | < 1 µA | 12 205 | 0.17 V | 1.1e-13 A |
| | 10-100 mA | 227 | 0.16 V | 31 mA (47 %) |
| | ≥ 100 mA | 10 937 | 0.27 V | 0.12 A (30 %) |
| Freewheeling diode | < 1 µA | 2 832 | 0.64 V | 0.84 mA |
| | 1-10 mA | 16 | 10 mV | 0.95 mA (78 %) |
| | 10-100 mA | 72 | 15 mV | 1.0 mA (9 %) |
| | ≥ 100 mA | 178 | 16 mV | 1.0 mA (0.8 %) |
| Pin driver, red LED | < 1 µA | 1 507 | 1.7 mV | 40 nA |
| | 1-10 µA | 381 | 33 mV | 1.8 µA (23 %) |
| | 10 µA-1 mA | 1 119 | 37 mV | 3.5 µA (16 %) |
| | 1-10 mA | 1 996 | 2.1 mV | 86 µA (2.1 %) |

The 0.64 V and 0.27 V rows are the diode's off state, where the node is
set by leakages that differ between the two models (the exponential
diode's IS against the fit's reverse segment). For the run's note this
means: currents in a diode or LED are approximate (tens of percent
between the knots); node voltages are good to tens of millivolts while
the diode conducts.

### G13a.7: the inventory with the engine

`analog-bench inventory` compiles each of the 75 netlists of phase 0 and
runs it for 10 ms with the inputs at rest
([evidence](evidence/E-13-inventory.json)):

- **21 exact**: 02 03 05 16 20 33 38 39 40 46 47 48 49 53 56 58 61 66 68
  71 73.
- **33 approximate** (PWL diodes and LEDs): 01 06 07 08 09 10 11 12 13 14
  15 18 19 24 25 26 27 28 29 30 44 45 50 51 52 54 55 57 59 60 67 69 70.
- **1 with the tanh ramp**: 75.
- **20 not supported**: 04 17 21 22 23 31 32 34 35 36 37 41 42 43 62 63 64
  65 72 74. By element: product of two unknowns 107, sin of an unknown
  13, Q 12, floor 5, exp 3, M 3, X 2, W 2, ddt 1, pwl of an unknown 1,
  cos 1, division by an unknown 1.
- All 55 supported examples run 10 ms without error (the largest, 26 with
  268 unknowns, in 22 ms with the inputs at rest).

One difference from phase 0: 31 is not supported here, because the
engine's classifier refuses `floor()` of an unknown (the ADC codes),
which `inventory.py` counted under the ramp. Slice 1 therefore covers 54
examples, 55 with the ramp.

Two fixes came from this run:

- **GMIN in the diode fit.** ngspice adds GMIN (1e-12 S) across every
  junction. Without it, an LED behind an open 1e15-ohm switch (01, 18) or
  in series with a current source (29) left part of the circuit held by
  4.8e-19 S, and A22 looked singular.
- **The singular-A22 test.** It is now a relative pivot of 1e-14 after
  equilibration, instead of 1e-11. Over all 55 netlists the smallest
  regular pivot is 1e-12 (parts held by GMIN, or the netlists' own 1e-8
  to 1e-10 shunts). A real loop of voltage sources or cutset of current
  sources cancels exactly: pivot 0 in the test decks, n eps at most.
  ngspice's own pivot tolerance is 1e-13.

### Notes from the implementation

- **Fast states are eliminated before the eigendecomposition.** States
  whose rate is above 1e12 1/s are eliminated by singular perturbation,
  provided the fast block is fast as a whole. The rest is balanced
  (Parlett-Reinsch) before the eigensolver. Without this, the
  extreme-values circuit lost its slow eigenvalue next to the 1e18 1/s
  mode. Conjugate pairs are evaluated once.
- **Speed.** Most of the time went into the transitions on input changes
  (a switch pair per edge). Four things removed it: a memo from (modes,
  inputs) to the derived statics, a per-trial cache of input transitions,
  guards that the inputs alone decide being settled without touching the
  state, and polynomial phi functions for small arguments. Cost parts: an
  input change 97 ns, an advance of 10 µs with a sample 96 ns, without
  71 ns.
- **Not in slice 1** (refused with the reason, listed by the inventory):
  products and divisions of unknowns, nonlinear functions of unknowns
  other than the tanh ramp (sin, cos, exp, floor, pwl), ddt, Q, M, X, W.

## Phase 2 (SN-313): the engine in the session

`src/sim/events_session.cpp`. `SimulationSession::start` compiles the
first segment's deck (`segment_deck` at t0 = 0, so the same initial
conditions as the ngspice path) when `SIMNODUS_ANALOG_ENGINE=events` or
`RunRequest::analog_engine` selects the engine. A circuit it supports runs
on it; otherwise ngspice runs. Either way an Info diagnostic
(`analog-engine`) says which engine runs and why: "Analog engine: SimNodus
events (experimental)." with the approximations, or "Analog engine:
ngspice. SimNodus events (experimental) cannot run this circuit: ..." with
the elements. The same text goes out with the boards' messages
(`take_mcu_diagnostics`, board `no_id`), which the engine process already
forwards to the editor and the CLI puts in the run's messages: no
protocol change. The ngspice path is unchanged except for
`pace_and_pause` and the bounce pattern, moved into shared functions.

How the interactive run works:

- **One continuous solution, no segments.** The `segments` counter still
  counts segment lengths of simulated time. A value change (SN-232)
  compiles the circuit again and continues from the present charges and
  fluxes (`EventEngine::replace_circuit`), as the next ngspice segment
  would start from them.
- **Points** on the output grid (the maximum step, at whole nanoseconds)
  and on both sides of every real input step (a board edge, a control or a
  bounce change), so a square wave stays square and the extremes of an RC
  it drives are points. A knob turned at a rate (slew) moves in steps of
  the grid.
- **Exact edges (ADR 0093)** go from edge to edge. Before passing the time
  up to which a board's edges are known, the session lets the firmware run
  to its next window boundary and asks for the edges there
  (`drive_changes`). At each edge `drives_at` gives the new drive. The
  limit leads the circuit by at least one coupling window, or no edge
  could ever become known. Without exact edges, or for a board that
  reports its edges late, the drive is the average over each output step
  (ADR 0091), held over the step.
- **Schmitt inputs (MCU-04)** are engine watches on the pin voltage. A
  watch is rising through the high threshold while the level is low and
  falling through the low one while it is high. A crossing stops the flow
  at its instant. The level goes to the firmware with that `changed_ns`
  and is shown from the crossing, or from where the board's limit already
  let the firmware run (as the ngspice path's accepted point). Input steps
  and value changes are checked for jumps across a threshold. In the
  engine, a watch now also fires when a mode event or a source step makes
  the state jump across it (a node behind a switch; unit test "a watch
  fires when a mode event makes its node jump across it").
- **The ADC (ADR 0092)** gets the pin voltages at every grid point and, at
  a step, the old value 1 ns before it and the new one at it. The
  firmware's lag rule is unchanged.
- **The lockstep, pacing, pause, `pause_at`, stop, serial links and the
  digital devices' outputs** are the ngspice path's own code or the same
  calls at the grid points.
- `SimulationSession::sent_inputs()` keeps the last 1024 levels the
  engine sent (board, pin, level, `time_ns`, `changed_ns`) for the tests
  and the bench.

Transient mode runs the same engine with the output grid at the transient
maximum step, both sides of every switching instant, and a last point at
the stop time.

### Gate G13b

Tests in `tests/unit/session_events_tests.cpp` (`engine_tests
"session-events"`; the soak runs only when asked: `"soak-events:" soak`).
Release build, this laptop. Numbers also in
[evidence/E-13-session.json](evidence/E-13-session.json).

| Item | Limit | Result | |
|---|---|---|---|
| G13b.1 without the variable | complete `ctest` as before | 28/28 on Windows; 28/28 on Linux in the pull request's CI (Ubuntu 24.04, GCC 13.3, ngspice 42, commit `a36f5db`) | met |
| G13b.1 with the variable | supported examples on the engine, the others on ngspice with the note; no new failure in `examples_pass.py` | 54 of 75 on the engine, 21 on ngspice with the note, **0 new problems** | met |
| G13b.2 example 10 ripple | 0.805 V within 0.5 %, no points between the levels | 0.80514 V against the formula's 0.80514 V (0.000 %); 281 points in 20 ms, 0 between the levels | met |
| G13b.2 example 13 mean | duty × 3.3 V within 0.5 % | 0.82513 V against 0.825 V (0.016 %) | met |
| G13b.2 example 14 codes | ngspice path ±1 LSB | 2048/819/3686 in both engines (0 LSB) | met |
| G13b.3 button with RC | `changed_ns` within 1 ns; delay up to Q | 0.280 ns from the analytic crossing (308 087 106.720 ns); largest delay 100 µs with Q = 1 ms | met |
| G13b.4 speed | ≥ the faster ngspice configuration and ≥ 0.8 × board alone | table below | met |
| G13b.5 soak | RSS within ±5 MB over 10 min at speed 1; pause, resume, stop | +0.00 to +1.00 MB of the first minute over 600 s (23.5 → 24.5 MB); paused at 300.152 s for 5 s with the time standing still, resumed, stopped | met |

The examples that fall back to ngspice, with what stops them (the note
names the elements): 04, 17, 21, 22, 23, 31, 32, 34, 35, 36, 37, 41, 42,
43, 62, 63, 64, 65, 72, 74, 75: the inventory's 20 unsupported ones and
75, which needs the optional tanh ramp that the session does not turn on.
So the session runs the inventory's 54 (21 exact, 33 approximate). Analog-only examples finish 3 s of simulated
time in 10-30 ms of wall time on the engine (0.09-0.27 s on ngspice), too
short for the session's factor (it needs 50 ms between samples), so
`examples_pass.py` prints them as "fast".

**G13b.4 speed.** The same `baseline.py` as the phase 0 baseline, with
`SIMNODUS_ANALOG_ENGINE=events`: Release `simnodus-cli serve`, speed 0,
2 s simulated (example 05: its own stop time), median of 3 with the range,
idle machine. The ngspice columns are phase 0's. The "averaged" column
was measured with the project's setting off on commit `41a828f`; since
SN-316 (DE13 (B)) the variable always takes exact edges, so that column is
reproducible only on that commit.

| Example | Engine, averaged | Engine, exact | Engine, board alone | ngspice, faster config. | Limit for exact (0.8 × board alone, ngspice) |
|---|---|---|---|---|---|
| 02 RC filter with pulse | 268.5x (222.7-275.4) | 248.1x (240.4-254.1) | — | 39.0x | — |
| 05 RC charging transient | 8.43x (7.99-9.64) | 10.58x (9.82-10.59) | — | 2.85x | — |
| 06 Half-wave rectifier | 86.2x (85.3-88.9) | 89.5x (88.7-91.5) | — | 29.0x | — |
| 10 Lesson 1 GPIO output | 23.85x (23.47-24.78) | **20.77x** (20.33-20.88) | 25.96x (25.21-26.13) | 5.95x | 7.95x |
| 13 Blue Pill timer PWM | 20.77x (19.31-21.06) | **19.16x** (18.78-19.36) | 22.98x (22.42-23.62) | 5.89x | 7.18x |
| 14 Blue Pill ADC to PWM | 19.17x (18.24-19.43) | **14.55x** (14.13-14.56) | 21.85x (21.34-21.90) | 4.42x | 6.87x |

With exact edges the engine is 3.5x (10), 3.3x (13) and 3.3x (14) the
faster ngspice configuration, and 3.9-5.3x the exact-edge ngspice runs.
The predeclared ceiling was the phase 0 "board alone", which still had
ngspice behind the board's pins; with the engine the board alone runs
2.2-2.6x faster, so that ceiling turned out to be ngspice-bound. Against
the new board-alone numbers, exact edges reach 0.80 (10), 0.83 (13) and
0.67 (14): the remaining cost is the board's lockstep and the edge feed,
not the circuit.

**G13b.5 soak.** Example 13 with exact edges at speed 1 for 600 s of
simulated time (605 s of wall time, 1.000x throughout), the resident set
read every simulated minute: 23.5, 23.6, 23.6, 23.6, 23.7, 23.7, 24.3,
24.4, 24.5, 24.5 MB. The first run of the test failed at the pause
because the test's own helpers timed out 300 s after the soak began (a
fault in the test, fixed); its memory up to then was the same (+0.74 MB
at 240 s).

## Phase 3 (SN-314): the trajectory Newton and the GPU

Research code only, in `tests/experiments/analog-engine/trajectory/`,
built with `SIMNODUS_BUILD_ANALOG_BENCH` and linked into no product
target. The mathematics are the prototype's README.

- `trajectory.{hpp,cpp}`: a netlist builder with the prototype's models
  (R, C, L, sources, time-controlled switches, exponential diodes with
  GMIN, level-1 MOSFETs, the smoothed Chua diode), compiled to
  f(x) + d/dt(P S Pᵀ x) = 0. Grids: trapezoidal or backward Euler, and
  variable-step BDF2, with Euler at the first step and at the switching
  edges. Solvers:
  - `solve_stepping`: Newton per step with dense LU and optional pnjlim;
    the reference and the CPU baseline. An ensemble runs its instances on
    all threads.
  - `solve_trajectory`, with `Scan::sequential` (the prototype's
    algorithm) or `Scan::parallel`: a blocked scan on all threads (each
    block composes its affine maps (M, c), a sequential carry crosses the
    blocks, each block replays from its true start).
  - `solve_homotopy`: gshunt 10 → 0.1 → 1e-3 → 1e-6 → 0 S, SPICE
    tolerance in the intermediate stages.
  - `solve_windowed`: windows of K steps, with a periodic guess.
  - Mixed precision: the Jacobian, the LU, D⁻¹[P | R], M, c and the scan
    in FP32; the residual and the state in FP64.
  - Ensembles: B instances of one topology with their own capacitances,
    inductances and linear conductances, in one call.
- `opencl.{hpp,cpp}`: OpenCL loaded at run time (`OpenCL.dll`,
  `libOpenCL.so.1`); only the Khronos headers v2024.10.24 are vendored.
- `gpu.{hpp,cpp}`: mixed precision on the device. Per iteration the CPU
  computes the FP64 residual (on all threads) and sends it as FP32. The
  kernels: `linearize` (one work-item per point: the Jacobian in FP32, D,
  its LU, D⁻¹[P | R], M and c), `chunk_aggregate` (32 points),
  `superchunk` (32 chunks per work-group, carried across work-groups in
  one pass by decoupled look-back: an atomic ticket orders the groups,
  flags publish the aggregate and then the inclusive prefix), `replay`
  (the back-substitution, the FP32 state for the next linearization and
  the convergence ratio per chunk) and `reduce_max`. The correction comes
  back and updates the FP64 state. The kernels are compiled per circuit
  (sizes as macros) in about 0.5 s.
- `circuits.{hpp,cpp}`: the prototype's circuits and the synthetic ladder
  (10 sections of series R-L with a capacitor to ground and a diode tap:
  n = 52, r = 20).
- Tests: `analog-trajectory` (bench builds only): RC against the formula,
  G13c.1 and G13c.2, an ensemble of 8 against the single runs, windows.
- `analog-trajectory-bench devices | gate | limits | long | scale`.

### Gate G13c

Release build, this laptop, 8 threads for the parallel runs. Numbers also
in [evidence/E-13-trajectory.json](evidence/E-13-trajectory.json).

| Item | Limit | Result | |
|---|---|---|---|
| G13c.1 rectifier, N = 20 000, TIGHT | 31-32 ± 10 % (28-35); ≤ 1e-9 V from step by step | 32 (sequential and parallel scan, GPU); 9.4e-14 V | met |
| G13c.1 synchronous buck, N = 1e5, TIGHT | 3 | 3 (FP64); 1.7e-13 V | met |
| G13c.1 buck with diode, BDF2 + homotopy, N = 1e5, SPICE | 86-88 ± 10 % (78-96); within the tolerance | 86 (2/27/31/24/2, as the prototype); 5.8e-8 V, 0.000 of the tolerance | met |
| G13c.1 ring, N = 2 500, SPICE | 32 ± 10 % (29-35); within the tolerance | 32; 3.0e-9 V, 0.000 of the tolerance | met |
| G13c.2 mixed precision, TIGHT, CPU | within 1e-9 V of FP64 in ≤ 3× the iterations | rectifier 32/32, 1.8e-15 V; synchronous buck 6/3, 1.8e-15 V; ring 15/15, 2.2e-16 V; buck with diode 91/88, 4.0e-10 V | met |
| G13c.2 on the RTX 3050 | the same | 32, 6, 15, 91 iterations; 1.8e-15, 1.8e-15, 2.2e-16, 4.4e-10 V | met |
| G13c.2 on the Iris Xe | the same | 32, 6, 15, 91 iterations; 1.8e-15, 1.8e-15, 2.2e-16, **1.31e-9 V** (buck with diode) | exceeded by 31 % in one case |
| G13c.3 | measurements | below | — |

The Iris Xe case: the FP64 reference of the gate is the parallel scan.
The same device against the sequential FP64 scan (the unit test) gives
9.6e-10 V, and the CPU's mixed precision 4.0e-10 to 5.9e-10 V depending
on the reference. The 12 V nodes of that buck converge to reltol 1e-9 ×
12 V + vntol 1e-9 V = 1.3e-8 V, so 1e-9 V is below what Newton's stopping
test guarantees, and the rounding of the last iteration decides it. The
criterion is kept as declared and reported as exceeded on that device.

The prototype's longer spans (`limits`, its `test_limits.py`) are also
reproduced: the ring needs 9, 14, 32, 60 and 117 iterations for 1, 2, 5,
10 and 20 ns (the prototype: the same); Chua 4, 4, 6, 27 and 93 for 0.5,
1, 2, 5 and 10 ms (the prototype: 94 at 10 ms), with the same differences
from step by step (4.5e-9 V, 4.3e-7 V, 3.5e-2 V at 10 ms), and it
diverges at 20 ms as the prototype did.

### G13c.3: measurements

**The GPU's latency** (`devices`, 1000 launches each):

| | RTX 3050 Laptop (WDDM) | Iris Xe |
|---|---|---|
| Empty kernel, enqueue and wait | 17.4 µs | 60.0 µs |
| Empty kernels back to back | 8.8 µs each | 3.7 µs each |
| Queued → start (profiling) | 16.0 µs | 65.8 µs |
| 4 bytes written / read, blocking | 21.5 / 23.2 µs | 0.5 / 0.5 µs |
| 64 MB up / down | 3.1 / 3.2 GB/s | 15.6 / 15.2 GB/s |
| Kernels built per circuit | 0.52 s | 0.65 s |

One Newton iteration on the GPU is 5 kernels and 2 buffer fills, the
residual up, the ratio and the correction down, and a wait: at least
about 0.15 ms on the RTX
3050 whatever N is. The shortest measured iteration took 0.35-0.44 ms.

**Single circuits**, wall time (best of 5 up to N = 1e4, of 2 up to 1e5,
one run above) and Newton iterations in parentheses. "Step" is Newton per
step with the same discretization, on one thread; the scans use 8
threads; ngspice runs the same circuit with its maximum step equal to h
(it takes 1-7 % more points than N).

| Circuit | N | Step | Sequential scan | Parallel scan | Mixed, parallel | GPU (mixed) | ngspice |
|---|---|---|---|---|---|---|---|
| Synchronous buck | 1e3 | 0.32 ms | 0.72 ms (2) | 1.4 ms (2) | 1.4 ms (3) | 1.3 ms (3) | 1.8 ms |
| | 1e4 | 1.8 ms | 5.5 ms (2) | 3.3 ms (2) | 3.9 ms (3) | 3.2 ms (3) | 15.8 ms |
| | 1e5 | 21.5 ms | 53.3 ms (2) | 24.4 ms (2) | 45.3 ms (5) | 30.2 ms (4) | 157 ms |
| | 1e6 | 230 ms | 548 ms (2) | **196 ms** (2) | 464 ms (5) | 292 ms (4) | 1.85 s |
| Buck with diode (BDF2, homotopy) | 1e3 | 0.30 ms | 6.0 ms (21) | 8.9 ms (21) | 8.1 ms (21) | 9.3 ms (21) | 2.2 ms |
| | 1e4 | 1.9 ms | 61.5 ms (21) | 28.4 ms (21) | 28.5 ms (21) | 20.2 ms (21) | 17.8 ms |
| | 1e5 | 24.9 ms | 2.66 s (86) | 798 ms (86) | 848 ms (89) | 497 ms (89) | 210 ms |
| | 1e6 | 321 ms | — | 8.21 s (86) | 7.99 s (89) | 4.56 s (89) | 2.32 s |
| Rectifier | 1e3 | 0.23 ms | 2.4 ms (16) | 1.2 ms (16) | 1.2 ms (16) | 5.7 ms (16) | 1.5 ms |
| | 1e4 | 2.3 ms | 52.9 ms (31) | 17.9 ms (31) | 18.0 ms (31) | 27.5 ms (31) | 15.8 ms |
| | 1e5 | 23.8 ms | 634 ms (31) | 161 ms (31) | 168 ms (31) | 213 ms (31) | 147 ms |
| | 1e6 | 252 ms | 5.63 s (31) | 1.78 s (31) | 1.87 s (31) | 1.28 s (31) | 1.50 s |
| Ring | 1e3 | 0.62 ms | 9.8 ms (14) | 3.8 ms (14) | 4.2 ms (14) | 8.9 ms (14) | 4.5 ms |
| | 1e4 | 6.1 ms | 879 ms (118) | 252 ms (117) | 215 ms (117) | 161 ms (118) | 40.2 ms |
| Ladder (n = 52, r = 20) | 1e3 | 23.3 ms | 1.38 s (23) | 249 ms (23) | 299 ms (23) | 993 ms (23) | — |
| | 1e4 | 321 ms | 13.7 s (23) | 2.61 s (23) | 2.66 s (23) | 1.90 s (23) | — |
| | 1e5 | 2.53 s | — | 24.9 s (23) | 26.2 s (23) | 16.2 s (23) | — |
| | 1e6 | 25.0 s | — | 246 s in windows of 1e5 (230) | — | — | — |

The ring stops at N = 1e4 because its iterations grow with the span. The
dashes are runs left out for time (the sequential scan) or memory (one
trajectory of the ladder at 1e6 would need about 12 GB); the ladder has
no ngspice deck.

**Time per iteration and where it goes** (selected; the evidence has all).
CPU shares are of thread-seconds. GPU shares are of the CPU residual, the
device's profiled kernels and the transfers, which together cover 0.56 to
1.0 of the wall time (the rest is waiting between launches).

| Circuit, N | Method | Per iteration | Evaluation | LU | Scan | Back-substitution | Transfers |
|---|---|---|---|---|---|---|---|
| Synchronous buck, 1e6 | parallel scan | 98 ms | 17 % | 60 % | 15 % | 8 % | — |
| | GPU | 73 ms | 40 % | 6 % | 2 % | 23 % | 31 % |
| Buck with diode, 1e6 | parallel scan | 96 ms | 17 % | 45 % | 31 % | 8 % | — |
| | GPU | 51 ms | 32 % | 7 % | 7 % | 27 % | 27 % |
| Rectifier, 1e6 | parallel scan | 58 ms | 32 % | 42 % | 20 % | 7 % | — |
| | GPU | 41 ms | 46 % | 4 % | 0 % | 20 % | 29 % |
| Rectifier, 1e3 | parallel scan | 76 µs | 28 % | 40 % | 22 % | 11 % | — |
| | GPU | 353 µs | 25 % | 7 % | 30 % | 28 % | 11 % |
| Ladder, 1e5 | parallel scan | 1.08 s | 4 % | 83 % | 11 % | 2 % | — |
| | GPU | 704 ms | 5 % | 83 % | 5 % | 5 % | 2 % |

On the GPU, "LU" is the `linearize` kernel and "back-substitution" the
replay with the norm. For the small circuits at N = 1e6 the device's own
work is a small part: the CPU's FP64 residual and the PCIe transfers take
59-75 % of an iteration. For the ladder, the kernel with one 52 × 52 LU
per work-item takes 83 %.

**Ensembles** (B variants: C1 and RL each uniform within ±20 %, seeded;
"step, threads" runs the instances step by step on all 8 threads; best of
3 up to B × N = 1e5, one run above):

| Circuit | N | B | Step, threads | Parallel scan | Mixed, parallel | GPU (mixed) |
|---|---|---|---|---|---|---|
| Rectifier | 1e3 | 1 | 0.23 ms | 1.4 ms (16) | 1.3 ms (16) | 5.8 ms (16) |
| | | 64 | 3.7 ms | 43.6 ms (16) | 39.9 ms (16) | 53.8 ms (16) |
| | | 1024 | **59 ms** | 665 ms (16) | 652 ms (16) | 606 ms (16) |
| | | 4096 | **237 ms** | 2.76 s (16) | 2.44 s (16) | 2.18 s (16) |
| | 1e4 | 64 | 71 ms | 880 ms (32) | 783 ms (32) | 885 ms (32) |
| | | 256 | **134 ms** | 3.60 s (32) | 3.21 s (32) | 2.78 s (32) |
| Synchronous buck | 1e3 | 64 | 4.0 ms | 9.7 ms (2) | 14.1 ms (3) | 13.5 ms (3) |
| | | 1024 | **68 ms** | 186 ms (2) | 244 ms (3) | 190 ms (3) |
| | | 4096 | **263 ms** | 688 ms (2) | 965 ms (3) | 686 ms (3) |
| | 1e4 | 256 | **113 ms** | 386 ms (2) | 684 ms (3) | 404 ms (3) |
| Buck with diode | 1e3 | 16 | 1.1 ms | 34.8 ms (21) | 34.9 ms (21) | 30.1 ms (21) |
| | | 256 | 19 ms | 479 ms (21) | 481 ms (21) | 396 ms (21) |
| | | 1024 | **79 ms** | 1.77 s (21) | 1.68 s (21) | 1.15 s (21) |

**The long buck** (`long`): 0.1 s at 20 ns (N = 5e6) in windows of K steps
with the periodic guess (one switching period, 500 steps), against step
by step on a grid with the same Euler steps at the window starts:

| Circuit | K | Step | CPU windows | GPU windows | Windows against step by step |
|---|---|---|---|---|---|
| Synchronous buck | 1e4 | 1.20 s | 1.30 s (535 iterations, 1.07 per window) | 1.06 s (543) | CPU 1.8e-13 V; GPU 1.6e-6 V (0.04 of the SPICE tolerance) |
| | 1e5 | 1.26 s | 0.90 s (54) | 0.97 s (56) | CPU 1.8e-13 V; GPU 5.5e-7 V |
| Buck with diode | 1e4 | 1.62 s | 1.26 s (855, 1.71 per window) | 1.34 s (855) | 4.6e-5 V (0.20 of the tolerance), both |
| | 1e5 | 1.68 s | 1.85 s (138) | 1.43 s (141) | 4.6e-5 V (0.20), both |

In the sweep's run of the same windows (on the grid without the extra
Euler steps) the CPU took 0.85 s and 0.91 s for the synchronous buck:
single runs on this laptop vary by up to 50 %. ngspice needs 1.71 s
(synchronous) and 2.02 s (diode) for 20 ms.

**Crossover points.**

- *The GPU against the same algorithm on the CPU's 8 threads:* the GPU is
  faster from N ≈ 1e4 for the ring, the buck with diode and the ladder,
  and from somewhere between 1e5 and 1e6 for the rectifier; at most 1.8x
  (the buck with diode at 1e6, 4.56 s against 7.99-8.21 s). The synchronous
  buck needs 4-5 iterations in FP32 against 2 in FP64, so the CPU's FP64
  scan stays ahead. In ensembles the GPU passes the CPU scan from about
  B × N = 1e6 for the rectifier and from B = 16 for the buck with diode;
  for the synchronous buck they are level.
- *The trajectory Newton against step by step:* step by step on one
  thread is faster in every single case but one: the synchronous buck at
  N = 1e6, where the parallel scan (2 iterations of a problem that is
  linear once the switches are known) takes 196 ms against 230 ms. In the
  long buck, windows with the periodic guess and step by step are level
  (0.85-1.85 s against 1.20-1.68 s per 0.1 s). For the synchronous buck
  at smaller N step by step is 1.1-2.3x faster than the best trajectory
  run; for the other circuits 5-26x: the trajectory needs 14-118
  iterations, each costs more per point than a whole step (an LU of D,
  r + 1 solves and the compositions), and 8 threads give at most 8x.
- *The GPU against the best CPU alternative:* never ahead. Single cases:
  step by step is 1.3x (synchronous buck, 1e6) to 43x (ladder, 1e3)
  faster. Ensembles: step by step on the threads is 2.6x (synchronous
  buck, B = 4096) to 27x (buck with diode, B = 16) faster. Even without
  its residual and transfers the GPU would stay behind the threads in the
  ensembles (the rectifier at B = 1024: about 28 % of 606 ms against
  59 ms).
- *ngspice:* step by step with the same models is 6-9x faster than
  ngspice on these circuits (ngspice's times include loading the deck).
  The best trajectory run beats ngspice for the synchronous buck at every
  N, and narrowly for the rectifier at 1e3 and 1e6 and the ring at 1e3.
- *Mixed precision on the CPU* gains nothing (within ±10 % of FP64, and
  2x slower where it needs more iterations); it exists for the GPU, whose
  FP64 rate is 1/64 of its FP32 rate on the RTX 3050.

**The two uses of the plan, with these numbers:**

- *A cloud of 1000 variants of an example.* The best measured method is
  step by step with the instances spread over the threads: about 45-80 ns
  per instance and step (the rectifier, B = 1024, N = 1e3, in 59 ms; the
  synchronous buck, B = 256, N = 1e4, in 113 ms; the buck with diode,
  B = 1024, N = 1e3, in 79 ms). 1000 variants of 2 ms of
  the buck at 20 ns (N = 1e5) would take about 4.4 s this way and about
  16 s on the GPU (158 ns per instance and step at B = 256, N = 1e4);
  longer with the diode, whose iterations grow with N (21 at 1e3, 86 at
  1e5). Variants on the event engine were not measured as an ensemble; at
  its single-run speed (G13a.6: the synchronous buck at 26.9x real time on
  one thread), 1000 variants of 2 ms would take about 0.1 s of CPU time.
- *1 s of a buck at 20 ns* (5e7 steps), ten times the 0.1 s above in the
  periodic steady state: step by step about 12 s (synchronous) and 16 s
  (diode); windows on the CPU or the GPU about 9-19 s; ngspice about 85 s
  and 100 s. The event engine runs the same second in 37 ms (synchronous)
  and 103 ms (PWL diode) on one thread (G13a.6): more than 100x faster
  than any of these, with the diode approximated.

So the GPU does not beat the best CPU alternative anywhere in the measured
range, for single circuits, long transients or ensembles. The trajectory
Newton itself pays only where Newton needs one or two iterations: a
circuit that is linear once its switches are known, or a periodic guess.

## Phase 4 (SN-315): conclusions

### Reproduction

From a developer shell (Windows: `vcvars64.bat`) at the repository root,
with the ngspice runtime staged by `python tools/fetch_backends.py`:

```
cmake --preset dev -DSIMNODUS_BUILD_ANALOG_BENCH=ON
cmake --build build/dev
ctest --test-dir build/dev
```

`ctest` then includes `analog-unit`, `analog-ngspice`, the
`session-events` cases (in `engine-ngspice`) and, with the bench option, `analog-trajectory` (its GPU test prints why
it skips when there is no OpenCL GPU). The measurements, from
`build/dev/tests/experiments/analog-engine/`:

| What | Command |
|---|---|
| G13a.6 speed, G13a.7 inventory | `analog-bench speed`; `analog-bench inventory <netlist dir> <out.md> [<out.json>]` (the netlists from `analog-netlist-dump`) |
| G13b.4 speed | `python tests/experiments/analog-engine/baseline.py --build-dir build/dev` with `SIMNODUS_ANALOG_ENGINE=events` |
| G13b.1 with the variable | `python tools/examples_pass.py --build-dir build/dev` with `SIMNODUS_ANALOG_ENGINE=events` |
| G13b.5 soak (10 min) | `engine_tests "soak-events:" soak` |
| OpenCL devices and latency | `analog-trajectory-bench devices devices.json` |
| G13c.1, G13c.2 | `analog-trajectory-bench gate gate.json` (another device: `SIMNODUS_OPENCL_DEVICE=<index>`) |
| The prototype's limits | `analog-trajectory-bench limits limits.json` |
| G13c.3 (about 10 min) | `analog-trajectory-bench scale scale.json <ngspice library> resources/ngspice` |
| The long buck | `analog-trajectory-bench long long.json` |

The Python reference (phase 0) runs from a venv in `build/` with the
packages its README lists. The ensembles' random variants are seeded
(`std::mt19937`, seed 1).

### Errors, by source

| Source | Where it shows | Size |
|---|---|---|
| Numerical, event engine | against analytic solutions and the same PWL model in ngspice (G13a.1-G13a.3, G13a.5) | 1e-13 V to 1e-10 V against formulas and golden states; within 0.06 % of full scale of ngspice outside the edge windows |
| Numerical, trajectory Newton | against step by step with the same discretization (G13c.1, `long`) | ≤ 1.7e-13 V with TIGHT; within the SPICE tolerance otherwise (0.20 of it at most) |
| Numerical, mixed precision | against FP64 (G13c.2) | 1.8e-15 V to 4.4e-10 V on the CPU and the RTX 3050; 1.31e-9 V on the Iris Xe |
| Model | PWL diodes and LEDs against ngspice's exponential ones (G13a.4) | currents tens of percent between the fit's knots (up to 83 % around 1-10 mA); node voltages within tens of millivolts while conducting, up to 0.64 V where leakages set an off node |
| Coupling | the firmware and the circuit (G13b.2, G13b.3) | exact edges: example 10's ripple equal to the formula (0.000 %), a crossing 0.28 ns from the analytic one; averaged edges keep ADR 0091's averaging; the ADC keeps ADR 0092's lag rule |
| Subsampling | the session's output grid | points every output step and on both sides of every input step, so edges and extremes of an RC are points; between points the plot is a straight line, as with ngspice's points. In G13a.3 the edge windows differ by up to the full swing for under 1 ns (edge timing) |

### Limitations and what was not tested

- **Linux.** Nothing of E-13 was built or run on Linux on this laptop.
  The pull request's CI (Ubuntu 24.04, GCC 13.3, ngspice 42) builds the
  engine and the session with warnings as errors and runs `ctest`
  without the bench option: 28/28 passed on `a36f5db`, including
  `analog-unit`, `analog-ngspice` and the `session-events` cases. The
  speeds, `examples_pass.py` with the variable and the soak ran only on
  Windows. The trajectory library and its tests are not built on Linux;
  they passed a GCC 14 front-end check with the CI's warning flags (the
  bare-metal compiler, with stub thread headers).
- **The event engine** covers slice 1 only (54 of 75 examples); it was not
  run as an ensemble, and only on examples, not on student circuits.
- **GPUs.** One discrete (RTX 3050 Laptop, WDDM) and one integrated (Iris
  Xe) GPU on Windows; no AMD, no Linux driver, no TCC mode, no desktop GPU
  with more FP64. The design is one of several: one work-item per point
  (no cooperative LU for larger n), the residual on the CPU, pageable host
  memory, buffers allocated per solve, no overlap of transfers and
  kernels. Removing the CPU residual and the transfers alone would cut at
  most 59-75 % of an iteration at N = 1e6 (2.4-4x); the gap to step by
  step on the threads is 2.6-27x in the ensembles.
- **ngspice** was compared on single cases only, with its own adaptive
  step bounded by h; its times include loading the deck.
- **Ensembles** vary C1 and RL only. The cloud of 1000 variants and the
  1 s buck are extrapolated from measured runs (B up to 4096, 0.1 s of the
  buck), as stated next to each number.
- **Timing spread.** Single runs on this laptop vary by up to 50 % (turbo
  and temperature); most small cases are the best of several runs, the
  largest ones a single run.

### Decision DE13: the proposal

The owner accepted (A), (B) and (C) on 2026-12-03;
[ADR 0111](../decisions/0111-own-event-driven-analog-engine.md) records the
decision and how (B) is built.

- **(A) Keep the event engine as an experimental option: yes.** G13a and
  G13b are met: on the examples with a board it runs 14.6-20.8x real
  time with exact edges, 3.3-3.5x the faster ngspice configuration, and
  analog-only examples 3.1-6.4x faster than ngspice (G13b.4). It stays behind
  `SIMNODUS_ANALOG_ENGINE=events`, with ngspice as the default and the
  fallback. The next element kinds by coverage gain (the inventory): the
  tanh ramp in the session (unblocks 75); products of two unknowns (14
  examples; 17 and 72 alone); bipolar transistors (4; 04 alone); other
  nonlinear behavioral sources (5, among them 31's `floor`); MOSFETs (3);
  current-controlled switches and vendor subcircuits (1 each).
- **(B) Exact edges by default when the event engine runs: yes.** They
  cost 13-24 % against averaged edges and remain 3.3x or more the faster
  ngspice configuration, and the waveform is the one the formula gives.
- **(C) The GPU line: stop.** No region of the measured range where the
  GPU beats the best CPU alternative (G13c.3), and the second use of the
  plan (1 s of a buck) is served 100x better by the event engine. The
  trajectory library stays as research code behind the bench option; it
  shows where a time-parallel Newton pays (problems linear once the
  switches are known, periodic guesses), should that come back.
