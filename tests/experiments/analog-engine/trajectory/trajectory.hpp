// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314): transient simulation by Newton over the whole
// trajectory, a C++ port of the prototype's scanspice.py
// (tests/experiments/analog-engine/reference). Research code for the bench:
// nothing in SimNodus uses it.
//
// MNA DAE  f(x, t) + d/dt q(x) = 0,  q = P S P^T x,  y = P^T x (dimension r);
// S holds +C for capacitors and -L for inductors.
//
// Trapezoidal / backward Euler at step n (h_n = t_n - t_{n-1}; trapezoidal
// alpha = 2/h, beta = 1; Euler alpha = 1/h, beta = 0, used on the first
// step and after the given edges):
//     qd_n = alpha_n S (y_n - y_{n-1}) - beta_n qd_{n-1},  R_n = f(x_n) + P qd_n
// Newton over the trajectory, D_n = J_n + alpha_n P S P^T:
//     D_n dx_n = P w_{n-1} - R_n,  w_n = M_n w_{n-1} + c_n,  w_0 = 0
//     M_n = k_n S P^T D_n^-1 P - beta_{n+1} I,  c_n = -k_n S P^T D_n^-1 R_n,
//     k_n = alpha_{n+1} + beta_{n+1} alpha_n
// Variable-step BDF2: qd_n = S (a0 y_n + a1 y_{n-1} + a2 y_{n-2}), with the
// scan state s_n = [dy_n; dy_{n-1}] (dimension 2r):
//     s_n = [[-a1 G, -a2 G], [I, 0]] s_{n-1} + [-P^T D^-1 R; 0],  G = P^T D^-1 P S
// The affine pairs compose associatively, (M_b, c_b) o (M_a, c_a) =
// (M_b M_a, M_b c_a + c_b): the parallel mode splits the time axis into
// blocks, composes each block, carries the block results in order and
// replays each block from its true start.
#pragma once

#include "thread_pool.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace simnodus::trajectory {

using Wave = std::function<double(double)>;

// Netlist builder; node "0" (or "gnd") is ground.
class Netlist {
public:
    explicit Netlist(std::string name = "circuit");

    int node(const std::string& name);

    void R(const std::string& name, const std::string& a, const std::string& b, double value);
    void C(const std::string& name, const std::string& a, const std::string& b, double value);
    void L(const std::string& name, const std::string& a, const std::string& b, double value);
    void V(const std::string& name, const std::string& p, const std::string& m, Wave wave);
    void D(const std::string& name, const std::string& a, const std::string& k, double is = 1e-14, double n = 1.0);
    // Time-controlled switch: ctrl(t) is 0 or 1.
    void SW(const std::string& name, const std::string& a, const std::string& b, Wave ctrl, double ron = 0.05,
        double roff = 1e6);
    void NMOS(const std::string& name, const std::string& d, const std::string& g, const std::string& s, double beta,
        double vt, double lambda = 0.0);
    // vt is the threshold's magnitude.
    void PMOS(const std::string& name, const std::string& d, const std::string& g, const std::string& s, double beta,
        double vt, double lambda = 0.0);
    // Chua's diode, a smoothed piecewise-linear conductance.
    void CHUA(const std::string& name, const std::string& a, const std::string& b, double ga, double gb, double e,
        double eps = 1e-2);

    struct Two {
        std::string name;
        int a = -1;
        int b = -1;
        double value = 0.0;
    };
    struct Source {
        std::string name;
        int p = -1;
        int m = -1;
        Wave wave;
    };
    struct Diode {
        std::string name;
        int a = -1;
        int k = -1;
        double is = 0.0;
        double n = 1.0;
    };
    struct Switch {
        std::string name;
        int a = -1;
        int b = -1;
        Wave ctrl;
        double ron = 0.0;
        double roff = 0.0;
    };
    struct Mos {
        std::string name;
        int d = -1;
        int g = -1;
        int s = -1;
        double polarity = 1.0;
        double beta = 0.0;
        double vt = 0.0;
        double lambda = 0.0;
    };
    struct Chua {
        std::string name;
        int a = -1;
        int b = -1;
        double ga = 0.0;
        double gb = 0.0;
        double e = 0.0;
        double eps = 0.0;
    };

    std::string name;
    std::vector<std::string> node_names;
    std::vector<Two> resistors;
    std::vector<Two> capacitors;
    std::vector<Two> inductors;
    std::vector<Source> sources;
    std::vector<Diode> diodes;
    std::vector<Switch> switches;
    std::vector<Mos> mosfets;
    std::vector<Chua> chuas;

private:
    std::map<std::string, int> index_;
};

