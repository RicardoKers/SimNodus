# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, sys, numpy as np
from scanspice import *
from circuits import *
c = buck(sync=False); cc = c.compile()
T_end, h = 0.2e-3, 20e-9
t = np.arange(int(round(T_end/h))+1)*h
g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
x0 = np.zeros(cc.n)
Xs, its = solve_sequential(cc, g, x0)
t0=time.time(); res = solve_scan3(cc, g, x0, tol=TIGHT, verbose=True, max_it=150); t1=time.time()
print(f"cold full window: iters {res.iters} conv {res.converged} {t1-t0:.1f}s stats {res.timings} max|err| {np.max(np.abs(res.X[0]-Xs)):.2e}")
