# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
out = {}
rng = np.random.default_rng(1)
B = 32
c = rectifier(); cc = c.compile(); g = make_grid(0.1, 5e-6, "trap")
iC = cc.dyn_names.index("C:C1")
# variations: C1 +-20%, RL +-20% (component tolerances)
Cs = 100e-6*(1 + 0.2*rng.uniform(-1, 1, B)); RLs = 1e3*(1 + 0.2*rng.uniform(-1, 1, B))
S = np.repeat(cc.S[None], B, axis=0); S[:, iC] = Cs
A = np.repeat(cc.A_lin[None], B, axis=0)
io = cc.names.index("out")
for b in range(B):
    A[b, io, io] += 1.0/RLs[b] - 1.0/1e3
x0 = np.zeros((B, cc.n))
t0=time.time(); r = solve_scan(cc, g, x0, tol=SPICE, limit=False, S=S, A_lin=A); t1=time.time()
# check 3 instances against individual solutions
errs = []
for b in (0, 7, 31):
    rb = solve_scan(cc, g, x0[b], tol=SPICE, limit=False, S=S[b], A_lin=A[b])
    errs.append(float(np.max(np.abs(rb.X[0]-r.X[b]))))
vmin = r.X[:, -int(0.02/5e-6):, io].min(axis=1); vmax = r.X[:, -int(0.02/5e-6):, io].max(axis=1)
ripple = vmax - vmin
print(f"ensemble B={B}, N={g.N}: iters {r.iters} conv {r.converged} {t1-t0:.1f}s; error vs individual {max(errs):.1e}")
print(f"   ripple in the last cycle: min {ripple.min():.3f} V, max {ripple.max():.3f} V, mean {ripple.mean():.3f} V")
out = dict(B=B, N=g.N, iters=r.iters, wall_s=t1-t0, err_vs_individual=max(errs), ripple_min=float(ripple.min()), ripple_max=float(ripple.max()))
json.dump(out, open("results_ensemble.json","w"), indent=1)
