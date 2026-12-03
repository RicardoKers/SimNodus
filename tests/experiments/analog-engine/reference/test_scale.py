# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
out = {}
# rectifier without pnjlim
c = rectifier(); cc = c.compile()
for T_end in (0.04, 0.1):
    g = make_grid(T_end, 5e-6, "trap")
    x0 = np.zeros(cc.n)
    Xs, its = solve_sequential(cc, g, x0)
    t0=time.time(); r = solve_scan(cc, g, x0, tol=TIGHT, limit=False); t1=time.time()
    print(f"rect N={g.N}: scan iters {r.iters} conv {r.converged} {t1-t0:.2f}s err {np.max(np.abs(r.X[0]-Xs)):.1e} | seq total {its.sum()} ({its.mean():.2f}/step)")
# diode and synchronous buck, several lengths
for sync in (False, True):
    for T_end in (0.05e-3, 0.2e-3, 0.5e-3, 1e-3, 2e-3):
        c = buck(sync=sync); cc = c.compile()
        h = 20e-9
        t = np.arange(int(round(T_end/h))+1)*h
        g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
        x0 = np.zeros(cc.n)
        t0=time.time(); r = solve_scan(cc, g, x0, tol=TIGHT, limit=False, max_it=300); t1=time.time()
        msg = f"buck sync={sync} T={T_end*1e3:.2f}ms N={g.N}: scan iters {r.iters} conv {r.converged} {t1-t0:.1f}s"
        if T_end <= 0.5e-3:
            Xs, its = solve_sequential(cc, g, x0)
            msg += f" err {np.max(np.abs(r.X[0]-Xs)):.1e} | seq total {its.sum()} ({its.mean():.2f}/step)"
        print(msg, flush=True)
