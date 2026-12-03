# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
out = {}
T_end, h = 2e-3, 20e-9
t = np.arange(int(round(T_end/h))+1)*h
def setup(**kw):
    c = buck(sync=False, **kw); cc = c.compile()
    g = make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
    return c, cc, g
c, cc, g = setup()
x0 = np.zeros(cc.n)
t0=time.time(); base = solve_homotopy(cc, g, x0, stages=(10.0, 0.1, 1e-3, 1e-6, 0.0), max_it=300); t1=time.time()
print(f"base (homotopy, cold) iters {base.iters} {base.timings['per_stage']} conv {base.converged} {t1-t0:.1f}s")
out["cold_homotopy"] = dict(iters=base.iters, per_stage=base.timings['per_stage'])
Xb = base.X[:, 1:]
for label, kw in [("RL 5->5.5", dict(RL=5.5)), ("RL 5->4", dict(RL=4.0)), ("L +10%", dict(L=110e-6)),
                  ("C -20%", dict(C=80e-6)), ("duty 0.50->0.55", dict(duty=0.55)), ("Vin 12->13", dict(Vin=13.0))]:
    c2, cc2, g2 = setup(**kw)
    t0=time.time(); r = solve_scan_lms(cc2, g2, x0, X_init=Xb, tol=SPICE, max_it=300); t1=time.time()
    print(f"warm start {label}: iters {r.iters} conv {r.converged} {t1-t0:.1f}s (tol SPICE)")
    out["warm_"+label] = r.iters
# 100 us windows (5000 steps) with a periodic guess (1 period = 500 steps)
c, cc, g = setup()
for K in (500, 5000, 25000):
    t0=time.time()
    Xw, its = solve_windowed_lms(cc, t, x0, K=K, be_at=edge_steps(c.ctrl, t), tol=SPICE, period_steps=500)
    t1=time.time()
    err = np.max(np.abs(Xw - base.X[0]))
    print(f"windows K={K}: n_windows {its.size} iters per window: mean {its.mean():.1f} max {its.max()} first {its[:4].tolist()} last {its[-4:].tolist()} | err vs base {err:.2e} {t1-t0:.1f}s")
    out[f"windows_K{K}"] = dict(mean=float(its.mean()), max=int(its.max()), first=its[:4].tolist(), last=its[-4:].tolist(), n=int(its.size))
json.dump(out, open("results_warm.json","w"), indent=1)
