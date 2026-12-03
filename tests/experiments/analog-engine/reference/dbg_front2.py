# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import numpy as np
from scanspice import *
from circuits import *
c = buck(sync=False); cc = c.compile()
T_end, h = 0.2e-3, 20e-9
t = np.arange(int(round(T_end/h))+1)*h
g = make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
x0 = np.zeros(cc.n)
Xs, its = solve_sequential_lms(cc, g, x0)
u = cc.sources(g.t); gsw = cc.switch_g(g.t)
N = g.N
X = np.repeat(x0[None,None,:], N, axis=1)
st = EvalState(vd=X @ cc.Inc_d.T)
isw = cc.names.index("sw"); iL = cc.names.index("I(L1)")
for it in range(1, 100):
    R, J, st, lim = residual_lms(cc, X, np.zeros((1,cc.n)), g, u, gsw, st, cc.S)
    dX = newton_step_lms(cc, R, J, g, cc.S)
    X = X + dX
    err = np.max(np.abs(X[0]-Xs[1:]), axis=1)
    bad = np.nonzero(err > 1e-6)[0]
    front = bad[0] if bad.size else N
    vd_it = -X[0,:,isw]; vd_seq = -Xs[1:,isw]
    mism = np.sum((vd_it>0.3) != (vd_seq>0.3))
    if it <= 12 or it % 10 == 0:
        print(f"it {it:2d} front {front:6d} ({front*h*1e6:6.2f}us) n_bad {bad.size:6d} diode-mism {mism:5d} max|sw| {np.max(np.abs(X[0,:,isw])):.3g} min iL {X[0,:,iL].min():.3g}")
    if bad.size == 0: print("converged at", it); break
