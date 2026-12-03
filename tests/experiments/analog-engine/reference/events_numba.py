# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""Compiled event engine (numba) to measure the real cost per interval.

Precomputed topologies (eigendecomposition of A per topology), one PWL diode,
switches controlled by the PWM. PWM edges at arbitrary times (e.g. duty
varying every period, like a control loop in the firmware).
"""
import math

import numpy as np
from numba import njit

from pwl_events import PWLModel


def tables(model: PWLModel, sw_codes, with_diode=True):
    """sw_codes: list of tuples of switch bits. Returns arrays per topology
    indexed by (switch_code * 2 + diode_mode)."""
    r = model.r
    nT = len(sw_codes) * 2
    lam = np.zeros((nT, r), complex)
    V = np.zeros((nT, r, r), complex)
    Vi = np.zeros((nT, r, r), complex)
    Vib = np.zeros((nT, r), complex)
    cd = np.zeros((nT, r))
    dd = np.zeros(nT)
    for s, bits in enumerate(sw_codes):
        for m in (0, 1):
            T = model.topo(bits, (m,) if with_diode else ())
            k = s * 2 + m
            lam[k], V[k], Vi[k], Vib[k] = T["lam"], T["V"], T["Vi"], T["Vib"]
            if with_diode:
                cd[k] = model.cc.Inc_d[0] @ T["Cx"]
                dd[k] = model.cc.Inc_d[0] @ T["dx"]
    return lam, V, Vi, Vib, cd, dd


@njit(cache=True)
def _flow(lam, V, Vi, Vib, k, y, t, out):
    r = y.shape[0]
    z = np.zeros(r, dtype=np.complex128)
    for i in range(r):
        s = 0j
        for j in range(r):
            s += Vi[k, i, j] * y[j]
        l = lam[k, i]
        e = np.exp(l * t)
        g = (e - 1.0) / l if abs(l) > 1e-300 else t + 0j
        z[i] = e * s + g * Vib[k, i]
    for i in range(r):
        s = 0j
        for j in range(r):
            s += V[k, i, j] * z[j]
        out[i] = s.real


@njit(cache=True)
def _efn(cd, dd, k, y, mode, Vf, gon):
    vd = dd[k]
    for i in range(y.shape[0]):
        vd += cd[k, i] * y[i]
    return gon * (vd - Vf) if mode == 1 else (Vf - vd)


@njit(cache=True)
def run_events(lam, V, Vi, Vib, cd, dd, Vf, gon, y0, dur, swc, has_diode, ns, nbis):
    M = dur.shape[0]
    r = y0.shape[0]
    Y = np.zeros((M + 1, r))
    Y[0] = y0
    y = y0.copy()
    tmp = np.zeros(r)
    ys = np.zeros(r)
    mode = 0
    nev = 0
    nflow = 0
    for j in range(M):
        s = swc[j]
        if not has_diode:
            _flow(lam, V, Vi, Vib, s * 2, y, dur[j], tmp)
            nflow += 1
            for i in range(r):
                y[i] = tmp[i]
            Y[j + 1] = y
            continue
        k = s * 2 + mode
        if _efn(cd, dd, k, y, mode, Vf, gon) < 0:
            mode = 1 - mode
        t_rem = dur[j]
        for seg in range(4):
            k = s * 2 + mode
            found = False
            tprev = 0.0
            for q in range(1, ns + 1):
                tq = t_rem * q / ns
                _flow(lam, V, Vi, Vib, k, y, tq, ys)
                nflow += 1
                if _efn(cd, dd, k, ys, mode, Vf, gon) < 0:
                    found = True
                    lo, hi = tprev, tq
                    for b in range(nbis):
                        mid = 0.5 * (lo + hi)
                        _flow(lam, V, Vi, Vib, k, y, mid, tmp)
                        nflow += 1
                        if _efn(cd, dd, k, tmp, mode, Vf, gon) < 0:
                            hi = mid
                        else:
                            lo = mid
                    _flow(lam, V, Vi, Vib, k, y, hi, tmp)
                    for i in range(r):
                        y[i] = tmp[i]
                    t_rem -= hi
                    mode = 1 - mode
                    nev += 1
                    break
                tprev = tq
            if not found:
                for i in range(r):
                    y[i] = ys[i]
                break
            if t_rem <= 0:
                break
        Y[j + 1] = y
    return Y, nev, nflow
