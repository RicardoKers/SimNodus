# E-13: own analog engine — exact events driven by the firmware, and time-parallel Newton — plan

Date: 2026-12-02. Tasks: SN-311..SN-315 in the [backlog](../planning/BACKLOG.md).
Status: **approved by the owner on 2026-12-02** in the terms of his request
(an isolated branch, a draft pull request, no merge, no release).
The criteria below are recorded before any engine code, as for
[E-10](E-10-plan.md) and [E-12](E-12-plan.md), and are not relaxed after a
run: a failed criterion is recorded with its explanation and leads to a
decision. The phase 0 coverage inventory may refine the *scope* (which
element kinds come first), never a criterion.

## Question

Can SimNodus simulate the piecewise-linear circuits of its examples with
**exact solutions between events** (matrix exponential of each linear
topology, events located on the exact trajectory, the firmware's edges
applied at their exact times), fast enough that exact edges stop costing
speed, with a measured and labeled error against ngspice? And, as research
beside it: does a **Newton iteration over the whole trajectory** solved by a
parallel scan (on the CPU threads and on a GPU through OpenCL) beat the best
sequential CPU solver anywhere SimNodus would use it?

## Why now

- Exact microcontroller edges cost speed (ADR 0093): 0.2x real time with a
  10 µs step and a 10 kHz PWM; examples 10, 13 and 14 fall from 2.7-2.9x to
  0.8-1.5x when the setting is on.
- G11b of E-11 failed (example 64 at 0.48x after SN-278); examples 23 and 26
  are slow because of behavioral sources.
- The note in `CURRENT.md` that a GPU would not help the step-by-step solver
  is right: the matrices are tiny. The gain must come from changing the axis
  of parallelism (time instead of the matrix), or from not stepping at all
  between events.

## Starting material

The owner's prototype (Python/NumPy/numba, MIT), translated to English in
[`tests/experiments/analog-engine/reference/`](../../tests/experiments/analog-engine/reference/README.md).
Its measurements (2.3 GHz cloud Xeon; the GPU only estimated):

| Case | n / r | Steps N | Result |
|---|---|---|---|
| Half-wave rectifier (10 V, 50 Hz, Rs 1 Ω, C 100 µF, RL 1 kΩ, diode IS 1e-14, N 1), 0.1 s | 4 / 1 | 20 000 | trajectory Newton: 32 iterations (31 with SPICE tolerance); 9e-14 V from step-by-step; 0.05 mV from ngspice-42 at 9.25 V peak |
| Synchronous buck 100 kHz (Vin 12 V, L 100 µH, C 100 µF, RL 5 Ω, RON 0.05 Ω, ROFF 1 MΩ, duty 0.5), 2 ms, h = 20 ns | 5 / 2 | 100 000 | 3 iterations in FP64; 8 with LU and scan in FP32 and the residual in FP64 |
| Buck with diode (the same, diode IS 1e-14), BDF2 + homotopy, SPICE tolerance, h = 20 ns | 5 / 2 | 100 000 | 86 iterations (per stage 2/27/31/24/2); 3.2 mV and 3.4 mA from ngspice; final Vout 5.3864 V against 5.3852 V |
| CMOS ring, 5 stages (VDD 1.8 V, β 200 µA/V², Vt 0.45 V, λ 0.05, 20 fF), 5 ns | 7 / 5 | 2 500 | 32 iterations; period 1.804 ns, as ngspice |
| Chua's circuit | 4 / 3 | — | 4-6 iterations up to 2 ms, 94 at 10 ms, diverges at 20 ms |
| Event engine (numba), buck 100 kHz, 1 s, duty per period 0.5 + 0.2·sin(2π·10·t) | — | 200 000 intervals | synchronous: 40x real time (0.125 µs per interval); PWL diode (Vf 0.8 V, Ron 0.015 Ω, Goff 1e-9 S): 3.1x with 12 samples per interval, 0.77x with 48 |
| Compiled step-by-step (numba, TRAP, 20 ns) | — | — | 0.31-0.37 µs per step, 0.054x real time |
| ngspice-42 (KLU, trapezoidal), buck with diode, 2 ms | — | — | 230 ms (104 610 points, 214 218 iterations), about 0.009x |

Tolerances of the prototype: TIGHT (reltol 1e-9, vntol 1e-9, abstol 1e-12)
and SPICE (1e-3, 1e-6, 1e-12).

Lessons already learned, not to be repeated:

1. SPICE junction limiting (pnjlim) slows the trajectory Newton: the
   convergence front moves about one step per iteration. The safeguard
   belongs in the model: an exponential with a linear extension above
   40·N·Vt.
