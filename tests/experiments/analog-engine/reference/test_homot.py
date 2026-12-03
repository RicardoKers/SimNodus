# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *
for stages in [(1.0, 1e-2, 1e-4, 1e-6, 1e-9, 0.0), (1.0, 1e-3, 1e-6, 0.0), (10.0, 1e-1, 1e-3, 1e-6, 0.0), (1.0, 0.0)]:
    for T_end in (0.2e-3, 2e-3):
        c = buck(sync=False); cc = c.compile()
        h = 20e-9
        t = np.arange(int(round(T_end/h))+1)*h
        g = make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
        x0 = np.zeros(cc.n)
        t0=time.time(); r = solve_homotopy(cc, g, x0, stages=stages, max_it=300); t1=time.time()
        print(f"stages {stages} T={T_end*1e3:.1f}ms N={g.N}: total iters {r.iters} {r.timings['per_stage']} conv {r.converged} {t1-t0:.1f}s", flush=True)
