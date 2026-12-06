// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Products and smooth functions of unknowns on the event engine (experiment
// E-14 phase 3, SN-323; docs/experiments/E-14-plan.md): compiled
// expressions with their exact derivatives, nodes only the parameters decide
// (solved), sampled sources held as straight lines between their instants,
// the topology computed only for the columns of b that can be nonzero, and
// the sample where a step through a fast mode has settled (so that the
// history shows a step, not a ramp to its next point).
// The examples (41, 64, 65) are compared with ngspice by
// tools/compare_engines.py (gate G14c.1) and timed by
// tests/experiments/analog-engine/baseline.py --script (G14c.2).
#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"
#include "analog/expression.hpp"
#include "analog/topology.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace simnodus::analog;

namespace {

Deck deck_of(std::vector<std::string> lines)
{
    lines.insert(lines.begin(), "test deck");
    return read_deck(lines);
}

std::unique_ptr<EventEngine> make_engine(const std::vector<std::string>& lines, const EngineOptions& options = {})
{
    return std::make_unique<EventEngine>(Circuit::compile(deck_of(lines), options.circuit), options);
}

bool near(double a, double b, double tolerance)
{
    return std::fabs(a - b) <= tolerance;
}

// V(a) and V(b) as unknowns 0 and 1, V(p) as parameter 0.
Expression bound(const std::string& text)
{
    auto e = parse_expression(text);
    e.ref_a.assign(e.nodes.size(), Ref{});
    e.ref_b.assign(e.nodes.size(), Ref{});
    auto ref = [](const std::string& name) {
        if (name == "a") {
            return Ref{Ref::Kind::unknown, 0};
        }
        if (name == "b") {
            return Ref{Ref::Kind::unknown, 1};
        }
        if (name == "p") {
            return Ref{Ref::Kind::parameter, 0};
        }
        return Ref{};
    };
    for (std::size_t k = 0; k < e.nodes.size(); ++k) {
        if (e.nodes[k].op == ExprNode::Op::voltage) {
            e.ref_a[k] = ref(e.nodes[k].node_a);
            e.ref_b[k] = ref(e.nodes[k].node_b);
        }
    }
    return e;
}

} // namespace

TEST_CASE("analog: a compiled expression gives the exact value and its derivative (E-14 phase 3)")
{
    const char* texts[] = {
        "V(a)*V(b) + tanh(V(a))/(1 + V(b)^2) - sin(V(a,b))*exp(-V(b))",
        "V(p)*sqrt(abs(V(a))+1) + max(V(a), V(b)) - min(V(a), 0.2) + cos(V(b))*atan(V(a))",
        "V(a) > V(b) ? pow(V(a), 3) : log(1 + V(b)^2)",
        "asin(sin(2*V(a)-2.0943951))/0.52359878 + V(p)*floor(4*V(b))/4",
        "V(a)/V(p) - (V(b) - 1)^2 + sinh(V(a))*cosh(V(b))",
    };
    const std::vector<double> params = {2.0};
    const double points[][2] = {{0.3, -0.7}, {1.2, 0.4}, {-0.5, 0.26}};
    const double dx[] = {1.0, -0.5};
    for (const char* text : texts) {
        const auto e = bound(text);
        REQUIRE(e.error.empty());
        const auto program = compile_program(e);
        CHECK(program.ok);
        for (const auto& point : points) {
            double d = 0.0;
            const double v = run_program(program, params, point, dx, &d);
            const double exact = evaluate(e, params, point, ClassifyOptions{});
            CHECK(near(v, exact, 1e-14 * (1.0 + std::fabs(exact))));
            CHECK(run_program(program, params, point, nullptr, nullptr) == v);
            // Central difference along dx.
            const double h = 1e-6;
            const double up[] = {point[0] + h * dx[0], point[1] + h * dx[1]};
            const double down[] = {point[0] - h * dx[0], point[1] - h * dx[1]};
            const double fd = (evaluate(e, params, up, ClassifyOptions{}) - evaluate(e, params, down, ClassifyOptions{}))
                / (2.0 * h);
            if (!near(d, fd, 1e-7 * (1.0 + std::fabs(fd)))) {
                std::printf("  %s at (%g, %g): derivative %.12g, difference %.12g\n", text, point[0], point[1], d, fd);
            }
            CHECK(near(d, fd, 1e-7 * (1.0 + std::fabs(fd))));
        }
    }
    // Comparisons, floor and the like are flat; an unknown function is refused.
    const auto step = bound("floor(4*V(a)) + (V(b) > 0)");
    double d = 1.0;
    const double x[] = {0.3, 0.2};
    CHECK(run_program(compile_program(step), params, x, dx, &d) == 2.0);
    CHECK(d == 0.0);
    CHECK(!compile_program(bound("nosuch(V(a))")).ok);
}

