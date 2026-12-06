// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Functions of one unknown as linear segments on the event engine
// (experiment E-14, SN-326, DE14 (C1); docs/experiments/E-14-results.md):
// tanh within a stated error, pwl exactly, a part of an expression that
// reads one unknown as a table, every obstacle named in a refusal, and a
// part's settled internal state (a latch) solved from the inputs with its
// hysteresis. The examples (22, 36, 43, 63) are compared with ngspice by
// tools/compare_engines.py (gate G14c.1) and timed by
// tests/experiments/analog-engine/baseline.py --script (G14c.2).
#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"
#include "analog/expression.hpp"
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

double at(const Lin& l, const std::vector<double>& x)
{
    double v = l.c;
    for (const auto& [i, a] : l.terms) {
        v += a * x[static_cast<std::size_t>(i)];
    }
    return v;
}

// The expression as the engine models it at x: the slot states that the
// guards accept, found from the start as the engine's settling finds them.
bool modeled(const Expression& e, const std::vector<double>& params, const std::vector<double>& x, double& value)
{
    std::vector<int> modes = e.slot_start;
    for (int iteration = 0; iteration < 500; ++iteration) {
        Lin out;
        std::vector<SlotGuard> guards;
        std::string why;
        if (!linearize(e, params, modes.empty() ? nullptr : modes.data(), out, &guards, &why)) {
            return false;
        }
        bool moved = false;
        std::vector<int> next = modes;
        for (const auto& g : guards) {
            if (at(g.g, x) < -1e-12) {
                next[static_cast<std::size_t>(g.slot)] = g.next;
                moved = true;
            }
        }
        if (!moved) {
            value = at(out, x);
            return true;
        }
        modes = next;
    }
    return false;
}

bool has(const std::vector<std::string>& list, const std::string& text)
{
    return std::any_of(list.begin(), list.end(), [&](const std::string& s) { return s.find(text) != std::string::npos; });
}

} // namespace

TEST_CASE("analog: tanh as segments stays within its stated error (E-14 SN-326)")
{
    for (const double error : {1e-2, 1e-3, 2e-4}) {
        const auto g = tanh_segments(error);
        REQUIRE(g.x.size() >= 3);
        // Odd, increasing, exact at the knots but the ends, which saturate.
        CHECK(g.y.front() == -1.0);
        CHECK(g.y.back() == 1.0);
        CHECK(g.value(100.0) == 1.0);
        for (std::size_t k = 0; k < g.x.size(); ++k) {
            CHECK(g.x[k] == -g.x[g.x.size() - 1 - k]);
            CHECK((k == 0 || k + 1 == g.x.size() || g.y[k] == std::tanh(g.x[k])));
            if (k > 0) {
                CHECK(g.x[k] > g.x[k - 1]);
            }
        }
        double worst = 0.0;
        for (int k = -200000; k <= 200000; ++k) {
            const double u = k * 5e-5;
            worst = std::max(worst, std::fabs(g.value(u) - std::tanh(u)));
        }
        std::printf("  tanh within %g: %d linear pieces, flat beyond %.4f, worst error %.4g\n", error, g.states(),
                    g.x.back(), worst);
        CHECK(worst <= error * (1.0 + 1e-9));
        CHECK(worst >= 0.5 * error); // not more segments than the error needs
    }
    // 0.1 %, the engine's default: 40 pieces (38 segments and the flat ends).
    CHECK(tanh_segments(1e-3).states() == 40);
}

TEST_CASE("analog: tanh and pwl of an unknown are slots with a state per segment (E-14 SN-326)")
{
    // A cell's open-circuit voltage against its charge (the battery's model).
    auto e = bound("pwl(V(a),0,3.0,0.05,3.45,0.1,3.55,0.5,3.78,1.0,4.2)+5*max(V(a)-1,0)-5*max(-V(a),0)");
    classify(e, {});
    REQUIRE(e.kind[static_cast<std::size_t>(e.root)] == Expression::Kind::affine);
    CHECK(e.problems.empty());
    REQUIRE(e.slots == 3);
    CHECK(e.slot_states[0] == 6); // five points: four segments and the flat ends
    CHECK(e.slot_start[0] == 0);  // 0 is the first point: the flat start holds it
    CHECK(e.notes.empty());       // pwl's segments are its own: exact
    const std::vector<double> none;
    double worst = 0.0;
    for (int k = -300; k <= 1500; ++k) {
        const std::vector<double> x = {k * 1e-3, 0.0};
        double v = 0.0;
        REQUIRE(modeled(e, none, x, v));
        worst = std::max(worst, std::fabs(v - evaluate(e, none, x, ClassifyOptions{})));
    }
    CHECK(worst < 1e-12);

    // tanh of an affine argument with a parameter: within the error.
    auto t = bound("V(p)*tanh(4*(V(a)-V(p)/2))");
    classify(t, {});
    REQUIRE(t.kind[static_cast<std::size_t>(t.root)] == Expression::Kind::affine);
    REQUIRE(t.slots == 1);
    CHECK(t.slot_states[0] == 40);
    CHECK(has(t.notes, "tanh of an unknown as 40 linear pieces (within 0.1 %)"));
    const std::vector<double> params = {5.0};
    worst = 0.0;
    for (int k = 0; k <= 500; ++k) {
        const std::vector<double> x = {k * 1e-2, 0.0};
        double v = 0.0;
        REQUIRE(modeled(t, params, x, v));
        worst = std::max(worst, std::fabs(v - evaluate(t, params, x, ClassifyOptions{})));
    }
    CHECK(worst <= 5.0 * 1e-3 * (1.0 + 1e-9));
    // Off: refused, as before SN-326.
    ClassifyOptions off;
    off.tanh_error = 0.0;
    off.table_error = 0.0;
    classify(t, off);
    CHECK(t.kind[static_cast<std::size_t>(t.root)] == Expression::Kind::unsupported);
    CHECK(has(t.problems, "tanh of an unknown"));
}

