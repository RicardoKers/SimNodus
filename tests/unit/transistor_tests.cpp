// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Transistors and subcircuits on the analog engine (experiment E-14 phase
// 2, SN-322): the deck reader's flattening of subcircuits, the
// piecewise-linear meshes of transistor.hpp (exact at their grid points,
// continuous, with consistent neighbours) and small transistor circuits on
// the event engine. The comparison with ngspice (gate G14b) is in
// transistor_events_tests.cpp.
#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"
#include "analog/transistor.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace simnodus::analog;

namespace {

Deck transistor_deck(std::vector<std::string> lines)
{
    lines.insert(lines.begin(), "transistor test deck");
    return read_deck(lines);
}

const DeckElement* element(const Deck& d, const char* name)
{
    return d.find(name);
}

// The corners of a triangle of the mesh, as grid indices.
std::vector<std::pair<std::size_t, std::size_t>> corners(const Mesh& m, int t)
{
    const int cw = static_cast<int>(m.w.size()) - 1;
    const auto i = static_cast<std::size_t>((t / 2) / cw);
    const auto j = static_cast<std::size_t>((t / 2) % cw);
    if (t % 2 == 0) {
        return {{i, j}, {i + 1, j}, {i + 1, j + 1}};
    }
    return {{i, j}, {i + 1, j + 1}, {i, j + 1}};
}

// Every triangle between real knots equals `f` at its corners; every guard
// has the neighbour on its other side, which points back.
template <class F>
void check_mesh(const Mesh& m, F f, const char* what)
{
    const std::size_t nu = m.u.size();
    const std::size_t nw = m.w.size();
    double worst = 0.0;
    std::vector<double> expected(static_cast<std::size_t>(m.currents));
    for (int t = 0; t < m.triangle_count(); ++t) {
        const auto c = corners(m, t);
        bool real = true;
        for (const auto& [i, j] : c) {
            real = real && i >= 1 && i + 2 <= nu && j >= 1 && j + 2 <= nw;
        }
        if (real) {
            // Relative to the largest current at the triangle's corners (a
            // zero current is matched to the rounding of the plane, 1e-13 of
            // that current: a u + b w + c near threshold sums terms a hundred
            // times the value).
            double scale = 1e-30;
            for (const auto& [i, j] : c) {
                f(m.u[i], m.w[j], expected.data());
                for (const double e : expected) {
                    scale = std::max(scale, std::fabs(e));
                }
            }
            for (const auto& [i, j] : c) {
                f(m.u[i], m.w[j], expected.data());
                for (int k = 0; k < m.currents; ++k) {
                    const double got = m.value(t, k, m.u[i], m.w[j]);
                    const double e = expected[static_cast<std::size_t>(k)];
                    const double rel = std::fabs(got - e) / (std::fabs(e) + 1e-4 * scale);
                    if (rel > 1e-9 && worst <= 1e-9) {
                        std::printf("    first bad corner: triangle %d at (%.6g, %.6g): %.10g against %.10g\n", t,
                                    m.u[i], m.w[j], got, e);
                    }
                    worst = std::max(worst, rel);
                }
            }
        }
        const auto& tri = m.triangles[static_cast<std::size_t>(t)];
        for (int k = 0; k < tri.edge_count; ++k) {
            const auto& e = tri.edges[static_cast<std::size_t>(k)];
            REQUIRE(e.next >= 0 && e.next < m.triangle_count());
            const auto& other = m.triangles[static_cast<std::size_t>(e.next)];
            bool back = false;
            for (int n = 0; n < other.edge_count; ++n) {
                const auto& o = other.edges[static_cast<std::size_t>(n)];
                back = back || (o.next == t && std::fabs(o.a + e.a) < 1e-12 && std::fabs(o.b + e.b) < 1e-12
                                && std::fabs(o.c + e.c) <= 1e-9 * (1.0 + std::fabs(e.c)));
            }
            CHECK(back);
        }
    }
    std::printf("  %s: %d triangles over %zu x %zu knots; worst relative error at the grid points %.3g\n", what,
                m.triangle_count(), nu, nw, worst);
    CHECK(worst <= 1e-9);
    // A point is inside the triangle that locate() names.
    for (std::size_t i = 1; i + 2 < nu; i += 3) {
        for (std::size_t j = 1; j + 2 < nw; j += 3) {
            for (const double s : {0.25, 0.5, 0.9}) {
                const double uu = m.u[i] + s * (m.u[i + 1] - m.u[i]);
                const double ww = m.w[j] + (1.0 - s) * (m.w[j + 1] - m.w[j]);
                const auto& tri = m.triangles[static_cast<std::size_t>(m.locate(uu, ww))];
                for (int k = 0; k < tri.edge_count; ++k) {
                    const auto& e = tri.edges[static_cast<std::size_t>(k)];
                    CHECK(e.a * uu + e.b * ww + e.c >= -1e-12);
                }
            }
        }
    }
}

} // namespace

