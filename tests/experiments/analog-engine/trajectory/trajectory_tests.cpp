// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314), gate G13c.1 and G13c.2: the trajectory Newton
// reproduces the prototype's iteration counts within +-10 % and the
// step-by-step solution of the same discretization; mixed precision reaches
// the FP64 solution. Run: analog-trajectory-tests "trajectory"
#include "circuits.hpp"
#include "gpu.hpp"
#include "test_support.hpp"
#include "trajectory.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace simnodus::trajectory;

namespace {

struct Case {
    std::string name;
    Netlist netlist;
    Grid grid;
    std::vector<double> x0;
    Tol tol;
    bool homotopy = false;
};

Case rectifier_case()
{
    return {"rectifier N=20000", rectifier(), make_grid(uniform_times(0.1, 5e-6), Method::trapezoidal), {}, tight};
}

Case buck_case(bool sync, double t_end, bool bdf2)
{
    BuckParameters p;
    p.sync = sync;
    Wave ctrl;
    Netlist net = buck(p, &ctrl);
    const auto t = uniform_times(t_end, 20e-9);
    const auto edges = edge_steps(ctrl, t);
    Grid g = bdf2 ? make_grid_bdf2(t, edges) : make_grid(t, Method::trapezoidal, edges);
    const std::string name = std::string(sync ? "synchronous buck" : "buck with diode") + (bdf2 ? " BDF2" : "")
        + " N=" + std::to_string(g.steps());
    return {name, net, g, {}, bdf2 ? spice : tight, bdf2};
}

Case ring_case(double t_end, Tol tol)
{
    Netlist net = ring_oscillator();
    const Compiled c(net);
    Grid g = make_grid(uniform_times(t_end, 2e-12), Method::trapezoidal);
    return {"ring N=" + std::to_string(g.steps()), net, g, ring_start(c), tol};
}

Instances start(const Compiled& c, const Case& k)
{
    return single(c, k.x0.empty() ? std::vector<double>(static_cast<std::size_t>(c.n), 0.0) : k.x0);
}

Result trajectory(const Compiled& c, const Case& k, Options o)
{
    o.tol = k.tol;
    o.max_it = 400;
    return k.homotopy ? solve_homotopy(c, k.grid, start(c, k), o) : solve_trajectory(c, k.grid, start(c, k), o);
}

// G13c.1: the iteration band and the difference from step by step.
void check_reproduces(const Case& k, int low, int high)
{
    const Compiled c(k.netlist);
    ThreadPool pool;
    Options seq;
    Options par;
    par.scan = Scan::parallel;
    par.pool = &pool;
    const Result a = trajectory(c, k, seq);
    const Result b = trajectory(c, k, par);
    const Result s = solve_stepping(c, k.grid, start(c, k), tight, true);
    const double dv = max_difference(c, a, s);
    const double di = max_difference(c, a, s, true);
    const double within = tolerance_ratio(c, a, s, k.tol);
    std::printf("  %s: %d iterations (band %d-%d), parallel %d", k.name.c_str(), a.iterations, low, high, b.iterations);
    if (!a.per_stage.empty()) {
        std::printf(" [");
        for (std::size_t i = 0; i < a.per_stage.size(); ++i) {
            std::printf("%s%d", i ? "/" : "", a.per_stage[i]);
        }
        std::printf("]");
    }
    std::printf("; against step by step %.2e V, %.2e A, %.3f of the tolerance; sequential vs parallel %.2e V\n", dv, di,
        within, max_difference(c, a, b));
    CHECK(a.converged);
    CHECK(b.converged);
    CHECK(s.converged);
    CHECK(a.iterations >= low && a.iterations <= high);
    CHECK(b.iterations >= low && b.iterations <= high);
    if (k.tol.reltol == tight.reltol) {
        CHECK(dv <= 1e-9);
    }
    CHECK(within <= 1.0);
    CHECK(max_difference(c, a, b) <= 1e-9);
}

// G13c.2: FP32 Jacobian, LU and scan with an FP64 residual.
void check_mixed(const Case& k)
{
    const Compiled c(k.netlist);
    Options o64;
    Options o32;
    o32.mixed = true;
    const Result a = trajectory(c, k, o64);
    const Result b = trajectory(c, k, o32);
    const double dv = max_difference(c, a, b);
    std::printf("  %s: FP64 %d iterations, mixed %d; |mixed - FP64| %.2e V, %.2e A\n", k.name.c_str(), a.iterations,
        b.iterations, dv, max_difference(c, a, b, true));
    CHECK(a.converged);
    CHECK(b.converged);
    CHECK(dv <= 1e-9);
    CHECK(b.iterations <= 3 * a.iterations);
}

} // namespace

