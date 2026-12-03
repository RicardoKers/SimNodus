# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, numpy as np
from scanspice import *
from circuits import *

np.set_printoptions(precision=4, suppress=False, linewidth=150)

# 1) Linear RC: analytic + seq + scan (TRAP)
c = rc_lowpass(R=1e3, C=1e-6); cc = c.compile()
g = make_grid(5e-3, 1e-6, "trap")
x0 = np.zeros(cc.n)
Xs, its = solve_sequential(cc, g, x0)
res = solve_scan(cc, g, x0, tol=TIGHT)
iout = cc.names.index("out")
an = 1 - np.exp(-g.t/1e-3)
print("RC: names", cc.names, "r=", cc.r)
print("RC seq vs analytic max err", np.max(np.abs(Xs[:, iout]-an)), " seq iters mean", its.mean())
print("RC scan iters", res.iters, "conv", res.converged, " max|scan-seq|", np.max(np.abs(res.X[0]-Xs)))

# 2) rectifier, short
c = rectifier(); cc = c.compile()
g = make_grid(0.04, 5e-6, "trap")
x0 = np.zeros(cc.n)
t0=time.time(); Xs, its = solve_sequential(cc, g, x0); t1=time.time()
res = solve_scan(cc, g, x0, tol=TIGHT, verbose=True); t2=time.time()
print("RECT names", cc.names, "N", g.N)
print("RECT seq iters total", its.sum(), "mean", its.mean(), "time", t1-t0)
print("RECT scan iters", res.iters, "conv", res.converged, "time", t2-t1, " max|scan-seq|", np.max(np.abs(res.X[0]-Xs)))
