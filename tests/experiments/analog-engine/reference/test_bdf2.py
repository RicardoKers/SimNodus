# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *
# validation: RC with BDF2 vs analytic
c = rc_lowpass(); cc = c.compile()
g = make_grid_bdf2(5e-3, 1e-6)
Xs, _ = solve_sequential_lms(cc, g, np.zeros(cc.n))
r = solve_scan_lms(cc, g, np.zeros(cc.n))
io = cc.names.index("out")
print("RC BDF2 err analytic", np.max(np.abs(Xs[:,io]-(1-np.exp(-g.t/1e-3)))), " scan iters", r.iters, " |scan-seq|", np.max(np.abs(r.X[0]-Xs)))
for T_end in (0.2e-3, 0.5e-3, 1e-3, 2e-3):
    c = buck(sync=False); cc = c.compile()
    h = 20e-9
    t = np.arange(int(round(T_end/h))+1)*h
    g = make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
    x0 = np.zeros(cc.n)
    t0=time.time(); r = solve_scan_lms(cc, g, x0, tol=TIGHT, max_it=300); t1=time.time()
    msg = f"buck BDF2 T={T_end*1e3:.2f}ms N={g.N}: scan iters {r.iters} conv {r.converged} {t1-t0:.1f}s"
    if T_end <= 0.5e-3:
        Xs, its = solve_sequential_lms(cc, g, x0)
        msg += f" err {np.max(np.abs(r.X[0]-Xs)):.1e} | seq total {its.sum()} ({its.mean():.2f}/step)"
    print(msg, flush=True)
