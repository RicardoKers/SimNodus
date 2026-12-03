// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314): the prototype's test circuits (reference/circuits.py)
// and a synthetic medium circuit for the scaling study.
#pragma once

#include "trajectory.hpp"

namespace simnodus::trajectory {

// PWM 0/1 with exact edges (a numerical tolerance of 1e-9 of a period).
Wave pwm(double fsw, double duty, double t_on0 = 0.0);

Netlist rc_lowpass(double R = 1e3, double C = 1e-6, double V = 1.0);
Netlist rectifier(double Vp = 10.0, double f = 50.0, double Rs = 1.0, double C = 100e-6, double RL = 1e3,
    double is = 1e-14, double n = 1.0);

struct BuckParameters {
    double vin = 12.0;
    double fsw = 100e3;
    double duty = 0.5;
    double L = 100e-6;
    double C = 100e-6;
    double RL = 5.0;
    double ron = 0.05;
    double roff = 1e6;
    bool sync = false;
    double is = 1e-14;
    double csw = 0.0;
};
// The buck and its control wave (for the edge steps).
Netlist buck(const BuckParameters& p, Wave* ctrl = nullptr);

Netlist ring_oscillator(int stages = 5, double vdd = 1.8, double beta_n = 200e-6, double beta_p = 200e-6,
    double vtn = 0.45, double vtp = 0.45, double lambda = 0.05, double cload = 20e-15);
// The ring's start: alternate stages at VDD and 0.
std::vector<double> ring_start(const Compiled& c, int stages = 5, double vdd = 1.8);

Netlist chua(double C1 = 10e-9, double C2 = 100e-9, double L = 18e-3, double R = 1.8e3, double ga = -0.757e-3,
    double gb = -0.409e-3, double e = 1.0, double r0 = 12.5);

// Synthetic medium circuit (n = 52, r = 20 with 10 sections): a 10 V,
// 1 kHz sine into a ladder of series R-L sections with a capacitor to
// ground, each node tapped by a diode into a resistor.
Netlist ladder(int sections = 10, double vp = 10.0, double f = 1e3, double R = 10.0, double L = 1e-3, double C = 1e-6,
    double rtap = 1e3, double rlink = 1.0, double rload = 1e3);

} // namespace simnodus::trajectory
