# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
res = {}
T_end, h = 2e-3, 20e-9
t = np.arange(int(round(T_end/h))+1)*h
for Csw in (100e-12, 1e-9):
    def setup(**kw):
        c = buck(sync=False, Csw=Csw, **kw); cc = c.compile()
        return c, cc, make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
    c, cc, g = setup(); x0 = np.zeros(cc.n)
    t0=time.time(); r0 = solve_scan_lms(cc, g, x0, tol=SPICE, max_it=300); t1=time.time()
    print(f"Csw={Csw*1e12:.0f}pF cold without homotopy: iters {r0.iters} conv {r0.converged} {t1-t0:.1f}s", flush=True)
    t0=time.time(); r1 = solve_homotopy(cc, g, x0, stages=(10.0, 0.1, 1e-3, 1e-6, 0.0), tol=SPICE, max_it=300); t1=time.time()
    print(f"Csw={Csw*1e12:.0f}pF cold with homotopy: iters {r1.iters} {r1.timings['per_stage']} conv {r1.converged} {t1-t0:.1f}s", flush=True)
    Xb = (r1 if r1.converged else r0).X[:, 1:]
    for label, kw in [("RL 5->4", dict(RL=4.0)), ("L +10%", dict(L=110e-6)), ("C -20%", dict(C=80e-6)), ("duty 0.55", dict(duty=0.55))]:
        c2, cc2, g2 = setup(**kw)
        t0=time.time(); r = solve_scan_lms(cc2, g2, x0, X_init=Xb, tol=SPICE, max_it=300); t1=time.time()
        print(f"   warm {label}: iters {r.iters} conv {r.converged} {t1-t0:.1f}s", flush=True)
    for K in (5000,):
        t0=time.time()
        Xw, its = solve_windowed_lms(cc, t, x0, K=K, be_at=edge_steps(c.ctrl, t), tol=SPICE, period_steps=500)
        print(f"   windows K={K}: mean {its.mean():.1f} max {its.max()} {its.tolist()} {time.time()-t0:.1f}s", flush=True)