TEST_CASE("analog: subcircuits are flattened with their local models and definitions")
{
    const auto d = transistor_deck({
        "V1 vcc 0 DC 5",
        "X1 vcc out 0 amp",
        ".subckt amp vp o vn",
        ".model qn NPN(BF=50)",
        "R1 vp o 1k",
        "Q1 o b vn qn",
        "X2 vp b inner",
        ".subckt inner a y",
        "R2 a y 100k",
        "V9 y m DC 0",
        "F1 m 0 V9 2",
        "B1 m 0 I=V(y)*1e-6+I(V9)",
        ".ends",
        ".ends amp",
        ".model qn NPN(BF=99)",
    });
    for (const auto& e : d.errors) {
        std::printf("  %s\n", e.c_str());
    }
    REQUIRE(d.errors.empty());
    REQUIRE(d.elements.size() == 7);
    const auto* r1 = element(d, "X1.R1");
    REQUIRE(r1 != nullptr);
    CHECK(r1->nodes == std::vector<std::string>({"vcc", "out"}));
    const auto* q1 = element(d, "X1.Q1");
    REQUIRE(q1 != nullptr);
    CHECK(q1->nodes == std::vector<std::string>({"out", "x1.b", "0"}));
    CHECK(q1->model == "amp.qn");
    REQUIRE(d.models.count("amp.qn") == 1);
    CHECK(d.models.at("amp.qn").get("bf", 0.0) == 50.0);
    CHECK(d.models.at("qn").get("bf", 0.0) == 99.0);
    const auto* r2 = element(d, "X1.X2.R2");
    REQUIRE(r2 != nullptr);
    CHECK(r2->nodes == std::vector<std::string>({"vcc", "x1.b"}));
    const auto* f1 = element(d, "X1.X2.F1");
    REQUIRE(f1 != nullptr);
    CHECK(f1->control == "x1.x2.v9");
    const auto* b1 = element(d, "X1.X2.B1");
    REQUIRE(b1 != nullptr);
    CHECK(b1->expression == "V(x1.b)*1e-6+I(x1.x2.v9)");
    const auto c = Circuit::compile(d);
    for (const auto& u : c.unsupported) {
        std::printf("  unsupported %s: %s\n", u.element.c_str(), u.reason.c_str());
    }
    CHECK(c.supported());
    CHECK(c.find_unknown("x1.x2.v9#branch") >= 0);
    CHECK(c.find_unknown("x1.b") >= 0);
}

TEST_CASE("analog: subcircuit problems are line errors")
{
    auto errors = [](std::vector<std::string> lines) {
        std::string all;
        for (const auto& e : transistor_deck(std::move(lines)).errors) {
            all += e + "\n";
        }
        return all;
    };
    CHECK(errors({"X1 a b missing"}).find("subcircuit missing of X1 not found") != std::string::npos);
    CHECK(errors({"X1 a b s", ".subckt s p q r", "R1 p q 1", ".ends"}).find("has 3 pins") != std::string::npos);
    CHECK(errors({"X1 a b s", ".subckt s p q params: r=1", "R1 p q {r}", ".ends"}).find("parameters") != std::string::npos);
    CHECK(errors({"X1 a b s", ".subckt s p q", "R1 p q {2*3}", ".ends"}).find("braces") != std::string::npos);
    CHECK(errors({"X1 a b s r=2", ".subckt s p q", "R1 p q 1", ".ends"}).find("instance parameters") != std::string::npos);
    CHECK(errors({".subckt s p q", "R1 p q 1"}).find(".subckt without .ends") != std::string::npos);
    CHECK(errors({"X1 a s", ".subckt s p", "X2 p s", ".ends"}).find("nested more than 32") != std::string::npos);
}

