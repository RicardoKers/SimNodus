# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *
from pwl_events import *
# 1) synchronous buck: event engine vs fixed step (TRAP 20 ns and 2 ns)
T_end, fsw, D = 2e-3, 100e3, 0.5
c = buck(sync=True); cc = c.compile()
starts, dur, s = base_intervals(c.ctrl, T_end, fsw, D)
sw = np.stack([s, 1 - s], axis=1)
model = PWLModel(cc)
y0 = np.zeros(cc.r)
t0=time.time(); Ys, _ = solve_sequential_events(model, y0, dur, sw); t1=time.time()
Yp, its, hist = solve_scan_events(model, y0, dur, sw, verbose=False); t2=time.time()
print(f"sync buck: intervals M={dur.size}; seq-events {t1-t0:.3f}s; scan-events iters {its} {t2-t1:.2f}s; |scan-seq|={np.max(np.abs(Yp-Ys)):.1e}")
print("  states at the end (iL, vout):", Ys[-1], " dyn:", cc.dyn_names)
edges_t = np.concatenate([starts, [T_end]])
for h in (20e-9, 2e-9):
    t = np.arange(int(round(T_end/h))+1)*h
    g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
    r = solve_scan(cc, g, np.zeros(cc.n), tol=TIGHT, limit=False)
    X = r.X[0]
    k = np.round(edges_t/h).astype(int)
    yts = X[k] @ cc.P
    print(f"  TRAP h={h*1e9:.0f}ns (iters {r.iters}): max|y_TRAP - y_events| at the edges = {np.max(np.abs(yts - Ys), axis=0)}")
# 2) buck with PWL diode (CCM + DCM at start-up)
c = buck(sync=False); cc = c.compile()
starts, dur, s = base_intervals(c.ctrl, T_end, fsw, D)
model = PWLModel(cc, Vf=0.8, Ron_d=0.015)
t0=time.time(); Ys, nev = solve_sequential_events(model, y0, dur, s); t1=time.time()
Yp, its, hist = solve_scan_events(model, y0, dur, s, verbose=True); t2=time.time()
print(f"diode buck (PWL): M={dur.size} natural events={nev}; seq {t1-t0:.2f}s; scan iters {its} {t2-t1:.2f}s; |scan-seq|={np.max(np.abs(Yp-Ys)):.1e}")
print("  hist:", [f"{e:.1e}" for e in hist])
np.save("events_diode_buck.npy", Ys)
