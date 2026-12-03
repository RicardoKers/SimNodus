# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *
c = buck(sync=False); cc = c.compile()
T_end, h = 0.2e-3, 20e-9
g = make_grid(T_end, h, "be")
x0 = np.zeros(cc.n)
Xs, its = solve_sequential(cc, g, x0)
print("seq BE iters", its.sum(), its.mean())
for name, fn, kw in [("scan (limiting global)", solve_scan, {}), ("scan2 (projection)", solve_scan2, {}), ("scan3 (projection+armijo)", solve_scan3, {})]:
    t0=time.time()
    try:
        res = fn(cc, g, x0, tol=TIGHT, max_it=100, **kw)
        print(f"{name}: iters {res.iters} conv {res.converged} {time.time()-t0:.1f}s max|err| {np.max(np.abs(res.X[0]-Xs)):.2e}  ratios {[round(np.log10(h['ratio']),1) for h in res.history][:40]}")
    except Exception as e:
        print(name, "error", e)