TEST_CASE("trajectory: an RC step equals the analytic solution and step by step")
{
    Netlist net = rc_lowpass();
    const Compiled c(net);
    const Grid g = make_grid(uniform_times(5e-3, 1e-6), Method::trapezoidal);
    const Instances in = single(c, {});
    const Result a = solve_trajectory(c, g, in, Options{});
    const Result s = solve_stepping(c, g, in, tight, false);
    const int out = c.index("out");
    double analytic = 0;
    for (std::size_t p = 0; p < a.points; ++p) {
        analytic = std::max(analytic, std::abs(a.x(0, p, out) - (1 - std::exp(-g.t[p] / 1e-3))));
    }
    std::printf("  %d iterations; against step by step %.2e V; against the exponential %.2e V\n", a.iterations,
        max_difference(c, a, s), analytic);
    CHECK(a.converged);
    CHECK(a.iterations <= 3);
    CHECK(max_difference(c, a, s) <= 1e-12);
    CHECK(analytic <= 1e-6); // the trapezoidal rule's own error at h = 1 us
}

TEST_CASE("trajectory: G13c.1 rectifier, 31-32 iterations within 10 %")
{
    check_reproduces(rectifier_case(), 28, 35);
}

TEST_CASE("trajectory: G13c.1 synchronous buck N=1e5, 3 iterations")
{
    check_reproduces(buck_case(true, 2e-3, false), 3, 3);
}

TEST_CASE("trajectory: G13c.1 buck with diode, BDF2 and homotopy N=1e5, 86-88 iterations within 10 %")
{
    check_reproduces(buck_case(false, 2e-3, true), 78, 96);
}

TEST_CASE("trajectory: G13c.1 ring oscillator N=2500, 32 iterations within 10 %")
{
    check_reproduces(ring_case(5e-9, spice), 29, 35);
}

TEST_CASE("trajectory: G13c.2 mixed precision reaches the FP64 solution")
{
    check_mixed(rectifier_case());
    check_mixed(buck_case(true, 2e-3, false));
    check_mixed(buck_case(false, 0.2e-3, false));
    check_mixed(ring_case(2e-9, tight));
    Case h = buck_case(false, 2e-3, true);
    h.tol = tight;
    h.name += " (homotopy, TIGHT)";
    check_mixed(h);
}

TEST_CASE("trajectory: an ensemble equals its instances run alone")
{
    Netlist net = rectifier();
    const Compiled c(net);
    const Grid g = make_grid(uniform_times(0.02, 5e-6), Method::trapezoidal);
    const std::size_t B = 8;
    Instances in;
    in.count = B;
    in.x0.assign(B * static_cast<std::size_t>(c.n), 0.0);
    in.S.resize(B * static_cast<std::size_t>(c.r));
    in.A.resize(B * c.A.size());
    const int cap = c.dyn_index("C:C1");
    const int out = c.index("out");
    for (std::size_t b = 0; b < B; ++b) {
        std::copy(c.S.begin(), c.S.end(), in.S.begin() + static_cast<std::ptrdiff_t>(b * c.S.size()));
        std::copy(c.A.begin(), c.A.end(), in.A.begin() + static_cast<std::ptrdiff_t>(b * c.A.size()));
        const double scale = 0.8 + 0.4 * static_cast<double>(b) / static_cast<double>(B - 1);
        in.S[b * static_cast<std::size_t>(c.r) + static_cast<std::size_t>(cap)] *= scale;
        in.A[b * c.A.size() + static_cast<std::size_t>(out * c.n + out)] += (1.0 / (1e3 * scale) - 1e-3);
    }
    ThreadPool pool;
    Options o;
    o.tol = spice;
    o.scan = Scan::parallel;
    o.pool = &pool;
    const Result all = solve_trajectory(c, g, in, o);
    double worst = 0;
    for (const std::size_t b : {std::size_t{0}, std::size_t{3}, B - 1}) {
        Instances one;
        one.count = 1;
        one.x0.assign(in.x0.begin(), in.x0.begin() + c.n);
        one.S.assign(in.S.begin() + static_cast<std::ptrdiff_t>(b * c.S.size()),
            in.S.begin() + static_cast<std::ptrdiff_t>((b + 1) * c.S.size()));
        one.A.assign(in.A.begin() + static_cast<std::ptrdiff_t>(b * c.A.size()),
            in.A.begin() + static_cast<std::ptrdiff_t>((b + 1) * c.A.size()));
        const Result alone = solve_trajectory(c, g, one, o);
        for (std::size_t p = 0; p < alone.points; ++p) {
            for (int j = 0; j < c.n; ++j) {
                worst = std::max(worst, std::abs(alone.x(0, p, j) - all.x(b, p, j)));
            }
        }
    }
    const Result steps = solve_stepping(c, g, in, tight, true, 100, &pool);
    std::printf("  B=%zu: %d iterations; largest difference from the instances alone %.2e; from step by step %.2e (%.3f of SPICE tol.)\n",
        B, all.iterations, worst, max_difference(c, all, steps), tolerance_ratio(c, all, steps, spice));
    CHECK(all.converged);
    CHECK(worst <= 1e-6);
    CHECK(tolerance_ratio(c, all, steps, spice) <= 1.0);
}

