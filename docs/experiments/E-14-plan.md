# E-14: the event engine beyond piecewise-linear parts — logic as events, transistors as PWL, products of unknowns — plan

Date: 2026-12-03. Tasks: SN-320..SN-324 in the
[backlog](../planning/BACKLOG.md).
Status: **approved by the owner on 2026-12-03**, with the three points he
was asked about (a phase merged at his word once its gate is met; the error
limits below; the schedule across the year's end) and one addition of his:
new examples, as many as needed, to compare and test the engine against
ngspice (see "Comparison examples and tool").
The criteria below are recorded before any engine code, as for
[E-13](E-13-plan.md), and are not relaxed after a run: a failed criterion is
recorded with its explanation and leads to a decision. Phase 0 may refine
the *scope* (which examples belong to which phase), never a criterion.

## Question

Can SimNodus's event engine (E-13, [ADR 0111](../decisions/0111-own-event-driven-analog-engine.md))
run the circuits that still go to ngspice — logic gates and chips, the 555,
bipolar and MOS transistors, and products of voltages and currents — with
every approximation labeled and measured against ngspice, and without
losing the speed that justified it, before the freeze of 2027-01-29?

## Why now

- The owner's request of 2026-12-03: the freeze moved to 2027-01-29 to work
  on the analog engine (BJT, MOSFET, multiplication of voltage and current).
  Classes start in mid-February with theory; simulations begin in March.
- Since SN-319 the engine is one click away (Simulate > Event-Driven Analog
  Engine), so students and the owner will meet its limits: 21 of the 75
  examples still fall back to ngspice.
- What blocks them (E-13 results, G13a.7 and G13b.1):

| Example | What the engine refuses |
|---|---|
| 17, 21, 23, 32, 37, 72 | products of two unknowns in the logic models (2 to 32 each) |
| 75 | `tanh` of an unknown (the optional ramp, off in the session) |
| 34 (555) | products of two unknowns (6) |
| 04, 74 | bipolar transistors (1, 2) |
| 35 | vendor subcircuit (X) with bipolar transistors |
| 63 | a bipolar transistor and `pwl` of an unknown |
| 42 | a MOSFET and `ddt` |
| 43 | current-controlled switches (W), a MOSFET, products |
| 62 | a MOSFET, `exp` of unknowns, products, a division by an unknown |
| 41, 64, 65 | products and `sin`/`cos`/`floor` of unknowns (motors, encoder) |
| 22, 36 | one product each (a regulator, a sensor) |
| 31 | `floor` of unknowns (the ADC and DAC codes) |

Diode-capacitor voltage multipliers already run on the engine (diodes as
PWL); "multiplication" here means products of two unknowns.

## Rules of the experiment

- **ngspice stays the default** of the classroom release, and the event
  engine stays experimental through 1.0. With the menu option off, the
  product behaves exactly as before: the ngspice path and the parts' SPICE
  models do not change, and `ctest` passes as before.
- **Branches and merges.** One branch per phase from an up-to-date `main`,
  with a pull request so CI builds and tests on Windows and Linux. Unlike
  E-13, a phase whose gate is met is merged at the owner's word, so it
  reaches the releases before the freeze. A phase whose gate fails is not
  merged.
- **Labels.** Every approximation is named in the run's Messages note, as
  the diodes are today ("U1: 74HC00 as a digital element, 7 ns delay").
- **Library.** A part may gain an optional event model next to its SPICE
  model (a library format addition, documented; no project format change).
- **Dependencies.** None new. Nothing GPL, nothing installed on the system.
- **Conventions.** As in E-13: English, C++20, `src/` Qt-free, warnings as
  errors on MSVC and GCC, the tests registered in the test support.
- **Stop and ask** if a gate fails in a way that changes the direction, a
  criterion would have to change, or the schedule threatens the freeze.
- **Continuity.** `E-14-results.md` starts with a "Status" section.

## Comparison examples and tool

The owner's addition of 2026-12-03. Every gate below is checked on circuits
anyone can open in SimNodus and run on both engines, not only in unit
tests.

- **`tools/compare_engines.py`** (phase 0) runs an example, or all of them,
  through `simnodus-cli` on ngspice and on the event engine with the same
  scripted inputs, and reports per probe the largest and the RMS difference
  (in % of the probe's full scale), the time differences of the digital
  edges, the engine each run really used (with the fallback reason) and
  the wall time of each. The report is JSON, kept as evidence in
  `docs/experiments/evidence/`, plus a readable table.
- **New examples**, as many as the gates need, numbered after 75 in their
  usual category folders, each a small circuit with its probes and a note
  saying what to compare and the differences the tool measured. At least:
  - phase 1: a chain of gates driven by a fast edge (delays), a flip-flop
    and a counter stepped by a button, the 555 astable and monostable, a
    74HC245 bus with tri-state outputs;
  - phase 2: the output curves of an NPN (a slow ramp on the collector at
    several base currents) and of an NMOS, a common-emitter amplifier, an
    emitter follower, a current mirror, an LED driven by a PWM through a BJT
    and through a MOSFET, a MOSFET H-bridge;
  - phase 3: a DC motor with PWM (speed and current), a product of a
    voltage and a current (a power reading), a solar panel's I-V curve.
- Each phase's gate includes: its new examples exist, run on both engines,
  and the tool's report on them, and on all 75 older examples, is in the
  results. The user guides list the new examples (EN and pt-BR).

## Phases

### Phase 0 (SN-320): inventory, references and the comparison tool — 12-04 → 12-08

- Assign each of the 21 examples to a phase by its elements; list the
  library parts each phase covers (logic gates, `logic_chips/`, the 555,
  the digital output, the RAM 16x4; the transistors of `basic_models.lib`
  and the models folders).
- Confirm how the digital devices (74HC595, RAM) and the boards read their
  inputs on the event engine (watches or sampled points) and choose the form
  of the logic event model (a device kind run by the session, or a model the
  engine runs itself). Recommended: reuse the device path, which already
  drives pins through the supported pin-driver sources.
- ngspice references for every gate test below (Gear, reltol 1e-6, maximum
  step at most 1/1000 of the shortest time of interest), kept as golden data.
- `tools/compare_engines.py` (above) and its first report on the 75
  examples, the baseline the phases are compared with.

### Phase 1 (SN-321): logic and timers as events — 12-08 → 12-19

Gates, flip-flops, counters, decoders, shift registers, the CD4017, the 555
and the digital input and output parts become **digital elements**: each
input is a watch at the threshold of the part's SPICE model (half of its
supply for the 74HC family; one third and two thirds for the 555), so a
crossing is an event at its exact time; the logic function runs in C++;
each output is a push-pull driver with the SPICE model's output resistance
(50 Ω for the 74HC family) to the part's supply and ground. A push-pull
output has the same conductance high and low, so an edge creates no new
topology. The output changes after the model's propagation delay, as an
inertial delay (a pulse shorter than the delay does not pass, as the
model's RC filters it). Tri-state outputs (74HC245, OE of the 74HC595) and
the 555's discharge are switches. Approximation, labeled: the output steps
instead of ramping over the model's few nanoseconds.

**Gate G14a (predeclared)**

| ID | Criterion |
|---|---|
| G14a.1 | **Function.** Every covered part: all input combinations (combinational parts) and a documented sequence of clocks, resets and loads (sequential parts) give the same settled outputs as the part's SPICE model in ngspice |
| G14a.2 | **Levels.** Settled output voltages within 1 mV of ngspice with loads of 330 Ω + LED, 10 kΩ and none |
| G14a.3 | **Timing.** Output 50 % crossing within 10 ns of ngspice's per gate, and within 40 ns at the end of a chain of four gates; the 555 astable's period and duty within 0.5 % of ngspice's |
| G14a.4 | **Examples.** The phase's examples (from phase 0; at least 17, 21, 23, 32, 34, 37, 72 and 75) run on the engine with the same observable behaviour as on ngspice over a scripted input sequence (LED states, display digits, counter values); one run of `tools/examples_pass.py` with the option on: no new failure |
| G14a.5 | **Speed** (speed 0, 2 s, median of 3, as G13b.4): on the phase's examples, at least the faster of the two ngspice configurations |

### Phase 2 (SN-322): bipolar and MOS transistors as PWL — 12-21 → 2027-01-12

- **Bipolar (Q)**, from the model's parameters: cutoff; active, with the
  base-emitter junction as E-13's PWL diode fit and the collector current
  β·Ib (a linear current-controlled source, exact within the region) with a
  fixed output conductance for the Early effect; saturation, with the
  collector-emitter voltage as a PWL segment. Regions change at events
  (the junction's segments, the saturation boundary). β is taken from the
  model at the current range in use; its fall at high current (IKF) is
  approximated by segments. Junction capacitances as fixed capacitors at
  their zero-bias value, or left out and reported. Reverse active as
  cutoff, labeled.
- **MOSFET (M), LEVEL 1** (the library's models): cutoff below VTO; triode
  and saturation as a piecewise-linear Id(Vgs, Vds) over a triangulation of
  the operating region (each triangle a linear element, its edges events);
  the overlap capacitances CGSO and CGDO are constant, so exact; the body
  diode as the PWL diode.
- **Vendor subcircuits (X)** are flattened when every element inside is
  supported (example 35).

**Gate G14b (predeclared)**

| ID | Criterion |
|---|---|
| G14b.1 | **Bipolar DC.** Against ngspice with the same model (Generic NPN, 2N2222A, 2N3904, BC547B and their PNPs): cutoff current below 1 µA; saturation Vce within 0.1 V for forced β of 10; active-region Ic within 10 % for Ic up to IKF/4 and Vce from 1 V to 10 V |
| G14b.2 | **MOS DC.** Against ngspice with the same model (Generic NMOS, 2N7000, BS170, IRF540N, IRLZ44N and the PMOS): Id within 5 % of the curve's full-scale current over Vgs from VTO to 10 V and Vds from 0 to 12 V; RDS(on) at the examples' gate drive within 5 % |
| G14b.3 | **Switching.** Examples 04 and 74 and a MOSFET low-side switch with PWM: the LED or load current within 3 % of ngspice's and the switching instants within one output step |
| G14b.4 | **An amplifier.** A common-emitter stage (gain about −10 at 1 kHz, 50 mV in): gain within 5 % of ngspice's; the distortion is reported, with no limit (the note says a PWL transistor is a teaching approximation for amplifiers) |
| G14b.5 | **Stability and speed.** No chattering diagnostic and no memory growth over 10 minutes of example 74 with a PWM; on 04, 74 and the switch: at least the faster ngspice configuration |

### Phase 3 (SN-323): products and smooth functions — research, with a stopping criterion — 2027-01-04 → 01-22

Three ways, tried in this order on the motors (41, 64, 65), the solar panel
(62), 22, 36, 31 and 43:

1. **Slow states as inputs.** A motor's speed and angle change slowly
   against its electrical part: they become piecewise-constant inputs
   updated at every output step (as a board's pins are), so the back-EMF
   k·ω·f(θ) and the torque are known sources within an interval. Error of
   the order of the step, labeled.
2. **PWL of the functions.** `x·y` over a 2-D triangulation, `exp`, `sin`,
   `tanh` and `floor` of one unknown as 1-D segments, with the segment count
   chosen for a stated error.
3. **A local implicit step** for the remaining elements. It would make the
   engine a stepping solver for them; studied only, not merged before the
   freeze.

**Gate G14c (predeclared)**

| ID | Criterion |
|---|---|
| G14c.1 | **Accuracy.** On each example covered: the observed quantities (motor speed and phase currents, panel power, the ADC codes, the sensor outputs) within 1 % of full scale of ngspice's over the example's scripted run |
| G14c.2 | **Speed.** On the same examples: at least the faster ngspice configuration |
| G14c.3 | **Stopping criterion.** If on 2027-01-15 neither way 1 nor way 2 meets G14c.1 and G14c.2 on at least the DC motor and the BLDC (41, 64), phase 3 stops: those circuits stay on ngspice, and the results are recorded for after the classroom release |

### Phase 4 (SN-324): report and decision DE14 — by 01-26

The report gives, per phase, the gates with numbers, the coverage of the 75
examples, the approximations and their measured errors, and proposes:

- **(A)** which phases stay in the product as part of the experimental
  option (only those whose gate was met);
- **(B)** whether the engine could become the default after the classroom
  release, and on what evidence (no change before 1.0);
- **(C)** what to do with phase 3's remaining ways.

## Schedule against the freeze

| Date | Milestone |
|---|---|
| 12-08 | Phase 0 done |
| 12-19 | G14a; phase 1 merged at the owner's word |
| 2027-01-12 | G14b; phase 2 merged at the owner's word |
| 01-15 | G14c.3 checkpoint |
| 01-22 | Phase 3 ends, merged only if G14c is met |
| 01-26 | Report, DE14 |
| 01-29 | Freeze (1.0 RC) |

Releases keep their two-week rhythm, each cut when the owner asks.

## Risks

1. **Topology growth.** Every transistor region and triangle multiplies the
   topologies; the cache and the counts per run are reported, and a circuit
   that exceeds the cache's bound is a finding, not a hang.
2. **Chattering** at region boundaries (a transistor at the edge of
   saturation in a feedback loop): the cycle detection and the Zeno
   diagnostic of E-13 stop the run with a message.
3. **Two models of one part.** A logic part's event model and its SPICE
   model can disagree; G14a.1 compares them on every covered part, and a
   library test fails when a part has one without the other's check.
4. **Schedule.** Phase 2 crosses the year's end; if G14b is not met by
   01-12, the transistors stay on ngspice and phase 3 is the only one left.

## References

- [E-13 plan](E-13-plan.md) and [results](E-13-results.md);
  [ADR 0111](../decisions/0111-own-event-driven-analog-engine.md); ADRs
  0085, 0091, 0092, 0093 and 0102 (board coupling).
- SIMPLIS (Transim): piecewise-linear transistor and logic models in an
  event-driven simulator.
- J. Katzenelson, "An Algorithm for Solving Nonlinear Resistor Networks",
  Bell System Technical Journal, 1965 (simplicial piecewise-linear
  analysis).
- L. O. Chua and A.-C. Deng, "Canonical Piecewise-Linear Modeling", IEEE
  Trans. Circuits and Systems, 1986.
