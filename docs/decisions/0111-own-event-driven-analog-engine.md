# ADR 0111: SimNodus's own event-driven analog engine, as an experimental option

Date: 2026-12-03. Status: **accepted** (decision DE13, the owner, 2026-12-03:
A, B and C, after his manual test of the draft pull request).

## Context

Every analog circuit runs on ngspice. With a board in the circuit, the
coupling costs most of the speed: on examples 10, 13 and 14 ngspice runs
3.6-4.6x real time with exact edges (ADR 0093) and 4.4-6.0x with averaged
edges (ADR 0091), while the board alone could run more than 20x. The
owner's prototype suggested that an engine built for piecewise-linear
circuits (exact solutions between events, events at switch and diode
changes, edges from the firmware at their instants) could be much faster
and exact for the circuits students build.

Experiment E-13 ([plan](../experiments/E-13-plan.md),
[results](../experiments/E-13-results.md)) recorded its gates before any
engine code:

- **G13a (the engine core, `src/analog/`): met.** Analytic cases within
  1e-13 V; the same PWL model in ngspice within 0.06 % of full scale; the
  prototype's golden states within 1e-10; 26.9x real time on the
  synchronous buck (limit 20x) and 9.7x with the PWL diode (limit 3x).
  Diode and LED currents are approximate (tens of percent between the
  fit's knots; node voltages within tens of millivolts).
- **G13b (the engine in the session, with the emulator): met** (measured
  on Windows; the Linux `ctest` passes on the pull request's CI).
  54 of the 75 examples run on it; the others fall back to ngspice with an
  Info note. With exact edges, examples 10, 13 and 14 run 20.8x, 19.2x and
  14.6x real time (3.3-3.5x the faster ngspice configuration); the RC
  ripple of example 10 equals the formula (0.000 %); a button's crossing
  reaches the firmware within 0.3 ns; 10 minutes flat in memory.
- **G13c (the trajectory Newton and the GPU, research only):** G13c.1 met;
  G13c.2 met on the CPU and the RTX 3050, exceeded on the Intel Iris Xe
  for one case (1.31e-9 V against 1e-9 V); G13c.3 measured: the GPU does
  not beat the best CPU alternative anywhere in the measured range (N from
  1e3 to 1e6, B from 1 to 4096). Step by step on the CPU is 1.3-43x faster
  for single circuits and, on its threads, 2.6-27x for ensembles. 1 s of a
  buck at 20 ns takes 12-16 s step by step, 85-100 s in ngspice and
  37-103 ms on the event engine.

## Decision

The owner accepted all three on 2026-12-03.

- **(A) Keep the event engine as an experimental option.** `src/analog/`
  and `src/sim/events_session.cpp` go into the product behind
  `SIMNODUS_ANALOG_ENGINE=events`; ngspice stays the default and the
  fallback for every circuit the engine refuses. The run's note keeps
  saying "SimNodus events (experimental)" and which approximations were
  used. The next element kinds, in order of coverage gain (the
  inventory): the optional tanh ramp in the session (example 75);
  products of two unknowns (logic gates, motors; 14 examples, 17 and 72
  alone); bipolar transistors (4; 04 alone); other nonlinear behavioral
  sources (5, among them 31's `floor`); MOSFETs (3); current-controlled
  switches and vendor subcircuits (1 each).
- **(B) Exact edges by default when the event engine runs.** They cost the
  engine 13-24 % against averaged edges (still 3.3x or more the faster
  ngspice configuration) and give the waveform the formula predicts, with
  no averaging artifact. As built (SN-316): while the event engine is asked
  for, interactive runs take exact edges whatever the project's setting
  says (`sim::uses_exact_edges`), and so does the ngspice run of a circuit
  the engine refuses, since the boards are set up before the engine is
  chosen. The run's note says so. The setting keeps its meaning for
  ngspice without the variable.
- **(C) Stop the GPU line.** The trajectory library and its OpenCL bench
  stay as research code under `tests/experiments/analog-engine/` (built
  only with `SIMNODUS_BUILD_ANALOG_BENCH`); no GPU code enters the engine
  or the application.

## Alternatives

- **ngspice only.** Simpler, one engine to maintain, but the board-in-the
  -circuit examples stay at 4-6x real time and edges stay approximate or
  slow.
- **Replace ngspice.** Slice 1 covers 54 of 75 examples; transistors,
  behavioral logic and vendor models are outside it. Not possible now.
- **Continue the GPU line.** The measurements give it no region of use for
  the examples' circuits on this hardware (G13c.3); it would need much
  larger circuits or ensembles, a cooperative LU per point and a device
  with low launch latency, none of which the classroom has.

## Consequences

- A second analog path to maintain, with its own tests (`analog-unit`,
  `analog-ngspice`, `session-events`), and the Eigen 3.4.0 dependency
  (MPL-2.0, file-level; `EIGEN_MPL2_ONLY`).
- The session gains an engine choice; the ngspice path is unchanged except
  for two functions moved into shared code.
- The user guides would describe the option and its approximations once it
  is offered in the interface (not part of this ADR). Since SN-319
  (2026-12-03) it is: Simulate > Event-Driven Analog Engine (Experimental),
  an application setting that reaches the engine process in the run request;
  the variable still chooses for the command line and scripts.
- Merged into `main` on 2026-12-03 at the owner's word (pull request
  #351), before the freeze of 2026-12-15.
- With the variable set, the "Exact microcontroller edges" setting no
  longer changes a run; without it, nothing changes.

## Revisit criteria

- (A) Once the next kinds cover most examples and a term of classroom use
  shows no difference that matters, consider making the engine the
  default for the circuits it supports.
- (C) Revisit the GPU only if SimNodus needs ensembles of circuits far
  larger than the examples (hundreds of unknowns) or long transients that
  the step-by-step solver cannot run fast enough; start from the G13c.3
  numbers.

Tasks SN-311..SN-316; experiment E-13.
