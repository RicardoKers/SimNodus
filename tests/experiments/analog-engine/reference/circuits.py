# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""Test circuits of the prototype."""
import numpy as np

from scanspice import Circuit


def pwm(fsw, duty, t_on0=0.0):
    """PWM signal 0/1 with exact edges (numerical tolerance of 1e-9 period)."""
    T = 1.0 / fsw

    def ctrl(t):
        ph = np.mod(np.asarray(t) - t_on0 + 1e-9 * T, T) / T
        return (ph < duty).astype(float)
    return ctrl


def rc_lowpass(R=1e3, C=1e-6, V=1.0):
    c = Circuit("rc")
    c.V("V1", "in", "0", lambda t: V * np.ones_like(t))
    c.R("R1", "in", "out", R)
    c.C("C1", "out", "0", C)
    return c


def rectifier(Vp=10.0, f=50.0, Rs=1.0, C=100e-6, RL=1e3, Is=1e-14, nD=1.0):
    c = Circuit("rectifier")
    c.V("V1", "in", "0", lambda t: Vp * np.sin(2 * np.pi * f * t))
    c.R("Rs", "in", "a", Rs)
    c.D("D1", "a", "out", Is, nD)
    c.C("C1", "out", "0", C)
    c.R("RL", "out", "0", RL)
    return c


def buck(Vin=12.0, fsw=100e3, duty=0.5, L=100e-6, C=100e-6, RL=5.0, ron=0.05, roff=1e6,
         sync=False, Is=1e-14, Csw=0.0):
    c = Circuit("buck_sync" if sync else "buck")
    c.V("Vin", "vin", "0", lambda t: Vin * np.ones_like(t))
    ctrl = pwm(fsw, duty)
    c.SW("S1", "vin", "sw", ctrl, ron, roff)
    if sync:
        c.SW("S2", "sw", "0", lambda t: 1.0 - ctrl(t), ron, roff)
    else:
        c.D("D1", "0", "sw", Is, 1.0)
    c.L("L1", "sw", "out", L)
    c.C("C1", "out", "0", C)
    c.R("RL", "out", "0", RL)
    if Csw > 0:
        c.C("Csw", "sw", "0", Csw)      # switching-node capacitance (Coss + Cj)
    c.ctrl = ctrl
    return c


def ring_oscillator(stages=5, VDD=1.8, beta_n=200e-6, beta_p=200e-6, vtn=0.45, vtp=0.45,
                    lam=0.05, Cload=20e-15):
    c = Circuit("ring")
    c.V("VDD", "vdd", "0", lambda t: VDD * np.ones_like(t))
    for k in range(stages):
        a, b = f"n{k}", f"n{(k + 1) % stages}"
        c.NMOS(f"MN{k}", b, a, "0", beta_n, vtn, lam)
        c.PMOS(f"MP{k}", b, a, "vdd", beta_p, vtp, lam)
        c.C(f"C{k}", b, "0", Cload)
    return c


def chua(C1=10e-9, C2=100e-9, L=18e-3, R=1.8e3, Ga=-0.757e-3, Gb=-0.409e-3, E=1.0, r0=12.5):
    c = Circuit("chua")
    c.R("R", "v1", "v2", R)
    c.C("C1", "v1", "0", C1)
    c.C("C2", "v2", "0", C2)
    c.L("L1", "v2", "x", L)
    c.R("R0", "x", "0", r0)
    c.CHUA("NR", "v1", "0", Ga, Gb, E, eps=1e-2)
    return c


def edge_steps(ctrl, t):
    """Step indices (0-based, step n goes from t[n] to t[n+1]) with a PWM edge."""
    s = ctrl(t)
    return np.nonzero(np.diff(s) != 0)[0]
