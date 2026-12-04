// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// The analog engine of experiment E-13 (SN-312): deck reader, expressions,
// the diode fit, and the event engine against analytic solutions (gate
// G13a.1), the structural cases (G13a.2) and the prototype's golden data
// (G13a.5). docs/experiments/E-13-plan.md has the criteria.
#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"
#include "analog/expression.hpp"
#include "analog/pwl_export.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace simnodus::analog;

namespace {

constexpr double kPi = 3.14159265358979323846;

Deck deck_of(std::vector<std::string> lines)
{
    lines.insert(lines.begin(), "test deck");
    return read_deck(lines);
}

std::unique_ptr<EventEngine> make_engine(const std::vector<std::string>& lines, const EngineOptions& options = {})
{
    return std::make_unique<EventEngine>(Circuit::compile(deck_of(lines), options.circuit), options);
}

int unknown(const EventEngine& e, const char* name)
{
    return e.circuit().find_unknown(name);
}

bool near(double a, double b, double tolerance)
{
    return std::fabs(a - b) <= tolerance;
}

// Golden data written by tests/experiments/analog-engine/reference/make_golden.py.
std::vector<std::vector<double>> read_csv(const std::string& name)
{
    std::vector<std::vector<double>> rows;
    std::ifstream in(std::string(SIMNODUS_ANALOG_GOLDEN_DIR) + "/" + name);
    std::string line;
    bool header = true;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (header || line.empty()) {
            header = false;
            continue;
        }
        std::vector<double> row;
        std::stringstream s(line);
        std::string cell;
        while (std::getline(s, cell, ',')) {
            row.push_back(std::stod(cell));
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

// The prototype's buck converters (circuits.buck with pwl_events.PWLModel):
// 12 V, 100 uH, 100 uF, 5 ohm, switches of 0.05 ohm / 1 Mohm driven at the
// edges, and for the asynchronous one its diode model (Vf 0.8 V, 0.015 ohm,
// 1e-9 S when off) as a behavioral source.
std::vector<std::string> buck_deck(bool sync)
{
    std::vector<std::string> d = {
        "Vin vin 0 DC 12",
        "Vc1 c1 0 DC 1 external",
        "S1 vin sw c1 0 swm",
        "L1 sw out 100u",
        "C1 out 0 100u",
        "RL out 0 5",
        ".model swm SW(VT=0.5 VH=0 RON=0.05 ROFF=1e6)",
    };
    if (sync) {
        d.push_back("Vc2 c2 0 DC 0 external");
        d.push_back("S2 sw 0 c2 0 swm");
    } else {
        d.push_back("B1 0 sw I=V(0,sw)>0.8 ? (V(0,sw)-0.8)/0.015 : V(0,sw)*1e-9");
    }
    return d;
}

} // namespace

// --- deck reader -------------------------------------------------------------

TEST_CASE("analog: numbers with SPICE suffixes")
{
    CHECK(near(*parse_number("4.7k"), 4700.0, 1e-9));
    CHECK(near(*parse_number("10meg"), 10e6, 1e-6));
    CHECK(near(*parse_number("1u"), 1e-6, 1e-21));
    CHECK(near(*parse_number("2.5mF"), 2.5e-3, 1e-18));
    CHECK(near(*parse_number("100nH"), 100e-9, 1e-22));
    CHECK(near(*parse_number("1e-9"), 1e-9, 1e-24));
    CHECK(near(*parse_number("3p"), 3e-12, 1e-27));
    CHECK(near(*parse_number("2mil"), 50.8e-6, 1e-15));
    CHECK(!parse_number("abc").has_value());
    CHECK(!parse_number("").has_value());
}

TEST_CASE("analog: deck elements, models, analysis and continuation lines")
{
    const auto d = deck_of({
        "V1 IN 0 PULSE(0 5 1u 2n 3n 10u 20u)",
        "R1 in out 1k",
        "C1 out GND 1u IC=0.5",
        "D1 out 0 DMOD 2",
        "B1 x 0 V=V(out)>2.5 ?",
        "+ 1 : 0",
        "S1 a b c 0 SMOD ON",
        "Vx x2 0 DC 1.5 external",
        ".model DMOD D(IS=1e-12 N=1.8 RS=0.5)",
        ".model smod sw vt=1 vh=0.1 ron=1 roff=1meg",
        ".ic v(out)=0.25",
        ".options method=gear reltol=1e-4",
        ".tran 1u 10m 0 100n uic",
        ".control",
        "run",
        ".endc",
        ".end",
    });
    CHECK(d.errors.empty());
    REQUIRE(d.elements.size() == 7);
    const auto* v1 = d.find("V1");
    REQUIRE(v1 != nullptr);
    CHECK(v1->nodes[0] == "in");
    CHECK(v1->wave.kind == Waveform::Kind::pulse);
    REQUIRE(v1->wave.p.size() == 7);
    CHECK(near(v1->wave.p[3], 2e-9, 1e-24));
    const auto* c1 = d.find("c1");
    REQUIRE(c1 != nullptr);
    CHECK(c1->nodes[1] == "0");
    CHECK(c1->ic.has_value() && near(*c1->ic, 0.5, 0.0));
    const auto* d1 = d.find("D1");
    REQUIRE(d1 != nullptr);
    CHECK(d1->model == "dmod");
    CHECK(near(d1->area, 2.0, 0.0));
    const auto* b1 = d.find("B1");
    REQUIRE(b1 != nullptr);
    CHECK(b1->voltage);
    CHECK(b1->expression.find(':') != std::string::npos);
    const auto* s1 = d.find("S1");
    REQUIRE(s1 != nullptr);
    CHECK(s1->initially_on);
    const auto* vx = d.find("Vx");
    REQUIRE(vx != nullptr);
    CHECK(vx->external);
    const auto m = d.models.find("dmod");
    REQUIRE(m != d.models.end());
    CHECK(m->second.type == "D");
    CHECK(near(m->second.get("n", 0.0), 1.8, 0.0));
    CHECK(d.models.count("smod") == 1);
    CHECK(near(d.node_ic.at("out"), 0.25, 0.0));
    CHECK(d.method == "gear");
    CHECK(near(d.tran_step, 1e-6, 0.0));
    CHECK(near(d.tran_stop, 10e-3, 0.0));
    CHECK(near(d.tran_max_step, 100e-9, 1e-22));
    CHECK(d.uic);
}

// --- expressions and compilation ---------------------------------------------

TEST_CASE("analog: unsupported elements are listed with the reason")
{
    const auto c = Circuit::compile(deck_of({
        "V1 a 0 DC 1",
        "R1 a b 1k",
        "B1 b 0 I=V(b)*V(c)",
        "B2 c 0 V=tanh(V(b))",
        "Q1 a b 0 qmod",
        "R2 c 0 1k",
    }));
    CHECK(!c.supported());
    std::string all;
    for (const auto& u : c.unsupported) {
        all += u.element + ": " + u.reason + "\n";
    }
    CHECK(all.find("B1") != std::string::npos);
    CHECK(all.find("product") != std::string::npos);
    CHECK(all.find("B2") != std::string::npos);
    CHECK(all.find("Q1") != std::string::npos);
    EventEngine e(c);
    CHECK(!e.ok());
    CHECK(e.error().find("Q1") != std::string::npos);
}

TEST_CASE("analog: parameters may enter coefficients (the pin driver)")
{
    // A pin driver: I = V(ext_i) - V(ext_g) * (V(p) - V(0)); with ext_g = 1e-2
    // S and ext_i = 3.3e-2 A it is a 3.3 V source behind 100 ohm.
    auto e = make_engine({
        "Vg ext_g 0 DC 0.01 external",
        "Vi ext_i 0 DC 0.033 external",
        "B1 0 p I=V(ext_i)-V(ext_g)*(V(p)-V(0))",
        "R1 p 0 100",
    });
    REQUIRE(e->ok());
    REQUIRE(e->start());
    const int p = unknown(*e, "p");
    CHECK(near(e->value(p), 3.3 * 100.0 / 200.0, 1e-12));
    // Drive low through 50 ohm: the coefficient changes (a new topology).
    REQUIRE(e->set_input(e->circuit().find_input("vg"), 0.02));
    REQUIRE(e->set_input(e->circuit().find_input("vi"), 0.0));
    CHECK(near(e->value(p), 0.0, 1e-12));
    REQUIRE(e->set_input(e->circuit().find_input("vi"), 0.02 * 3.3));
    CHECK(near(e->value(p), 3.3 * 100.0 / 150.0, 1e-12));
}

TEST_CASE("analog: diode fit is exact at the knots and continuous")
{
    DiodeModelParams m;
    m.is = 1e-14;
    m.n = 1.0;
    m.rs = 0.1;
    m.bv = 5.1;
    m.ibv = 1e-3;
    m.gmin = 0.0;
    const auto f = fit_diode(m);
    REQUIRE(f.g.size() >= 6);
    for (std::size_t k = 0; k < f.knot_v.size(); ++k) {
        if (f.knot_i[k] > 0.0) {
            CHECK(near(f.knot_v[k], diode_voltage(m, f.knot_i[k]), 1e-9));
        }
    }
    for (std::size_t k = 0; k + 1 < f.g.size(); ++k) {
        const double v = f.hi[k];
        CHECK(near(f.lo[k + 1], v, 0.0));
        const double left = f.g[k] * v + f.i0[k];
        const double right = f.g[k + 1] * v + f.i0[k + 1];
        CHECK(near(left, right, 1e-12 * (1.0 + std::fabs(left))));
    }
    for (const double v : {-6.0, -5.1, -1.0, 0.0, 0.3, 0.65, 0.8, 1.2}) {
        const int s = f.segment_at(v);
        REQUIRE(s >= 0);
        CHECK(f.lo[static_cast<std::size_t>(s)] <= v && v <= f.hi[static_cast<std::size_t>(s)]);
    }
    // 1 mA at the exponential model's voltage.
    const double v1m = diode_voltage(m, 1e-3);
    const int s = f.segment_at(v1m);
    CHECK(near(f.g[static_cast<std::size_t>(s)] * v1m + f.i0[static_cast<std::size_t>(s)], 1e-3, 1e-12));
    // GMIN as ngspice adds it: parallel to every segment.
    m.gmin = 1e-12;
    const auto fg = fit_diode(m);
    REQUIRE(fg.g.size() == f.g.size());
    for (std::size_t k = 0; k < f.g.size(); ++k) {
        CHECK(near(fg.g[k], f.g[k] + 1e-12, 1e-12 * 1e-6 + 1e-15 * std::fabs(f.g[k])));
        CHECK(near(fg.i0[k], f.i0[k], 1e-15 * (1.0 + std::fabs(f.i0[k]))));
    }
}

// --- G13a.1: analytic accuracy ---------------------------------------------------

TEST_CASE("analog: RC step within 1e-9 V and its 1.83 V crossing within 1 ps (G13a.1)")
{
    EngineOptions o;
    o.output_step = 1e-6;
    auto e = make_engine({"V1 in 0 DC 3.3", "R1 in out 1k", "C1 out 0 1u IC=0"}, o);
    REQUIRE(e->ok());
    const int out = unknown(*e, "out");
    REQUIRE(out >= 0);
    double worst = 0.0;
    long long samples = 0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        worst = std::max(worst, std::fabs(x(out) - 3.3 * (1.0 - std::exp(-t / 1e-3))));
        ++samples;
    });
    REQUIRE(e->start());
    const int w = e->add_watch({{out, 1.0}}, -1.83, +1);
    auto stop = e->advance(10e-3);
    REQUIRE(stop.kind == EventEngine::Stop::Kind::watch);
    CHECK(stop.watch == w);
    const double crossing = -1e-3 * std::log(1.0 - 1.83 / 3.3);
    std::printf("  RC: crossing error %.3g s\n", e->time() - crossing);
    CHECK(near(e->time(), crossing, 1e-12));
    stop = e->advance(10e-3);
    CHECK(stop.kind == EventEngine::Stop::Kind::reached);
    std::printf("  RC: %lld samples, max error %.3g V\n", samples, worst);
    CHECK(samples == 10001);
    CHECK(worst <= 1e-9);
}

