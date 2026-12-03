# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import numpy as np
from scanspice import *
from circuits import *
c = buck(sync=False); cc = c.compile()
T_end, h = 0.2e-3, 20e-9
t = np.arange(int(round(T_end/h))+1)*h
g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
x0 = np.zeros(cc.n)
Xs, its = solve_sequential(cc, g, x0)
u = cc.sources(g.t); gsw = cc.switch_g(g.t); Q = algebraic_basis(cc)
print("Q^T rows:\n", Q.T.round(3))
X = np.repeat(x0[None,None,:], g.N, axis=1)
st = EvalState(vd=X @ cc.Inc_d.T)
for it in range(1, 16):
    X, st, kloc = project_algebraic(cc, X, u[1:], gsw[1:], st, Q, TIGHT)
    R, J, _, _ = residual(cc, X, np.zeros((1,cc.n)), g, u, gsw, st, cc.S, limit=False)
    dX = newton_step(cc, R, J, g, cc.S)
    Xn = X + dX
    atol = np.where(cc.is_current, TIGHT.abstol, TIGHT.vntol)
    sc = TIGHT.reltol*np.maximum(abs(X),abs(Xn)) + atol
    rat = abs(dX)/sc
    k = np.unravel_index(np.argmax(rat), rat.shape)
    err = np.max(np.abs(X[0]-Xs[1:]), axis=0)
    print(f"it {it:2d} loc {kloc:2d} maxratio {rat.max():.2e} at step {k[1]} var {cc.names[k[2]]} x={X[k]:.4g} dx={dX[k]:.4g} | err vs seq per var {np.array2string(err, precision=3)}")
    X = Xn