// The circuit as dense matrices (small n), as the prototype's Compiled.
struct Compiled {
    explicit Compiled(const Netlist& netlist, double gmin = 1e-12);

    int index(const std::string& name) const;     // unknown by name: "out", "I(L1)"
    int dyn_index(const std::string& name) const; // dynamic element: "C:C1", "L:L1"

    int nn = 0; // nodes
    int n = 0;  // unknowns: nodes, source currents, inductor currents
    int r = 0;  // dynamic elements: inductors, then capacitors
    std::vector<std::string> names;
    std::vector<char> is_current;
    std::vector<double> A; // n x n, row-major: the linear part of f
    // Dynamic element k: y_k = x[pa_k] - x[pb_k] (-1: absent), S_k = +C or -L.
    std::vector<int> pa;
    std::vector<int> pb;
    std::vector<double> S;
    std::vector<std::string> dyn_names;
    struct SourceRow {
        int row = 0;
        Wave wave;
    };
    std::vector<SourceRow> sources;
    struct Switch {
        int a = -1;
        int b = -1;
        Wave ctrl;
        double ron = 0.0;
        double roff = 0.0;
    };
    std::vector<Switch> switches;
    struct Diode {
        int a = -1;
        int k = -1;
        double is = 0.0;
        double nvt = 0.0;
        double vcrit = 0.0;
    };
    std::vector<Diode> diodes;
    struct Mos {
        int d = -1;
        int g = -1;
        int s = -1;
        double polarity = 1.0;
        double beta = 0.0;
        double vt = 0.0;
        double lambda = 0.0;
    };
    std::vector<Mos> mosfets;
    struct Chua {
        int a = -1;
        int b = -1;
        double ga = 0.0;
        double gb = 0.0;
        double e = 0.0;
        double eps = 0.0;
    };
    std::vector<Chua> chuas;
    double gmin = 1e-12;
};

// The thermal voltage at 27 C (the ngspice default).
double thermal_voltage();

// Source values and switch conductances at the grid's times.
struct Samples {
    std::size_t points = 0;
    std::vector<double> u; // points x sources
    std::vector<double> g; // points x switches
};
Samples sample(const Compiled& c, const std::vector<double>& t);

// f(x) = A x - u + devices, and J = df/dx when `J` is not null. `vd_old`
// and `vd_new` (one per diode) turn on SPICE junction limiting (pnjlim);
// `limited` reports whether it acted. gshunt is added to every junction's
// GMIN (the homotopy).
void evaluate(const Compiled& c, const double* A, const double* x, const double* u, const double* g, double gshunt,
    double* F, double* J, const double* vd_old = nullptr, double* vd_new = nullptr, bool* limited = nullptr);

enum class Method { trapezoidal, backward_euler, bdf2 };
struct Grid;
struct Instances;

struct Grid {
    Method method = Method::trapezoidal;
    std::vector<double> t;     // N + 1 points
    std::vector<double> alpha; // trapezoidal / Euler, per step (N)
    std::vector<double> beta;
    std::vector<double> a0; // BDF2, per step (N)
    std::vector<double> a1;
    std::vector<double> a2;
    std::size_t steps() const { return t.empty() ? 0 : t.size() - 1; }
};

// t_k = k h for k = 0..round(t_end / h).
std::vector<double> uniform_times(double t_end, double h);
// Trapezoidal or Euler on the given times; Euler on the first step and on
// the steps in `be_at` (step k goes from t[k] to t[k + 1]).
Grid make_grid(const std::vector<double>& t, Method method, const std::vector<std::size_t>& be_at = {},
    bool be_first = true);
// Variable-step BDF2, Euler on the first step and on the steps in `be_at`.
Grid make_grid_bdf2(const std::vector<double>& t, const std::vector<std::size_t>& be_at = {}, bool be_first = true);
// Steps i0+1..i1 (points i0..i1); the first step becomes Euler, since the
// history is not carried into a window.
Grid subgrid(const Grid& grid, std::size_t i0, std::size_t i1);
// The steps where ctrl changes: k with ctrl(t[k + 1]) != ctrl(t[k]).
std::vector<std::size_t> edge_steps(const Wave& ctrl, const std::vector<double>& t);

// SPICE-style convergence: |dx| <= reltol max(|x_old|, |x_new|) + vntol
// (voltages) or abstol (currents).
struct Tol {
    double reltol = 1e-3;
    double vntol = 1e-6;
    double abstol = 1e-12;
};
inline constexpr Tol tight{1e-9, 1e-9, 1e-12};
inline constexpr Tol spice{1e-3, 1e-6, 1e-12};

