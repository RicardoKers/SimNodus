// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "circuits.hpp"

#include <cmath>
#include <string>

namespace simnodus::trajectory {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

Wave pwm(double fsw, double duty, double t_on0)
{
    const double T = 1.0 / fsw;
    return [=](double t) {
        // np.mod of a non-negative argument is fmod.
        const double ph = std::fmod(t - t_on0 + 1e-9 * T, T) / T;
        return ph < duty ? 1.0 : 0.0;
    };
}

Netlist rc_lowpass(double R, double C, double V)
{
    Netlist c("rc");
    c.V("V1", "in", "0", [V](double) { return V; });
    c.R("R1", "in", "out", R);
    c.C("C1", "out", "0", C);
    return c;
}

Netlist rectifier(double Vp, double f, double Rs, double C, double RL, double is, double n)
{
    Netlist c("rectifier");
    c.V("V1", "in", "0", [Vp, f](double t) { return Vp * std::sin(2 * kPi * f * t); });
    c.R("Rs", "in", "a", Rs);
    c.D("D1", "a", "out", is, n);
    c.C("C1", "out", "0", C);
    c.R("RL", "out", "0", RL);
    return c;
}

Netlist buck(const BuckParameters& p, Wave* ctrl_out)
{
    Netlist c(p.sync ? "buck_sync" : "buck");
    const double vin = p.vin;
    c.V("Vin", "vin", "0", [vin](double) { return vin; });
    const Wave ctrl = pwm(p.fsw, p.duty);
    c.SW("S1", "vin", "sw", ctrl, p.ron, p.roff);
    if (p.sync) {
        c.SW("S2", "sw", "0", [ctrl](double t) { return 1.0 - ctrl(t); }, p.ron, p.roff);
    } else {
        c.D("D1", "0", "sw", p.is, 1.0);
    }
    c.L("L1", "sw", "out", p.L);
    c.C("C1", "out", "0", p.C);
    c.R("RL", "out", "0", p.RL);
    if (p.csw > 0) {
        c.C("Csw", "sw", "0", p.csw);
    }
    if (ctrl_out != nullptr) {
        *ctrl_out = ctrl;
    }
    return c;
}

Netlist ring_oscillator(int stages, double vdd, double beta_n, double beta_p, double vtn, double vtp, double lambda,
    double cload)
{
    Netlist c("ring");
    c.V("VDD", "vdd", "0", [vdd](double) { return vdd; });
    for (int k = 0; k < stages; ++k) {
        const std::string a = "n" + std::to_string(k);
        const std::string b = "n" + std::to_string((k + 1) % stages);
        c.NMOS("MN" + std::to_string(k), b, a, "0", beta_n, vtn, lambda);
        c.PMOS("MP" + std::to_string(k), b, a, "vdd", beta_p, vtp, lambda);
        c.C("C" + std::to_string(k), b, "0", cload);
    }
    return c;
}

std::vector<double> ring_start(const Compiled& c, int stages, double vdd)
{
    std::vector<double> x0(static_cast<std::size_t>(c.n), 0.0);
    for (int k = 0; k < stages; ++k) {
        x0[static_cast<std::size_t>(c.index("n" + std::to_string(k)))] = k % 2 == 0 ? vdd : 0.0;
    }
    x0[static_cast<std::size_t>(c.index("vdd"))] = vdd;
    return x0;
}

Netlist chua(double C1, double C2, double L, double R, double ga, double gb, double e, double r0)
{
    Netlist c("chua");
    c.R("R", "v1", "v2", R);
    c.C("C1", "v1", "0", C1);
    c.C("C2", "v2", "0", C2);
    c.L("L1", "v2", "x", L);
    c.R("R0", "x", "0", r0);
    c.CHUA("NR", "v1", "0", ga, gb, e, 1e-2);
    return c;
}

Netlist ladder(int sections, double vp, double f, double R, double L, double C, double rtap, double rlink,
    double rload)
{
    Netlist c("ladder");
    c.V("V1", "in", "0", [vp, f](double t) { return vp * std::sin(2 * kPi * f * t); });
    for (int k = 0; k < sections; ++k) {
        const std::string s = std::to_string(k);
        const std::string a = k == 0 ? "in" : "a" + s;
        c.R("Rs" + s, a, "b" + s, R);
        c.L("L" + s, "b" + s, "c" + s, L);
        c.C("C" + s, "c" + s, "0", C);
        c.D("D" + s, "c" + s, "d" + s);
        c.R("Rt" + s, "d" + s, "0", rtap);
        c.R("Rc" + s, "c" + s, "a" + std::to_string(k + 1), rlink);
    }
    c.R("RL", "a" + std::to_string(sections), "0", rload);
    return c;
}

} // namespace simnodus::trajectory
