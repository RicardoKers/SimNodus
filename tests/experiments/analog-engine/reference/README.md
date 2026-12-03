# scanspice — prototype of circuit simulation with parallelism in time

Version 0.1 · 2026-12-02 · research for SimNodus · MIT license

This folder is the reference implementation of experiment E-13 (plan:
`docs/experiments/E-13-plan.md`). The `results_*.json` files keep the prototype's
original measurements, taken on a 2.3 GHz cloud Xeon (2 vCPUs). Runs on other
machines should write to a copy of this folder under `build/`, so that these
records stay unchanged.

Python/NumPy prototype that tests the central idea of the document
"GPU circuit simulation: research, prototype and proposal for SimNodus":
solve the whole transient with **a single Newton over the trajectory**, whose
correction is an affine recurrence of dimension r (capacitors + inductors) solved
by an **associative scan** (depth O(log N)). It also includes an **event-driven
engine** for piecewise-linear circuits driven by PWM.

Nothing here ran on a GPU: the development environment had no GPU. The GPU times
in the document come from `gpu_model.py` (a cost model, explicitly estimated).

## Files

| File | Contents |
| --- | --- |
| `scanspice.py` | Core: dense MNA compilation, models (diode with linear extension of the exponential, level-1 MOSFET, controlled switch, Chua diode), step-by-step reference solver, trajectory Newton with associative scan for trapezoidal/BE (`solve_scan`) and BDF2 (`solve_scan_lms`), algebraic projection (`solve_scan2/3`), gmin homotopy (`solve_homotopy`), windows (`solve_windowed_lms`) |
| `circuits.py` | Test circuits: RC, rectifier, buck (synchronous and with diode, optional `Csw`), CMOS ring oscillator, Chua |
| `pwl_events.py` | Event-driven engine: piecewise-linear topologies, matrix exponential by eigendecomposition, diode event location, multiple-shooting Newton with a scan over the edges |
| `events_numba.py` | Compiled event-driven engine (numba) to measure the cost per interval |
| `seq_numba.py` | Compiled step-by-step solver (numba): the honest CPU baseline |
| `gpu_model.py` | GPU cost model (assumptions at the top of the file) |
| `test_*.py`, `bench_*.py`, `cmp_ngspice.py`, `dbg_*.py` | Experiments (list below) |
| `results_*.json`, `ngspice_runs/*.json` | Raw results |
| `ngspice_runs/*.cir` | Netlists used in ngspice-42 |

## How to run

Requirements: Python ≥ 3.11, NumPy ≥ 2.0; numba for the compiled baselines;
ngspice ≥ 42 on the PATH for the comparisons.

```
pip install numpy numba
python test_basic.py          # RC and rectifier: scan vs step by step
python test_scale.py          # iterations vs N (trapezoidal, no pnjlim)
python test_homot_series.py   # buck with diode: BDF2 + homotopy
python test_limits.py         # ring oscillator and Chua (limits)
python test_fp32.py           # mixed precision
python test_ensemble.py       # 32 variants in a single scan
python test_events.py         # event-driven engine (Python)
python bench_events.py        # compiled event-driven engine, 1 s simulated
python bench_cpu.py           # compiled step-by-step solver
cd ngspice_runs && python run_ng2.py && cd .. && python cmp_ngspice.py
python gpu_model.py
```

## Experiments and what each one showed

