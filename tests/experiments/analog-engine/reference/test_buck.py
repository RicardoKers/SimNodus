# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *
np.set_printoptions(precision=4, linewidth=150)

for sync in (True, False):
    c = buck(sync=sync); cc = c.compile()
    T_end, h = 0.2e-3, 20e-9
    t = np.arange(int(round(T_end/h))+1)*h
    be = edge_steps(c.ctrl, t)
    g = make_grid(T_end, h, "trap", be_at=be)
    x0 = np.zeros(cc.n)
    t0=time.time(); Xs, its = solve_sequential(cc, g, x0); t1=time.time()
    res = solve_scan(cc, g, x0, tol=TIGHT, verbose=False); t2=time.time()
    print(f"BUCK sync={sync} names {cc.names} r={cc.r} N={g.N}")
    print("  seq iters total", its.sum(), "mean", its.mean().round(3), "time", round(t1-t0,2))
    print("  scan iters", res.iters, "conv", res.converged, "time", round(t2-t1,2), " max|scan-seq|", np.max(np.abs(res.X[0]-Xs)))
    print("  hist ratios", [f"{h['ratio']:.1e}{'L' if h['limited'] else ''}" for h in res.history])
    io = cc.names.index("out"); iL = cc.names.index("I(L1)")
    print("  vout(end)", Xs[-1, io], " iL(end)", Xs[-1, iL])
