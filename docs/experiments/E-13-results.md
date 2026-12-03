# E-13: own analog engine — results

Plan and gates: [E-13-plan.md](E-13-plan.md). This report grows with the
work; a gate is marked met only with its numbers here.

## Status

Updated 2026-12-03. Branch `experiment/e13-analog-engine`.

- Done: the plan (gates recorded before any engine code); the owner's
  prototype translated to English; phase 0 (SN-311); phase 1 (SN-312):
  `src/analog/`, `analog-unit`, `analog-ngspice`, `analog-bench`; phase 2
  (SN-313): `src/sim/events_session.cpp`.
- **G13a met**: every item with a limit passes (G13a.1-G13a.3, G13a.5,
  G13a.6); G13a.4 and G13a.7 are reported. Numbers below.
- Phase 2 (SN-313): the engine in the session behind
  `SIMNODUS_ANALOG_ENGINE=events`. **G13b met** on Windows (G13b.1-G13b.5);
  the Linux half of G13b.1 is the pull request's CI.
- Next: phase 3 (SN-314), the trajectory Newton in C++ and the GPU.

## Environment

The owner's laptop: Intel Core i7-11370H (4 cores, 8 threads, 3.3 GHz),
31.8 GB RAM, Windows 11 Home 10.0.26300; NVIDIA GeForce RTX 3050 Laptop
(4 GB, driver 32.0.16.2140) and Intel Iris Xe (driver 31.0.101.4502), with
`OpenCL.dll` present. MSVC 14.51 (Visual Studio 18 Build Tools), Ninja,
Release, Qt 6.11.1; ngspice-47 (the shared library SimNodus ships). The
Python reference: Python 3.11.9, NumPy 2.4.6, numba 0.68.1, in a venv in
`build/` (nothing installed on the system).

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
| G13b.1 without the variable | complete `ctest` as before | 28/28 (Windows); Linux on the pull request's CI | met (Windows) |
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
idle machine. The ngspice columns are phase 0's.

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
