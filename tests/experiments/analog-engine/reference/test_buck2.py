# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *
for T_end in (0.2e-3, 2e-3):
    c = buck(sync=False); cc = c.compile()
    h = 20e-9
    t = np.arange(int(round(T_end/h))+1)*h
    g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
    x0 = np.zeros(cc.n)
    t0=time.time(); Xs, its = solve_sequential(cc, g, x0); t1=time.time()
    res = solve_scan2(cc, g, x0, tol=TIGHT, verbose=True); t2=time.time()
    print(f"BUCK diode N={g.N}: seq iters {its.sum()} ({its.mean():.3f}/step) {t1-t0:.1f}s | scan2 iters {res.iters} conv {res.converged} {t2-t1:.1f}s loc_total {res.timings['local_iters']}  max|scan-seq| {np.max(np.abs(res.X[0]-Xs)):.3e}")
