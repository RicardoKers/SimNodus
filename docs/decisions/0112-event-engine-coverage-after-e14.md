# ADR 0112: The event engine after E-14: logic, transistors and motors in the experimental option

Date: 2026-12-06. Status: **accepted** (decision DE14, the owner,
2026-12-06: A, B and C as proposed, with (C1)).

## Context

[ADR 0111](0111-own-event-driven-analog-engine.md) (DE13) put SimNodus's
own event-driven analog engine in the product as an experimental option,
for piecewise-linear circuits: 54 of the 75 examples then. Experiment E-14
([plan](../experiments/E-14-plan.md),
[results](../experiments/E-14-results.md)) extended it, with its gates
recorded before any code and each phase merged at the owner's word once its
gate was met:

- **Phase 1 (SN-321), logic as events: G14a met.** 39 parts run as digital
  elements (inputs as threshold watches, outputs stepping after the SPICE
  model's delay through its output resistance); the same settled levels as
  their SPICE models in every case compared; the 555's period within
  0.09 %; 5.8 to 88 times the faster ngspice configuration.
- **Phase 2 (SN-322), transistors as tables: G14b met** (example 80's
  speed by 3 %). Bipolar (Gummel-Poon DC) and LEVEL 1 MOS transistors as
  ngspice's own currents interpolated over triangles: Ic within 1.73 %, Id
  within 1.90 % of full scale; capacitances at zero bias, no transit times.
- **Phase 3 (SN-323), motors as sampled sources: G14c.1 met, G14c.2 met
  on 41, a tie on 64 and not met on 65** (0.83x), which the owner accepted
  on 2026-12-06. The motors' functions are exact at every event and at
  least every 20 µs and straight lines in between; their speed within
  0.55 % and their phase currents within 0.63 % of ngspice converged.
- **Phase 4 (SN-324), on `main` after the merges:** 75 of the 81 examples
  run on the engine; 57 of the 74 compared agree within 1 % of full scale
  at every point, the others by named causes (the diodes' PWL fit, ngspice
  drawing fast edges as ramps, transistor charges, the motors' angle).
  Speed on all 75: a median of 3.0 times the faster ngspice configuration,
  five below 1 (68, 44, 65, 38, 64: fast PWMs, busy lines and bridges,
  where ngspice's averaged edges take no time point at an edge), and
  faster than ngspice with exact edges on all 75 (1.02 to 40 times). Six
  examples fall back to ngspice: `tanh` of an unknown in 22, 36, 42, 43
  and 63, with `pwl` of an unknown (63), products (43, 62), `exp` and a
  division (62) and `ddt` (42).

## Decision

The owner accepted all three on 2026-12-06, with (C1).

- **(A) Keep phases 1, 2 and 3 in the experimental option.** They are in
  `main` already. The option stays experimental through 1.0, ngspice stays
  the default and the fallback, and the run's note names every
  approximation.
- **(B) Do not make the event engine the default before 1.0; decide after
  the first term**, on evidence recorded now: (1) every example on the
  engine or falling back with its note, the quantities a lesson reads
  within 1 % of ngspice converged and the rest explained by a named
  approximation; (2) at least ngspice with exact edges on every example
  (met today), and the examples where ngspice's averaged edges are faster
  caught up or accepted; (3) about twenty circuits from the first term's
  lab sessions, chosen by the owner, through `tools/compare_engines.py`
  with no unexplained difference and no run stopped by a diagnostic;
  (4) a term with the option offered and no difference reported that
  matters to a lesson; (5) the comparison and the examples pass run on
  Linux; (6) a decision on the LEDs' fit (a current off by up to 2.4 %).
- **(C) Phase 3's remaining ways.**
  - (C1) Way 2 in one dimension before the freeze: `tanh` and `pwl` of an
    unknown as linear segments with events at their boundaries, as the
    diodes are, under G14c.1 and G14c.2 as recorded, on 22, 36 and 63;
    the plan's checkpoint (2027-01-15) and end (01-22) kept; merged at the
    owner's word (SN-326). Coverage would reach 78 of 81.
  - (C2) Products of two unknowns, `exp` and `ddt` (42, 43, 62) after 1.0,
    as research.
  - (C3) Way 3, a local implicit step, not built.

## Alternatives

- **(C) Stop at way 1.** The six fallbacks keep running on ngspice, as they
  do today, until after 1.0: no engine work between now and the freeze,
  and the regulators, sensors and the LM317 stay outside the engine.
- **Way 2 in two dimensions now** (products and `exp`, 43 and 62 too): a
  product is a table like a transistor's, about 2000 triangles, and the
  panel has several, so its topologies would multiply as example 74's did;
  too uncertain for the weeks before the freeze.
- **(B) Make the engine the default for the circuits it supports at 1.0.**
  The speed and agreement on the examples would allow it, but nothing has
  been measured on students' circuits, on Linux or in a classroom, and the
  plan rules it out before 1.0.

## Consequences

- The event engine covers logic, transistors and motors in the option;
  three more element kinds to maintain, with their tests (`sim-unit`:
  `logic_events_tests.cpp`, `transistor_events_tests.cpp`,
  `session_events_tests.cpp`; `analog-unit`: `transistor_tests.cpp`,
  `held_events_tests.cpp`) and the comparison tool's scripts.
- A part may carry an event model or a list of sampled sources next to its
  SPICE model (library format, documented); a library test fails when a
  part's event model is not compared with its SPICE model.
- With (C1), the freeze's last weeks include engine work under a
  predeclared gate; a failed gate leaves the three examples on ngspice.

## Revisit criteria

- (B) After the first term, against the six points above; supersedes the
  revisit criterion (A) of ADR 0111.
- (C2) After 1.0, or earlier if students' circuits often need products of
  unknowns (the fallback notes name them).

## Update (SN-326, 2026-12-06)

(C1) was built on 22, 36 and 63, and on 43 at the owner's word of
2026-12-06; coverage is 79 of the 81 examples, not 78. It needed more than
`tanh` and `pwl` as segments: an obstacle inside another had hidden the
outer one in phase 4's list, so the proposal's "whose only refusals they
are" held for 63 only. The TL431's product of two functions of one voltage (22) is a table
of segments in that voltage, and the Hall and inductive sensors' latch
(36, 43), a 1 µs internal node, is solved from the inputs at each input
change (library key `settled`), which makes their outputs' products a
parameter times a function of one voltage. Gate G14c: G14c.1 met on 22,
43 and 63, and on 36 except its LED's cathode at rest, 33 % of full scale
by the LEDs' fit at nanoamperes, (B)(6), which the owner accepted on
2026-12-06; G14c.2 met (3.2 to 13.5 times). Merged at the owner's word on
2026-12-06 (pull request #362).
See the [results](../experiments/E-14-results.md#sn-326-de14-c1-way-2-in-one-dimension).

Tasks SN-320..SN-324 and SN-326; experiment E-14.