TEST_CASE("analog: underdamped series RLC within 1e-9 (G13a.1)")
{
    EngineOptions o;
    o.output_step = 1e-6;
    auto e = make_engine({"V1 in 0 DC 1", "R1 in a 10", "L1 a b 1m", "C1 b 0 1u"}, o);
    REQUIRE(e->ok());
    const int vc = unknown(*e, "b");
    const int il = unknown(*e, "l1#branch");
    REQUIRE(vc >= 0);
    REQUIRE(il >= 0);
    const double alpha = 10.0 / (2.0 * 1e-3);
    const double w0sq = 1.0 / (1e-3 * 1e-6);
    const double wd = std::sqrt(w0sq - alpha * alpha);
    double worst_v = 0.0;
    double worst_i = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        const double decay = std::exp(-alpha * t);
        const double v = 1.0 - decay * (std::cos(wd * t) + alpha / wd * std::sin(wd * t));
        const double i = 1e-6 * w0sq / wd * decay * std::sin(wd * t);
        worst_v = std::max(worst_v, std::fabs(x(vc) - v));
        worst_i = std::max(worst_i, std::fabs(x(il) - i));
    });
    REQUIRE(e->start());
    CHECK(e->advance(10e-3).kind == EventEngine::Stop::Kind::reached);
    std::printf("  RLC: max error %.3g V, %.3g A\n", worst_v, worst_i);
    CHECK(worst_v <= 1e-9);
    CHECK(worst_i <= 1e-9);
}

