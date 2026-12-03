# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *
for meth in ("be", "trap"):
    c = buck(sync=False); cc = c.compile()
    T_end, h = 0.2e-3, 20e-9
    t = np.arange(int(round(T_end/h))+1)*h
    g = make_grid(T_end, h, meth, be_at=edge_steps(c.ctrl, t))
    x0 = np.zeros(cc.n)
    Xs, its = solve_sequential(cc, g, x0)
    t0=time.time(); res = solve_scan(cc, g, x0, tol=TIGHT, max_it=200, limit=False); t1=time.time()
    print(f"{meth}: no pnjlim: iters {res.iters} conv {res.converged} {t1-t0:.1f}s max|err| {np.max(np.abs(res.X[0]-Xs)):.2e} seq iters {its.sum()}")
    print("   log10 ratio:", [round(float(np.log10(h['ratio'])),1) for h in res.history])
