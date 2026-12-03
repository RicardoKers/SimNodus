# E-13: own analog engine — results

Plan and gates: [E-13-plan.md](E-13-plan.md). This report grows with the
work; a gate is marked met only with its numbers here.

## Status

Updated 2026-12-02. Branch `experiment/e13-analog-engine`.

- Done: the plan (gates recorded before any engine code); the owner's
  prototype translated to English; phase 0 (SN-311): the reference rerun in
  a venv, golden data, the coverage inventory, the speed baseline.
- Next: phase 1 (SN-312): Eigen in `third_party/eigen`, then `src/analog/`.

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