TEST_CASE("analog: a fast mode driven by a sine over long steps stays finite and exact")
{
    // 1 ohm and 100 pF: lambda = -1e10 1/s, kept in the modal form. A step
    // of 50 us has lambda tau = -5e5: e^{lambda tau} underflows while
    // phi1((s - lambda) tau) overflows; their product must not be 0 * inf.
    auto e = make_engine({"V1 in 0 SIN(0 1 1k)", "R1 in out 1", "C1 out 0 100p IC=0"});
    REQUIRE(e->ok());
    const int out = unknown(*e, "out");
    REQUIRE(out >= 0);
    REQUIRE(e->start());
    const double w = 2.0 * 3.14159265358979323846 * 1e3;
    const double wt = w * 1e-10;
    double worst = 0.0;
    for (int k = 1; k <= 40; ++k) {
        const double t = k * 50e-6;
        REQUIRE(e->advance(t).kind == EventEngine::Stop::Kind::reached);
        const double v = (std::sin(w * t) - wt * std::cos(w * t)) / (1.0 + wt * wt);
        REQUIRE(std::isfinite(e->value(out)));
        worst = std::max(worst, std::fabs(e->value(out) - v));
    }
    std::printf("  fast mode with a sine: max error %.3g V\n", worst);
    CHECK(worst <= 1e-9);
}

// --- G13a.2: structural cases ------------------------------------------------------

