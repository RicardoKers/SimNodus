# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""Compiled sequential solver (numba): an honest CPU baseline.

Same discrete equations as the prototype (TRAP with BE steps at the edges), Newton
per step with pnjlim limiting, hand-written dense LU with partial pivoting
(small n). Represents a native engine specialized in small circuits.
"""
import math

import numpy as np
from numba import njit

from scanspice import Compiled, Grid, Tol, SPICE


@njit(cache=True, fastmath=False)
def _lu_solve(A, b):
    n = A.shape[0]
    M = A.copy()
    x = b.copy()
    for k in range(n):
        p = k
        mx = abs(M[k, k])
        for i in range(k + 1, n):
            if abs(M[i, k]) > mx:
                mx = abs(M[i, k])
                p = i
        if p != k:
            for j in range(n):
                tmp = M[k, j]
                M[k, j] = M[p, j]
                M[p, j] = tmp
            tmp = x[k]
            x[k] = x[p]
            x[p] = tmp
        piv = M[k, k]
        for i in range(k + 1, n):
            f = M[i, k] / piv
            if f != 0.0:
                for j in range(k + 1, n):
                    M[i, j] -= f * M[k, j]
                x[i] -= f * x[k]
    for i in range(n - 1, -1, -1):
        s = x[i]
        for j in range(i + 1, n):
            s -= M[i, j] * x[j]
        x[i] = s / M[i, i]
    return x


@njit(cache=True)
def _pnjlim(vnew, vold, vt, vcrit):
    if vnew > vcrit and abs(vnew - vold) > 2.0 * vt:
        if vold > 0:
            arg = 1.0 + (vnew - vold) / vt
            if arg > 0:
                return vold + vt * math.log(arg), True
            return vcrit, True
        return vt * math.log(max(vnew / vt, 1e-300)), True
    if vnew < 0:
        argn = -vold - 1.0 if vold > 0 else 2.0 * vold - 1.0
        if vnew < argn:
            return argn, True
    return vnew, False


@njit(cache=True)
def _level1(vgs, vds, beta, vt, lam, gmin):
    vov = vgs - vt
    f = 1.0 + lam * vds
    if vov <= 0:
        return gmin * vds, 0.0, gmin
    if vds >= vov:
        return 0.5 * beta * vov * vov * f + gmin * vds, beta * vov * f, 0.5 * beta * vov * vov * lam + gmin
    It = beta * (vov * vds - 0.5 * vds * vds) * f
    return (It + gmin * vds, beta * vds * f,
            beta * (vov - vds) * f + beta * (vov * vds - 0.5 * vds * vds) * lam + gmin)


@njit(cache=True)
def _run(A_lin, P, S, u, gsw, Inc_sw, Inc_d, d_Is, d_nVt, d_vcrit, gmin,
         m_d, m_g, m_s, m_pol, m_beta, m_vt, m_lam,
         alpha, beta, x0, reltol, vntol, abstol, is_current, max_it):
    N = alpha.shape[0]
    n = A_lin.shape[0]
    r = P.shape[1]
    nsw = Inc_sw.shape[0]
    nd = Inc_d.shape[0]
    nm = m_d.shape[0]
    X = np.zeros((N + 1, n))
    X[0] = x0
    PSPt = np.zeros((n, n))
    for i in range(n):
        for j in range(n):
            s = 0.0
            for k in range(r):
                s += P[i, k] * S[k] * P[j, k]
            PSPt[i, j] = s
    y_prev = np.zeros(r)
    for k in range(r):
        s = 0.0
        for i in range(n):
            s += P[i, k] * x0[i]
        y_prev[k] = s
    qd_prev = np.zeros(r)
    vd_st = np.zeros(nd)
    for j in range(nd):
        s = 0.0
        for i in range(n):
            s += Inc_d[j, i] * x0[i]
        vd_st[j] = s
    x = x0.copy()
    xe = np.zeros(n + 1)
    total_it = 0
    F = np.zeros(n)
    J = np.zeros((n, n))
    y = np.zeros(r)
    qd = np.zeros(r)
    for kstep in range(1, N + 1):
        a = alpha[kstep - 1]
        b = beta[kstep - 1]
        for it in range(max_it):
            total_it += 1
            # F = A x - u ; J = A
            for i in range(n):
                s = -u[kstep, i]
                for j in range(n):
                    s += A_lin[i, j] * x[j]
                    J[i, j] = A_lin[i, j] + a * PSPt[i, j]
                F[i] = s
            for q in range(nsw):
                g = gsw[kstep, q]
                v = 0.0
                for i in range(n):
                    v += Inc_sw[q, i] * x[i]
                for i in range(n):
                    if Inc_sw[q, i] != 0.0:
                        F[i] += Inc_sw[q, i] * g * v
                        for j in range(n):
                            J[i, j] += Inc_sw[q, i] * g * Inc_sw[q, j]
            lim_any = False
            for q in range(nd):
                vraw = 0.0
                for i in range(n):
                    vraw += Inc_d[q, i] * x[i]
                vev, lim = _pnjlim(vraw, vd_st[q], d_nVt[q], d_vcrit[q])
                if lim:
                    lim_any = True
                vd_st[q] = vev
                vmax = 40.0 * d_nVt[q]
                e = math.exp(min(vev, vmax) / d_nVt[q])
                i_d = d_Is[q] * (e - 1.0) + gmin * vev
                g_d = d_Is[q] * e / d_nVt[q] + gmin
                if vev > vmax:
                    i_d += d_Is[q] * e / d_nVt[q] * (vev - vmax)
                ilin = i_d + g_d * (vraw - vev)
                for i in range(n):
                    if Inc_d[q, i] != 0.0:
                        F[i] += Inc_d[q, i] * ilin
                        for j in range(n):
                            J[i, j] += Inc_d[q, i] * g_d * Inc_d[q, j]
            if nm > 0:
                for i in range(n):
                    xe[i] = x[i]
                xe[n] = 0.0
                for q in range(nm):
                    pol = m_pol[q]
                    vdd = pol * xe[m_d[q]]
                    vgg = pol * xe[m_g[q]]
                    vss = pol * xe[m_s[q]]
                    vds = vdd - vss
                    if vds >= 0:
                        I, gm, gds = _level1(vgg - vss, vds, m_beta[q], m_vt[q], m_lam[q], gmin)
                        Id = I
                        dd = gds
                        dg = gm
                        ds = -gm - gds
                    else:
                        I, gm, gds = _level1(vgg - vdd, -vds, m_beta[q], m_vt[q], m_lam[q], gmin)
                        Id = -I
                        dd = gm + gds
                        dg = -gm
                        ds = -gds
                    Id *= pol
                    di, si = m_d[q], m_s[q]
                    for (row, sgn) in ((di, 1.0), (si, -1.0)):
                        if row < n:
                            F[row] += sgn * Id
                            if m_d[q] < n:
                                J[row, m_d[q]] += sgn * dd
                            if m_g[q] < n:
                                J[row, m_g[q]] += sgn * dg
                            if m_s[q] < n:
                                J[row, m_s[q]] += sgn * ds
            # dynamics
            for k in range(r):
                s = 0.0
                for i in range(n):
                    s += P[i, k] * x[i]
                y[k] = s
                qd[k] = a * S[k] * (y[k] - y_prev[k]) - b * qd_prev[k]
            for i in range(n):
                s = 0.0
                for k in range(r):
                    s += P[i, k] * qd[k]
                F[i] = -(F[i] + s)
            dx = _lu_solve(J, F)
            conv = not lim_any
            for i in range(n):
                xn = x[i] + dx[i]
                atol = abstol if is_current[i] else vntol
                if abs(dx[i]) > reltol * max(abs(x[i]), abs(xn)) + atol:
                    conv = False
                x[i] = xn
            if conv:
                break
        for k in range(r):
            s = 0.0
            for i in range(n):
                s += P[i, k] * x[i]
            qd_prev[k] = a * S[k] * (s - y_prev[k]) - b * qd_prev[k]
            y_prev[k] = s
        X[kstep] = x
    return X, total_it


def solve_sequential_numba(cc: Compiled, grid: Grid, x0, tol: Tol = SPICE, max_it=100):
    u = cc.sources(grid.t)
    gsw = cc.switch_g(grid.t)
    nm = cc.nm
    return _run(cc.A_lin, cc.P, cc.S.astype(float), u, gsw, cc.Inc_sw, cc.Inc_d,
                cc.d_Is, cc.d_nVt, cc.d_vcrit, cc.gmin,
                cc.m_d.astype(np.int64), cc.m_g.astype(np.int64), cc.m_s.astype(np.int64),
                cc.m_pol.astype(float), cc.m_beta.astype(float), cc.m_vt.astype(float), cc.m_lam.astype(float),
                grid.alpha, grid.beta, np.asarray(x0, dtype=float), tol.reltol, tol.vntol, tol.abstol,
                cc.is_current, max_it)
