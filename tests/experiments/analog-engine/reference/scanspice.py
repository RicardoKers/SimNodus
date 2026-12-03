# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""
scanspice - prototype of transient circuit simulation with Newton over the
whole trajectory and an associative scan (parallelism in time).

Formulation (MNA, DAE):   f(x, t) + d/dt q(x) = 0,   q(x) = P S P^T x
  x  : node voltages + branch currents (voltage sources, inductors), dim n
  P  : (n, r) incidence of the dynamic elements (capacitors, inductors)
  S  : (r,)   capacitances (+C) and inductances (-L) - linear elements

Discretization at step n (BE: alpha=1/h, beta=0 ; TRAP: alpha=2/h, beta=1):
  qd_n = alpha_n * S * (y_n - y_{n-1}) - beta_n * qd_{n-1},   y = P^T x
  R_n  = f(x_n, t_n) + P qd_n = 0

Newton over the whole trajectory: the correction satisfies an affine
recurrence of dimension r (number of dynamic elements), solved with an
associative scan at O(log N) depth:
  w_n = M_n w_{n-1} + c_n
See README.md for the derivation.

All functions work with axes (B, N, ...) - B instances (ensemble),
N time points - and serve both NumPy and CuPy (xp).
"""
from __future__ import annotations

import math
import time
from dataclasses import dataclass, field

import numpy as np

K_BOLTZ = 1.380649e-23
Q_E = 1.602176634e-19
VT_300 = K_BOLTZ * 300.15 / Q_E          # 27 C, the ngspice default


# --------------------------------------------------------------------------
# Circuit description
# --------------------------------------------------------------------------
class Circuit:
    """Simple netlist builder. Nodes by name; '0' is ground."""

    def __init__(self, name: str = "circuit"):
        self.name = name
        self._idx: dict[str, int] = {}
        self.node_names: list[str] = []
        self.R_: list = []
        self.C_: list = []
        self.L_: list = []
        self.V_: list = []
        self.D_: list = []
        self.SW_: list = []
        self.M_: list = []
        self.CH_: list = []

    def node(self, name: str) -> int:
        if name in ("0", "gnd", "GND"):
            return -1
        if name not in self._idx:
            self._idx[name] = len(self.node_names)
            self.node_names.append(name)
        return self._idx[name]

    def R(self, name, a, b, value):
        self.R_.append((name, self.node(a), self.node(b), float(value)))

    def C(self, name, a, b, value):
        self.C_.append((name, self.node(a), self.node(b), float(value)))

    def L(self, name, a, b, value):
        self.L_.append((name, self.node(a), self.node(b), float(value)))

    def V(self, name, p, m, wave):
        """wave: constant or vectorized function t -> V."""
        self.V_.append((name, self.node(p), self.node(m), wave))

    def D(self, name, a, k, Is=1e-14, n=1.0):
        self.D_.append((name, self.node(a), self.node(k), float(Is), float(n)))

    def SW(self, name, a, b, ctrl, ron=0.05, roff=1e6):
        """Time-controlled switch: ctrl(t) -> 0/1 (vectorized)."""
        self.SW_.append((name, self.node(a), self.node(b), ctrl, float(ron), float(roff)))

    def NMOS(self, name, d, g, s, beta, vt, lam=0.0):
        self.M_.append((name, self.node(d), self.node(g), self.node(s), +1.0, float(beta), float(vt), float(lam)))

    def PMOS(self, name, d, g, s, beta, vt, lam=0.0):
        """vt is the magnitude of the threshold voltage."""
        self.M_.append((name, self.node(d), self.node(g), self.node(s), -1.0, float(beta), float(abs(vt)), float(lam)))

    def CHUA(self, name, a, b, Ga, Gb, E, eps=1e-2):
        """Chua diode (smoothed piecewise linear)."""
        self.CH_.append((name, self.node(a), self.node(b), float(Ga), float(Gb), float(E), float(eps)))

    def compile(self, gmin=1e-12) -> "Compiled":
        return Compiled(self, gmin)


def _inc(rows, n):
    """Incidence matrix (len(rows), n): +1 at a, -1 at b (ground omitted)."""
    A = np.zeros((len(rows), n))
    for k, (a, b) in enumerate(rows):
        if a >= 0:
            A[k, a] += 1.0
        if b >= 0:
            A[k, b] -= 1.0
    return A


class Compiled:
    """Circuit compiled into dense matrices (prototype: small n)."""

    def __init__(self, ckt: Circuit, gmin: float):
        self.ckt = ckt
        nn = len(ckt.node_names)
        nb = len(ckt.V_) + len(ckt.L_)
        n = nn + nb
        self.nn, self.n = nn, n
        self.names = list(ckt.node_names) + [f"I({v[0]})" for v in ckt.V_] + [f"I({l[0]})" for l in ckt.L_]
        self.is_current = np.array([False] * nn + [True] * nb)
        A = np.zeros((n, n))
        # resistors
        for (_, a, b, R) in ckt.R_:
            g = 1.0 / R
            for (i, si) in ((a, 1), (b, -1)):
                for (j, sj) in ((a, 1), (b, -1)):
                    if i >= 0 and j >= 0:
                        A[i, j] += si * sj * g
        # voltage sources
        self.vsrc = []
        k = nn
        for (name, p, m, wave) in ckt.V_:
            if p >= 0:
                A[p, k] += 1.0
                A[k, p] += 1.0
            if m >= 0:
                A[m, k] -= 1.0
                A[k, m] -= 1.0
            self.vsrc.append((k, wave))
            k += 1
        # inductors: branch row f = va - vb ; q = -L i
        dyn_cols, S = [], []
        for (name, a, b, Lv) in ckt.L_:
            if a >= 0:
                A[a, k] += 1.0
                A[k, a] += 1.0
            if b >= 0:
                A[b, k] -= 1.0
                A[k, b] -= 1.0
            col = np.zeros(n)
            col[k] = 1.0
            dyn_cols.append(col)
            S.append(-Lv)
            k += 1
        # capacitors
        for (name, a, b, Cv) in ckt.C_:
            col = np.zeros(n)
            if a >= 0:
                col[a] += 1.0
            if b >= 0:
                col[b] -= 1.0
            dyn_cols.append(col)
            S.append(Cv)
        self.A_lin = A
        self.P = np.array(dyn_cols).T if dyn_cols else np.zeros((n, 0))
        self.S = np.array(S)
        self.r = self.P.shape[1]
        self.dyn_names = [f"L:{l[0]}" for l in ckt.L_] + [f"C:{c[0]}" for c in ckt.C_]
        # switches
        self.sw = ckt.SW_
        self.nsw = len(ckt.SW_)
        self.Inc_sw = _inc([(s[1], s[2]) for s in ckt.SW_], n)
        # diodes
        self.nd = len(ckt.D_)
        self.Inc_d = _inc([(d[1], d[2]) for d in ckt.D_], n)
        self.d_Is = np.array([d[3] for d in ckt.D_])
        self.d_nVt = np.array([d[4] * VT_300 for d in ckt.D_])
        self.d_vcrit = self.d_nVt * np.log(self.d_nVt / (math.sqrt(2.0) * np.maximum(self.d_Is, 1e-300))) if self.nd else np.zeros(0)
        # MOSFETs (indices into the extended x: ground = n)
        self.nm = len(ckt.M_)
        g2e = lambda i: n if i < 0 else i
        self.m_d = np.array([g2e(m[1]) for m in ckt.M_], dtype=int)
        self.m_g = np.array([g2e(m[2]) for m in ckt.M_], dtype=int)
        self.m_s = np.array([g2e(m[3]) for m in ckt.M_], dtype=int)
        self.m_pol = np.array([m[4] for m in ckt.M_])
        self.m_beta = np.array([m[5] for m in ckt.M_])
        self.m_vt = np.array([m[6] for m in ckt.M_])
        self.m_lam = np.array([m[7] for m in ckt.M_])
        E = np.eye(n + 1)
        self.m_Ed = E[self.m_d] if self.nm else np.zeros((0, n + 1))
        self.m_Eg = E[self.m_g] if self.nm else np.zeros((0, n + 1))
        self.m_Es = E[self.m_s] if self.nm else np.zeros((0, n + 1))
        # Chua
        self.nch = len(ckt.CH_)
        self.Inc_ch = _inc([(c[1], c[2]) for c in ckt.CH_], n)
        self.ch_par = np.array([c[3:] for c in ckt.CH_]) if self.nch else np.zeros((0, 4))
        self.gmin = gmin

    # ----------------------------------------------------------------------
    def sources(self, t):
        """u (len(t), n): f = A x + devices - u."""
        t = np.asarray(t, dtype=float)
        u = np.zeros((t.size, self.n))
        for (k, wave) in self.vsrc:
            u[:, k] = wave(t) if callable(wave) else wave
        return u

    def switch_g(self, t):
        t = np.asarray(t, dtype=float)
        g = np.zeros((t.size, self.nsw))
        for j, (_, a, b, ctrl, ron, roff) in enumerate(self.sw):
            s = ctrl(t)
            g[:, j] = s / ron + (1.0 - s) / roff
        return g


# --------------------------------------------------------------------------
# Vectorized device models
# --------------------------------------------------------------------------
def pnjlim(vnew, vold, vt, vcrit):
    """Junction voltage limiting of SPICE3/ngspice (vectorized)."""
    big = (vnew > vcrit) & (np.abs(vnew - vold) > 2.0 * vt)
    arg = 1.0 + (vnew - vold) / vt
    up = np.where(arg > 0, vold + vt * np.log(np.maximum(arg, 1e-300)), vcrit)
    lo = vt * np.log(np.maximum(vnew / vt, 1e-300))
    v1 = np.where(vold > 0, up, lo)
    # negative branch (ngspice >= 26)
    argn = np.where(vold > 0, -vold - 1.0, 2.0 * vold - 1.0)
    neg = (~big) & (vnew < 0) & (vnew < argn)
    out = np.where(big, v1, np.where(neg, argn, vnew))
    return out, big | neg


def diode_ig(v, Is, nVt, gmin, kmax=40.0):
    vmax = kmax * nVt
    e = np.exp(np.minimum(v, vmax) / nVt)
    i = Is * (e - 1.0) + gmin * v
    g = Is * e / nVt + gmin
    i = np.where(v > vmax, i + Is * e / nVt * (v - vmax), i)
    return i, g


def level1(vgs, vds, beta, vt, lam, gmin):
    """Shichman-Hodges (level 1), vds >= 0. Returns I, gm, gds."""
    vov = vgs - vt
    on = vov > 0
    sat = vds >= vov
    f = 1.0 + lam * vds
    It = beta * (vov * vds - 0.5 * vds * vds) * f
    gmt = beta * vds * f
    gdst = beta * (vov - vds) * f + beta * (vov * vds - 0.5 * vds * vds) * lam
    Isat = 0.5 * beta * vov * vov * f
    gms = beta * vov * f
    gdss = 0.5 * beta * vov * vov * lam
    I = np.where(on, np.where(sat, Isat, It), 0.0) + gmin * vds
    gm = np.where(on, np.where(sat, gms, gmt), 0.0)
    gds = np.where(on, np.where(sat, gdss, gdst), 0.0) + gmin
    return I, gm, gds


def mos_eval(vd, vg, vs, pol, beta, vt, lam, gmin):
    """Drain->source current and derivatives with respect to (vd, vg, vs)."""
    vd_, vg_, vs_ = pol * vd, pol * vg, pol * vs
    vds = vd_ - vs_
    rev = vds < 0
    vgs_e = np.where(rev, vg_ - vd_, vg_ - vs_)
    vds_e = np.abs(vds)
    I, gm, gds = level1(vgs_e, vds_e, beta, vt, lam, gmin)
    Id_ = np.where(rev, -I, I)
    dd = np.where(rev, gm + gds, gds)
    dg = np.where(rev, -gm, gm)
    ds = np.where(rev, -gds, -gm - gds)
    return pol * Id_, dd, dg, ds


def chua_ig(v, Ga, Gb, E, eps):
    sp = np.sqrt((v + E) ** 2 + eps ** 2)
    sm = np.sqrt((v - E) ** 2 + eps ** 2)
    i = Gb * v + 0.5 * (Ga - Gb) * (sp - sm)
    g = Gb + 0.5 * (Ga - Gb) * ((v + E) / sp - (v - E) / sm)
    return i, g


# --------------------------------------------------------------------------
# Static evaluation: F (resistive currents - sources) and Jacobian
# --------------------------------------------------------------------------
@dataclass
class EvalState:
    vd: np.ndarray | None = None      # diode evaluation voltages (limiting)


def eval_static(cc: Compiled, X, u, gsw, st: EvalState | None, limit=True, A_lin=None, gshunt=0.0):
    """X: (B, M, n); u: (M, n); gsw: (M, nsw) or (B, M, nsw).
    Returns F (B, M, n), J (B, M, n, n), new state, whether limiting occurred."""
    B, M, n = X.shape
    A = cc.A_lin if A_lin is None else A_lin            # (n,n) or (B,n,n)
    if A.ndim == 2:
        F = X @ A.T - u[None]
        J = np.broadcast_to(A, (B, M, n, n)).copy()
    else:
        F = np.einsum("bij,bmj->bmi", A, X) - u[None]
        J = np.broadcast_to(A[:, None], (B, M, n, n)).copy()
    limited = False
    new_st = EvalState()
    if cc.nsw:
        v = X @ cc.Inc_sw.T
        g = np.broadcast_to(gsw, v.shape)
        F += (g * v) @ cc.Inc_sw
        J += np.einsum("bmd,di,dj->bmij", g, cc.Inc_sw, cc.Inc_sw)
    if cc.nd:
        vraw = X @ cc.Inc_d.T
        if limit and st is not None and st.vd is not None:
            vev, lim = pnjlim(vraw, st.vd, cc.d_nVt, cc.d_vcrit)
            limited = bool(np.any(lim))
        else:
            vev = vraw
        i, g = diode_ig(vev, cc.d_Is, cc.d_nVt, cc.gmin + gshunt)
        ilin = i + g * (vraw - vev)
        F += ilin @ cc.Inc_d
        J += np.einsum("bmd,di,dj->bmij", g, cc.Inc_d, cc.Inc_d)
        new_st.vd = vev
    if cc.nm:
        Xe = np.concatenate([X, np.zeros((B, M, 1))], axis=-1)
        vd, vg, vs = Xe[..., cc.m_d], Xe[..., cc.m_g], Xe[..., cc.m_s]
        Id, dd, dg, ds = mos_eval(vd, vg, vs, cc.m_pol, cc.m_beta, cc.m_vt, cc.m_lam, cc.gmin + gshunt)
        Out = cc.m_Ed - cc.m_Es                                   # (nm, n+1)
        Fe = Id @ Out
        Je = (np.einsum("bmk,ki,kj->bmij", dd, Out, cc.m_Ed)
              + np.einsum("bmk,ki,kj->bmij", dg, Out, cc.m_Eg)
              + np.einsum("bmk,ki,kj->bmij", ds, Out, cc.m_Es))
        F += Fe[..., :n]
        J += Je[..., :n, :n]
    if cc.nch:
        v = X @ cc.Inc_ch.T
        Ga, Gb, E, eps = (cc.ch_par[:, j] for j in range(4))
        i, g = chua_ig(v, Ga, Gb, E, eps)
        F += i @ cc.Inc_ch
        J += np.einsum("bmd,di,dj->bmij", g, cc.Inc_ch, cc.Inc_ch)
    return F, J, new_st, limited


# --------------------------------------------------------------------------
# Time grid and integration method
# --------------------------------------------------------------------------
@dataclass
class Grid:
    t: np.ndarray                  # (N+1,) time points t0..tN
    alpha: np.ndarray              # (N,) for steps 1..N
    beta: np.ndarray               # (N,)

    @property
    def N(self):
        return self.t.size - 1


def make_grid(t_end, h, method="trap", be_first=True, be_at=None, t0=0.0):
    N = int(round((t_end - t0) / h))
    t = t0 + h * np.arange(N + 1)
    hs = np.diff(t)
    if method == "be":
        alpha, beta = 1.0 / hs, np.zeros(N)
    else:
        alpha, beta = 2.0 / hs, np.ones(N)
        if be_first:
            alpha[0], beta[0] = 1.0 / hs[0], 0.0
        if be_at is not None:                     # BE steps after discontinuities
            idx = np.asarray(be_at, dtype=int)
            idx = idx[(idx >= 0) & (idx < N)]
            alpha[idx], beta[idx] = 1.0 / hs[idx], 0.0
    return Grid(t, alpha, beta)


# --------------------------------------------------------------------------
# Associative scans (Hillis-Steele, axis 1)
# --------------------------------------------------------------------------
def scan_affine(M, c):
    """w_n = M_n w_{n-1} + c_n, w_{-1} = 0. M: (B,N,r,r), c: (B,N,r)."""
    A, b = M.copy(), c.copy()
    N = M.shape[1]
    d = 1
    while d < N:
        A2, b2 = A.copy(), b.copy()
        A2[:, d:] = A[:, d:] @ A[:, :-d]
        b2[:, d:] = np.einsum("bnij,bnj->bni", A[:, d:], b[:, :-d]) + b[:, d:]
        A, b = A2, b2
        d *= 2
    return b


def scan_diag(a, b):
    """q_n = a_n * q_{n-1} + b_n (element-wise), q_{-1} = 0."""
    A = np.broadcast_to(a, b.shape).copy()
    bb = b.copy()
    N = b.shape[1]
    d = 1
    while d < N:
        A2, b2 = A.copy(), bb.copy()
        A2[:, d:] = A[:, d:] * A[:, :-d]
        b2[:, d:] = A[:, d:] * bb[:, :-d] + bb[:, d:]
        A, bb = A2, b2
        d *= 2
    return bb


# --------------------------------------------------------------------------
# Tolerances (SPICE style)
# --------------------------------------------------------------------------
@dataclass
class Tol:
    reltol: float = 1e-3
    vntol: float = 1e-6
    abstol: float = 1e-12

    def ok(self, cc: Compiled, x_old, x_new):
        atol = np.where(cc.is_current, self.abstol, self.vntol)
        scale = self.reltol * np.maximum(np.abs(x_old), np.abs(x_new)) + atol
        return np.abs(x_new - x_old) <= scale

    def ratio(self, cc: Compiled, x_old, x_new):
        atol = np.where(cc.is_current, self.abstol, self.vntol)
        scale = self.reltol * np.maximum(np.abs(x_old), np.abs(x_new)) + atol
        return float(np.max(np.abs(x_new - x_old) / scale))


TIGHT = Tol(reltol=1e-9, vntol=1e-9, abstol=1e-12)
SPICE = Tol()


# --------------------------------------------------------------------------
# Reference solver: step by step (same discrete equations)
# --------------------------------------------------------------------------
def solve_sequential(cc: Compiled, grid: Grid, x0, tol: Tol = TIGHT, max_it=100, S=None, A_lin=None):
    """Newton per step. x0: (n,) initial state (only P^T x0 matters)."""
    N, n, r = grid.N, cc.n, cc.r
    S = cc.S if S is None else S
    u = cc.sources(grid.t)
    gsw = cc.switch_g(grid.t)
    P = cc.P
    PSPt = (P * S) @ P.T
    X = np.zeros((N + 1, n))
    X[0] = x0
    y_prev = P.T @ x0
    qd_prev = np.zeros(r)
    st = EvalState(vd=(cc.Inc_d @ x0) if cc.nd else None)
    iters = np.zeros(N, dtype=int)
    x = x0.copy()
    for k in range(1, N + 1):
        a, b = grid.alpha[k - 1], grid.beta[k - 1]
        for it in range(1, max_it + 1):
            F, J, st_new, lim = eval_static(cc, x[None, None], u[k:k + 1], gsw[k:k + 1], st, A_lin=A_lin)
            y = P.T @ x
            qd = a * S * (y - y_prev) - b * qd_prev
            R = F[0, 0] + P @ qd
            D = J[0, 0] + a * PSPt
            dx = np.linalg.solve(D, -R)
            st = st_new
            x_new = x + dx
            conv = (not lim) and bool(np.all(tol.ok(cc, x, x_new)))
            x = x_new
            if conv:
                break
        iters[k - 1] = it
        y = P.T @ x
        qd_prev = a * S * (y - y_prev) - b * qd_prev
        y_prev = y
        X[k] = x
    return X, iters


# --------------------------------------------------------------------------
# Time-parallel solver: trajectory Newton + associative scan
# --------------------------------------------------------------------------
@dataclass
class ScanResult:
    X: np.ndarray                 # (B, N+1, n)
    iters: int
    converged: bool
    history: list = field(default_factory=list)
    timings: dict = field(default_factory=dict)


def residual(cc, X, x0, grid, u, gsw, st, S, A_lin=None, limit=True):
    """X: (B, N, n) trajectory (time points 1..N). Returns R, J, state, limiting."""
    B, N, n = X.shape
    P = cc.P
    F, J, st_new, lim = eval_static(cc, X, u[1:], gsw[1:], st, limit=limit, A_lin=A_lin)
    Y = X @ P                                              # (B,N,r)
    y0 = (x0 @ P)[:, None, :]                              # (B,1,r)
    Yprev = np.concatenate([y0, Y[:, :-1]], axis=1)
    Sb = S if S.ndim == 1 else S[:, None, :]
    bq = grid.alpha[None, :, None] * Sb * (Y - Yprev)
    aq = -grid.beta[None, :, None]
    qd = scan_diag(np.broadcast_to(aq, bq.shape), bq)      # qd_0 = 0
    R = F + qd @ P.T
    return R, J, st_new, lim


def newton_step(cc, R, J, grid, S, dtype=np.float64):
    """Newton correction of the whole trajectory (B, N, n)."""
    B, N, n = R.shape
    P, r = cc.P, cc.r
    Sb = S if S.ndim == 1 else S[:, None, :]               # (r,) or (B,1,r)
    if S.ndim == 1:
        PSPt = (P * S) @ P.T
        D = J + grid.alpha[None, :, None, None] * PSPt[None, None]
    else:
        PSPt = np.einsum("ir,br,jr->bij", P, S, P)
        D = J + grid.alpha[None, :, None, None] * PSPt[:, None]
    RHS = np.concatenate([np.broadcast_to(P, (B, N, n, r)), R[..., None]], axis=-1)
    D_, RHS_ = D.astype(dtype), RHS.astype(dtype)
    Ysol = np.linalg.solve(D_, RHS_)                         # (B,N,n,r+1)
    YP, YR = Ysol[..., :r], Ysol[..., r]
    Zp = np.einsum("ir,bnis->bnrs", P.astype(dtype), YP)    # (B,N,r,r)
    z = YR @ P.astype(dtype)                                 # (B,N,r)
    a_next = np.concatenate([grid.alpha[1:], [0.0]])
    b_next = np.concatenate([grid.beta[1:], [0.0]])
    coef = (a_next + b_next * grid.alpha).astype(dtype)
    Sd = np.asarray(Sb, dtype=dtype)
    if S.ndim == 1:
        SZ = Sd[None, None, :, None] * Zp
        Sz = Sd[None, None, :] * z
    else:
        SZ = Sd[:, :, :, None] * Zp
        Sz = Sd * z
    M = coef[None, :, None, None] * SZ - b_next.astype(dtype)[None, :, None, None] * np.eye(r, dtype=dtype)
    c = -coef[None, :, None] * Sz
    W = scan_affine(M, c)                                    # w_1..w_N
    Wprev = np.concatenate([np.zeros((B, 1, r), dtype=dtype), W[:, :-1]], axis=1)
    dX = np.einsum("bnir,bnr->bni", YP, Wprev) - YR
    return dX.astype(np.float64)


def solve_scan(cc: Compiled, grid: Grid, x0, X_init=None, tol: Tol = TIGHT, max_it=200,
               dtype=np.float64, S=None, A_lin=None, vlimit=None, verbose=False, limit=True,
               record=None):
    """Newton over the whole trajectory. x0: (B, n) or (n,). X_init: (B, N, n)."""
    x0 = np.atleast_2d(np.asarray(x0, dtype=float))
    B, n = x0.shape
    N = grid.N
    S = cc.S if S is None else np.asarray(S, dtype=float)
    u = cc.sources(grid.t)
    gsw = cc.switch_g(grid.t)
    X = np.repeat(x0[:, None, :], N, axis=1) if X_init is None else np.array(X_init, dtype=float)
    st = EvalState(vd=X @ cc.Inc_d.T if cc.nd else None)
    hist = []
    t_res = t_step = 0.0
    converged = False
    it = 0
    for it in range(1, max_it + 1):
        t1 = time.perf_counter()
        R, J, st_new, lim = residual(cc, X, x0, grid, u, gsw, st, S, A_lin, limit=limit)
        t2 = time.perf_counter()
        if not np.all(np.isfinite(R)):
            raise FloatingPointError("non-finite residual")
        dX = newton_step(cc, R, J, grid, S, dtype)
        if record is not None:
            record(it, X, dX)
        t3 = time.perf_counter()
        t_res += t2 - t1
        t_step += t3 - t2
        if vlimit is not None:                    # optional global limiting
            m = np.max(np.abs(dX[..., ~cc.is_current]))
            if m > vlimit:
                dX *= vlimit / m
        st = st_new
        X_new = X + dX
        ratio = tol.ratio(cc, X, X_new)
        hist.append(dict(it=it, ratio=ratio, rmax=float(np.max(np.abs(R))), limited=lim))
        if verbose:
            print(f"  it {it:3d}  max|dx|/tol={ratio:10.3e}  max|R|={hist[-1]['rmax']:.3e}  lim={lim}")
        X = X_new
        if ratio <= 1.0 and not lim:
            converged = True
            break
    Xfull = np.concatenate([x0[:, None, :], X], axis=1)
    return ScanResult(Xfull, it, converged, hist, dict(residual_s=t_res, newton_step_s=t_step))


# --------------------------------------------------------------------------
# Local algebraic projection (two-level Newton)
# --------------------------------------------------------------------------
def algebraic_basis(cc: Compiled):
    """Q: basis of null(P^T) (n x (n-r)). Q^T R contains only algebraic equations."""
    if cc.r == 0:
        return np.eye(cc.n)
    U, s, Vt = np.linalg.svd(cc.P, full_matrices=True)
    rank = int(np.sum(s > 1e-12 * s.max()))
    return U[:, rank:]


def project_algebraic(cc: Compiled, X, u, gsw, st, Q, tol: Tol, max_it=60, A_lin=None):
    """At each time point, with y = P^T x fixed, solve Q^T f(x) = 0 (parallel in time).
    Returns the projected X, the device state and the number of local iterations."""
    B, N, n = X.shape
    m = Q.shape[1]
    if m == 0:
        return X, st, 0
    P = cc.P
    bottom = np.broadcast_to(P.T, (B, N, cc.r, n))
    k = 0
    for k in range(1, max_it + 1):
        F, J, st_new, lim = eval_static(cc, X, u, gsw, st, A_lin=A_lin)
        rq = F @ Q                                        # (B,N,m)
        Jq = np.einsum("im,bnij->bnmj", Q, J)             # (B,N,m,n)
        K = np.concatenate([Jq, bottom], axis=-2)
        rhs = np.concatenate([-rq, np.zeros((B, N, cc.r))], axis=-1)
        dx = np.linalg.solve(K, rhs[..., None])[..., 0]
        st = st_new
        Xn = X + dx
        done = (not lim) and bool(np.all(tol.ok(cc, X, Xn)))
        X = Xn
        if done:
            break
    return X, st, k


def solve_scan2(cc: Compiled, grid: Grid, x0, X_init=None, tol: Tol = TIGHT, max_it=200,
                dtype=np.float64, S=None, A_lin=None, verbose=False, loc_tol: Tol | None = None):
    """Two-level Newton: local algebraic projection (parallel) + global trajectory
    Newton via associative scan."""
    x0 = np.atleast_2d(np.asarray(x0, dtype=float))
    B, n = x0.shape
    N = grid.N
    S = cc.S if S is None else np.asarray(S, dtype=float)
    u = cc.sources(grid.t)
    gsw = cc.switch_g(grid.t)
    Q = algebraic_basis(cc)
    loc_tol = tol if loc_tol is None else loc_tol
    X = np.repeat(x0[:, None, :], N, axis=1) if X_init is None else np.array(X_init, dtype=float)
    st = EvalState(vd=X @ cc.Inc_d.T if cc.nd else None)
    hist = []
    t_proj = t_res = t_step = 0.0
    loc_total = 0
    converged = False
    it = 0
    for it in range(1, max_it + 1):
        t0 = time.perf_counter()
        X, st, kloc = project_algebraic(cc, X, u[1:], gsw[1:], st, Q, loc_tol, A_lin=A_lin)
        loc_total += kloc
        t1 = time.perf_counter()
        R, J, _, _ = residual(cc, X, x0, grid, u, gsw, st, S, A_lin, limit=False)
        t2 = time.perf_counter()
        if not np.all(np.isfinite(R)):
            raise FloatingPointError("non-finite residual")
        dX = newton_step(cc, R, J, grid, S, dtype)
        t3 = time.perf_counter()
        t_proj += t1 - t0
        t_res += t2 - t1
        t_step += t3 - t2
        X_new = X + dX
        ratio = tol.ratio(cc, X, X_new)
        hist.append(dict(it=it, ratio=ratio, rmax=float(np.max(np.abs(R))), loc=kloc))
        if verbose:
            print(f"  it {it:3d}  loc={kloc:2d}  max|dx|/tol={ratio:10.3e}  max|R|={hist[-1]['rmax']:.3e}")
        X = X_new
        if ratio <= 1.0:
            converged = True
            break
    Xfull = np.concatenate([x0[:, None, :], X], axis=1)
    return ScanResult(Xfull, it, converged, hist,
                      dict(project_s=t_proj, residual_s=t_res, newton_step_s=t_step, local_iters=loc_total))


# --------------------------------------------------------------------------
# Two-level Newton with line search (Armijo) and windowed mode
# --------------------------------------------------------------------------
def _merit(R):
    return float(np.sum(R * R))


def solve_scan3(cc: Compiled, grid: Grid, x0, X_init=None, tol: Tol = TIGHT, max_it=200,
                dtype=np.float64, S=None, A_lin=None, verbose=False, loc_tol: Tol | None = None,
                linesearch=True, lam_min=1.0 / 1024, qd0=None):
    """Algebraic projection + global Newton by scan + Armijo line search."""
    x0 = np.atleast_2d(np.asarray(x0, dtype=float))
    B, n = x0.shape
    N = grid.N
    S = cc.S if S is None else np.asarray(S, dtype=float)
    u = cc.sources(grid.t)
    gsw = cc.switch_g(grid.t)
    Q = algebraic_basis(cc)
    loc_tol = tol if loc_tol is None else loc_tol
    X = np.repeat(x0[:, None, :], N, axis=1) if X_init is None else np.array(X_init, dtype=float)
    st = EvalState(vd=X @ cc.Inc_d.T if cc.nd else None)
    stats = dict(project_s=0.0, residual_s=0.0, newton_step_s=0.0, local_iters=0, ls_trials=0)

    def proj_res(Xin, stin):
        t0 = time.perf_counter()
        Xp, stp, kl = project_algebraic(cc, Xin, u[1:], gsw[1:], stin, Q, loc_tol, A_lin=A_lin)
        t1 = time.perf_counter()
        R, J, _, _ = residual(cc, Xp, x0, grid, u, gsw, stp, S, A_lin, limit=False)
        t2 = time.perf_counter()
        stats["project_s"] += t1 - t0
        stats["residual_s"] += t2 - t1
        stats["local_iters"] += kl
        return Xp, stp, R, J

    X, st, R, J = proj_res(X, st)
    hist = []
    converged = False
    it = 0
    for it in range(1, max_it + 1):
        if not np.all(np.isfinite(R)):
            raise FloatingPointError("non-finite residual")
        t2 = time.perf_counter()
        dX = newton_step(cc, R, J, grid, S, dtype)
        stats["newton_step_s"] += time.perf_counter() - t2
        ratio = tol.ratio(cc, X, X + dX)
        phi0 = _merit(R)
        if ratio <= 1.0:
            X = X + dX
            hist.append(dict(it=it, ratio=ratio, lam=1.0, phi=phi0))
            converged = True
            break
        lam = 1.0
        while True:
            Xt, stt, Rt, Jt = proj_res(X + lam * dX, st)
            stats["ls_trials"] += 1
            phit = _merit(Rt)
            if (not linesearch) or phit <= (1.0 - 1e-4 * lam) * phi0 or lam <= lam_min:
                break
            lam *= 0.5
        hist.append(dict(it=it, ratio=ratio, lam=lam, phi=phi0))
        if verbose:
            print(f"  it {it:3d} max|dx|/tol={ratio:9.2e} phi={phi0:9.3e} lam={lam:.4g}")
        X, st, R, J = Xt, stt, Rt, Jt
    Xfull = np.concatenate([x0[:, None, :], X], axis=1)
    return ScanResult(Xfull, it, converged, hist, stats)


def subgrid(grid: Grid, i0, i1):
    """Window with steps i0+1..i1 (time point indices i0..i1)."""
    return Grid(grid.t[i0:i1 + 1], grid.alpha[i0:i1], grid.beta[i0:i1])


def solve_windowed(cc: Compiled, grid: Grid, x0, K, tol: Tol = TIGHT, guess="hold", period_steps=None,
                   verbose=False, **kw):
    """Sequential windows of K steps; inside each window, time-parallel Newton.
    guess: 'hold' (final state repeated) or 'periodic' (copy of the previous window
    shifted by period_steps, useful with PWM)."""
    N, n = grid.N, cc.n
    X = np.zeros((N + 1, n))
    X[0] = x0
    iters, wins = [], 0
    stats = dict(local_iters=0, ls_trials=0)
    i0 = 0
    xprev = np.asarray(x0, dtype=float)
    while i0 < N:
        i1 = min(N, i0 + K)
        sg = subgrid(grid, i0, i1)
        if sg.beta[0] != 0.0:          # the first step of each window is BE (qd is not carried over)
            sg = Grid(sg.t, sg.alpha.copy(), sg.beta.copy())
            h0 = sg.t[1] - sg.t[0]
            sg.alpha[0], sg.beta[0] = 1.0 / h0, 0.0
        Xi = None
        if guess == "periodic" and period_steps and i0 - period_steps >= 0:
            src = X[i0 - period_steps + 1:i1 - period_steps + 1]
            if src.shape[0] == i1 - i0:
                Xi = src[None].copy()
        res = solve_scan3(cc, sg, xprev, X_init=Xi, tol=tol, **kw)
        X[i0 + 1:i1 + 1] = res.X[0, 1:]
        iters.append(res.iters)
        stats["local_iters"] += res.timings["local_iters"]
        stats["ls_trials"] += res.timings["ls_trials"]
        if verbose:
            print(f"  window {wins:4d} [{i0},{i1}] iters {res.iters} conv {res.converged}")
        if not res.converged:
            stats.setdefault("failed_windows", 0)
            stats["failed_windows"] += 1
        xprev = res.X[0, -1]
        i0 = i1
        wins += 1
    return X, np.array(iters), stats


# --------------------------------------------------------------------------
# Multistep methods in q (BE, BDF2/Gear-2): qd_n = a0 q_n + a1 q_{n-1} + a2 q_{n-2}
# Scan state: s_n = [dy_n ; dy_{n-1}]  (dimension 2r)
# --------------------------------------------------------------------------
@dataclass
class GridLMS:
    t: np.ndarray            # (N+1,)
    a0: np.ndarray           # (N,)
    a1: np.ndarray
    a2: np.ndarray

    @property
    def N(self):
        return self.t.size - 1


def make_grid_bdf2(t_end=None, h=None, t=None, be_first=True, be_at=None):
    if t is None:
        N = int(round(t_end / h))
        t = h * np.arange(N + 1)
    t = np.asarray(t, dtype=float)
    hs = np.diff(t)
    N = hs.size
    hp = np.concatenate([[hs[0]], hs[:-1]])          # h_{n-1}
    a0 = (2 * hs + hp) / (hs * (hs + hp))
    a1 = -(hs + hp) / (hs * hp)
    a2 = hs / (hp * (hs + hp))
    be = np.zeros(N, dtype=bool)
    if be_first:
        be[0] = True
    if be_at is not None:
        idx = np.asarray(be_at, dtype=int)
        be[idx[(idx >= 0) & (idx < N)]] = True
    a0[be], a1[be], a2[be] = 1.0 / hs[be], -1.0 / hs[be], 0.0
    return GridLMS(t, a0, a1, a2)


def residual_lms(cc, X, x0, grid: GridLMS, u, gsw, st, S, A_lin=None, limit=False, gshunt=0.0):
    B, N, n = X.shape
    P = cc.P
    F, J, st_new, lim = eval_static(cc, X, u[1:], gsw[1:], st, limit=limit, A_lin=A_lin, gshunt=gshunt)
    Y = X @ P
    y0 = (x0 @ P)[:, None, :]
    Y1 = np.concatenate([y0, Y[:, :-1]], axis=1)                  # y_{n-1}
    Y2 = np.concatenate([y0, y0, Y[:, :-2]], axis=1)[:, :N]       # y_{n-2} (y_{-1}=y_0)
    Sb = S if S.ndim == 1 else S[:, None, :]
    qd = Sb * (grid.a0[None, :, None] * Y + grid.a1[None, :, None] * Y1 + grid.a2[None, :, None] * Y2)
    R = F + qd @ P.T
    return R, J, st_new, lim


def newton_step_lms(cc, R, J, grid: GridLMS, S, dtype=np.float64):
    B, N, n = R.shape
    P, r = cc.P, cc.r
    PSPt = (P * S) @ P.T
    D = J + grid.a0[None, :, None, None] * PSPt[None, None]
    RHS = np.concatenate([np.broadcast_to(P, (B, N, n, r)), R[..., None]], axis=-1)
    Ysol = np.linalg.solve(D.astype(dtype), RHS.astype(dtype))
    YP, YR = Ysol[..., :r], Ysol[..., r]
    Pd = P.astype(dtype)
    Zp = np.einsum("ir,bnis->bnrs", Pd, YP)        # P^T D^-1 P
    z = YR @ Pd                                     # P^T D^-1 R
    Sd = np.asarray(S, dtype=dtype)
    ZS = Zp * Sd[None, None, None, :]               # Z S
    a1 = grid.a1.astype(dtype)[None, :, None, None]
    a2 = grid.a2.astype(dtype)[None, :, None, None]
    # dy_n = -z_n - Z S (a1 dy_{n-1} + a2 dy_{n-2})
    M = np.zeros((B, N, 2 * r, 2 * r), dtype=dtype)
    M[:, :, :r, :r] = -a1 * ZS
    M[:, :, :r, r:] = -a2 * ZS
    M[:, :, r:, :r] = np.eye(r, dtype=dtype)
    c = np.zeros((B, N, 2 * r), dtype=dtype)
    c[:, :, :r] = -z
    Ssc = scan_affine(M, c)                         # s_n = [dy_n; dy_{n-1}], n=1..N
    Sprev = np.concatenate([np.zeros((B, 1, 2 * r), dtype=dtype), Ssc[:, :-1]], axis=1)
    dy1, dy2 = Sprev[..., :r], Sprev[..., r:]
    corr = (grid.a1.astype(dtype)[None, :, None] * dy1 + grid.a2.astype(dtype)[None, :, None] * dy2) * Sd
    dX = -np.einsum("bnir,bnr->bni", YP, corr) - YR
    return dX.astype(np.float64)


def solve_scan_lms(cc: Compiled, grid: GridLMS, x0, X_init=None, tol: Tol = TIGHT, max_it=200,
                   dtype=np.float64, S=None, A_lin=None, verbose=False, limit=False, gshunt=0.0):
    x0 = np.atleast_2d(np.asarray(x0, dtype=float))
    B, n = x0.shape
    N = grid.N
    S = cc.S if S is None else np.asarray(S, dtype=float)
    u = cc.sources(grid.t)
    gsw = cc.switch_g(grid.t)
    X = np.repeat(x0[:, None, :], N, axis=1) if X_init is None else np.array(X_init, dtype=float)
    st = EvalState(vd=X @ cc.Inc_d.T if cc.nd else None)
    hist = []
    converged = False
    t_res = t_step = 0.0
    it = 0
    for it in range(1, max_it + 1):
        t1 = time.perf_counter()
        R, J, st_new, lim = residual_lms(cc, X, x0, grid, u, gsw, st, S, A_lin, limit=limit, gshunt=gshunt)
        t2 = time.perf_counter()
        if not np.all(np.isfinite(R)):
            raise FloatingPointError("non-finite residual")
        dX = newton_step_lms(cc, R, J, grid, S, dtype)
        t3 = time.perf_counter()
        t_res += t2 - t1
        t_step += t3 - t2
        st = st_new
        X_new = X + dX
        ratio = tol.ratio(cc, X, X_new)
        hist.append(dict(it=it, ratio=ratio, rmax=float(np.max(np.abs(R)))))
        if verbose:
            print(f"  it {it:3d} max|dx|/tol={ratio:10.3e}")
        X = X_new
        if ratio <= 1.0 and not lim:
            converged = True
            break
    Xfull = np.concatenate([x0[:, None, :], X], axis=1)
    return ScanResult(Xfull, it, converged, hist, dict(residual_s=t_res, newton_step_s=t_step))


def solve_sequential_lms(cc: Compiled, grid: GridLMS, x0, tol: Tol = TIGHT, max_it=100, S=None, limit=True):
    N, n = grid.N, cc.n
    S = cc.S if S is None else S
    u = cc.sources(grid.t)
    gsw = cc.switch_g(grid.t)
    P = cc.P
    PSPt = (P * S) @ P.T
    X = np.zeros((N + 1, n))
    X[0] = x0
    y1 = y2 = P.T @ x0
    st = EvalState(vd=(cc.Inc_d @ x0) if cc.nd else None)
    iters = np.zeros(N, dtype=int)
    x = np.array(x0, dtype=float)
    for k in range(1, N + 1):
        a0, a1, a2 = grid.a0[k - 1], grid.a1[k - 1], grid.a2[k - 1]
        for it in range(1, max_it + 1):
            F, J, st_new, lim = eval_static(cc, x[None, None], u[k:k + 1], gsw[k:k + 1], st, limit=limit)
            y = P.T @ x
            R = F[0, 0] + P @ (S * (a0 * y + a1 * y1 + a2 * y2))
            D = J[0, 0] + a0 * PSPt
            dx = np.linalg.solve(D, -R)
            st = st_new
            x_new = x + dx
            conv = (not lim) and bool(np.all(tol.ok(cc, x, x_new)))
            x = x_new
            if conv:
                break
        iters[k - 1] = it
        y2, y1 = y1, P.T @ x
        X[k] = x
    return X, iters


def solve_homotopy(cc: Compiled, grid, x0, stages=(1.0, 1e-2, 1e-4, 1e-6, 1e-9, 0.0), tol: Tol = TIGHT,
                   stage_tol: Tol = SPICE, X_init=None, max_it=200, dtype=np.float64, S=None, A_lin=None,
                   verbose=False):
    """gmin homotopy in the time-parallel Newton: each stage starts from the previous one.
    Intermediate stages use a loose tolerance; the last one, the requested tolerance."""
    solver = solve_scan_lms if isinstance(grid, GridLMS) else solve_scan
    X = X_init
    total, per_stage = 0, []
    res = None
    for k, gs in enumerate(stages):
        last = (k == len(stages) - 1)
        kw = dict(tol=tol if last else stage_tol, max_it=max_it, dtype=dtype, S=S, A_lin=A_lin, X_init=X)
        if solver is solve_scan_lms:
            res = solver(cc, grid, x0, gshunt=gs, **kw)
        else:
            res = solver(cc, grid, x0, limit=False, **kw)
        total += res.iters
        per_stage.append(res.iters)
        if verbose:
            print(f"   stage gshunt={gs:g}: iters {res.iters} conv {res.converged}")
        X = res.X[:, 1:]
    return ScanResult(res.X, total, res.converged, res.history, dict(per_stage=per_stage))


def solve_windowed_lms(cc: Compiled, t, x0, K, be_at=None, tol: Tol = TIGHT, period_steps=None,
                       first_homotopy=True, max_it=300, verbose=False, S=None, A_lin=None):
    """Sequential windows of K steps with BDF2; the initial guess of each window =
    the last computed period repeated (period_steps) or the final state held."""
    t = np.asarray(t, dtype=float)
    N, n = t.size - 1, cc.n
    X = np.zeros((N + 1, n))
    X[0] = x0
    iters = []
    i0, w = 0, 0
    be_set = set(np.asarray(be_at, dtype=int).tolist()) if be_at is not None else set()
    while i0 < N:
        i1 = min(N, i0 + K)
        tw = t[i0:i1 + 1]
        be_local = [j - i0 for j in be_set if i0 <= j < i1]
        g = make_grid_bdf2(t=tw, be_first=True, be_at=be_local)   # 1st step BE (history not carried over)
        Xi = None
        if period_steps and i0 >= period_steps:
            last = X[i0 - period_steps + 1:i0 + 1]                  # last computed period
            reps = int(np.ceil((i1 - i0) / period_steps))
            Xi = np.tile(last, (reps, 1))[: i1 - i0][None]
        if Xi is None and first_homotopy:
            res = solve_homotopy(cc, g, X[i0], tol=tol, max_it=max_it, S=S, A_lin=A_lin)
        else:
            res = solve_scan_lms(cc, g, X[i0], X_init=Xi, tol=tol, max_it=max_it, S=S, A_lin=A_lin)
        X[i0 + 1:i1 + 1] = res.X[0, 1:]
        iters.append(res.iters)
        if verbose:
            print(f"  window {w:3d} [{i0},{i1}] iters {res.iters} conv {res.converged}")
        i0 = i1
        w += 1
    return X, np.array(iters)