TEST_CASE("analog: transistor lines are read with their model, substrate and instance parameters")
{
    const auto d = transistor_deck({
        "Q1 c b e qa",
        "Q2 c b e sub qa 2",
        "Q3 c b e qa area=3 m=2",
        "M1 d g s s nm W=20u L=2u m=3",
        ".model qa PNP(IS=1f)",
        ".model nm NMOS(KP=1m VTO=1)",
    });
    REQUIRE(d.errors.empty());
    CHECK(element(d, "Q1")->nodes.size() == 3);
    CHECK(element(d, "Q1")->model == "qa");
    CHECK(element(d, "Q2")->nodes == std::vector<std::string>({"c", "b", "e", "sub"}));
    CHECK(element(d, "Q2")->area == 2.0);
    CHECK(element(d, "Q3")->area == 3.0);
    CHECK(element(d, "Q3")->params.at("m") == 2.0);
    const auto* m1 = element(d, "M1");
    CHECK(m1->nodes == std::vector<std::string>({"d", "g", "s", "s"}));
    CHECK(m1->model == "nm");
    CHECK(std::fabs(m1->params.at("w") - 20e-6) < 1e-18);
    CHECK(std::fabs(m1->params.at("l") - 2e-6) < 1e-18);
    // Beta = KP W / L times the multiplier.
    const auto p = mos_params(d.models.at("nm"), m1->params, 1e-12);
    CHECK(std::fabs(p.beta - 1e-3 * 10.0 * 3.0) < 1e-12);
    CHECK(std::fabs(mos_current(p, 3.0, 5.0) - 0.03 * 0.5 * 4.0) < 1e-12);       // saturation
    CHECK(std::fabs(mos_current(p, 3.0, 1.0) - 0.03 * 1.0 * (2.0 - 0.5)) < 1e-12); // triode
    CHECK(std::fabs(mos_current(p, 3.0, -1.0) + 0.03 * 1.0 * (3.0 - 0.5)) < 1e-12); // reversed: Vgd = 4
}

TEST_CASE("analog: transistor meshes are exact at their grid points and continuous")
{
    DeckModel npn;
    npn.type = "NPN";
    npn.params = {{"is", 14e-15}, {"bf", 220.0}, {"vaf", 100.0}, {"ikf", 0.3}, {"ise", 14e-15}, {"ne", 1.5},
                  {"br", 6.0}};
    const auto bp = bjt_params(npn, 1.0, 1e-12);
    check_mesh(bjt_mesh(bp), [&](double u, double w, double* out) {
        double ic = 0.0;
        double ib = 0.0;
        bjt_currents(bp, u, w, ic, ib);
        out[0] = ic;
        out[1] = ib;
        out[2] = -(ic + ib);
    }, "NPN 2N2222A-like");
    DeckModel pnp = npn;
    pnp.type = "PNP";
    const auto pp = bjt_params(pnp, 1.0, 1e-12);
    check_mesh(bjt_mesh(pp), [&](double u, double w, double* out) {
        double ic = 0.0;
        double ib = 0.0;
        bjt_currents(pp, u, w, ic, ib);
        out[0] = -ic;
        out[1] = -ib;
        out[2] = ic + ib;
    }, "PNP");
    DeckModel nmos;
    nmos.type = "NMOS";
    nmos.params = {{"level", 1.0}, {"vto", 1.5}, {"kp", 13.0}, {"lambda", 0.005}};
    const auto mp = mos_params(nmos, {}, 1e-12);
    const auto mm = mos_mesh(mp);
    check_mesh(mm, [&](double u, double w, double* out) {
        out[0] = mos_current(mp, u, w);
        out[1] = -out[0];
    }, "NMOS IRLZ44N-like");
    // The usual gate drives are knots.
    for (const double drive : {1.8, 2.5, 3.3, 5.0, 10.0, 12.0}) {
        CHECK(std::find(mm.u.begin(), mm.u.end(), drive) != mm.u.end());
    }
}

TEST_CASE("analog: a bipolar switch turns an LED on and off")
{
    EngineOptions o;
    auto e = std::make_unique<EventEngine>(Circuit::compile(transistor_deck({
        "VIN in 0 DC 0 external",
        "R1 in b 10k",
        "Q1 c b 0 qn",
        "VM a led DC 0",
        "D1 led c dled",
        "R2 vcc a 330",
        "V1 vcc 0 DC 5",
        ".model qn NPN(IS=14f BF=200 VAF=74 IKF=0.28 BR=6 RB=10 RC=1 CJE=22p CJC=7p TF=0.4n TR=46n)",
        ".model dled D(IS=2.5e-20 N=2 RS=5 BV=5 IBV=10u)",
    })), o);
    for (const auto& a : e->circuit().approximations) {
        std::printf("  %s\n", a.c_str());
    }
    REQUIRE(e->ok());
    const int led = e->circuit().find_unknown("vm#branch");
    const int c = e->circuit().find_unknown("c");
    REQUIRE(led >= 0);
    REQUIRE(e->start());
    REQUIRE(e->advance(1e-3).kind == EventEngine::Stop::Kind::reached);
    const double off = e->value(led);
    REQUIRE(e->set_input(e->circuit().find_input("vin"), 5.0));
    REQUIRE(e->advance(2e-3).kind == EventEngine::Stop::Kind::reached);
    const double on = e->value(led);
    const double vce = e->value(c);
    REQUIRE(e->set_input(e->circuit().find_input("vin"), 0.0));
    REQUIRE(e->advance(3e-3).kind == EventEngine::Stop::Kind::reached);
    const double off_again = e->value(led);
    std::printf("  LED off %.3g A, on %.4g A at Vce %.4g V, off again %.3g A; %lld topologies, %lld events\n", off, on,
                vce, off_again, static_cast<long long>(e->stats().topologies),
                static_cast<long long>(e->stats().events));
    CHECK(std::fabs(off) < 1e-6);
    CHECK(on > 5e-3 && on < 10e-3);
    CHECK(vce > 0.0 && vce < 0.2);
    CHECK(std::fabs(off_again) < 1e-6);
}