TEST_CASE("trajectory: windows join into the whole-run solution")
{
    BuckParameters p;
    p.sync = true;
    Wave ctrl;
    Netlist net = buck(p, &ctrl);
    const Compiled c(net);
    const auto t = uniform_times(0.4e-3, 20e-9);
    // Each window starts with an Euler step (the history is not carried
    // over), so the reference has Euler steps there too.
    const std::size_t K = 2000;
    auto euler = edge_steps(ctrl, t);
    for (std::size_t k = 0; k < t.size(); k += K) {
        euler.push_back(k);
    }
    const Grid g = make_grid(t, Method::trapezoidal, euler);
    const Instances in = single(c, {});
    Options o;
    const WindowedResult w = solve_windowed(c, g, in, K, o, 500);
    const Result s = solve_stepping(c, g, in, tight, true);
    std::printf("  %zu windows, %d iterations (first %d, last %d), failed %d; against step by step %.2e V\n",
        w.per_window.size(), w.result.iterations, w.per_window.front(), w.per_window.back(), w.failed_windows,
        max_difference(c, w.result, s));
    CHECK(w.failed_windows == 0);
    CHECK(max_difference(c, w.result, s) <= 1e-9);
}

// The OpenCL path (G13c.2 on the device): the same iterations as the CPU's
// mixed precision and the FP64 solution within the convergence tolerance.
// The bench reports the 1e-9 V criterion per device; without an OpenCL GPU
// this only prints why.
TEST_CASE("trajectory: the GPU's mixed precision reaches the FP64 solution")
{
    std::vector<Case> cases = {rectifier_case(), buck_case(true, 2e-3, false), ring_case(2e-9, tight)};
    Case h = buck_case(false, 2e-3, true);
    h.tol = tight;
    h.name += " (homotopy, TIGHT)";
    cases.push_back(h);
    ThreadPool pool;
    for (const Case& k : cases) {
        const Compiled c(k.netlist);
        std::string why;
        auto gpu = GpuSolver::create(c, k.grid.method, why);
        if (!gpu) {
            std::printf("  no OpenCL GPU: %s\n", why.c_str());
            return;
        }
        Options o;
        o.tol = k.tol;
        o.max_it = 400;
        o.pool = &pool;
        const Instances in = start(c, k);
        const Result a = trajectory(c, k, Options{});
        Options m;
        m.mixed = true;
        const Result b = trajectory(c, k, m);
        const Result g = k.homotopy ? gpu->solve_homotopy(k.grid, in, o) : gpu->solve(k.grid, in, o);
        const double dv = max_difference(c, a, g);
        std::printf("  %s on %s: GPU %d iterations, CPU mixed %d, FP64 %d; |GPU - FP64| %.2e V (%.3f of the tolerance)\n",
            k.name.c_str(), gpu->device().name.c_str(), g.iterations, b.iterations, a.iterations, dv,
            tolerance_ratio(c, g, a, k.tol));
        CHECK(g.converged);
        CHECK(g.iterations <= 3 * a.iterations);
        CHECK(std::abs(g.iterations - b.iterations) <= std::max(2, b.iterations / 10));
        CHECK(tolerance_ratio(c, g, a, k.tol) <= 1.0);
    }
}