TEST_CASE("analog: capacitor across an ideal source carries C dV/dt (G13a.2)")
{
    EngineOptions o;
    o.output_step = 0.1e-6;
    auto e = make_engine({"V1 a 0 PULSE(0 1 1u 1u 1u 5u 20u)", "C1 a 0 1u", "R1 a 0 1k"}, o);
    REQUIRE(e->ok());
    const int a = unknown(*e, "a");
    const int i = unknown(*e, "v1#branch");
    double worst_v = 0.0;
    double worst_i = 0.0;
    int compared = 0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        const double us = t * 1e6;
        for (const double edge : {1.0, 2.0, 7.0, 8.0}) {
            if (std::fabs(us - edge) < 1e-6) {
                return; // the current is discontinuous at the corners
            }
        }
        double v = 0.0;
        double slope = 0.0;
        if (us > 1.0 && us < 2.0) {
            v = us - 1.0;
            slope = 1e6;
        } else if (us >= 2.0 && us <= 7.0) {
            v = 1.0;
        } else if (us > 7.0 && us < 8.0) {
            v = 1.0 - (us - 7.0);
            slope = -1e6;
        }
        worst_v = std::max(worst_v, std::fabs(x(a) - v));
        worst_i = std::max(worst_i, std::fabs(x(i) + (1e-6 * slope + v / 1e3)));
        ++compared;
    });
    REQUIRE(e->start());
    CHECK(e->advance(10e-6).kind == EventEngine::Stop::Kind::reached);
    std::printf("  C across source: %d samples, max error %.3g V, %.3g A\n", compared, worst_v, worst_i);
    CHECK(compared > 90);
    CHECK(worst_v <= 1e-9);
    CHECK(worst_i <= 1e-9);
}

TEST_CASE("analog: capacitors in parallel share charge at the start (G13a.2)")
{
    EngineOptions o;
    o.output_step = 10e-6;
    auto e = make_engine({"C1 a 0 1u IC=1", "C2 a 0 3u IC=0", "R1 a 0 1k"}, o);
    REQUIRE(e->ok());
    const int a = unknown(*e, "a");
    double worst = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        worst = std::max(worst, std::fabs(x(a) - 0.25 * std::exp(-t / 4e-3)));
    });
    REQUIRE(e->start());
    CHECK(e->advance(10e-3).kind == EventEngine::Stop::Kind::reached);
    CHECK(worst <= 1e-9);
}

TEST_CASE("analog: a capacitor loop with a source jumps conserving charge (G13a.2)")
{
    EngineOptions o;
    o.output_step = 10e-6;
    auto e = make_engine({"V1 in 0 DC 1", "C1 in a 1u", "C2 a 0 1u", "R1 a 0 1k"}, o);
    REQUIRE(e->ok());
    const int a = unknown(*e, "a");
    double worst = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        worst = std::max(worst, std::fabs(x(a) - 0.5 * std::exp(-t / 2e-3)));
    });
    REQUIRE(e->start());
    CHECK(e->stats().jumps >= 1);
    CHECK(e->advance(10e-3).kind == EventEngine::Stop::Kind::reached);
    std::printf("  C loop with source: max error %.3g V\n", worst);
    CHECK(worst <= 1e-9);
}

TEST_CASE("analog: a loop of three capacitors (G13a.2)")
{
    EngineOptions o;
    o.output_step = 10e-6;
    auto e = make_engine({"C1 a 0 1u", "C2 a b 2u", "C3 b 0 1u", "R1 a 0 1k", "R2 b 0 1k", ".ic v(a)=1 v(b)=0"}, o);
    REQUIRE(e->ok());
    const int a = unknown(*e, "a");
    const int b = unknown(*e, "b");
    double worst = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        const double s = std::exp(-t / 1e-3);
        const double d = std::exp(-t / 5e-3);
        worst = std::max({worst, std::fabs(x(a) - 0.5 * (s + d)), std::fabs(x(b) - 0.5 * (s - d))});
    });
    REQUIRE(e->start());
    CHECK(e->advance(10e-3).kind == EventEngine::Stop::Kind::reached);
    CHECK(worst <= 1e-9);
}

TEST_CASE("analog: inductors in series jump conserving flux (G13a.2)")
{
    EngineOptions o;
    o.output_step = 1e-6;
    auto e = make_engine({"L1 a b 1m IC=1", "L2 b 0 2m IC=0", "R1 a 0 10"}, o);
    REQUIRE(e->ok());
    const int i1 = unknown(*e, "l1#branch");
    const int i2 = unknown(*e, "l2#branch");
    double worst = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        const double i = std::exp(-t / 0.3e-3) / 3.0;
        worst = std::max({worst, std::fabs(x(i1) - i), std::fabs(x(i2) - i)});
    });
    REQUIRE(e->start());
    CHECK(e->stats().jumps >= 1);
    CHECK(e->advance(2e-3).kind == EventEngine::Stop::Kind::reached);
    std::printf("  series L: max error %.3g A\n", worst);
    CHECK(worst <= 1e-9);
}