TEST_CASE("analog: a CMOS inverter of an NMOS and a PMOS switches")
{
    auto e = std::make_unique<EventEngine>(Circuit::compile(transistor_deck({
        "VIN in 0 DC 0 external",
        "V1 vdd 0 DC 5",
        "MP out in vdd vdd pm",
        "MN out in 0 0 nm",
        "RL out 0 100k",
        ".model nm NMOS(LEVEL=1 VTO=2.1 KP=0.1 LAMBDA=0.02 CGSO=20n CGDO=5n)",
        ".model pm PMOS(LEVEL=1 VTO=-2.0 KP=0.05 LAMBDA=0.02 CGSO=20n CGDO=5n)",
    })));
    for (const auto& u : e->circuit().unsupported) {
        std::printf("  unsupported %s: %s\n", u.element.c_str(), u.reason.c_str());
    }
    REQUIRE(e->ok());
    const int out = e->circuit().find_unknown("out");
    const int in = e->circuit().find_input("vin");
    REQUIRE(e->start());
    double t = 0.0;
    std::vector<std::pair<double, double>> curve;
    for (double v = 0.0; v <= 5.0 + 1e-9; v += 0.25) {
        REQUIRE(e->set_input(in, v));
        t += 1e-4;
        REQUIRE(e->advance(t).kind == EventEngine::Stop::Kind::reached);
        curve.emplace_back(v, e->value(out));
    }
    std::printf("  out at in 0, 2.5, 5 V: %.4g, %.4g, %.4g V\n", curve.front().second, curve[10].second,
                curve.back().second);
    CHECK(curve.front().second > 4.99);
    CHECK(curve.back().second < 0.01);
    for (std::size_t k = 1; k < curve.size(); ++k) {
        CHECK(curve[k].second <= curve[k - 1].second + 1e-9); // monotonic
    }
}

TEST_CASE("analog: a supply step on a cut-off transistor runs without chattering")
{
    // The step reaches the base through the junction capacitances and drives
    // the transistor far past its table for a moment (an ideal source on the
    // collector): the engine must cross the mesh, not chatter at an edge.
    for (const bool npn : {true, false}) {
        const std::string model = npn ? ".model QM NPN(IS=14f BF=200 VAF=74 IKF=0.28 BR=6 RB=10 RC=1 CJE=22p CJC=7p)"
                                      : ".model QM PNP(IS=1.4f BF=200 VAF=20 IKF=80m BR=4 RB=10 RC=2.5 CJE=4.5p CJC=4.5p)";
        auto d = transistor_deck({"VB bb 0 DC 0 external", "RBB bb b 10k", "Q1 c b 0 QM", "VCE cc 0 DC 0 external",
                                  "VM cc c DC 0", model});
        EventEngine e(Circuit::compile(d));
        REQUIRE(e.ok());
        REQUIRE(e.start());
        const int vce = e.circuit().find_input("VCE");
        const int im = e.circuit().find_unknown("vm#branch");
        double t = 0.0;
        for (const double v : {1.0, 5.0, 10.0, 1.0}) {
            REQUIRE(e.set_inputs({{vce, npn ? v : -v}}));
            t += 1e-3;
            const auto stop = e.advance(t);
            if (stop.kind != EventEngine::Stop::Kind::reached) {
                std::printf("  %s\n", e.error().c_str());
            }
            REQUIRE(stop.kind == EventEngine::Stop::Kind::reached);
            CHECK(std::fabs(e.value(im)) < 1e-9);
        }
        std::printf("  %s: %lld events, %lld topologies\n", npn ? "NPN" : "PNP", e.stats().events,
                    e.stats().topologies);
    }
}