// B instances of one topology. S (count x r) and A (count x n x n) are the
// parameters an ensemble varies; empty means the compiled ones for all.
struct Instances {
    std::size_t count = 1;
    std::vector<double> S;
    std::vector<double> A;
    std::vector<double> x0; // count x n
};
Instances single(const Compiled& c, std::vector<double> x0);

enum class Scan { sequential, parallel };

struct Options {
    Tol tol = tight;
    int max_it = 200;
    // Jacobian, LU and scan in FP32; the residual and the state in FP64.
    bool mixed = false;
    Scan scan = Scan::sequential;
    ThreadPool* pool = nullptr; // for Scan::parallel
    double gshunt = 0.0;
};

// Time per phase. In a parallel run these are thread-seconds summed over
// the workers; `wall` is the elapsed time. On the GPU: evaluation is the
// FP64 residual on the CPU, lu the device's Jacobian, LU, D^-1 [P | R]
// and M, c; transfers the residual up and the correction down.
struct Timings {
    double evaluation = 0.0;        // device models, residual
    double lu = 0.0;                // D_n, its LU, D_n^-1 [P | R_n]
    double scan = 0.0;              // M_n, c_n, the block compositions and replays
    double back_substitution = 0.0; // dx_n, the update and the norm
    double transfers = 0.0;
    double wall = 0.0;
};

// R_n = f(x_n) + P qd_n in FP64 for points 1..N of every instance
// (count x N x n), in blocks on the pool when there is one. X is count x
// (N + 1) x n.
void residual(const Compiled& c, const Grid& grid, const Instances& instances, const Samples& samples,
    const std::vector<double>& X, double gshunt, std::vector<double>& R, ThreadPool* pool);

struct Result {
    std::size_t points = 0; // N + 1 per instance
    int n = 0;
    std::vector<double> X; // count x (N + 1) x n; point 0 is x0
    int iterations = 0;
    bool converged = false;
    bool diverged = false; // a non-finite residual
    std::vector<double> ratios; // max |dx| / tol per iteration
    std::vector<int> per_stage; // homotopy
    Timings timings;
    double x(std::size_t instance, std::size_t point, int unknown) const
    {
        return X[(instance * points + point) * static_cast<std::size_t>(n) + static_cast<std::size_t>(unknown)];
    }
};

// Newton over the trajectory. X_init (count x N x n, points 1..N) is the
// initial guess; by default x0 held.
Result solve_trajectory(const Compiled& c, const Grid& grid, const Instances& instances, const Options& options,
    const std::vector<double>* X_init = nullptr);

// gshunt homotopy: each stage starts from the previous one; the
// intermediate stages use stage_tol, the last options.tol.
Result solve_homotopy(const Compiled& c, const Grid& grid, const Instances& instances, const Options& options,
    const std::vector<double>& stages = {10.0, 0.1, 1e-3, 1e-6, 0.0}, Tol stage_tol = spice,
    const std::vector<double>* X_init = nullptr);

// Step by step with the same discrete equations (the reference and the
// CPU baseline): Newton per step from the previous point, dense LU,
// optional pnjlim. Instances run in parallel on the pool, if any.
// `iterations` is the total of Newton iterations over all steps.
Result solve_stepping(const Compiled& c, const Grid& grid, const Instances& instances, Tol tol, bool limit,
    int max_it = 100, ThreadPool* pool = nullptr, double gshunt = 0.0);

// Windows of K steps, each solved by solve_trajectory; the next window
// starts from the last point. The guess repeats the last `period_steps`
// computed points when there are enough of them, else holds the last point;
// with `homotopy`, the windows without a periodic guess use solve_homotopy.
struct WindowedResult {
    Result result;              // the whole trajectory; iterations = sum
    std::vector<int> per_window;
    int failed_windows = 0;
};
WindowedResult solve_windowed(const Compiled& c, const Grid& grid, const Instances& instances, std::size_t K,
    const Options& options, std::size_t period_steps = 0, bool homotopy = false);

// Largest |a - b| over the voltages (or the currents) of two results.
double max_difference(const Compiled& c, const Result& a, const Result& b, bool currents = false);
// Largest |a - b| / (reltol max(|a|, |b|) + vntol or abstol): <= 1 is within tol.
double tolerance_ratio(const Compiled& c, const Result& a, const Result& b, Tol tol);

} // namespace simnodus::trajectory
