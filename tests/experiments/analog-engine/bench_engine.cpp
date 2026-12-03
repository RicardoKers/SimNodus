// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 analog engine bench (SN-312), gate G13a:
//
//   analog-bench speed [repeats]
//       G13a.6: the synchronous buck and the buck with the prototype's PWL
//       diode for 1 s simulated, the duty 0.5 + 0.2 sin(2 pi 10 k T) per
//       period k as in bench_events.py, samples every 10 us on two vectors
//       (iL, vC). One thread. Prints the best and the median of the repeats.
//
//   analog-bench inventory <netlist dir> <out.md> [<out.json>]
//       G13a.7: every netlist written by analog-netlist-dump compiled by the
//       engine (supported exactly, approximately, with the optional tanh
//       ramp, or not, with the reasons) and run for 10 ms with the inputs at
//       their initial values.
#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace simnodus::analog;
namespace fs = std::filesystem;

namespace {

constexpr double kPi = 3.14159265358979323846;

std::vector<std::string> buck_deck(bool sync)
{
    std::vector<std::string> d = {
        "buck",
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

struct SpeedResult {
    double wall = 0.0;
    long long samples = 0;
    EngineStats stats;
    double il = 0.0;
    double vc = 0.0;
    bool ok = true;
    std::string error;
};

SpeedResult run_buck(bool sync, double seconds)
{
    SpeedResult r;
    EngineOptions o;
    o.output_step = 10e-6;
    o.event_samples = false;
    auto e = std::make_unique<EventEngine>(Circuit::compile(read_deck(buck_deck(sync))), o);
    const int il = e->circuit().find_unknown("l1#branch");
    const int vc = e->circuit().find_unknown("out");
    const int c1 = e->circuit().find_input("vc1");
    const int c2 = sync ? e->circuit().find_input("vc2") : -1;
    const long long periods = std::llround(seconds / 10e-6);
    std::vector<double> trace;
    trace.reserve(static_cast<std::size_t>(2 * (periods + 2)));
    e->set_sink([&](double, const Eigen::VectorXd& x, bool) {
        trace.push_back(x(il));
        trace.push_back(x(vc));
    });
    const auto begin = std::chrono::steady_clock::now();
    if (!e->start()) {
        r.ok = false;
        r.error = e->error();
        return r;
    }
    const double period = 10e-6;
    for (long long k = 0; k < periods && r.ok; ++k) {
        const double d = 0.5 + 0.2 * std::sin(2.0 * kPi * 10.0 * static_cast<double>(k) * period);
        const double t0 = static_cast<double>(k) * period;
        for (int half = 0; half < 2; ++half) {
            const bool on = half == 0;
            if (sync) {
                e->set_inputs({{c1, on ? 1.0 : 0.0}, {c2, on ? 0.0 : 1.0}});
            } else {
                e->set_input(c1, on ? 1.0 : 0.0);
            }
            const double t = on ? t0 + d * period : t0 + period;
            if (e->advance(t).kind != EventEngine::Stop::Kind::reached) {
                r.ok = false;
                r.error = e->error();
                break;
            }
        }
    }
    r.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    r.samples = static_cast<long long>(trace.size() / 2);
    r.stats = e->stats();
    r.il = e->value(il);
    r.vc = e->value(vc);
    return r;
}

int speed(int repeats)
{
    for (const bool sync : {true, false}) {
        std::vector<double> walls;
        SpeedResult last;
        for (int i = 0; i < repeats; ++i) {
            last = run_buck(sync, 1.0);
            if (!last.ok) {
                std::printf("%s: error: %s\n", sync ? "sync" : "diode", last.error.c_str());
                return 1;
            }
            walls.push_back(last.wall);
        }
        std::sort(walls.begin(), walls.end());
        const double best = walls.front();
        const double median = walls[walls.size() / 2];
        std::printf("%s buck, 1 s simulated: best %.4f s (%.1fx real time), median %.4f s (%.1fx); %lld samples, "
                    "%lld events, %lld steps, %lld input changes, %lld topologies built, %lld cache hits; "
                    "final iL %.12f A, vC %.12f V\n",
                    sync ? "synchronous" : "diode", best, 1.0 / best, median, 1.0 / median, last.samples,
                    last.stats.events, last.stats.steps, last.stats.input_changes, last.stats.topologies,
                    last.stats.cache_hits, last.il, last.vc);
    }
    return 0;
}

// Cost of the parts, for the report: input changes alone (the switch pair
// toggled at one instant), the flow with grid samples, the flow alone.
int parts()
{
    auto make = [](double output_step) {
        EngineOptions o;
        o.output_step = output_step;
        o.event_samples = false;
        auto e = std::make_unique<EventEngine>(Circuit::compile(read_deck(buck_deck(true))), o);
        e->start();
        return e;
    };
    using clock = std::chrono::steady_clock;
    {
        auto e = make(0.0);
        const int c1 = e->circuit().find_input("vc1");
        const int c2 = e->circuit().find_input("vc2");
        const int n = 200000;
        const auto begin = clock::now();
        for (int k = 0; k < n; ++k) {
            const bool on = k % 2 == 0;
            e->set_inputs({{c1, on ? 0.0 : 1.0}, {c2, on ? 1.0 : 0.0}});
        }
        const double s = std::chrono::duration<double>(clock::now() - begin).count();
        std::printf("input change (switch pair): %.0f ns each\n", s / n * 1e9);
    }
    for (const double step : {10e-6, 0.0}) {
        auto e = make(step);
        long long count = 0;
        double sum = 0.0;
        const int il = e->circuit().find_unknown("l1#branch");
        e->set_sink([&](double, const Eigen::VectorXd& x, bool) {
            ++count;
            sum += x(il);
        });
        const int n = 100000;
        const auto begin = clock::now();
        for (int k = 1; k <= n; ++k) {
            e->advance(k * 10e-6);
        }
        const double s = std::chrono::duration<double>(clock::now() - begin).count();
        std::printf("advance by 10 us %s: %.0f ns each (%lld samples)\n", step > 0.0 ? "with a sample" : "without samples",
                    s / n * 1e9, count);
    }
    return 0;
}

std::string json_text(const std::string& s)
{
    std::string out = "\"";
    for (const char c : s) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += c;
    }
    return out + "\"";
}

int inventory(const std::string& dir, const std::string& md_path, const std::string& json_path)
{
    struct Row {
        std::string name;
        std::string status; // exact, approximate, tanh-ramp, unsupported
        std::vector<std::string> reasons;
        std::vector<std::string> approximations;
        std::string run;    // ran 10 ms / error
        double wall = 0.0;
        long long events = 0;
        int unknowns = 0;
        long long topologies = 0;
    };
    std::vector<Row> rows;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir)) {
        if (entry.path().extension() == ".cir") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    std::map<std::string, int> reason_count;
    for (const auto& f : files) {
        Row row;
        row.name = f.stem().string();
        const Deck deck = read_deck_file(f.string());
        Circuit c = Circuit::compile(deck);
        CircuitOptions ramp;
        ramp.tanh_ramp = true;
        if (!c.supported()) {
            Circuit c2 = Circuit::compile(deck, ramp);
            if (c2.supported()) {
                row.status = "tanh-ramp";
                c = std::move(c2);
            } else {
                row.status = "unsupported";
                for (const auto& u : c2.unsupported) {
                    row.reasons.push_back(u.element + ": " + u.reason);
                    ++reason_count[u.reason];
                }
                for (const auto& e : c2.errors) {
                    row.reasons.push_back(e);
                    ++reason_count[e];
                }
            }
        } else {
            row.status = c.approximations.empty() ? "exact" : "approximate";
        }
        row.approximations = c.approximations;
        row.unknowns = c.size();
        if (row.status != "unsupported") {
            EngineOptions o;
            o.circuit = row.status == "tanh-ramp" ? ramp : CircuitOptions{};
            EventEngine e(std::move(c), o);
            const auto begin = std::chrono::steady_clock::now();
            if (!e.start()) {
                row.run = "error at start: " + e.error();
            } else {
                const auto stop = e.advance(10e-3);
                row.run = stop.kind == EventEngine::Stop::Kind::reached ? "ran 10 ms" : "error: " + e.error();
            }
            row.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
            row.events = e.stats().events;
            row.topologies = e.stats().topologies;
        }
        rows.push_back(std::move(row));
    }
    std::map<std::string, int> by_status;
    int ran = 0;
    for (const auto& r : rows) {
        ++by_status[r.status];
        if (r.run == "ran 10 ms") {
            ++ran;
        }
    }
    std::ofstream md(md_path);
    md << "# E-13 coverage inventory with the engine (G13a.7)\n\n";
    md << "Generated by `analog-bench inventory` from the netlists of `analog-netlist-dump`.\n\n";
    md << "| Status | Examples |\n|---|---|\n";
    for (const auto& [s, n] : by_status) {
        md << "| " << s << " | " << n << " |\n";
    }
    md << "| ran 10 ms without error | " << ran << " |\n\n";
    md << "| Example | Status | Unknowns | Run (inputs at rest) | Events | Topologies | Wall (ms) | Notes |\n";
    md << "|---|---|---|---|---|---|---|---|\n";
    for (const auto& r : rows) {
        std::string notes;
        for (const auto& x : r.reasons) {
            notes += (notes.empty() ? "" : "; ") + x;
        }
        if (notes.size() > 300) {
            notes = notes.substr(0, 300) + " ...";
        }
        char wall[32];
        std::snprintf(wall, sizeof wall, "%.1f", r.wall * 1e3);
        md << "| " << r.name << " | " << r.status << " | " << r.unknowns << " | " << (r.run.empty() ? "-" : r.run)
           << " | " << r.events << " | " << r.topologies << " | " << wall << " | " << notes << " |\n";
    }
    md << "\n## Reasons for unsupported elements\n\n| Reason | Elements |\n|---|---|\n";
    std::vector<std::pair<int, std::string>> reasons;
    for (const auto& [reason, n] : reason_count) {
        reasons.emplace_back(n, reason);
    }
    std::sort(reasons.rbegin(), reasons.rend());
    for (const auto& [n, reason] : reasons) {
        md << "| " << reason << " | " << n << " |\n";
    }
    if (!json_path.empty()) {
        std::ofstream js(json_path);
        js << "{\n  \"examples\": [\n";
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i];
            js << "    {\"name\": " << json_text(r.name) << ", \"status\": " << json_text(r.status)
               << ", \"unknowns\": " << r.unknowns << ", \"run\": " << json_text(r.run) << ", \"events\": " << r.events
               << ", \"wall_s\": " << r.wall << ", \"reasons\": [";
            for (std::size_t k = 0; k < r.reasons.size(); ++k) {
                js << (k ? ", " : "") << json_text(r.reasons[k]);
            }
            js << "]}" << (i + 1 < rows.size() ? "," : "") << "\n";
        }
        js << "  ]\n}\n";
    }
    for (const auto& [s, n] : by_status) {
        std::printf("%s: %d\n", s.c_str(), n);
    }
    std::printf("ran 10 ms without error: %d of %zu\n", ran, rows.size());
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "speed") {
        return speed(argc > 2 ? std::atoi(argv[2]) : 5);
    }
    if (mode == "parts") {
        return parts();
    }
    if (mode == "inventory" && argc >= 4) {
        return inventory(argv[2], argv[3], argc > 4 ? argv[4] : "");
    }
    std::fprintf(stderr, "usage: analog-bench speed [repeats] | inventory <netlist dir> <out.md> [<out.json>]\n");
    return 2;
}