TEST_CASE("analog: an inductor driven by a current source has V = L dI/dt (G13a.2)")
{
    EngineOptions o;
    o.output_step = 10e-6;
    auto e = make_engine({"I1 0 a PULSE(0 1 0 1m 1m 5m 20m)", "L1 a 0 1m"}, o);
    REQUIRE(e->ok());
    const int a = unknown(*e, "a");
    const int il = unknown(*e, "l1#branch");
    double worst_v = 0.0;
    double worst_i = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        const double ms = t * 1e3;
        for (const double edge : {0.0, 1.0, 6.0, 7.0}) {
            if (std::fabs(ms - edge) < 1e-9) {
                return;
            }
        }
        double i = 0.0;
        double v = 0.0;
        if (ms < 1.0) {
            i = ms;
            v = 1.0;
        } else if (ms <= 6.0) {
            i = 1.0;
        } else if (ms < 7.0) {
            i = 1.0 - (ms - 6.0);
            v = -1.0;
        }
        worst_v = std::max(worst_v, std::fabs(x(a) - v));
        worst_i = std::max(worst_i, std::fabs(x(il) - i));
    });
    REQUIRE(e->start());
    CHECK(e->advance(8e-3).kind == EventEngine::Stop::Kind::reached);
    std::printf("  L with I source: max error %.3g V, %.3g A\n", worst_v, worst_i);
    CHECK(worst_v <= 1e-9);
    CHECK(worst_i <= 1e-9);
}

TEST_CASE("analog: a switch opening an inductor's path hands the current to the diode at once (G13a.2)")
{
    auto e = make_engine({
        "V1 in 0 DC 10",
        "Vc c 0 DC 1 external",
        "S1 in sw c 0 swm",
        "L1 sw out 1m",
        "R1 out 0 10",
        "D1 0 sw dmod",
        ".model swm SW(VT=0.5 VH=0 RON=0.01 ROFF=1e9)",
        ".model dmod D(IS=1e-14 N=1)",
    });
    REQUIRE(e->ok());
    REQUIRE(e->start());
    const int il = unknown(*e, "l1#branch");
    const int sw = unknown(*e, "sw");
    REQUIRE(e->advance(1e-3).kind == EventEngine::Stop::Kind::reached);
    const double before = e->value(il);
    CHECK(before > 0.99 && before < 1.0);
    REQUIRE(e->set_input(e->circuit().find_input("vc"), 0.0));
    CHECK(near(e->value(il), before, 1e-12));
    const double vsw = e->value(sw);
    std::printf("  freewheel: iL %.6f A, v(sw) %.6f V right after the switch opens\n", before, vsw);
    CHECK(vsw < -0.6 && vsw > -1.0);
    // The diode carries the current (less the open switch's leakage): its
    // voltage follows its fit.
    const auto& fit = e->circuit().diode_fits().at(0);
    const int s = fit.segment_at(-vsw);
    const double leak = (10.0 - vsw) / 1e9;
    CHECK(near(fit.g[static_cast<std::size_t>(s)] * -vsw + fit.i0[static_cast<std::size_t>(s)], before - leak, 1e-12));
    REQUIRE(e->advance(3e-3).kind == EventEngine::Stop::Kind::reached);
    CHECK(e->value(il) < 1e-3);
    CHECK(e->stats().events > 0);
}

TEST_CASE("analog: a current-controlled switch (W) follows its coil's current with hysteresis")
{
    // The coil's current ramps from 0 to 10 mA in 10 ms and back; the
    // contact closes at IT + IH = 7 mA (7 ms) and opens at IT - IH = 3 mA
    // (17 ms), at the exact crossings.
    auto e = make_engine({
        "V1 in 0 PWL(0 0 10m 10 20m 0)",
        "R1 in s 1k",
        "VS s 0 DC 0",
        "V2 vcc 0 DC 5",
        "W1 vcc out VS relay",
        "RL out 0 100",
        ".model relay CSW(IT=5m IH=2m RON=0.1 ROFF=1e9)",
    });
    REQUIRE(e->ok());
    REQUIRE(e->start());
    const int out = unknown(*e, "out");
    std::vector<std::pair<double, double>> changes; // (time, V(out) after)
    double last = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        if (std::fabs(x(out) - last) > 1.0) {
            changes.emplace_back(t, x(out));
        }
        last = x(out);
    });
    REQUIRE(e->advance(25e-3).kind == EventEngine::Stop::Kind::reached);
    REQUIRE(changes.size() == 2);
    std::printf("  closed at %.9f ms (%.4f V), opened at %.9f ms\n", changes[0].first * 1e3, changes[0].second,
                changes[1].first * 1e3);
    CHECK(near(changes[0].first, 7e-3, 1e-12));
    CHECK(near(changes[0].second, 5.0 * 100.0 / 100.1, 1e-9));
    CHECK(near(changes[1].first, 17e-3, 1e-12));
    CHECK(std::fabs(changes[1].second) < 1e-6);
}

TEST_CASE("analog: a watch fires when a mode event makes its node jump across it")
{
    // The switch closes when C1 reaches 1 V; node o jumps from 3.3 uV to 3.297 V.
    auto e = make_engine({
        "V1 in 0 DC 3.3",
        "R1 in c 1k",
        "C1 c 0 1u IC=0",
        "S1 in o c 0 swm",
        "R2 o 0 1k",
        ".model swm SW(VT=1 VH=0 RON=1 ROFF=1e9)",
    });
    REQUIRE(e->ok());
    REQUIRE(e->start());
    const int o = unknown(*e, "o");
    const int falling = e->add_watch({{o, 1.0}}, -1.83, -1);
    const int rising = e->add_watch({{o, 1.0}}, -1.83, +1);
    const auto stop = e->advance(5e-3);
    REQUIRE(stop.kind == EventEngine::Stop::Kind::watch);
    CHECK(stop.watch == rising);
    const double closing = -1e-3 * std::log(1.0 - 1.0 / 3.3);
    std::printf("  jump: watch at %.12g s, switch at %.12g s, v(o) %.6f V\n", e->time(), closing, e->value(o));
    CHECK(near(e->time(), closing, 1e-12));
    CHECK(e->value(o) > 3.29);
    // The falling watch stays armed and does not fire on a rising jump.
    CHECK(e->advance(5e-3).kind == EventEngine::Stop::Kind::reached);
    e->set_watch(falling, -1.83, -1, false);
}

