# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import numpy as np
from scanspice import *
from circuits import *
c = buck(sync=False); cc = c.compile()
T_end, h = 0.5e-3, 20e-9
t = np.arange(int(round(T_end/h))+1)*h
g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
x0 = np.zeros(cc.n)
Xs, its = solve_sequential(cc, g, x0)
iL = cc.names.index("I(L1)"); io = cc.names.index("out"); isw = cc.names.index("sw")
il = Xs[:, iL]
print("min iL", il.min(), "at t(us)", g.t[np.argmin(il)]*1e6)
dcm = np.nonzero(il < 1e-3)[0]
print("points with iL<1mA:", dcm.size, " first at t(us)=", g.t[dcm[0]]*1e6 if dcm.size else None)
print("vout max", Xs[:, io].max(), "at", g.t[np.argmax(Xs[:,io])]*1e6, "us")
# sign oscillation of iL in DCM (trapezoidal ringing)?
seg = il[dcm[0]:dcm[0]+12] if dcm.size else []
print("iL at the first DCM points:", np.array2string(np.asarray(seg), precision=3))
print("vsw at the same points:", np.array2string(Xs[dcm[0]:dcm[0]+12, isw] if dcm.size else np.zeros(0), precision=3))
# DCM points after start-up
late = dcm[dcm > 1000]
print("DCM after 20us: n", late.size, " first t(us)", g.t[late[0]]*1e6 if late.size else None, " last", g.t[late[-1]]*1e6 if late.size else None)
k = late[0] if late.size else 0
print("iL:", np.array2string(il[k-3:k+15], precision=4))
print("vsw:", np.array2string(Xs[k-3:k+15, isw], precision=3))
print("alpha/beta steps:", g.beta[k-3:k+15])
