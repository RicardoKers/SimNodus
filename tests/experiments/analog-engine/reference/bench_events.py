# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
from pwl_events import PWLModel, base_intervals, solve_sequential_events
from events_numba import tables, run_events
out = {}
fsw = 100e3; Tp = 1/fsw
def intervals_varduty(t_end, duty_fn):
    """Edges with the duty varying per period (like a control loop in the firmware)."""
    K = int(round(t_end/Tp))
    k = np.arange(K)
    d = duty_fn(k*Tp)
    st = np.empty(2*K); du = np.empty(2*K); sw = np.empty(2*K, dtype=np.int64)
    st[0::2] = k*Tp; du[0::2] = d*Tp; sw[0::2] = 1
    st[1::2] = k*Tp + d*Tp; du[1::2] = (1-d)*Tp; sw[1::2] = 0
    return st, du, sw
for sync in (True, False):
    c = buck(sync=sync); cc = c.compile()
    model = PWLModel(cc, Vf=0.8, Ron_d=0.015)
    codes = [(0, 1), (1, 0)] if sync else [(0,), (1,)]
    lam, V, Vi, Vib, cd, dd = tables(model, codes, with_diode=not sync)
    # validation against the Python engine (2 ms, fixed duty)
    st, du, s = base_intervals(c.ctrl, 2e-3, fsw, 0.5)
    swc = s.astype(np.int64)                 # code: index into codes (sync: 1 -> (1,0))
    Yp, _ = solve_sequential_events(model, np.zeros(cc.r), du, np.stack([s, 1-s], 1) if sync else s)
    Yn, nev, nflow = run_events(lam, V, Vi, Vib, cd, dd, 0.8, 1/0.015, np.zeros(cc.r), du, swc, not sync, 48, 40)
    print(f"{'sync' if sync else 'diode'}: |numba - python| = {np.max(np.abs(Yn-Yp)):.1e}")
    # 1 s simulated with varying duty (slow sine 0.3..0.7 at 10 Hz)
    st, du, swc = intervals_varduty(1.0, lambda t: 0.5 + 0.2*np.sin(2*np.pi*10*t))
    run_events(lam, V, Vi, Vib, cd, dd, 0.8, 1/0.015, np.zeros(cc.r), du[:10], swc[:10], not sync, 48, 40)
    best = 1e9
    for ns, nb in ((48, 40), (12, 30)):
        t0 = time.perf_counter(); Y, nev, nflow = run_events(lam, V, Vi, Vib, cd, dd, 0.8, 1/0.015, np.zeros(cc.r), du, swc, not sync, ns, nb); dt = time.perf_counter()-t0
        print(f"   1 s simulated, {du.size} intervals, natural events {nev}, evaluations {nflow}: {dt:.3f} s  -> {1.0/dt:.1f}x real time ({dt/du.size*1e6:.2f} us/interval) [samples {ns}]")
        out[f"{'sync' if sync else 'diode'}_ns{ns}"] = dict(intervals=int(du.size), natural_events=int(nev), wall_s=dt, rt_factor=1.0/dt, us_per_interval=dt/du.size*1e6)
json.dump(out, open("results_events.json","w"), indent=1)