TEST_CASE("analog: a part that reads one unknown and no parameter becomes a table (E-14 SN-326)")
{
    // The TL431's error amplifier with REF and K tied: a product of two
    // functions of the same voltage.
    auto e = bound("1m*(max(10*(V(a)-2.495),0)*tanh(max(V(a),0)/0.5)-V(b))");
    classify(e, {});
    REQUIRE(e.kind[static_cast<std::size_t>(e.root)] == Expression::Kind::affine);
    CHECK(e.problems.empty());
    REQUIRE(e.notes.size() == 1);
    CHECK(e.notes[0].find("a product of V(a) as ") != std::string::npos);
    REQUIRE(e.slots == 1);
    std::printf("  TL431 product: %s\n", e.notes[0].c_str());
    const std::vector<double> none;
    for (int k = -2000; k <= 5000; ++k) {
        const double u = k * 1e-2;
        const std::vector<double> x = {u, 0.3};
        double v = 0.0;
        REQUIRE(modeled(e, none, x, v));
        const double exact = evaluate(e, none, x, ClassifyOptions{});
        const double product = exact + 1e-3 * 0.3; // the table's part
        CHECK(std::fabs(v - exact) <= 1e-3 * std::fabs(product) + 1e-12);
    }
    // Beyond the table's range (1000 V), its end line.
    const std::vector<double> far = {3000.0, 0.0};
    double v = 0.0;
    REQUIRE(modeled(e, none, far, v));
    CHECK(std::fabs(v - evaluate(e, none, far, ClassifyOptions{})) <= 1e-3 * std::fabs(v));

    // With a parameter, two unknowns, or not finite: no table.
    auto p = bound("V(p)*V(a)*V(a)");
    classify(p, {});
    CHECK(p.kind[static_cast<std::size_t>(p.root)] == Expression::Kind::unsupported);
    CHECK(has(p.problems, "product of two unknowns"));
    auto two = bound("V(a)*V(b)");
    classify(two, {});
    CHECK(two.kind[static_cast<std::size_t>(two.root)] == Expression::Kind::unsupported);
    auto growing = bound("exp(V(a))");
    classify(growing, {});
    CHECK(growing.kind[static_cast<std::size_t>(growing.root)] == Expression::Kind::unsupported);
    CHECK(has(growing.problems, "not finite"));
}

TEST_CASE("analog: a refusal names every obstacle (E-14 SN-326)")
{
    // The obstacles of a parent are named even when a kid is refused.
    auto e = bound("ddt(V(a))*V(b) + V(a)/V(b) + V(p)*exp(V(a)+V(b))");
    classify(e, {});
    CHECK(e.kind[static_cast<std::size_t>(e.root)] == Expression::Kind::unsupported);
    CHECK(has(e.problems, "time derivative (ddt)"));
    CHECK(has(e.problems, "product of two unknowns"));
    CHECK(has(e.problems, "division by an unknown"));
    CHECK(has(e.problems, "nonlinear function of an unknown: exp"));
    CHECK(e.notes.empty());
}

