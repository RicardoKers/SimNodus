// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314) bench, gate G13c:
//
//   analog-trajectory-bench devices [out.json]
//       The OpenCL platforms and devices, and the launch latency of the
//       chosen GPU (WDDM on Windows).
//   analog-trajectory-bench gate [out.json]
//       G13c.1 and G13c.2 with every solver, the GPU included.
//   analog-trajectory-bench limits [out.json]
//       The ring and Chua over longer spans (the prototype's test_limits.py).
//   analog-trajectory-bench long [out.json]
//       The buck for 0.1 s at 20 ns: step by step against windows with a
//       periodic guess, on the CPU and on the GPU.
//   analog-trajectory-bench scale <out.json> [<ngspice library> <ngspice scripts>] [quick]
//       G13c.3: time and time per iteration, split into phases, for N from
//       1e3 to 1e6 and ensembles of B from 1 to 4096; step by step, the
//       sequential and parallel scans, mixed precision, the GPU and ngspice;
//       the cloud of 1000 variants and the 1 s buck at 20 ns.
#include "circuits.hpp"
#include "gpu.hpp"
#include "sim/ngspice_runtime.hpp"
#include "trajectory.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace simnodus::trajectory;
using json = nlohmann::json;

namespace {

using Clock = std::chrono::steady_clock;

double seconds(Clock::time_point a, Clock::time_point b)
{
    return std::chrono::duration<double>(b - a).count();
}

void save(const json& j, const std::string& path)
{
    if (path.empty()) {
        return;
    }
    std::ofstream out(path, std::ios::binary);
    out << j.dump(1) << "\n";
    std::printf("wrote %s\n", path.c_str());
}

json timings_json(const Timings& t)
{
    return {{"evaluation_s", t.evaluation}, {"lu_s", t.lu}, {"scan_s", t.scan},
        {"back_substitution_s", t.back_substitution}, {"transfers_s", t.transfers}, {"wall_s", t.wall}};
}

// ---------------------------------------------------------------------------
// Cases

struct Case {
    std::string name;
    std::string kind; // buck_sync, buck_diode, rectifier, ring, ladder
    Netlist netlist;
    Grid grid;
    std::vector<double> x0;
    bool homotopy = false;
    Tol tol = spice;
    bool limit = true; // pnjlim in step by step
};

Case make_case(const std::string& kind, std::size_t N)
{
    Case k;
    k.kind = kind;
    if (kind == "buck_sync" || kind == "buck_diode") {
        BuckParameters p;
        p.sync = kind == "buck_sync";
        Wave ctrl;
        k.netlist = buck(p, &ctrl);
        const auto t = uniform_times(20e-9 * static_cast<double>(N), 20e-9);
        const auto edges = edge_steps(ctrl, t);
        k.grid = p.sync ? make_grid(t, Method::trapezoidal, edges) : make_grid_bdf2(t, edges);
        k.homotopy = !p.sync;
    } else if (kind == "rectifier") {
        k.netlist = rectifier();
        k.grid = make_grid(uniform_times(5e-6 * static_cast<double>(N), 5e-6), Method::trapezoidal);
    } else if (kind == "ring") {
        k.netlist = ring_oscillator();
        k.grid = make_grid(uniform_times(2e-12 * static_cast<double>(N), 2e-12), Method::trapezoidal);
        const Compiled c(k.netlist);
        k.x0 = ring_start(c);
        k.limit = false;
    } else if (kind == "ladder") {
        k.netlist = ladder();
        k.grid = make_grid(uniform_times(1e-6 * static_cast<double>(N), 1e-6), Method::trapezoidal);
    }
    k.name = kind + " N=" + std::to_string(N);
    return k;
}

Instances start(const Compiled& c, const Case& k)
{
    return single(c, k.x0.empty() ? std::vector<double>(static_cast<std::size_t>(c.n), 0.0) : k.x0);
}

// B variants: C1 and RL within +-20 % (uniform, seeded), as the prototype's ensemble.
Instances variants(const Compiled& c, const Case& k, std::size_t B, unsigned seed = 1)
{
    Instances in;
    in.count = B;
    const auto n = static_cast<std::size_t>(c.n);
    const auto r = static_cast<std::size_t>(c.r);
    in.x0.resize(B * n);
    in.S.resize(B * r);
    in.A.resize(B * n * n);
    std::mt19937 gen(seed);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    const int cap = c.dyn_index("C:C1");
    const int out = c.index("out");
    const double rl = k.kind == "rectifier" ? 1e3 : 5.0;
    for (std::size_t b = 0; b < B; ++b) {
        const auto x0 = start(c, k).x0;
        std::copy(x0.begin(), x0.end(), in.x0.begin() + static_cast<std::ptrdiff_t>(b * n));
        std::copy(c.S.begin(), c.S.end(), in.S.begin() + static_cast<std::ptrdiff_t>(b * r));
        std::copy(c.A.begin(), c.A.end(), in.A.begin() + static_cast<std::ptrdiff_t>(b * n * n));
        const double sc = 1.0 + 0.2 * u(gen);
        const double sr = 1.0 + 0.2 * u(gen);
        if (b == 0) {
            continue; // the nominal circuit first
        }
        in.S[b * r + static_cast<std::size_t>(cap)] *= sc;
        in.A[b * n * n + static_cast<std::size_t>(out) * n + static_cast<std::size_t>(out)] += 1.0 / (rl * sr) - 1.0 / rl;
    }
    return in;
}

// ---------------------------------------------------------------------------
// Runners

struct Run {
    std::string method;
    Result result;
    std::string error;
};

Options base_options(const Case& k)
{
    Options o;
    o.tol = k.tol;
    o.max_it = 400;
    return o;
}

Result cpu_trajectory(const Compiled& c, const Case& k, const Instances& in, Scan scan, bool mixed, ThreadPool* pool)
{
    Options o = base_options(k);
    o.scan = scan;
    o.pool = pool;
    o.mixed = mixed;
    return k.homotopy ? solve_homotopy(c, k.grid, in, o) : solve_trajectory(c, k.grid, in, o);
}

Result gpu_trajectory(GpuSolver& gpu, const Case& k, const Instances& in, ThreadPool* pool)
{
    Options o = base_options(k);
    o.pool = pool;
    o.mixed = true;
    return k.homotopy ? gpu.solve_homotopy(k.grid, in, o) : gpu.solve(k.grid, in, o);
}

json run_json(const Case& k, const std::string& method, std::size_t B, const Result& r, double wall,
    const std::string& note = {})
{
    json j = {{"case", k.kind}, {"N", k.grid.steps()}, {"B", B}, {"method", method}, {"iterations", r.iterations},
        {"converged", r.converged}, {"wall_s", wall}, {"timings", timings_json(r.timings)}};
    if (!r.per_stage.empty()) {
        j["per_stage"] = r.per_stage;
    }
    if (r.iterations > 0 && method.rfind("step", 0) != 0) {
        j["per_iteration_s"] = wall / r.iterations;
    }
    if (!note.empty()) {
        j["note"] = note;
    }
    return j;
}

void print_run(const json& j)
{
    std::printf("  %-12s %-14s N=%-8zu B=%-5zu it=%-4d %s wall %9.4f s", j["case"].get<std::string>().c_str(),
        j["method"].get<std::string>().c_str(), j["N"].get<std::size_t>(), j["B"].get<std::size_t>(),
        j["iterations"].get<int>(), j["converged"].get<bool>() ? "ok " : "NC ", j["wall_s"].get<double>());
    const auto& t = j["timings"];
    const double sum = t["evaluation_s"].get<double>() + t["lu_s"].get<double>() + t["scan_s"].get<double>()
        + t["back_substitution_s"].get<double>() + t["transfers_s"].get<double>();
    if (sum > 0) {
        std::printf("  [eval %.0f%% lu %.0f%% scan %.0f%% back %.0f%% xfer %.0f%%]",
            100 * t["evaluation_s"].get<double>() / sum, 100 * t["lu_s"].get<double>() / sum,
            100 * t["scan_s"].get<double>() / sum, 100 * t["back_substitution_s"].get<double>() / sum,
            100 * t["transfers_s"].get<double>() / sum);
    }
    if (j.contains("note")) {
        std::printf("  %s", j["note"].get<std::string>().c_str());
    }
    std::printf("\n");
    std::fflush(stdout);
}

// Best of `repeats` by wall time.
template <typename F>
std::pair<Result, double> best(int repeats, F&& f)
{
    Result r;
    double w = 1e300;
    for (int k = 0; k < repeats; ++k) {
        const auto t0 = Clock::now();
        Result x = f();
        const double s = seconds(t0, Clock::now());
        if (s < w) {
            w = s;
            r = std::move(x);
        }
    }
    return {std::move(r), w};
}

// ---------------------------------------------------------------------------
// ngspice, for single cases

std::vector<std::string> ngspice_deck(const std::string& kind, double t_end)
{
    char tran[128];
    std::vector<std::string> d;
    if (kind == "buck_sync" || kind == "buck_diode") {
        d = {"* buck", "Vin vin 0 DC 12", "Vc1 c1 0 PULSE(0 1 0 1n 1n 4.998u 10u)", "S1 vin sw c1 0 SWMOD",
            ".model SWMOD SW(VT=0.5 VH=0 RON=0.05 ROFF=1e6)", "L1 sw out 100u IC=0", "C1 out 0 100u IC=0",
            "RL out 0 5"};
        if (kind == "buck_sync") {
            d.push_back("Vc2 c2 0 PULSE(1 0 0 1n 1n 4.998u 10u)");
            d.push_back("S2 sw 0 c2 0 SWMOD");
            d.push_back(".options method=trap");
        } else {
            d.push_back("D1 0 sw DMOD");
            d.push_back(".model DMOD D(IS=1e-14 N=1)");
            d.push_back(".options method=gear maxord=2");
        }
        std::snprintf(tran, sizeof tran, ".tran 20n %.9g 0 20n UIC", t_end);
    } else if (kind == "rectifier") {
        d = {"* rectifier", "V1 in 0 SIN(0 10 50)", "Rs in a 1", "D1 a out DMOD", "C1 out 0 100u", "RL out 0 1k",
            ".model DMOD D(IS=1e-14 N=1)", ".options method=trap"};
        std::snprintf(tran, sizeof tran, ".tran 5u %.9g 0 5u", t_end);
    } else if (kind == "ring") {
        d = {"* ring", "VDD vdd 0 1.8", ".model NM NMOS(LEVEL=1 KP=200u VTO=0.45 LAMBDA=0.05)",
            ".model PM PMOS(LEVEL=1 KP=200u VTO=-0.45 LAMBDA=0.05)"};
        for (int k = 0; k < 5; ++k) {
            const std::string a = "n" + std::to_string(k);
            const std::string b = "n" + std::to_string((k + 1) % 5);
            d.push_back("MN" + std::to_string(k) + " " + b + " " + a + " 0 0 NM W=1u L=1u");
            d.push_back("MP" + std::to_string(k) + " " + b + " " + a + " vdd vdd PM W=1u L=1u");
            d.push_back("C" + std::to_string(k) + " " + b + " 0 20f");
        }
        d.push_back(".ic v(n0)=1.8 v(n1)=0 v(n2)=1.8 v(n3)=0 v(n4)=1.8");
        d.push_back(".options method=trap");
        std::snprintf(tran, sizeof tran, ".tran 2p %.9g 0 2p UIC", t_end);
    } else {
        return {};
    }
    d.push_back(tran);
    d.push_back(".end");
    return d;
}

struct NgRun {
    bool ok = false;
    double wall = 0.0;
    std::size_t points = 0;
};

NgRun run_ngspice(simnodus::sim::NgspiceSession& s, const std::vector<std::string>& deck)
{
    NgRun r;
    const auto t0 = Clock::now();
    r.ok = s.load_circuit(deck) && s.command("run");
    r.wall = seconds(t0, Clock::now());
    r.points = s.vector("time").size();
    s.command("destroy all");
    s.command("remcirc");
    s.take_output();
    return r;
}

// ---------------------------------------------------------------------------
// Commands

int devices_command(const std::string& out)
{
    json j;
    const auto& a = cl::api();
    j["library"] = a.library;
    j["loaded"] = a.loaded;
    json list = json::array();
    for (const auto& d : cl::devices()) {
        std::printf("%s | %s | %s | %s | driver %s | %s | fp64 %d | unified %d | %u CU @ %u MHz | %.2f GB\n",
            d.platform_name.c_str(), d.platform_version.c_str(), d.name.c_str(), d.version.c_str(), d.driver.c_str(),
            d.c_version.c_str(), d.fp64, d.unified_memory, d.compute_units, d.clock_mhz,
            static_cast<double>(d.global_memory) / 1e9);
        list.push_back({{"platform", d.platform_name}, {"platform_version", d.platform_version}, {"device", d.name},
            {"vendor", d.vendor}, {"version", d.version}, {"driver", d.driver}, {"opencl_c", d.c_version},
            {"gpu", d.gpu}, {"fp64", d.fp64}, {"unified_memory", d.unified_memory},
            {"compute_units", d.compute_units}, {"clock_mhz", d.clock_mhz}, {"global_memory", d.global_memory},
            {"max_allocation", d.max_allocation}});
    }
    j["devices"] = list;
    // Latency on every GPU.
    json lat = json::array();
    const auto all = cl::devices();
    for (std::size_t k = 0; k < all.size(); ++k) {
        if (!all[k].gpu) {
            continue;
        }
#ifdef _WIN32
        _putenv_s("SIMNODUS_OPENCL_DEVICE", std::to_string(k).c_str());
#else
        setenv("SIMNODUS_OPENCL_DEVICE", std::to_string(k).c_str(), 1);
#endif
        Netlist net = rc_lowpass();
        const Compiled c(net);
        std::string why;
        auto gpu = GpuSolver::create(c, Method::trapezoidal, why);
        if (!gpu) {
            std::printf("%s: %s\n", all[k].name.c_str(), why.c_str());
            continue;
        }
        const LatencyReport r = gpu->measure_latency(1000);
        std::printf("%s: launch+finish %.1f us, queued launches %.1f us each, queued->start %.1f us, run %.1f us, "
                    "4-byte write %.1f us, read %.1f us, upload %.2f GB/s, download %.2f GB/s; kernels built in %.3f s\n",
            all[k].name.c_str(), r.launch_and_finish_us, r.queued_launch_us, r.queued_to_start_us, r.start_to_end_us,
            r.small_write_us, r.small_read_us, r.upload_GBps, r.download_GBps, gpu->build_seconds());
        lat.push_back({{"device", all[k].name}, {"launches", r.launches},
            {"launch_and_finish_us", r.launch_and_finish_us}, {"queued_launch_us", r.queued_launch_us},
            {"queued_to_start_us", r.queued_to_start_us}, {"start_to_end_us", r.start_to_end_us},
            {"small_write_us", r.small_write_us}, {"small_read_us", r.small_read_us},
            {"upload_GBps", r.upload_GBps}, {"download_GBps", r.download_GBps},
            {"build_s", gpu->build_seconds()}});
    }
#ifdef _WIN32
    _putenv_s("SIMNODUS_OPENCL_DEVICE", "");
#else
    unsetenv("SIMNODUS_OPENCL_DEVICE");
#endif
    j["latency"] = lat;
    save(j, out);
    return 0;
}

int gate_command(const std::string& out)
{
    ThreadPool pool;
    json rows = json::array();
    struct G {
        std::string kind;
        std::size_t N;
        Tol tol;
        int low, high;
    };
    const std::vector<G> gates = {{"rectifier", 20000, tight, 28, 35}, {"buck_sync", 100000, tight, 3, 3},
        {"buck_diode", 100000, spice, 78, 96}, {"ring", 2500, spice, 29, 35}};
    for (const auto& g : gates) {
        Case k = make_case(g.kind, g.N);
        k.tol = g.tol;
        const Compiled c(k.netlist);
        const Instances in = start(c, k);
        json row = {{"case", k.name}, {"band", {g.low, g.high}}, {"tol", g.tol.reltol == tight.reltol ? "TIGHT" : "SPICE"}};
        auto [step, ws] = best(1, [&] { return solve_stepping(c, k.grid, in, tight, k.limit); });
        auto [seq, w1] = best(1, [&] { return cpu_trajectory(c, k, in, Scan::sequential, false, nullptr); });
        auto [par, w2] = best(1, [&] { return cpu_trajectory(c, k, in, Scan::parallel, false, &pool); });
        auto [mix, w3] = best(1, [&] { return cpu_trajectory(c, k, in, Scan::parallel, true, &pool); });
        row["step_by_step"] = {{"newton_iterations", step.iterations}, {"wall_s", ws}};
        row["sequential"] = {{"iterations", seq.iterations}, {"per_stage", seq.per_stage}, {"wall_s", w1},
            {"diff_step_V", max_difference(c, seq, step)}, {"diff_step_A", max_difference(c, seq, step, true)},
            {"tolerance_ratio", tolerance_ratio(c, seq, step, k.tol)}};
        row["parallel"] = {{"iterations", par.iterations}, {"wall_s", w2}, {"diff_sequential_V", max_difference(c, par, seq)}};
        row["mixed"] = {{"iterations", mix.iterations}, {"wall_s", w3}, {"diff_fp64_V", max_difference(c, mix, seq)}};
        std::printf("%s: step %d Newton its %.3f s | seq %d its %.3f s, |d step| %.2e V (%.3f tol) | par %d its %.3f s | "
                    "mixed %d its %.3f s, |d fp64| %.2e V",
            k.name.c_str(), step.iterations, ws, seq.iterations, w1, max_difference(c, seq, step),
            tolerance_ratio(c, seq, step, k.tol), par.iterations, w2, mix.iterations, w3, max_difference(c, mix, seq));
        std::string why;
        auto gpu = GpuSolver::create(c, k.grid.method, why);
        if (gpu) {
            try {
                auto [gr, wg] = best(1, [&] { return gpu_trajectory(*gpu, k, in, &pool); });
                row["gpu"] = {{"iterations", gr.iterations}, {"per_stage", gr.per_stage}, {"wall_s", wg},
                    {"converged", gr.converged}, {"diff_fp64_V", max_difference(c, gr, seq)},
                    {"timings", timings_json(gr.timings)}};
                std::printf(" | GPU %d its %.3f s, |d fp64| %.2e V", gr.iterations, wg, max_difference(c, gr, seq));
            } catch (const std::exception& e) {
                row["gpu"] = {{"error", e.what()}};
                std::printf(" | GPU error: %s", e.what());
            }
        } else {
            row["gpu"] = {{"error", why}};
            std::printf(" | no GPU: %s", why.c_str());
        }
        std::printf("\n");
        std::fflush(stdout);
        rows.push_back(row);
    }
    // G13c.2 cases of the prototype's test_fp32.py.
    struct M {
        std::string kind;
        std::size_t N;
        Tol tol;
    };
    const std::vector<M> mixed = {{"rectifier", 20000, tight}, {"buck_sync", 100000, tight}, {"ring", 1000, tight},
        {"buck_diode", 100000, tight}};
    json mrows = json::array();
    for (const auto& g : mixed) {
        Case k = make_case(g.kind, g.N);
        k.tol = g.tol;
        const Compiled c(k.netlist);
        const Instances in = start(c, k);
        const Result a = cpu_trajectory(c, k, in, Scan::parallel, false, &pool);
        const Result b = cpu_trajectory(c, k, in, Scan::parallel, true, &pool);
        json row = {{"case", k.name}, {"tol", "TIGHT"}, {"fp64_iterations", a.iterations},
            {"mixed_iterations", b.iterations}, {"diff_V", max_difference(c, a, b)},
            {"diff_A", max_difference(c, a, b, true)}};
        std::printf("mixed %s: FP64 %d, mixed %d, |d| %.2e V", k.name.c_str(), a.iterations, b.iterations,
            max_difference(c, a, b));
        std::string why;
        if (auto gpu = GpuSolver::create(c, k.grid.method, why)) {
            const Result gr = gpu_trajectory(*gpu, k, in, &pool);
            row["gpu_iterations"] = gr.iterations;
            row["gpu_diff_V"] = max_difference(c, a, gr);
            std::printf(", GPU %d, |d| %.2e V", gr.iterations, max_difference(c, a, gr));
        }
        std::printf("\n");
        mrows.push_back(row);
    }
    save(json{{"g13c1", rows}, {"g13c2", mrows}}, out);
    return 0;
}

// The prototype's test_limits.py: the ring and Chua over longer spans, where
// the iterations grow (results_limits.json).
int limits_command(const std::string& out)
{
    ThreadPool pool;
    json rows = json::array();
    auto one = [&](const std::string& name, const Netlist& net, const std::vector<double>& x0, double t_end,
                   double h) {
        const Compiled c(net);
        const Grid grid = make_grid(uniform_times(t_end, h), Method::trapezoidal);
        const Instances in = single(c, x0);
        Options o;
        o.tol = spice;
        o.max_it = 600;
        o.scan = Scan::parallel;
        o.pool = &pool;
        const auto t0 = Clock::now();
        const Result r = solve_trajectory(c, grid, in, o);
        const double w = seconds(t0, Clock::now());
        const Result s = solve_stepping(c, grid, in, spice, false);
        json row = {{"case", name}, {"N", grid.steps()}, {"iterations", r.iterations}, {"converged", r.converged},
            {"diverged", r.diverged}, {"wall_s", w}, {"step_newton_iterations", s.iterations}};
        std::printf("%s N=%zu: its %d %s%s %.3f s", name.c_str(), grid.steps(), r.iterations,
            r.converged ? "converged" : "not converged", r.diverged ? " (diverged)" : "", w);
        if (r.converged) {
            row["diff_step_V"] = max_difference(c, r, s);
            std::printf(" | |d step| %.2e V", max_difference(c, r, s));
        }
        std::printf("\n");
        std::fflush(stdout);
        rows.push_back(row);
    };
    {
        const Netlist net = ring_oscillator();
        const Compiled c(net);
        const auto x0 = ring_start(c);
        for (const double T : {1e-9, 2e-9, 5e-9, 10e-9, 20e-9}) {
            char name[32];
            std::snprintf(name, sizeof name, "ring %.0f ns", T * 1e9);
            one(name, net, x0, T, 2e-12);
        }
    }
    {
        const Netlist net = chua();
        const Compiled c(net);
        std::vector<double> x0(static_cast<std::size_t>(c.n), 0.0);
        x0[static_cast<std::size_t>(c.index("v1"))] = 0.1;
        for (const double T : {0.5e-3, 1e-3, 2e-3, 5e-3, 10e-3, 20e-3}) {
            char name[32];
            std::snprintf(name, sizeof name, "chua %.1f ms", T * 1e3);
            one(name, net, x0, T, 1e-6);
        }
    }
    save(json{{"limits", rows}}, out);
    return 0;
}

// solve_windowed on the GPU: the same windows, starts and periodic guess.
WindowedResult gpu_windowed(GpuSolver& gpu, const Compiled& c, const Grid& grid, const Instances& instances,
    std::size_t K, const Options& options, std::size_t period_steps, bool homotopy)
{
    const std::size_t N = grid.steps();
    const auto n = static_cast<std::size_t>(c.n);
    const std::size_t B = instances.count;
    WindowedResult w;
    Result& out = w.result;
    out.points = N + 1;
    out.n = c.n;
    out.X.assign(B * (N + 1) * n, 0.0);
    out.converged = true;
    for (std::size_t b = 0; b < B; ++b) {
        std::copy(&instances.x0[b * n], &instances.x0[b * n] + n, &out.X[b * (N + 1) * n]);
    }
    for (std::size_t i0 = 0; i0 < N;) {
        const std::size_t i1 = std::min(N, i0 + K);
        const std::size_t len = i1 - i0;
        const Grid sg = subgrid(grid, i0, i1);
        Instances wi = instances;
        for (std::size_t b = 0; b < B; ++b) {
            std::copy(&out.X[(b * (N + 1) + i0) * n], &out.X[(b * (N + 1) + i0) * n] + n, &wi.x0[b * n]);
        }
        const bool periodic = period_steps > 0 && i0 >= period_steps;
        std::vector<double> guess;
        if (periodic) {
            guess.resize(B * len * n);
            for (std::size_t b = 0; b < B; ++b) {
                for (std::size_t j = 0; j < len; ++j) {
                    const std::size_t from = i0 - period_steps + 1 + (j % period_steps);
                    std::copy(&out.X[(b * (N + 1) + from) * n], &out.X[(b * (N + 1) + from) * n] + n,
                        &guess[(b * len + j) * n]);
                }
            }
        }
        const Result r = !periodic && homotopy ? gpu.solve_homotopy(sg, wi, options)
                                               : gpu.solve(sg, wi, options, periodic ? &guess : nullptr);
        for (std::size_t b = 0; b < B; ++b) {
            std::copy(&r.X[(b * (len + 1) + 1) * n], &r.X[(b * (len + 1) + 1) * n] + len * n,
                &out.X[(b * (N + 1) + i0 + 1) * n]);
        }
        w.per_window.push_back(r.iterations);
        out.iterations += r.iterations;
        out.timings.evaluation += r.timings.evaluation;
        out.timings.lu += r.timings.lu;
        out.timings.scan += r.timings.scan;
        out.timings.back_substitution += r.timings.back_substitution;
        out.timings.transfers += r.timings.transfers;
        if (!r.converged) {
            ++w.failed_windows;
            out.converged = false;
        }
        if (r.diverged) {
            out.diverged = true;
            break;
        }
        i0 = i1;
    }
    return w;
}

// G13c.3's second use: a long buck transient at 20 ns (0.1 s here; 1 s is
// ten times this in steady state), step by step against windows with the
// periodic guess on the CPU and on the GPU, with their differences.
int long_command(const std::string& out)
{
    ThreadPool pool;
    json rows = json::array();
    const std::vector<std::pair<std::string, std::size_t>> runs = {
        {"buck_sync", 10000}, {"buck_sync", 100000}, {"buck_diode", 10000}, {"buck_diode", 100000}};
    for (const auto& run : runs) {
        const std::string& kind = run.first;
        const std::size_t K = run.second;
        const std::size_t N = 5'000'000;
        Case k = make_case(kind, N);
        // Each window starts with an Euler step (no history is carried), so
        // the step-by-step reference gets Euler steps there too: the same
        // discretization, so the differences are the solvers' alone.
        {
            BuckParameters p;
            p.sync = kind == "buck_sync";
            Wave ctrl;
            (void)buck(p, &ctrl);
            auto euler = edge_steps(ctrl, k.grid.t);
            for (std::size_t i = 0; i < N; i += K) {
                euler.push_back(i);
            }
            k.grid = p.sync ? make_grid(k.grid.t, Method::trapezoidal, euler) : make_grid_bdf2(k.grid.t, euler);
        }
        const Compiled c(k.netlist);
        const Instances in = start(c, k);
        auto t0 = Clock::now();
        const Result s = solve_stepping(c, k.grid, in, k.tol, k.limit);
        const double ws = seconds(t0, Clock::now());
        std::printf("%s N=%zu, Euler every %zu steps, step by step: %d Newton iterations, %.3f s\n", kind.c_str(), N,
            K, s.iterations, ws);
        rows.push_back({{"case", kind}, {"N", N}, {"K", K}, {"method", "step"}, {"iterations", s.iterations},
            {"wall_s", ws}});
        auto report = [&](const std::string& method, const WindowedResult& w, double wall) {
            const double dv = max_difference(c, w.result, s);
            const double di = max_difference(c, w.result, s, true);
            const double ratio = tolerance_ratio(c, w.result, s, k.tol);
            std::printf("  %-6s K=%-7zu %zu windows, %d iterations (%.2f per window), failed %d, %.3f s; "
                        "|d step| %.2e V, %.2e A (%.3f of the tolerance)\n",
                method.c_str(), K, w.per_window.size(), w.result.iterations,
                static_cast<double>(w.result.iterations) / static_cast<double>(w.per_window.size()), w.failed_windows,
                wall, dv, di, ratio);
            std::fflush(stdout);
            rows.push_back({{"case", kind}, {"N", N}, {"method", method}, {"K", K}, {"windows", w.per_window.size()},
                {"iterations", w.result.iterations}, {"failed_windows", w.failed_windows}, {"wall_s", wall},
                {"diff_step_V", dv}, {"diff_step_A", di}, {"tolerance_ratio", ratio},
                {"timings", timings_json(w.result.timings)}});
        };
        Options o = base_options(k);
        o.scan = Scan::parallel;
        o.pool = &pool;
        t0 = Clock::now();
        const WindowedResult wc = solve_windowed(c, k.grid, in, K, o, 500, k.homotopy);
        report("cpu", wc, seconds(t0, Clock::now()));
        std::string why;
        if (auto gpu = GpuSolver::create(c, k.grid.method, why)) {
            t0 = Clock::now();
            const WindowedResult wg = gpu_windowed(*gpu, c, k.grid, in, K, o, 500, k.homotopy);
            report("gpu", wg, seconds(t0, Clock::now()));
        } else {
            std::printf("  no GPU: %s\n", why.c_str());
        }
    }
    save(json{{"long", rows}}, out);
    return 0;
}

int scale_command(const std::string& out, const std::string& ngspice_library, const std::string& scripts, bool quick)
{
    ThreadPool pool;
    std::printf("threads: %u\n", pool.size());
    std::unique_ptr<simnodus::sim::NgspiceSession> ng;
    if (!ngspice_library.empty()) {
        std::string error;
        ng = simnodus::sim::NgspiceSession::open({ngspice_library, scripts}, error);
        if (!ng) {
            std::printf("ngspice: %s\n", error.c_str());
        }
    }
    json runs = json::array();
    auto record = [&](json j) {
        print_run(j);
        runs.push_back(std::move(j));
    };
    const std::vector<std::size_t> Ns = quick ? std::vector<std::size_t>{1000, 10000}
                                              : std::vector<std::size_t>{1000, 10000, 100000, 1000000};

    // 1. Single instances, N from 1e3 to 1e6.
    for (const std::string kind : {"buck_sync", "buck_diode", "rectifier", "ring", "ladder"}) {
        for (const std::size_t N : Ns) {
            if (kind == "ring" && N > 10000) {
                continue; // iterations grow with N (results_limits.json); windows below
            }
            Case k = make_case(kind, N);
            const Compiled c(k.netlist);
            const Instances in = start(c, k);
            const int reps = kind == "ladder" ? (N <= 1000 ? 3 : 1) : (N <= 10000 ? 5 : (N <= 100000 ? 2 : 1));
            const bool big = kind == "ladder" && N > 100000;
            {
                auto [r, w] = best(reps, [&] { return solve_stepping(c, k.grid, in, k.tol, k.limit); });
                json j = run_json(k, "step", 1, r, w, "Newton iterations in total");
                j["per_step_s"] = w / static_cast<double>(N);
                record(j);
            }
            if (big) {
                // Too large for one trajectory (about 12 kB per point): windows of 1e5.
                Options o = base_options(k);
                o.scan = Scan::parallel;
                o.pool = &pool;
                const auto t0 = Clock::now();
                const WindowedResult wr = solve_windowed(c, k.grid, in, 100000, o);
                record(run_json(k, "scan-par-K1e5", 1, wr.result, seconds(t0, Clock::now()),
                    "windows of 1e5 steps, x0 held"));
                continue;
            }
            // The sequential scan: skipped where it would take minutes.
            if ((kind == "buck_diode" && N <= 100000) || (kind == "ladder" && N <= 10000)
                || (kind != "buck_diode" && kind != "ladder")) {
                auto [r, w] = best(reps, [&] { return cpu_trajectory(c, k, in, Scan::sequential, false, nullptr); });
                record(run_json(k, "scan-seq", 1, r, w));
            }
            {
                auto [r, w] = best(reps, [&] { return cpu_trajectory(c, k, in, Scan::parallel, false, &pool); });
                record(run_json(k, "scan-par", 1, r, w));
            }
            {
                auto [r, w] = best(reps, [&] { return cpu_trajectory(c, k, in, Scan::parallel, true, &pool); });
                record(run_json(k, "scan-par-mixed", 1, r, w));
            }
            std::string why;
            if (auto gpu = GpuSolver::create(c, k.grid.method, why)) {
                try {
                    auto [r, w] = best(reps, [&] { return gpu_trajectory(*gpu, k, in, &pool); });
                    record(run_json(k, "gpu", 1, r, w));
                } catch (const std::exception& e) {
                    record(run_json(k, "gpu", 1, Result{}, 0.0, e.what()));
                }
            }
            if (ng) {
                const auto deck = ngspice_deck(kind, k.grid.t.back());
                if (!deck.empty()) {
                    NgRun best_run;
                    best_run.wall = 1e300;
                    for (int rep = 0; rep < reps; ++rep) {
                        const NgRun r = run_ngspice(*ng, deck);
                        if (r.ok && r.wall < best_run.wall) {
                            best_run = r;
                        }
                    }
                    if (best_run.ok) {
                        json j = {{"case", kind}, {"N", N}, {"B", 1}, {"method", "ngspice"}, {"iterations", 0},
                            {"converged", true}, {"wall_s", best_run.wall}, {"timings", timings_json(Timings{})},
                            {"note", "time points " + std::to_string(best_run.points)}};
                        record(j);
                    }
                }
            }
        }
    }

    // 2. Ensembles: B variants (C1 and RL within +-20 %).
    struct E {
        std::string kind;
        std::size_t N;
    };
    const std::vector<E> ens = quick ? std::vector<E>{{"rectifier", 1000}, {"buck_sync", 1000}}
                                     : std::vector<E>{{"rectifier", 1000}, {"rectifier", 10000}, {"buck_sync", 1000},
                                           {"buck_sync", 10000}, {"buck_diode", 1000}};
    const std::vector<std::size_t> Bs = quick ? std::vector<std::size_t>{1, 16, 256}
                                              : std::vector<std::size_t>{1, 4, 16, 64, 256, 1024, 4096};
    for (const auto& e : ens) {
        for (const std::size_t B : Bs) {
            if (B * e.N > 10'000'000 || (e.kind == "buck_diode" && B > 1024)) {
                continue;
            }
            Case k = make_case(e.kind, e.N);
            const Compiled c(k.netlist);
            const Instances in = variants(c, k, B);
            const int reps = B * e.N <= 100000 ? 3 : 1;
            {
                auto [r, w] = best(reps, [&] { return solve_stepping(c, k.grid, in, k.tol, k.limit, 100, &pool); });
                record(run_json(k, "step-par", B, r, w, "instances on all threads"));
            }
            {
                auto [r, w] = best(reps, [&] { return cpu_trajectory(c, k, in, Scan::parallel, false, &pool); });
                record(run_json(k, "scan-par", B, r, w));
            }
            {
                auto [r, w] = best(reps, [&] { return cpu_trajectory(c, k, in, Scan::parallel, true, &pool); });
                record(run_json(k, "scan-par-mixed", B, r, w));
            }
            std::string why;
            if (auto gpu = GpuSolver::create(c, k.grid.method, why)) {
                try {
                    auto [r, w] = best(reps, [&] { return gpu_trajectory(*gpu, k, in, &pool); });
                    record(run_json(k, "gpu", B, r, w));
                } catch (const std::exception& ex) {
                    record(run_json(k, "gpu", B, Result{}, 0.0, ex.what()));
                }
            }
        }
    }

    // 3. Long transients in windows: the buck at 20 ns, periodic guess.
    if (!quick) {
        for (const std::string kind : {"buck_sync", "buck_diode"}) {
            const std::size_t N = 5'000'000; // 0.1 s; 1 s is 10 times this
            Case k = make_case(kind, N);
            const Compiled c(k.netlist);
            const Instances in = start(c, k);
            {
                const auto t0 = Clock::now();
                const Result r = solve_stepping(c, k.grid, in, k.tol, k.limit);
                json j = run_json(k, "step", 1, r, seconds(t0, Clock::now()), "Newton iterations in total");
                j["per_step_s"] = j["wall_s"].get<double>() / static_cast<double>(N);
                record(j);
            }
            for (const std::size_t K : {std::size_t{10000}, std::size_t{100000}}) {
                Options o = base_options(k);
                o.scan = Scan::parallel;
                o.pool = &pool;
                const auto t0 = Clock::now();
                const WindowedResult wr = solve_windowed(c, k.grid, in, K, o, 500, k.homotopy);
                json j = run_json(k, "scan-par-K" + std::to_string(K), 1, wr.result, seconds(t0, Clock::now()),
                    "periodic guess (500 steps); failed windows " + std::to_string(wr.failed_windows));
                j["windows"] = wr.per_window.size();
                j["mean_iterations_per_window"] = static_cast<double>(wr.result.iterations)
                    / static_cast<double>(wr.per_window.size());
                record(j);
            }
            if (ng) {
                const NgRun r = run_ngspice(*ng, ngspice_deck(kind, 0.02));
                if (r.ok) {
                    json j = {{"case", kind}, {"N", 1000000}, {"B", 1}, {"method", "ngspice"}, {"iterations", 0},
                        {"converged", true}, {"wall_s", r.wall}, {"timings", timings_json(Timings{})},
                        {"note", "20 ms; time points " + std::to_string(r.points)}};
                    record(j);
                }
            }
        }
    }
    save(json{{"threads", pool.size()}, {"runs", runs}}, out);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const std::string cmd = argc > 1 ? argv[1] : "";
    try {
        if (cmd == "devices") {
            return devices_command(argc > 2 ? argv[2] : "");
        }
        if (cmd == "gate") {
            return gate_command(argc > 2 ? argv[2] : "");
        }
        if (cmd == "limits") {
            return limits_command(argc > 2 ? argv[2] : "");
        }
        if (cmd == "long") {
            return long_command(argc > 2 ? argv[2] : "");
        }
        if (cmd == "scale" && argc > 2) {
            const bool quick = std::string(argv[argc - 1]) == "quick";
            const int plain = quick ? argc - 1 : argc;
            return scale_command(argv[2], plain > 3 ? argv[3] : "", plain > 4 ? argv[4] : "", quick);
        }
    } catch (const std::exception& e) {
        std::printf("error: %s\n", e.what());
        return 1;
    }
    std::printf("usage: analog-trajectory-bench devices [out.json] | gate [out.json] | limits [out.json] |\n"
                "       long [out.json] |\n"
                "       scale <out.json> [<ngspice library> <ngspice scripts>] [quick]\n");
    return 2;
}