TEST_CASE("analog: simultaneous events in two identical branches (G13a.2)")
{
    EngineOptions o;
    o.output_step = 5e-6;
    auto e = make_engine({
        "V1 in 0 SIN(0 2 1k)",
        "D1 in a dmod",
        "R1 a 0 1k",
        "D2 in b dmod",
        "R2 b 0 1k",
        ".model dmod D(IS=1e-14 N=1)",
    }, o);
    REQUIRE(e->ok());
    const int in = unknown(*e, "in");
    const int a = unknown(*e, "a");
    const int b = unknown(*e, "b");
    const auto& fit = e->circuit().diode_fits().at(0);
    double worst_pair = 0.0;
    double worst_fit = 0.0;
    double worst_source = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        worst_pair = std::max(worst_pair, std::fabs(x(a) - x(b)));
        const double v = x(in) - x(a);
        const int s = fit.segment_at(v);
        const double i = fit.g[static_cast<std::size_t>(s)] * v + fit.i0[static_cast<std::size_t>(s)];
        worst_fit = std::max(worst_fit, std::fabs(i - x(a) / 1e3));
        worst_source = std::max(worst_source, std::fabs(x(in) - 2.0 * std::sin(2.0 * kPi * 1e3 * t)));
    });
    REQUIRE(e->start());
    CHECK(e->advance(3e-3).kind == EventEngine::Stop::Kind::reached);
    std::printf("  two branches: %lld events, |va - vb| %.3g, fit residual %.3g A\n", e->stats().events, worst_pair,
                worst_fit);
    CHECK(e->stats().events >= 6);
    CHECK(worst_pair <= 1e-12);
    CHECK(worst_fit <= 1e-12);
    CHECK(worst_source <= 1e-12);
}

TEST_CASE("analog: extreme values from 1 mohm to 1e15 ohm and a 1 fF fast mode (G13a.2)")
{
    EngineOptions o;
    o.output_step = 10e-6;
    auto e = make_engine({
        "V1 in 0 DC 1",
        "R1 in a 1m",
        "R6 a 0 1t",
        "C1 a 0 1f",
        "R2 a b 0.01",
        "R3 b 0 100meg",
        "R4 b c 1g",
        "R5 c 0 1e15",
        "C2 c 0 1n",
    }, o);
    REQUIRE(e->ok());
    const int a = unknown(*e, "a");
    const int b = unknown(*e, "b");
    const int c = unknown(*e, "c");
    const int i = unknown(*e, "v1#branch");
    // Thevenin equivalents, left to right.
    const double R1 = 1e-3, R6 = 1e12, R2 = 0.01, R3 = 1e8, R4 = 1e9, R5 = 1e15, C2 = 1e-9;
    const double va_th = R6 / (R1 + R6);
    const double ra = R1 * R6 / (R1 + R6);
    const double vb_th = va_th * R3 / (ra + R2 + R3);
    const double rb = (ra + R2) * R3 / (ra + R2 + R3);
    const double vc_th = vb_th * R5 / (rb + R4 + R5);
    const double rc = (rb + R4) * R5 / (rb + R4 + R5);
    double worst_v = 0.0;
    double worst_i = 0.0;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) {
        const double vc = vc_th * -std::expm1(-t / (C2 * rc));
        const double vb = vb_th + (vc - vb_th) * rb / (rb + R4);
        const double va = va_th + (vb - va_th) * ra / (ra + R2);
        // Current from the source: through R6 and through R2, without cancellation.
        const double drop = va_th * (ra + R2) / (ra + R2 + R3) - (vc - vb_th) * rb / (rb + R4);
        const double current = -(va / R6 + drop / (ra + R2));
        worst_v = std::max({worst_v, std::fabs(x(a) - va), std::fabs(x(b) - vb), std::fabs(x(c) - vc)});
        worst_i = std::max(worst_i, std::fabs(x(i) - current));
    });
    REQUIRE(e->start());
    CHECK(e->advance(10e-3).kind == EventEngine::Stop::Kind::reached);
    std::printf("  extreme values: max error %.3g V, source current error %.3g A (11 nA)\n", worst_v, worst_i);
    CHECK(worst_v <= 1e-9);
    // The 11 nA through 1 mohm is known only to the rounding of 1 V over
    // 1 mohm (2.2e-16 V / 1e-3 ohm = 2.2e-13 A), as in any nodal solver.
    CHECK(worst_i <= 1e-12);
}

TEST_CASE("analog: a mode cycle at one instant ends with the tie break, never a loop")
{
    // An inverter driving its own input: no consistent mode exists.
    auto e = make_engine({"B1 a 0 V=V(a)<0.5 ? 1 : 0", "R1 a 0 1k"});
    REQUIRE(e->ok());
    const bool started = e->start();
    CHECK(started || !e->error().empty());
    if (started) {
        CHECK(e->stats().tie_breaks >= 1);
    }
}

