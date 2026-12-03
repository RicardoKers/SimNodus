# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
out = []
for T_end in (0.2e-3, 0.5e-3, 1e-3, 2e-3):
    c = buck(sync=False); cc = c.compile(); h = 20e-9
    t = np.arange(int(round(T_end/h))+1)*h
    g = make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
    t0=time.time(); r = solve_homotopy(cc, g, np.zeros(cc.n), stages=(10.0, 0.1, 1e-3, 1e-6, 0.0), tol=SPICE, max_it=300); dt=time.time()-t0
    print(f"N={g.N}: iters {r.iters} {r.timings['per_stage']} conv {r.converged} {dt:.1f}s", flush=True)
    out.append(dict(N=g.N, iters=r.iters, per_stage=r.timings['per_stage'], conv=r.converged))
json.dump(out, open("results_homotopy_series.json","w"), indent=1)