TEST_CASE("analog: a node only the parameters decide is solved exactly (E-14 phase 3)")
{
    // A pin driver (3.3 V behind 100 ohm, as a board drives it) into a
    // nonlinear load: the pin's voltage is the root of its current balance,
    // whatever function of it the load is.
    const std::vector<std::string> lines = {
        "Vg ext_g 0 DC 0.01 external",
        "Vi ext_i 0 DC 0.033 external",
        "B1 0 p I=V(ext_i)-V(ext_g)*V(p)",
        "B2 p 0 I=1m*tanh(V(p)/0.5)",
        "R1 p 0 1k",
    };
    auto root = [](double g, double i) {
        double lo = -10.0;
        double hi = 10.0;
        for (int k = 0; k < 200; ++k) {
            const double mid = 0.5 * (lo + hi);
            const double f = i - g * mid - 1e-3 * std::tanh(mid / 0.5) - mid / 1e3;
            (f > 0.0 ? lo : hi) = mid;
        }
        return 0.5 * (lo + hi);
    };
    auto e = make_engine(lines);
    REQUIRE(e->ok());
    REQUIRE(e->start());
    const int p = e->circuit().find_unknown("p");
    REQUIRE(p >= 0);
    CHECK(near(e->value(p), root(0.01, 0.033), 1e-12));
    // Driven low through 50 ohm, then high again: a root for each.
    REQUIRE(e->set_input(e->circuit().find_input("vg"), 0.02));
    REQUIRE(e->set_input(e->circuit().find_input("vi"), 0.0));
    CHECK(near(e->value(p), 0.0, 1e-12));
    REQUIRE(e->set_input(e->circuit().find_input("vi"), 0.066));
    CHECK(near(e->value(p), root(0.02, 0.066), 1e-12));
    // With a capacitor the node is a state, not a parameter: tanh of it
    // becomes linear segments (SN-326).
    auto with_c = lines;
    with_c.push_back("C1 p 0 1n");
    const auto state = Circuit::compile(deck_of(with_c));
    CHECK(state.supported());
    CHECK(state.parameter_count() == 2);
    CHECK(std::any_of(state.approximations.begin(), state.approximations.end(),
                      [](const std::string& a) { return a.find("B2: tanh of an unknown as") != std::string::npos; }));
}

TEST_CASE("analog: the deck names its sampled sources in a comment line (E-14 phase 3)")
{
    const auto d = deck_of({"* sampled B_M1_eu b_m1_T", "R1 a 0 1k", "*sampled B2", "* not sampled B3"});
    CHECK((d.sampled == std::vector<std::string>{"b_m1_eu", "b_m1_t", "b2"}));
    CHECK(d.errors.empty());
    CHECK(d.elements.size() == 1);
}

TEST_CASE("analog: a sampled source is exact to second order in its hold step (E-14 phase 3)")
{
    // A capacitor discharged by a tanh current: sinh(V) = sinh(V0) e^(-t/1 ms).
    auto run = [](double hold) {
        EngineOptions o;
        o.circuit.hold_step = hold;
        auto e = make_engine({"C1 c 0 1u IC=1", "B1 c 0 I=1m*tanh(V(c))", "* sampled B1"}, o);
        REQUIRE(e->ok());
        REQUIRE(e->circuit().held.size() == 1);
        REQUIRE(e->start());
        const int c = e->circuit().find_unknown("c");
        double worst = 0.0;
        for (int k = 1; k <= 40; ++k) {
            const double t = k * 50e-6;
            REQUIRE(e->advance(t).kind == EventEngine::Stop::Kind::reached);
            const double exact = std::asinh(std::sinh(1.0) * std::exp(-1000.0 * t));
            worst = std::max(worst, std::fabs(e->value(c) - exact));
        }
        return worst;
    };
    const double coarse = run(20e-6);
    const double fine = run(5e-6);
    std::printf("  sampled tanh discharge: worst error %.3g V at 20 us, %.3g V at 5 us\n", coarse, fine);
    CHECK(coarse < 1e-3);
    CHECK(fine < coarse / 8.0); // 16 times smaller for a 4 times shorter step

    // The approximation is named, with its step.
    const auto c = Circuit::compile(deck_of({"C1 c 0 1u IC=1", "B1 c 0 I=1m*tanh(V(c))", "* sampled B1"}));
    REQUIRE(c.approximations.size() == 1);
    CHECK(c.approximations[0].find("B1") != std::string::npos);
    CHECK(c.approximations[0].find("20 \xC2\xB5s") != std::string::npos);
}