2. The trapezoidal rule rings under natural switching (a diode in DCM): the
   step-by-step solution itself alternates the switching node between 3 V
   and 14 V, and the global Newton cannot converge to that. BDF2 (Gear)
   converges, as in ADR 0087.
3. Algebraic projection, Armijo line search and extra capacitance at the
   switching node did not help. A gshunt homotopy did (247 → 86 iterations).
4. Mixed precision works: LU and scan in FP32 with the residual in FP64
   converge to the FP64 solution (differences of 1e-13 to 1e-16 V).
5. Warm starts help little when a change moves the DCM stretches. Windows
   of 100 µs in periodic steady state cost 2 iterations; transition windows
   up to 111.
6. Oscillators cost about 10 iterations per period, and chaos diverges: the
   trajectory Newton is not for autonomous circuits.
7. In the event engine with diodes, the dominant cost is searching for
   natural events by sampling inside each interval: root exclusion must be
   smarter.

## Rules of the experiment

- **Branch and pull request.** `experiment/e13-analog-engine` from an
  up-to-date `main`; commits per work package; a **draft** pull request so CI
  builds and tests on Windows and Linux. **No merge**, no release, zip,
  installer or preview. `main` and the freeze of 2026-12-15 stay untouched:
  with the environment variable off, the product behaves exactly as before.
- **Selection** only through `SIMNODUS_ANALOG_ENGINE=events` (default
  `ngspice`): no interface or project format change; only what is necessary
  in the engine protocol.
- **Dependencies.** Eigen 3.4.0 (header-only, MPL-2.0) in `third_party/eigen`:
  only the headers used and `COPYING.MPL2`, `EIGEN_MPL2_ONLY` defined,
  included as SYSTEM, recorded in `docs/research/DEPENDENCIES.md` and the
  licence notes. OpenCL: the Khronos headers (Apache-2.0) in `third_party`,
  `OpenCL.dll`/`libOpenCL.so` loaded at run time, nothing linked; kernels
  compiled by the driver. No CUDA toolkit, nothing GPL. No GPU code in
  `simnodus-engine` or the application in this experiment. Nothing is
  installed on the system; Python packages only in a venv under `build/`.
- **Conventions.** Repository content in English; C++20; `src/` Qt-free;
  warnings as errors on MSVC and GCC; the repository's copyright and SPDX
  header; tests registered with `tests/unit/test_support.hpp`. No change to
  the user guides or the interface.
- **Failure.** If the engine fails during a run, the run stops with a clear
  message; it never falls back to ngspice silently in the middle of a run.
- **Stop and ask the owner** only if a gate fails in a way that changes the
  direction of the experiment, a criterion would have to change, or
  something needs software installed on the system. If G13a fails, phase 2
  is not done; phase 3 may go on.
- **Continuity.** `E-13-results.md` starts with a "Status" section (what is
  done, the next step) so another session can continue.

## Design (phase 1)

A new Qt-free library `src/analog/` (`simnodus::analog`).

**Input.** The `netlist::Netlist` the session sends to ngspice today, with
its `.model` lines, read through a minimal SPICE deck reader that also reads
the prototype's `.cir` files and synthetic cases. Both give one intermediate
form (elements, nodes, values, source waveforms, models, B-source expression
trees).

**Element scope, slice 1.**

- *Exact:* R; linear C and L with `IC=`; K (mutual inductance) if an example
  uses it; independent V and I sources (DC, PULSE, SIN, PWL); E and G with a
  constant gain; F and H; S with an SW model (VT, VH, RON, ROFF, hysteresis).
  B sources whose expression is affine in the unknowns with coefficients
  that depend only on parameters (nodes fixed by external or control
  sources), such as the pin driver `I=V(ext_i)-V(ext_g)*(V(p)-V(g))` and the
  potentiometer; and piecewise-linear B sources (max, min, abs, comparisons,
  `?:`), such as the ideal diode, the library's op-amp and the three-phase
  bridge's body diodes.
- *Approximate, always labeled:* diodes and LEDs (element D) as PWL of 3 to 5
  segments fitted to the exponential model (IS, N, RS) over a current range,
  with a breakdown segment when BV is given. The fit and its maximum voltage
  error per current range are documented. CJO and TT are left out, and the
  run says so.
- *Optional, off by default, counted apart in the coverage:* `tanh` (and the
  sigmoid `0.5*(1+tanh(k*x))`) of an affine argument replaced by a saturated
  3-segment ramp with the same slope at the centre. `asin(sin(x))` is a
  triangle wave, exact.
