# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import numpy as np
from scanspice import *
from circuits import *
c = buck(sync=False); cc = c.compile()
T_end, h = 0.2e-3, 20e-9
g = make_grid(T_end, h, "be")
x0 = np.zeros(cc.n)
Xs, its = solve_sequential(cc, g, x0)
u = cc.sources(g.t); gsw = cc.switch_g(g.t)
N = g.N
X = np.repeat(x0[None,None,:], N, axis=1)
st = EvalState(vd=X @ cc.Inc_d.T)
isw = cc.names.index("sw"); iL = cc.names.index("I(L1)")
for it in range(1, 41):
    R, J, st_new, lim = residual(cc, X, np.zeros((1,cc.n)), g, u, gsw, st, cc.S)
    dX = newton_step(cc, R, J, g, cc.S)
    st = st_new
    X = X + dX
    err = np.max(np.abs(X[0]-Xs[1:]), axis=1)
    bad = np.nonzero(err > 1e-6)[0]
    front = bad[0] if bad.size else N
    # diode on/off mismatch: diode voltage > 0.5 in seq vs iterate
    vd_it = -X[0,:,isw]; vd_seq = -Xs[1:,isw]
    mism = np.sum((vd_it>0.3) != (vd_seq>0.3))
    print(f"it {it:2d} front(step) {front:6d} ({front*h*1e6:7.2f} us)  n_bad {bad.size:6d}  diode-state mismatches {mism:6d}  max err sw {np.max(np.abs(X[0,:,isw]-Xs[1:,isw])):.3g} iL {np.max(np.abs(X[0,:,iL]-Xs[1:,iL])):.3g}  limited {lim}")