| Script | Result |
| --- | --- |
| `test_basic.py` | RC: 2 iterations, equal to step by step (3e-15). Rectifier (8 000 steps): converges from a cold start, difference 7e-14 V |
| `test_buck.py` | Synchronous buck: 2 iterations. Buck with diode and pnjlim: does not converge in 200 |
| `dbg_front.py` | With pnjlim, the convergence front moves ~1 step per iteration |
| `test_nolim.py` | Without pnjlim (only the linear extension of the exponential): 22 iterations (trapezoidal, 0.2 ms) |
| `test_scale.py` | Rectifier: 32 iterations with 8 000 and 20 000 steps; synchronous buck: 2–3 up to 100 000; buck with diode + trapezoidal fails from 0.5 ms on |
| `dbg_dcm.py` | Cause: in DCM the trapezoidal solution itself oscillates (switching node 3 V ↔ 14 V at every step) |
| `test_bdf2.py` | BDF2 converges at all horizons (247 iterations, plateau) |
| `dbg_front2.py` | Mechanism: the "diode off" linearization kills the current; the front moves 3 steps per iteration in each off phase |
| `test_homot.py`, `test_homot_series.py` | gmin homotopy: 21, 77, 86, 86 iterations for 10, 25, 50 and 100 thousand steps |
| `test_warm.py` | Warm start: 18–32 iterations for small changes; changes that shift DCM do not converge without homotopy; 100 µs windows: 2 iterations in steady state |
| `test_csw.py` | Capacitance at the switching node does not solve it (negative result) |
| `test_limits.py` | Ring: 9→117 iterations from 500 to 10 000 steps; Chua: 4→94 and divergence at 20 000 |
| `test_fp32.py` | LU and scan in FP32 with FP64 residual: same solution (1e-13 to 1e-16) |
| `test_ensemble.py` | 32 variants (C, RL ±20%): 32 iterations, identical to the individual runs |
| `test_events.py` | Event-driven engine: synchronous buck in 3 iterations (400 intervals); PWL diode with DCM in 27 |
| `bench_events.py` | Compiled: 1 s of buck at 100 kHz with variable duty at 40× (synchronous) and 3.1× (diode) real time |
| `bench_cpu.py` | Compiled step by step: 0.31–0.73 µs per step |
| `cmp_ngspice.py` | Against ngspice-42: 0.05 mV (rectifier), 3.2 mV / 3.4 mA (buck), identical period for the ring |

CPU used: 2.3 GHz Xeon, 2 vCPUs, in the cloud (times on a modern desktop
should be better).

## The mathematics on one page

MNA DAE: `f(x,t) + d/dt q(x) = 0`, `q = P S Pᵀ x`, `y = Pᵀ x` (dimension r).

Trapezoidal/BE per step: `qd_n = α_n S (y_n − y_{n−1}) − β_n qd_{n−1}`,
`R_n = f(x_n,t_n) + P qd_n`.

Trajectory Newton: `D_n δx_n = P w_{n−1} − R_n`, `D_n = J_n + α_n P S Pᵀ`, and

```
w_n = (κ_n S Pᵀ D_n⁻¹ P − β_{n+1} I) w_{n−1} − κ_n S Pᵀ D_n⁻¹ R_n,   κ_n = α_{n+1} + β_{n+1} α_n,   w_0 = 0
```

Scan: pairs (M, c) composed by `(M_b, c_b)∘(M_a, c_a) = (M_b M_a, M_b c_a + c_b)`.

BDF2: `qd_n = S (a0 y_n + a1 y_{n−1} + a2 y_{n−2})`, scan state
`s_n = [δy_n; δy_{n−1}]` (dimension 2r).

Event-driven engine: between events, `y(t) = Φ(t) y_0 + Γ(t)` exactly;
multiple-shooting Newton at the edges: `δ_{j+1} = Ψ_j δ_j − (y_{j+1} − φ_j(y_j))`,
same scan.

## Known limitations

- Dense LU per step (small n); a real engine would use sparse LU with a fixed
  pattern (code generated per topology or batched cuDSS).
- Fixed time grid; the method accepts unequal steps, but there is no local error
  control or automatic refinement.
- In windows with BDF2, the first step of each window is BE (the history is not
  carried over), which produces differences of ~0.1% between windows and a
  whole-run execution.
- The event-driven engine handles one diode; event detection samples the event
  function (it can be replaced by monotonicity tests, which are much cheaper).
- `solve_scan_events` walks over the intervals in a Python loop (they are
  independent of each other; on a GPU they would be threads).
- The code uses NumPy directly. Switching to CuPy looks straightforward (the
  operations are batched `einsum`, `matmul`, `linalg.solve` and slicing), but it
  was not tested.

## License

MIT. Copyright (c) 2026 SimNodus contributors.