TEST_CASE("analog: sampled voltage sources come before the sources that read their nodes (E-14 phase 3)")
{
    // B2 reads B1's node: B1 is evaluated first, whatever the deck's order.
    const auto c = Circuit::compile(deck_of({
        "B2 w 0 I=1m*V(f)*V(c)",
        "B1 f 0 V=sin(V(c))",
        "C1 c 0 1u IC=0.5",
        "C2 w 0 1u",
        "R1 w 0 1k",
        "* sampled B2 B1",
    }));
    REQUIRE(c.held.size() == 2);
    CHECK(c.deck().elements[static_cast<std::size_t>(c.held[0].element)].name == "B1");
    CHECK(c.held[0].voltage);
    CHECK(!c.held[1].voltage);
    // B2 reads c, and f through B1's exact value and slope.
    const int f = c.find_unknown("f");
    CHECK(std::find(c.held[1].unknowns.begin(), c.held[1].unknowns.end(), f) != c.held[1].unknowns.end());
    std::vector<double> params;
    c.evaluate_parameters({}, params);
    Eigen::VectorXd x = Eigen::VectorXd::Zero(c.size());
    Eigen::VectorXd dx = Eigen::VectorXd::Zero(c.size());
    const int cn = c.find_unknown("c");
    x(cn) = 0.5;
    dx(cn) = 2.0;
    double slope0 = 0.0;
    double slope1 = 0.0;
    const double v0 = c.held_value(0, params, x, dx, slope0);
    const double v1 = c.held_value(1, params, x, dx, slope1);
    CHECK(near(v0, std::sin(0.5), 1e-15));
    CHECK(near(slope0, std::cos(0.5) * 2.0, 1e-15));
    CHECK(near(x(f), std::sin(0.5), 1e-15)); // its node set for the next one
    CHECK(near(v1, 1e-3 * std::sin(0.5) * 0.5, 1e-18));
    CHECK(near(slope1, 1e-3 * (std::cos(0.5) * 2.0 * 0.5 + std::sin(0.5) * 2.0), 1e-17));
}

TEST_CASE("analog: a sampled source that steps changes where its straight lines predict (E-14 phase 3)")
{
    // c rises at 1000 V/s: floor(4 V(c))/4 steps by 0.25 V every 250 us, each
    // step between two samples 20 us apart. The source is sampled again where
    // the straight line of V(c) crosses the step, within 1e-6 of the hold step.
    auto e = make_engine({"I1 0 c DC 1m", "C1 c 0 1u IC=0", "B1 q 0 V=floor(4*V(c))/4", "R1 q 0 1k", "* sampled B1"});
    REQUIRE(e->ok());
    REQUIRE(e->circuit().held.size() == 1);
    CHECK(e->circuit().held[0].steps);
    REQUIRE(e->start());
    const int q = e->circuit().find_unknown("q");
    for (int k = 1; k <= 4; ++k) {
        const double at = k * 250e-6;
        REQUIRE(e->advance(at - 1e-9).kind == EventEngine::Stop::Kind::reached);
        CHECK(near(e->value(q), 0.25 * (k - 1), 1e-12));
        REQUIRE(e->advance(at + 1e-9).kind == EventEngine::Stop::Kind::reached);
        CHECK(near(e->value(q), 0.25 * k, 1e-12));
    }
}

TEST_CASE("analog: a topology for b's support equals the full one in those columns")
{
    // A buck converter with a diode: its static b, its switch inputs and the
    // diode's offsets are all the columns of b that can be nonzero.
    const auto c = Circuit::compile(deck_of({
        "Vin vin 0 DC 12",
        "Vc1 c1 0 DC 1 external",
        "S1 vin sw c1 0 swm",
        "L1 sw out 100u",
        "C1 out 0 100u",
        "RL out 0 5",
        "D1 0 sw dmod",
        ".model swm SW(VT=0.5 VH=0 RON=0.05 ROFF=1e6)",
        ".model dmod D(IS=1e-14 N=1)",
    }));
    REQUIRE(c.supported());
    const auto support = c.b_support();
    CHECK(!support.empty());
    CHECK(static_cast<int>(support.size()) < c.size());
    std::vector<double> inputs;
    for (const auto& in : c.inputs) {
        inputs.push_back(in.initial);
    }
    std::vector<double> params;
    c.evaluate_parameters(inputs, params);
    std::vector<int> inductors;
    for (const auto& it : c.items()) {
        if (it.type == 'L' && it.value > 0.0) {
            inductors.push_back(it.branch);
        }
    }
    auto st = make_structure(c.E(), c.node_count, c.capacitor_edges(), inductors);
    REQUIRE(st.error.empty());
    // Each state of each mode slot (the diode's segments, the switch).
    REQUIRE(!c.slots.empty());
    int compared = 0;
    std::vector<std::vector<int>> all;
    for (std::size_t slot = 0; slot < c.slots.size(); ++slot) {
        for (int state = 0; state < c.slots[slot].states; ++state) {
            all.push_back(c.initial_modes());
            all.back()[slot] = state;
        }
    }
    for (const auto& modes : all) {
        Circuit::Linear lin;
        if (!c.linearize(modes, params, lin)) {
            continue;
        }
        const auto A = c.matrix(modes, lin);
        st.b_columns.clear();
        const auto full = build_topology(st, A, {});
        st.b_columns = support;
        const auto part = build_topology(st, A, {});
        REQUIRE(full.ok == part.ok);
        if (!full.ok) {
            continue;
        }
        CHECK((full.F - part.F).norm() == 0.0);
        CHECK((full.Px - part.Px).norm() == 0.0);
        for (const int j : support) {
            CHECK((full.Pb.col(j) - part.Pb.col(j)).norm() <= 1e-12 * (1.0 + full.Pb.col(j).norm()));
            CHECK((full.Gb.col(j) - part.Gb.col(j)).norm() <= 1e-12 * (1.0 + full.Gb.col(j).norm()));
        }
        // The static b never leaves the support.
        Eigen::VectorXd b;
        c.rhs_static(modes, lin, inputs, b);
        for (Eigen::Index i = 0; i < b.size(); ++i) {
            if (b(i) != 0.0) {
                CHECK(std::binary_search(support.begin(), support.end(), static_cast<int>(i)));
            }
        }
        ++compared;
    }
    CHECK(compared >= 2);
}