- *Not supported in slice 1:* Q, M, J, vendor X subcircuits, A (XSPICE),
  products of two unknowns (the BLDC's back-EMF) and nonlinear functions of
  unknowns outside this list. The engine refuses such a circuit with a
  readable list: element, component, reason.

**Formulation.** MNA as E x′ + A(m,u) x = b(t,m,u), E = P S Pᵀ, m the modes
of the PWL elements and switches, u piecewise-constant parameters. Each
combination of m with the part of u that enters the matrix is a topology. A
push-pull MCU pin has the same conductance high and low (1/40 S), so a PWM
edge changes only b and creates no new topology.

**Reduction per topology.** The algebraic part is eliminated by a Schur
complement after a rank-revealing decomposition, with an index-1 check. The
common index-2 cases are handled: capacitors whose voltage is imposed by
ideal sources (a capacitor straight across a source, capacitor loops) and
inductors in a cutset with a current source or in series. State jumps at such
reconfigurations conserve charge and flux. Anything else is "not supported".

**Exact flow.** Modal form (eigenvalues and eigenvectors, real form with 2×2
blocks), with the conditioning of the eigenvector matrix checked; when it is
poor, the matrix exponential by scaling and squaring (Higham). Time-varying
sources enter through state augmentation (an exosystem generating ramps and
sines) so the flow stays exact. A zero eigenvalue uses φ₁(z) = (eᶻ − 1)/z.

**Stiffness.** The library has 1 mΩ (the Blue Pill's ground ties), RON
0.01 Ω, 100 MΩ and 1 GΩ (pins and inputs), ROFF 1e15 Ω and 1 TΩ. Matrices are
scaled, solutions refined iteratively, and modes faster than about 1 ps are
treated as algebraic (singular perturbation); the choice is documented and
validated against ngspice with a test circuit that combines all of these
values.

**Events.** Event functions are affine in the state: diode current and
voltage, a switch's control voltage with hysteresis, the Schmitt thresholds
of MCU inputs, the arguments of max, min and abs. Root exclusion with
derivative bounds from the modal form skips stretches where no root is
possible; then bracketing and refinement to 1 ps or better. Simultaneous
events are applied together. Mode consistency at an event comes from a
complementarity-like iteration with cycle detection and a deterministic tie
break. Against Zeno behaviour, a diagnostic, never an endless loop.

**Performance.** A bounded topology cache (LRU) with hit counts,
precomputation per topology, no allocation in the hot loop.

**Output.** Samples on a fixed grid (the run's maximum step) plus the event
instants with the values on both sides, under ngspice's vector names (nodes,
`#branch`, current probes), so the session and the analyzer see no change.

**API for the session.** `analog::CircuitEngine`, in the pattern of
`McuBackend`, with time in integer nanoseconds (and double offsets inside an
interval): inputs by index, `advance_to(t)` returning the natural events
with their exact times, reading vectors, and changing values during a run
(the topology is recompiled and the run continues from the present state).
Only the event engine implements it now; an ngspice adapter waits for the
decision.

**Validation tools.** An exporter of an "equivalent PWL netlist" for ngspice,
with every approximation written as a B source; and the deck reader above.

**Bench.** `tests/experiments/analog-engine/`, behind the CMake option
`SIMNODUS_BUILD_ANALOG_BENCH` (off by default). The library and the unit
tests (`analog-unit`, `analog-ngspice`) always build.

## Work packages

| # | Package | Done when |
|---|---|---|
| 0 | SN-311: the reference in Python (translated, run in a venv, reproducing the table above); golden data in `tests/experiments/analog-engine/golden/` (a few hundred kB, no Python needed by the C++ tests); the coverage inventory of every `examples/*/*.snx` (per example and per element kind, ordered by coverage gain); the baseline on the owner's laptop | Recorded in the results |
| 1 | SN-312: `src/analog/`: deck reader, expression classifier, MNA with modes, reduction per topology, exact flow, events, the PWL diode fit, the PWL netlist exporter, `CircuitEngine`; tests `analog-unit` and `analog-ngspice`; the bench | → **G13a** |
| 2 | SN-313: the engine in the session behind `SIMNODUS_ANALOG_ENGINE=events`, coupled with the own emulator | → **G13b** |
| 3 | SN-314: trajectory Newton in C++ (sequential stepping, sequential scan, parallel CPU scan), mixed precision, OpenCL, ensembles | → **G13c** |
| 4 | SN-315: results report, evidence, proposal DE13 (ADR 0111 as "proposed" only if adoption is recommended) | Owner's decision |

## Gate G13a — the event engine core (predeclared)

| ID | Criterion |
|---|---|
| G13a.1 | **Analytic accuracy.** RC of 1 kΩ and 1 µF with a 0 → 3.3 V step, and an underdamped series RLC: maximum error 1e-9 V over 10 ms sampled every 1 µs. Time of the RC's 1.83 V crossing: maximum error 1 ps against the formula |
| G13a.2 | **Structural cases**, each with an analytic or ngspice reference: a capacitor across an ideal source, capacitors in parallel, a capacitor loop, inductors in series, an inductor with a current source, a switch opening an inductor's path with a freewheeling diode (consistent mode at the same instant), simultaneous events, and the extreme-values circuit |
| G13a.3 | **The same model in ngspice.** The equivalent PWL netlist, Gear, reltol 1e-6, vntol 1e-9, abstol 1e-12 and a maximum step of at most T/1000. Cases: RC with PULSE, rectifier with the PWL diode, synchronous buck and buck with the PWL diode (the prototype's parameters), a saturating op-amp, the potentiometer with control changes, and the pin driver with edges at given times. Maximum deviation 0.1 % of full scale outside windows of ±1 µs around the discontinuities; the deviation inside them is reported too. If ngspice cannot run a case, an independent fine-step reference is used and the report says so |
| G13a.4 | **Model error, apart from the numerical error** (as `QUALITY.md` asks): the same circuits with ngspice's exponential diodes and LEDs. No pass limit; the error is reported per current range |
| G13a.5 | **Agreement with the prototype.** States at the edges equal the golden data: within 1e-9 V and 1e-9 A for the synchronous buck; within 1e-6 for the buck with diode, because of the reference's own event-time precision |
| G13a.6 | **Speed** (one thread, Release, the owner's laptop). Synchronous buck for 1 s with a duty per period as in `bench_events.py`, with samples every 10 µs on two vectors: at least 20x real time. Buck with the PWL diode: at least 3x. The exact numbers are reported too |
| G13a.7 | The coverage inventory redone with the real engine; no pass limit |

## Gate G13b — the engine in the session, with the emulator (predeclared)

Behaviour: with the variable on and a supported circuit, the interactive and
transient modes use the new engine; otherwise ngspice runs, with an Info
diagnostic listing what prevented it. The run's note says "Analog engine:
SimNodus events (experimental)" and which approximations were used. The
session's rings, `latest_`, controls (bounce, slew, detents), pacing against
the clock, pause, `pause_at` and stop, value changes while running, serial
links and digital devices' outputs are reused; the initial-condition
semantics of the ngspice path (`segment_deck`) are replicated exactly. The
ngspice path is not refactored beyond extracting shared functions; it stays
identical. Coupling keeps the semantics of ADRs 0085, 0091, 0092, 0093 and
0102: exact edges are native through `drive_changes` and `drives_at` (the
engine never advances past what the firmware has run); Schmitt crossings of
inputs are located as events and delivered with an exact `changed_ns`;
`set_analog` goes at the accepted points with the lag rule of ADR 0092; a
board that does not report edges ahead uses the average.

| ID | Criterion |
|---|---|
| G13b.1 | Without the variable, the complete `ctest` passes as before (Windows locally; Linux on the pull request's CI). With the variable, supported examples run on the new engine and the others fall back to ngspice with the diagnostic. One run of `tools/examples_pass.py` with the variable on: no new failure |
| G13b.2 | **Waveforms.** Example 10: the RC ripple read from the points is 0.805 V, the formula of ADRs 0091 and 0093, within 0.5 %, with no intermediate points at the edges at the default 100 µs output step. Example 13: the RC's mean equals duty × 3.3 V within 0.5 %. Example 14: the ADC codes equal those of the ngspice path (±1 LSB) at the same potentiometer positions |
| G13b.3 | **Inputs.** Button with RC (example 11, no bounce): `changed_ns` equals the analytic threshold crossing within 1 ns; the delay to the firmware stays up to Q |
| G13b.4 | **Speed** (speed 0, 2 s, median of 3) on examples 10, 13 and 14: the new engine with exact edges is at least as fast as the faster of the two ngspice configurations of the baseline, and at least 0.8 × the ceiling of the board alone |
| G13b.5 | **Stability.** 10 minutes of example 13 at speed 1 without memory growth (RSS stable within ±5 MB), with pause, resume and stop working |

## Gate G13c — trajectory Newton and the GPU (predeclared)

Research only: library and bench, no session integration. It may start after
G13a and does not depend on phase 2.

| ID | Criterion |
|---|---|
| G13c.1 | Reproduces the prototype within ±10 % in iterations: rectifier 31 to 32 (N = 20 000), synchronous buck 3 (N = 1e5), buck with diode with BDF2 and homotopy 86 to 88 (N = 1e5), ring 32 (N = 2 500). The difference from step-by-step with the same discretization stays within the tolerance used (with TIGHT, at most 1e-9 V) |
| G13c.2 | Mixed precision converges to the FP64 solution (within 1e-9 V with TIGHT) in at most 3× the FP64 iterations |
| G13c.3 | **Measurements, no pass limit.** Total time and time per iteration, split into evaluation, LU, scan, back-substitution and transfers. N from 1e3 to 1e6 and B from 1 to 4096, in the combinations that fit in memory (with windows). Compare C++ step-by-step, the CPU scan, the GPU and, for single cases, ngspice. Find the crossover points. The conclusion says, with numbers, whether and where the GPU beats the best CPU alternative, and what that would mean for two uses: a cloud of 1000 variants of an example, and a 1 s transient of a buck at 20 ns |

If the machine has no OpenCL platform with a GPU, that is recorded and the
rest is concluded. Phase 3's mathematics are those of the prototype's
README (trapezoidal/backward Euler and variable-step BDF2 recurrences, the
associative composition (M_b, c_b) ∘ (M_a, c_a) = (M_b M_a, M_b c_a + c_b),
gshunt homotopy 10 → 0.1 → 1e-3 → 1e-6 → 0 S, smooth models without
pnjlim, SPICE convergence at every step); the solver has three modes
(sequential stepping, sequential trajectory Newton, parallel CPU scan with
all threads and a blocked scan), windows of K steps, FP32 Jacobian/LU/scan
with an FP64 residual, and OpenCL kernels for the Jacobian, batched LU,
blocked scan with look-back, back-substitution and the convergence norm. The
enqueue latency on Windows (WDDM) is measured. Ensembles run B instances of
one topology with different parameters in one call. Circuits: the
prototype's (rectifier, synchronous buck, buck with diode in DCM, ring,
Chua) and a synthetic medium one (n ≈ 50, r ≈ 20: an RC/RLC ladder with
diodes).

## Baseline (phase 0, the owner's laptop)

Release build, `simnodus-cli`, speed 0, 2 s simulated, median of 3 with the
spread. Examples 02, 05, 06, 10, 13 and 14 with ngspice, with averaged edges
and with exact edges, and the board alone (the example's firmware without
the circuit) as the emulator's ceiling. CPU, memory, GPU and versions are
recorded.

## Outcomes (decision DE13)

The report proposes, with numbers:

- **(A)** keep the event engine as an experimental option, with the next
  element kinds in order of coverage gain;
- **(B)** exact edges by default whenever the event engine runs;
- **(C)** continue or stop the GPU line.

ADR 0111 is written as "proposed" only if adoption is recommended (0109 is
reserved for DE9).

## Risks

1. **Numerical range.** Conductances from 1e-15 S to 1000 S in one matrix:
   scaling, iterative refinement and the singular-perturbation threshold are
   there for it, and the extreme-values circuit tests it.
2. **Index-2 structures** the reduction does not recognize: refused with a
   readable reason, never solved wrongly.
3. **Event chattering** (a diode at its threshold with a stiff loop): cycle
   detection and the Zeno diagnostic stop the run instead of hanging.
4. **Coverage.** The examples may depend on elements outside slice 1 (MOS
   and bipolar transistors, behavioral logic): the inventory says how much,
   and decision A orders the next kinds by gain.
5. **Coupling.** The firmware and the circuit must keep running in parallel
   (the circuit one window behind) or exact edges lose what the engine wins.

## References

- ADRs 0080, 0085, 0087, 0091, 0092, 0093, 0101 and 0102;
  [E-11 results](E-11-results.md); [CURRENT.md](../planning/CURRENT.md);
  [QUALITY.md](../development/QUALITY.md).
- SIMPLIS (Transim): event-driven simulation of piecewise-linear systems.
- Plexim, "How PLECS Works": switched state-space models.
- N. J. Higham, "The Scaling and Squaring Method for the Matrix Exponential
  Revisited", SIAM J. Matrix Anal. Appl., 2005.
- Lim et al., "DEER: Parallelizing Non-Linear Sequential Models over the
  Sequence Length", ICLR 2024; Gonzalez et al., NeurIPS 2024 and 2025;
  Iacob, Razavi and Särkkä, "A Parallel-in-Time Newton's Method-Based ODE
  Solver", 2025.
- G. E. Blelloch, "Prefix Sums and Their Applications", 1990; D. Merrill and
  M. Garland, "Single-pass Parallel Prefix Scan with Decoupled Look-back",
  2016.
