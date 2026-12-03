# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""
Event engine for piecewise-linear circuits (ideal switches and PWL diodes).

Idea: between events the topology is constant and the circuit is linear, so
    y(t) = Phi(t) y0 + Gamma(t)     (exact solution by matrix exponential)
The PWM edges (known to the MCU emulator) define the base intervals.
Within each interval, natural events (diode turn-on/off) are located
from the initial state of the interval (exact local integration).

Multiple-shooting Newton on the states at the edges:
    E_j = y_{j+1} - phi_j(y_j) = 0
    delta_{j+1} = Psi_j delta_j - E_j          (Psi_j = d phi_j / d y_j)
affine recurrence -> same associative scan (O(log M) depth).
"""
from __future__ import annotations

import numpy as np

from scanspice import Compiled, scan_affine


class PWLModel:
    """Topologies of a compiled circuit with (controlled) switches and PWL diodes."""

    def __init__(self, cc: Compiled, Vf=0.8, Ron_d=0.015, Goff_d=1e-9, u_const=None):
        self.cc = cc
        self.Vf, self.gon, self.goff = Vf, 1.0 / Ron_d, Goff_d
        n, r = cc.n, cc.r
        self.n, self.r = n, r
        self.u0 = cc.sources(np.array([0.0]))[0] if u_const is None else u_const
        self._cache = {}

    def topo(self, sw_bits: tuple, d_bits: tuple):
        key = (sw_bits, d_bits)
        if key in self._cache:
            return self._cache[key]
        cc = self.cc
        n, r = self.n, self.r
        A = cc.A_lin.copy()
        u = self.u0.copy()
        for j, (_, a, b, ctrl, ron, roff) in enumerate(cc.sw):
            g = 1.0 / ron if sw_bits[j] else 1.0 / roff
            A += g * np.outer(cc.Inc_sw[j], cc.Inc_sw[j])
        for j in range(cc.nd):
            inc = cc.Inc_d[j]
            if d_bits[j]:
                A += self.gon * np.outer(inc, inc)
                u += self.gon * self.Vf * inc          # i = gon (vD - Vf)
            else:
                A += self.goff * np.outer(inc, inc)
        P, S = cc.P, cc.S
        K = np.zeros((n + r, n + r))
        K[:n, :n] = A
        K[:n, n:] = P * S
        K[n:, :n] = P.T
        Kinv = np.linalg.inv(K)
        Cx, Ass = Kinv[:n, n:], Kinv[n:, n:]
        dx, bss = Kinv[:n, :n] @ u, Kinv[n:, :n] @ u
        lam, V = np.linalg.eig(Ass)
        Vi = np.linalg.inv(V)
        T = dict(A=Ass, b=bss, Cx=Cx, dx=dx, lam=lam, V=V, Vi=Vi, Vib=Vi @ bss)
        self._cache[key] = T
        return T

    @staticmethod
    def flow(T, y0, t):
        """y(t) from y0 (..., r) for times t (...)."""
        lam = T["lam"]
        t = np.asarray(t)[..., None]
        e = np.exp(lam * t)
        with np.errstate(divide="ignore", invalid="ignore"):
            g = np.where(np.abs(lam) > 0, np.expm1(lam * t) / np.where(lam == 0, 1, lam), t)
        z = (T["Vi"] @ y0[..., None])[..., 0]
        w = e * z + g * T["Vib"]
        return np.real((T["V"] @ w[..., None])[..., 0])

    def diode_v(self, T, y, j=0):
        x = (T["Cx"] @ y[..., None])[..., 0] + T["dx"]
        return x @ self.cc.Inc_d[j]

    def event_fn(self, T, y, mode, j=0):
        """>= 0 while the mode is consistent."""
        vd = self.diode_v(T, y, j)
        return self.gon * (vd - self.Vf) if mode else (self.Vf - vd)

    # ------------------------------------------------------------------
    def propagate(self, y0, dur, sw_bits, d_prev, max_seg=4, ns=48, nbis=40):
        """Exactly integrates one base interval (parallel across intervals).
        Zero or one diode. Returns final state, final diode mode, events."""
        y = np.array(y0, dtype=float)
        if self.cc.nd == 0:
            T = self.topo(sw_bits, ())
            return self.flow(T, y, dur), 0, []
        mode = d_prev
        # consistency at the start of the interval (complementarity)
        T = self.topo(sw_bits, (mode,))
        if self.event_fn(T, y, mode) < 0:
            mode = 1 - mode
        t_rem = dur
        events = []
        for _ in range(max_seg):
            T = self.topo(sw_bits, (mode,))
            ts = np.linspace(0.0, t_rem, ns + 1)[1:]
            ys = self.flow(T, y, ts)
            gv = self.event_fn(T, ys, mode)
            bad = np.nonzero(gv < 0)[0]
            if bad.size == 0:
                y = ys[-1]
                break
            k = bad[0]
            lo = 0.0 if k == 0 else ts[k - 1]
            hi = ts[k]
            for _ in range(nbis):
                mid = 0.5 * (lo + hi)
                if self.event_fn(T, self.flow(T, y, mid), mode) < 0:
                    hi = mid
                else:
                    lo = mid
            tau = hi
            y = self.flow(T, y, tau)
            events.append(dur - t_rem + tau)
            t_rem -= tau
            mode = 1 - mode
            if t_rem <= 0:
                break
        return y, mode, events


def base_intervals(ctrl, t_end, fsw, duty):
    """Base intervals from the PWM edges (no time grid)."""
    T = 1.0 / fsw
    edges = []
    k = 0
    while k * T < t_end - 1e-15:
        edges += [k * T, k * T + duty * T]
        k += 1
    edges = [e for e in edges if e < t_end] + [t_end]
    edges = np.array(sorted(set(np.round(np.array(edges), 15))))
    starts, ends = edges[:-1], edges[1:]
    sw = ctrl(starts + 1e-3 * (ends - starts)).astype(int)
    return starts, ends - starts, sw


def _bits(sw, j):
    s = sw[j]
    return tuple(int(v) for v in np.atleast_1d(s))


def solve_sequential_events(model: PWLModel, y0, dur, sw):
    M = dur.size
    Y = np.zeros((M + 1, model.r))
    Y[0] = y0
    mode = 0
    nev = 0
    for j in range(M):
        Y[j + 1], mode, ev = model.propagate(Y[j], dur[j], _bits(sw, j), mode)
        nev += len(ev)
    return Y, nev


def solve_scan_events(model: PWLModel, y0, dur, sw, Y_init=None, tol=1e-9, max_it=50, fd=1e-6, verbose=False):
    """Multiple-shooting Newton with an associative scan over the interval edges."""
    M, r = dur.size, model.r
    Y = np.zeros((M + 1, r)) if Y_init is None else np.array(Y_init, dtype=float)
    Y[0] = y0
    hist = []
    mode_prev = np.zeros(M, dtype=int)          # diode mode at the end of each interval (previous iteration)
    for it in range(1, max_it + 1):
        phi = np.zeros((M, r))
        Psi = np.zeros((M, r, r))
        mode_out = np.zeros(M, dtype=int)
        for j in range(M):                      # independent across intervals (loop only in the prototype)
            mprev = mode_prev[j - 1] if j > 0 else 0
            yj = Y[j]
            bits = _bits(sw, j)
            phi[j], mode_out[j], _ = model.propagate(yj, dur[j], bits, mprev)
            scale = np.maximum(np.abs(yj), 1e-3)
            for k in range(r):
                yp = yj.copy()
                dk = fd * scale[k]
                yp[k] += dk
                ypp, _, _ = model.propagate(yp, dur[j], bits, mprev)
                Psi[j, :, k] = (ypp - phi[j]) / dk
        mode_prev = mode_out
        E = Y[1:] - phi
        err = float(np.max(np.abs(E)))
        hist.append(err)
        if verbose:
            print(f"   it {it}: max|E| = {err:.3e}")
        if err < tol:
            return Y, it, hist
        Mmat = Psi[None]
        c = (-E)[None]
        d = scan_affine(Mmat, c)[0]             # delta_{j+1} = Psi_j delta_j - E_j
        Y[1:] = Y[1:] + d
    return Y, max_it, hist


def dense_output(model: PWLModel, Y, starts, dur, sw, t_query):
    """Waveform at arbitrary time points (parallel per time point)."""
    out = np.zeros((t_query.size, model.r))
    idx = np.searchsorted(starts, t_query, side="right") - 1
    idx = np.clip(idx, 0, dur.size - 1)
    mode = 0
    modes = np.zeros(dur.size, dtype=int)
    evs = []
    for j in range(dur.size):
        modes[j] = mode
        _, mode, ev = model.propagate(Y[j], dur[j], _bits(sw, j), mode)
        evs.append(ev)
    for q, tq in enumerate(t_query):
        j = idx[q]
        tl = tq - starts[j]
        y = Y[j].copy()
        m = modes[j]
        bits = _bits(sw, j)
        db = (m,) if model.cc.nd else ()
        T = model.topo(bits, db)
        if model.cc.nd and model.event_fn(T, y, m) < 0:
            m = 1 - m
        t0 = 0.0
        for e in evs[j]:
            if e >= tl:
                break
            T = model.topo(bits, (m,))
            y = model.flow(T, y, e - t0)
            t0 = e
            m = 1 - m
        T = model.topo(bits, (m,) if model.cc.nd else ())
        out[q] = model.flow(T, y, tl - t0)
    return out