TEST_CASE("analog: a step through a fast mode gets a sample where it has settled")
{
    // A coil with 10 Mohm (a bridge output that floats, as in example 64):
    // tau = L/R = 50 ps, far below the output's spacing, yet slower than the
    // modes the engine takes as algebraic (1e12/s).
    const std::vector<std::string> lines = {"Vin in 0 DC 3 external", "L1 in b 0.5m", "R1 b 0 10Meg"};
    for (const bool settle : {true, false}) {
        EngineOptions o;
        o.settle_samples = settle;
        auto e = make_engine(lines, o);
        REQUIRE(e->ok());
        const int b = e->circuit().find_unknown("b");
        REQUIRE(b >= 0);
        std::vector<std::pair<double, double>> samples;
        e->set_sink([&](double t, const Eigen::VectorXd& x, bool) { samples.emplace_back(t, x(b)); }, {b});
        REQUIRE(e->start());
        REQUIRE(e->advance(1e-6).kind == EventEngine::Stop::Kind::reached);
        CHECK(near(e->value(b), 3.0, 1e-9));
        samples.clear();
        REQUIRE(e->set_input(e->circuit().find_input("vin"), -3.0));
        CHECK(near(e->value(b), 3.0, 1e-6)); // the coil's current holds it at first
        REQUIRE(e->advance(2e-6).kind == EventEngine::Stop::Kind::reached);
        if (!settle) {
            CHECK(samples.empty());
            continue;
        }
        // Ten time constants later: -3 + 6 e^-10.
        REQUIRE(samples.size() == 1);
        CHECK(near(samples[0].first, 1e-6 + 10.0 * 5e-11, 1e-18));
        CHECK(near(samples[0].second, -3.0 + 6.0 * std::exp(-10.0), 1e-9));
    }
}

TEST_CASE("analog: no settle sample when a switch turns within the fast step")
{
    // The same output with its low diode: the step crosses -0.6 V some 46 ps
    // after the edge, the diode conducts and the output stays near -0.6 V;
    // the settle sample of the diode-off flow (-3 V) must not be drawn.
    const std::vector<std::string> lines = {"Vin in 0 DC 3 external", "L1 in b 0.5m", "R1 b 0 10Meg",
                                            "B1 0 b I=10*max(V(0,b)-0.6,0)"};
    EngineOptions o;
    o.settle_samples = true;
    auto e = make_engine(lines, o);
    REQUIRE(e->ok());
    const int b = e->circuit().find_unknown("b");
    REQUIRE(b >= 0);
    std::vector<std::pair<double, double>> samples;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool) { samples.emplace_back(t, x(b)); }, {b});
    REQUIRE(e->start());
    REQUIRE(e->advance(1e-6).kind == EventEngine::Stop::Kind::reached);
    samples.clear();
    REQUIRE(e->set_input(e->circuit().find_input("vin"), -3.0));
    REQUIRE(e->advance(2e-6).kind == EventEngine::Stop::Kind::reached);
    REQUIRE(samples.size() >= 2); // both sides of the diode's event
    const double turn = 1e-6 + 5e-11 * std::log(6.0 / 2.4);
    CHECK(near(samples[0].first, turn, 1e-15));
    for (const auto& [t, v] : samples) {
        CHECK(v >= -0.61);
    }
    CHECK(near(e->value(b), -0.6, 0.01));
}
