# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import json, numpy as np
from scanspice import *
from circuits import *
from seq_numba import solve_sequential_numba
out = {}
def load(f):
    d = np.loadtxt(f)
    return d
# rectifier
d = load("ngspice_runs/rect_out.txt"); tn, vn = d[:,0], d[:,1]
c = rectifier(); cc = c.compile(); g = make_grid(0.1, 5e-6, "trap")
r = solve_scan(cc, g, np.zeros(cc.n), tol=SPICE, limit=False)
vo = np.interp(tn, g.t, r.X[0][:, cc.names.index("out")])
out["rect"] = dict(max_abs_V=float(np.max(np.abs(vo-vn))), vpk=float(vn.max()), scan_iters=r.iters)
print(f"rectifier: max|v_scan - v_ngspice| = {np.max(np.abs(vo-vn))*1e3:.2f} mV (peak {vn.max():.3f} V), iters {r.iters}")
# buck (exponential, TRAP and Gear)
c = buck(sync=False); cc = c.compile(); T_end, h = 2e-3, 20e-9
t = np.arange(int(round(T_end/h))+1)*h
g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
Xn, _ = solve_sequential_numba(cc, g, np.zeros(cc.n), tol=SPICE)
gb = make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
rb = solve_homotopy(cc, gb, np.zeros(cc.n), stages=(10.0, 0.1, 1e-3, 1e-6, 0.0), tol=SPICE, max_it=300)
for f, lab in (("ngspice_runs/buck_out.txt", "trap"), ("ngspice_runs/buckg_out.txt", "gear")):
    d = load(f); tn, vn, iln = d[:,0], d[:,1], d[:,3]
    for X, nm in ((Xn, "seq TRAP 20ns"), (rb.X[0], "scan BDF2 20ns")):
        vo = np.interp(tn, t, X[:, cc.names.index("out")]); il = np.interp(tn, t, X[:, cc.names.index("I(L1)")])
        e_v = np.max(np.abs(vo-vn)); e_i = np.max(np.abs(il-iln))
        # mean over the last period
        m = tn > T_end - 10e-6
        print(f"buck ngspice-{lab} vs {nm}: max|dv|={e_v*1e3:.1f} mV max|diL|={e_i*1e3:.1f} mA | final vout: ng {vn[m].mean():.4f} V, ours {vo[m].mean():.4f} V")
        out[f"buck_{lab}_vs_{nm}"] = dict(max_dv=float(e_v), max_di=float(e_i), vout_ng=float(vn[m].mean()), vout_ours=float(vo[m].mean()))
print("homotopy BDF2 iters", rb.iters, rb.timings)
# ring: period
d = load("ngspice_runs/ring_out.txt"); tn, vn = d[:,0], d[:,1]
cr = np.nonzero((vn[:-1] < 0.9) & (vn[1:] >= 0.9))[0]
per_ng = np.diff(tn[cr]).mean()*1e9
c = ring_oscillator(); cc = c.compile(); x0 = np.zeros(cc.n)
for k in range(5): x0[cc.names.index(f"n{k}")] = 1.8 if k % 2 == 0 else 0.0
x0[cc.names.index("vdd")] = 1.8
g = make_grid(5e-9, 2e-12, "trap")
r = solve_scan(cc, g, x0, tol=SPICE, limit=False, max_it=400)
v = r.X[0][:, cc.names.index("n0")]
cr2 = np.nonzero((v[:-1] < 0.9) & (v[1:] >= 0.9))[0]
per = np.diff(g.t[cr2]).mean()*1e9
vi = np.interp(tn, g.t, v)
print(f"ring: period ngspice {per_ng:.4f} ns, scan {per:.4f} ns; max|dv| {np.max(np.abs(vi-vn))*1e3:.1f} mV")
out["ring"] = dict(period_ng_ns=float(per_ng), period_scan_ns=float(per), max_dv=float(np.max(np.abs(vi-vn))))
json.dump(out, open("results_ngspice_cmp.json","w"), indent=1)