TEST_CASE("analog: chattering without hysteresis stops with the Zeno diagnostic, in bounded time")
{
    // A comparator charging its own capacitor: a sliding mode at 0.5 V.
    auto e = make_engine({"B1 s 0 V=V(c)<0.5 ? 1 : 0", "R1 s c 1k", "C1 c 0 1u"});
    REQUIRE(e->ok());
    REQUIRE(e->start());
    const auto begin = std::chrono::steady_clock::now();
    const auto stop = e->advance(5e-3);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::printf("  chattering: t = %.9g s after %lld events, %lld tie breaks, %.3f s: %s\n", e->time(),
                e->stats().events, e->stats().tie_breaks, seconds, e->error().c_str());
    CHECK(seconds < 10.0);
    CHECK(stop.kind == EventEngine::Stop::Kind::error);
    CHECK(e->error().find("Zeno") != std::string::npos);
    CHECK(e->error().find("B1") != std::string::npos);
    CHECK(near(e->time(), -1e-3 * std::log(0.5), 1e-9));
}

// --- topology cache, inputs, circuit changes, the session interface ------------

TEST_CASE("analog: a small topology cache gives the same result")
{
    auto run = [](std::size_t capacity, double& il, double& vc, std::size_t& kept) {
        EngineOptions o;
        o.cache_capacity = capacity;
        auto e = make_engine(buck_deck(false), o);
        REQUIRE(e->ok());
        REQUIRE(e->start());
        const int in = e->circuit().find_input("vc1");
        for (int k = 0; k < 100; ++k) {
            REQUIRE(e->set_input(in, k % 2 == 0 ? 1.0 : 0.0));
            REQUIRE(e->advance((k + 1) * 5e-6).kind == EventEngine::Stop::Kind::reached);
        }
        il = e->value(unknown(*e, "l1#branch"));
        vc = e->value(unknown(*e, "out"));
        kept = e->cached_topologies();
    };
    double il_big = 0.0, vc_big = 0.0, il_small = 0.0, vc_small = 0.0;
    std::size_t kept_big = 0, kept_small = 0;
    run(256, il_big, vc_big, kept_big);
    run(2, il_small, vc_small, kept_small);
    CHECK(kept_big >= 3);
    CHECK(kept_small <= 2);
    CHECK(near(il_small, il_big, 1e-12));
    CHECK(near(vc_small, vc_big, 1e-12));
}

TEST_CASE("analog: changing a value while running keeps the state")
{
    auto deck = deck_of({"V1 in 0 DC 1", "R1 in out 1k", "C1 out 0 1u"});
    auto e = std::make_unique<EventEngine>(Circuit::compile(deck));
    REQUIRE(e->start());
    REQUIRE(e->advance(1e-3).kind == EventEngine::Stop::Kind::reached);
    const double v1 = e->value(unknown(*e, "out"));
    CHECK(near(v1, -std::expm1(-1.0), 1e-12));
    deck.elements[1].value = 2e3;
    REQUIRE(e->replace_circuit(Circuit::compile(deck)));
    CHECK(near(e->time(), 1e-3, 0.0));
    CHECK(near(e->value(unknown(*e, "out")), v1, 1e-12));
    REQUIRE(e->advance(3e-3).kind == EventEngine::Stop::Kind::reached);
    const double expected = 1.0 - (1.0 - v1) * std::exp(-2e-3 / 2e-3);
    CHECK(near(e->value(unknown(*e, "out")), expected, 1e-12));
}