TEST_CASE("analog: a capacitor discharged by tanh of its voltage follows the exact solution (E-14 SN-326)")
{
    // sinh(V) = sinh(V0) e^(-t/1 ms), with tanh as segments within 0.1 %.
    auto e = make_engine({"C1 c 0 1u IC=1", "B1 c 0 I=1m*tanh(V(c))"});
    REQUIRE(e->ok());
    CHECK(has(e->circuit().approximations, "B1: tanh of an unknown as 40 linear pieces (within 0.1 %)"));
    REQUIRE(e->start());
    const int c = e->circuit().find_unknown("c");
    double worst = 0.0;
    for (int k = 1; k <= 60; ++k) {
        const double t = k * 50e-6;
        REQUIRE(e->advance(t).kind == EventEngine::Stop::Kind::reached);
        const double exact = std::asinh(std::sinh(1.0) * std::exp(-1000.0 * t));
        worst = std::max(worst, std::fabs(e->value(c) - exact));
    }
    std::printf("  tanh discharge as segments: worst error %.3g V over 3 ms, %llu events\n", worst,
                static_cast<unsigned long long>(e->stats().events));
    CHECK(worst < 2e-3);
}

TEST_CASE("analog: a settled latch keeps its hysteresis and is solved from the inputs (E-14 SN-326)")
{
    // The A3144's model: its state st switches on above Bop = 20 mT and off
    // below Brp = 15 mT (the field as an input), behind 1 nF; the output
    // sinks current while it is on.
    const std::vector<std::string> lines = {
        "Vq q 0 DC 0 external",
        "B_st 0 st I=1m*(0.5*(1+tanh(4*(V(q)-15-(20-15)*(1-V(st)))))-V(st))",
        "C_st st 0 1n",
        "R_st st 0 1G",
        "* settled st",
        "Vcc vcc 0 DC 5",
        "R_pull vcc out 10k",
        "B_out out 0 I=V(st)*0.025*tanh(max(V(out),0)/0.2)",
    };
    auto e = make_engine(lines);
    REQUIRE(e->ok());
    const auto& c = e->circuit();
    CHECK(has(c.approximations, "st: a part's fast internal state"));
    CHECK(c.history_parameters().size() == 1);
    REQUIRE(e->start());
    const int st = c.find_unknown("st");
    const int out = c.find_unknown("out");
    const int q = c.find_input("vq");
    // The state's roots: the current into st at v for the field b.
    auto f = [](double b, double v) {
        return 1e-3 * (0.5 * (1.0 + std::tanh(4.0 * (b - 15.0 - 5.0 * (1.0 - v)))) - v) - v / 1e9;
    };
    auto root = [&](double b, double lo, double hi) {
        for (int k = 0; k < 200; ++k) {
            const double mid = 0.5 * (lo + hi);
            ((f(b, mid) > 0.0) == (f(b, lo) > 0.0) ? lo : hi) = mid;
        }
        return 0.5 * (lo + hi);
    };
    double t = 0.0;
    auto field = [&](double b) {
        t += 1e-3;
        REQUIRE(e->set_input(q, b));
        REQUIRE(e->advance(t).kind == EventEngine::Stop::Kind::reached);
    };
    auto low = [&](double b) { return root(b, -0.5, 0.5); };
    auto high = [&](double b) { return root(b, 0.5, 1.5); };
    field(0.0);
    CHECK(std::fabs(e->value(st) - low(0.0)) < 1e-12);
    CHECK(e->value(out) > 4.99);
    field(18.0); // between the points: stays off
    CHECK(std::fabs(e->value(st) - low(18.0)) < 1e-12);
    CHECK(e->value(out) > 4.9);
    field(25.0); // on
    CHECK(std::fabs(e->value(st) - high(25.0)) < 1e-12);
    CHECK(e->value(out) < 0.01);
    const double on = e->value(out);
    field(18.0); // the same field as before, now on
    CHECK(std::fabs(e->value(st) - high(18.0)) < 1e-12);
    CHECK(e->value(out) < 0.01);
    field(10.0); // off
    CHECK(std::fabs(e->value(st) - low(10.0)) < 1e-12);
    CHECK(e->value(out) > 4.99);
    field(18.0);
    CHECK(std::fabs(e->value(st) - low(18.0)) < 1e-12);
    std::printf("  latch at 18 mT: state off %.6g, on %.6g; output off %.4g V, on %.4g V\n", low(18.0), high(18.0),
                e->value(out), on);

    // Without the settled line the state is a node with a capacitor, and
    // the output's product of two unknowns is refused.
    auto dynamic = lines;
    dynamic.erase(dynamic.begin() + 4);
    const auto refused = Circuit::compile(deck_of(dynamic));
    CHECK(!refused.supported());
    // A settled name that is not a node is an error.
    auto wrong = lines;
    wrong[4] = "* settled nosuch";
    CHECK(!Circuit::compile(deck_of(wrong)).errors.empty());
}

TEST_CASE("analog: the deck names its settled nodes in a comment line (E-14 SN-326)")
{
    const auto d = deck_of({"* settled st_U2 St_U3", "R1 a 0 1k", "* sampled B2"});
    CHECK((d.settled == std::vector<std::string>{"st_u2", "st_u3"}));
    CHECK((d.sampled == std::vector<std::string>{"b2"}));
    CHECK(d.elements.size() == 1);
}