TEST_CASE("analog: the circuit-engine interface counts integer nanoseconds")
{
    auto engine = make_engine({"V1 in 0 DC 3.3", "R1 in out 1k", "C1 out 0 1u"});
    REQUIRE(engine->start());
    auto& raw = *engine;
    const int out = unknown(raw, "out");
    const int w = raw.add_watch({{out, 1.0}}, -1.83, +1);
    EventCircuitEngine ce(std::move(engine));
    CHECK(ce.vector_names().at(static_cast<std::size_t>(out)) == "out");
    CHECK(ce.advance_to(100'000) == -1);
    CHECK(ce.now_ns() == 100'000);
    CHECK(near(ce.now_fraction_ns(), 0.0, 1e-6));
    CHECK(ce.advance_to(10'000'000) == w);
    const double crossing_ns = -1e6 * std::log(1.0 - 1.83 / 3.3);
    CHECK(ce.now_ns() == static_cast<std::int64_t>(std::floor(crossing_ns)));
    CHECK(near(static_cast<double>(ce.now_ns()) + ce.now_fraction_ns(), crossing_ns, 1e-3));
    CHECK(near(ce.read(out), 1.83, 1e-9));
    CHECK(ce.advance_to(10'000'000) == -1);
    CHECK(ce.now_ns() == 10'000'000);
}

// --- the equivalent PWL netlist ----------------------------------------------------

TEST_CASE("analog: the exported PWL netlist is the same model")
{
    const auto c = Circuit::compile(deck_of({
        "V1 in 0 SIN(0 5 50)",
        "D1 in out dmod",
        "C1 out 0 100u",
        "R1 out 0 1k",
        ".model dmod D(IS=1e-14 N=1.5 RS=0.2)",
    }));
    REQUIRE(c.supported());
    ExportOptions x;
    x.step = 1e-5;
    x.stop = 40e-3;
    x.max_step = 1e-5;
    const auto lines = export_pwl_deck(c, x);
    std::string text;
    for (const auto& l : lines) {
        text += l + "\n";
    }
    CHECK(text.find("BD1 in out I=") != std::string::npos);
    CHECK(text.find("max(") != std::string::npos);
    CHECK(text.find(".tran 1.0000000000000001e-05 0.040000000000000001 0") != std::string::npos);
    // The exported deck runs on this engine too, with the same result.
    const auto deck2 = read_deck(lines);
    CHECK(deck2.errors.empty());
    EngineOptions o;
    auto e1 = std::make_unique<EventEngine>(c, o);
    auto e2 = std::make_unique<EventEngine>(Circuit::compile(deck2), o);
    REQUIRE(e1->ok());
    REQUIRE(e2->ok());
    REQUIRE(e1->start());
    REQUIRE(e2->start());
    double worst = 0.0;
    for (int k = 1; k <= 40; ++k) {
        REQUIRE(e1->advance(k * 1e-3).kind == EventEngine::Stop::Kind::reached);
        REQUIRE(e2->advance(k * 1e-3).kind == EventEngine::Stop::Kind::reached);
        worst = std::max(worst, std::fabs(e1->value(unknown(*e1, "out")) - e2->value(unknown(*e2, "out"))));
    }
    std::printf("  exported deck: max difference %.3g V\n", worst);
    CHECK(worst <= 1e-9);
}

// --- G13a.5: the prototype's golden data ------------------------------------------

namespace {

// Runs a buck with the edges of the golden rows; returns the worst state error.
double golden_run(bool sync, const std::string& file, bool per_edge_file, double tolerance)
{
    const auto rows = read_csv(file);
    REQUIRE(rows.size() > 2);
    auto e = make_engine(buck_deck(sync));
    REQUIRE(e->ok());
    REQUIRE(e->start());
    const int il = unknown(*e, "l1#branch");
    const int vc = unknown(*e, "out");
    const int c1 = e->circuit().find_input("vc1");
    const int c2 = sync ? e->circuit().find_input("vc2") : -1;
    double worst = 0.0;
    std::size_t next = 0;
    // The edges: for the 2 ms files every row is an edge; for the 1 s files
    // the rows are every 500th edge of the duty 0.5 + 0.2 sin(2 pi 10 k T).
    const double period = 1e-5;
    const long long edges = per_edge_file ? static_cast<long long>(rows.size()) - 1
                                          : static_cast<long long>(std::llround(rows.back()[0]));
    for (long long edge = 0; edge <= edges; ++edge) {
        double t = 0.0;
        if (per_edge_file) {
            t = rows[static_cast<std::size_t>(edge)][0];
        } else {
            const long long k = edge / 2;
            const double d = 0.5 + 0.2 * std::sin(2.0 * kPi * 10.0 * static_cast<double>(k) * period);
            t = static_cast<double>(k) * period + (edge % 2 == 1 ? d * period : 0.0);
        }
        if (e->advance(t).kind != EventEngine::Stop::Kind::reached) {
            simnodus::test::fail(__FILE__, __LINE__, "advance failed: " + e->error());
            return 1e300;
        }
        const bool sample = per_edge_file || (next < rows.size() && std::llround(rows[next][0]) == edge);
        if (sample) {
            const auto& row = rows[next];
            const std::size_t col = per_edge_file ? 1 : 2;
            worst = std::max({worst, std::fabs(e->value(il) - row[col]), std::fabs(e->value(vc) - row[col + 1])});
            ++next;
        }
        const bool on = edge % 2 == 0;
        REQUIRE(e->set_input(c1, on ? 1.0 : 0.0));
        if (sync) {
            REQUIRE(e->set_input(c2, on ? 0.0 : 1.0));
        }
    }
    std::printf("  %s: %zu states compared, max difference %.3g (limit %.0e), %lld events, %lld topologies\n",
                file.c_str(), next, worst, tolerance, e->stats().events, e->stats().topologies);
    CHECK(next == rows.size());
    return worst;
}

} // namespace

TEST_CASE("analog: synchronous buck equals the prototype within 1e-9 (G13a.5)")
{
    CHECK(golden_run(true, "events_buck_sync_2ms.csv", true, 1e-9) <= 1e-9);
}

TEST_CASE("analog: buck with diode equals the prototype within 1e-6 (G13a.5)")
{
    CHECK(golden_run(false, "events_buck_diode_2ms.csv", true, 1e-6) <= 1e-6);
}

TEST_CASE("analog-long: synchronous buck over 1 s with a varying duty (G13a.5)")
{
    CHECK(golden_run(true, "events_buck_sync_1s.csv", false, 1e-9) <= 1e-9);
}

TEST_CASE("analog-long: buck with diode over 1 s with a varying duty (G13a.5)")
{
    CHECK(golden_run(false, "events_buck_diode_1s.csv", false, 1e-6) <= 1e-6);
}
