// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// The analog engine of experiment E-13 against ngspice (SN-312, gates G13a.3
// and G13a.4): analog_ngspice_tests <ngspice-library> <scripts-dir> [filter].
//
// G13a.3: ngspice runs the equivalent PWL netlist (the engine's own model:
// a diode as its piecewise-linear fit) with Gear, reltol 1e-6, vntol 1e-9,
// abstol 1e-12 and a maximum step of at most T/1000; the engine is read at
// ngspice's time points. Limit: 0.1 % of full scale outside windows of
// +-1 us around the discontinuities (input edges, source corners and the
// circuit's own mode events, where a node such as a switching node jumps);
// the deviation inside them is reported too.
//
// G13a.4: the same circuits with ngspice's exponential diodes: the model
// error of the fit, reported per diode current range, no pass limit.
#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"
#include "analog/pwl_export.hpp"
#include "sim/ngspice_runtime.hpp"
#include "test_support.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace simnodus::analog;
using simnodus::sim::NgspiceLocation;
using simnodus::sim::NgspiceSession;

namespace {

std::unique_ptr<NgspiceSession> session;
std::string dump_dir;

struct Edge {
    double t;
    std::string input; // lowercase element name
    double value;
};

struct Case {
    std::string name;
    std::vector<std::string> deck; // first line is the title; inputs are "external" V sources
    double stop = 1e-3;
    double max_step = 1e-6;
    std::vector<Edge> edges;
    std::vector<double> corners;      // source corners (discontinuities besides the edges)
    std::vector<std::string> vectors; // compared
    std::string diode_current;        // a 0 V source in series with the diode (G13a.4), or empty
};

struct Series {
    std::vector<double> t;
    std::map<std::string, std::vector<double>> v;
    // The engine's mode events with, per compared vector, the jump across
    // the event and the rate right after it.
    struct Mark {
        double t = 0.0;
        std::vector<double> jump;
        std::vector<double> rate;
    };
    std::vector<Mark> marks;
    double wall = 0.0;
};

// A mode event is a discontinuity of a vector when the vector jumps across
// it, or when it moves right after it at a rate that would cross its whole
// full scale within the window width (a jump carried by a fast mode, as the
// switching node of a buck when its diode turns off: 9 V in a fraction of a
// nanosecond). A change of diode segment alone is continuous: no window.
std::vector<double> discontinuities(const Series& s, const std::vector<double>& scale)
{
    std::vector<double> out;
    for (const auto& m : s.marks) {
        for (std::size_t i = 0; i < scale.size(); ++i) {
            if (m.jump[i] > 1e-3 * scale[i] || m.rate[i] * 1e-6 > scale[i]) {
                out.push_back(m.t);
                break;
            }
        }
    }
    return out;
}

double full_scale(const std::vector<double>& a, const std::vector<double>& b)
{
    double scale = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        scale = std::max({scale, std::fabs(a[i]), std::fabs(b[i])});
    }
    return scale;
}

// Input waveforms for ngspice: steps as 1 ns ramps.
std::map<std::string, std::vector<std::pair<double, double>>> waves_of(const Circuit& c, const Case& k)
{
    std::map<std::string, std::vector<std::pair<double, double>>> waves;
    for (const auto& in : c.inputs) {
        double value = in.initial;
        std::vector<std::pair<double, double>> w{{0.0, value}};
        for (const auto& e : k.edges) {
            if (e.input == in.name) {
                w.emplace_back(e.t, value);
                w.emplace_back(e.t + 1e-9, e.value);
                value = e.value;
            }
        }
        w.emplace_back(k.stop * 1.01, value);
        waves[in.name] = w;
    }
    return waves;
}

std::vector<std::string> tokens(const std::string& line)
{
    std::istringstream s(line);
    std::vector<std::string> out;
    std::string t;
    while (s >> t) {
        out.push_back(t);
    }
    return out;
}

std::string num(double v)
{
    char b[40];
    std::snprintf(b, sizeof b, "%.17g", v);
    return b;
}

// The case deck as written (exponential diodes) with the inputs as PWL.
std::vector<std::string> original_deck(const Case& k, const ExportOptions& x)
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < k.deck.size(); ++i) {
        const auto& line = k.deck[i];
        const auto t = tokens(line);
        if (i > 0 && !t.empty() && x.input_waves.count(lower(t[0])) != 0) {
            std::string l = t[0] + " " + t[1] + " " + t[2] + " PWL(";
            bool first = true;
            for (const auto& [tt, v] : x.input_waves.at(lower(t[0]))) {
                l += (first ? "" : " ") + num(tt) + " " + num(v);
                first = false;
            }
            out.push_back(l + ")");
        } else {
            out.push_back(line);
        }
    }
    out.push_back(".options method=" + x.method + " reltol=" + num(x.reltol) + " vntol=" + num(x.vntol)
                  + " abstol=" + num(x.abstol));
    out.push_back(".tran " + num(x.step) + " " + num(x.stop) + " 0 " + num(x.max_step) + " uic");
    out.push_back(".end");
    return out;
}

bool run_ngspice(const std::vector<std::string>& lines, const std::vector<std::string>& names, Series& out)
{
    const auto begin = std::chrono::steady_clock::now();
    if (!session->load_circuit(lines) || !session->command("run")) {
        for (const auto& l : session->take_output()) {
            std::printf("    ngspice: %s\n", l.c_str());
        }
        return false;
    }
    out.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    out.t = session->vector("time");
    for (const auto& n : names) {
        out.v[n] = session->vector(n);
    }
    session->command("destroy all");
    session->command("remcirc");
    session->take_output();
    return !out.t.empty();
}

// The engine read at the given time points, inputs changed at the edges.
bool run_engine(const Circuit& circuit, const Case& k, const std::vector<double>& times,
                const std::vector<std::string>& names, Series& out, std::string& error)
{
    EngineOptions o;
    auto e = std::make_unique<EventEngine>(circuit, o);
    std::vector<int> index;
    for (const auto& n : names) {
        index.push_back(e->circuit().find_unknown(n));
        if (index.back() < 0) {
            error = "no vector " + n;
            return false;
        }
        out.v[n].reserve(times.size());
    }
    // Event samples come in pairs: before and after the event.
    Eigen::VectorXd before;
    bool pending = false;
    e->set_sink([&](double t, const Eigen::VectorXd& x, bool event) {
        if (!event) {
            return;
        }
        if (!pending) {
            before = x;
            pending = true;
            return;
        }
        pending = false;
        Series::Mark m;
        m.t = t;
        for (const int i : index) {
            m.jump.push_back(std::fabs(x(i) - before(i)));
            m.rate.push_back(std::fabs(e->slope(i)));
        }
        out.marks.push_back(std::move(m));
    });
    const auto begin = std::chrono::steady_clock::now();
    if (!e->start()) {
        error = e->error();
        return false;
    }
    std::size_t edge = 0;
    for (const double t : times) {
        while (edge < k.edges.size() && k.edges[edge].t <= t) {
            const double te = k.edges[edge].t;
            if (e->advance(te).kind != EventEngine::Stop::Kind::reached) {
                error = e->error();
                return false;
            }
            std::vector<std::pair<int, double>> changes;
            while (edge < k.edges.size() && k.edges[edge].t == te) {
                changes.emplace_back(e->circuit().find_input(k.edges[edge].input), k.edges[edge].value);
                ++edge;
            }
            if (!e->set_inputs(changes)) {
                error = e->error();
                return false;
            }
        }
        if (e->advance(t).kind != EventEngine::Stop::Kind::reached) {
            error = e->error();
            return false;
        }
        for (std::size_t i = 0; i < names.size(); ++i) {
            out.v[names[i]].push_back(e->value(index[i]));
        }
    }
    out.t = times;
    out.wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    return true;
}

bool in_window(const Case& k, const std::vector<double>& events, double t)
{
    const auto at = std::lower_bound(events.begin(), events.end(), t - 1e-6);
    if (at != events.end() && *at <= t + 1e-6) {
        return true;
    }
    for (const auto& e : k.edges) {
        if (std::fabs(t - e.t) <= 1e-6) {
            return true;
        }
    }
    for (const double c : k.corners) {
        if (std::fabs(t - c) <= 1e-6) {
            return true;
        }
    }
    return false;
}

void run_case(const Case& k)
{
    REQUIRE(session != nullptr);
    const auto circuit = Circuit::compile(read_deck(k.deck));
    if (!circuit.supported()) {
        for (const auto& u : circuit.unsupported) {
            std::printf("    unsupported %s: %s\n", u.element.c_str(), u.reason.c_str());
        }
    }
    REQUIRE(circuit.supported());
    ExportOptions x;
    x.stop = k.stop;
    x.step = k.max_step;
    x.max_step = k.max_step;
    x.input_waves = waves_of(circuit, k);
    REQUIRE(x.max_step <= k.stop / 1000.0);

    // G13a.3: the same model.
    std::vector<std::string> names = k.vectors;
    if (!k.diode_current.empty() && std::find(names.begin(), names.end(), k.diode_current) == names.end()) {
        names.push_back(k.diode_current);
    }
    Series ng;
    REQUIRE(run_ngspice(export_pwl_deck(circuit, x), names, ng));
    Series en;
    std::string error;
    if (!run_engine(circuit, k, ng.t, names, en, error)) {
        simnodus::test::fail(__FILE__, __LINE__, "engine: " + error);
        return;
    }
    std::vector<double> scales;
    for (const auto& n : names) {
        REQUIRE(en.v[n].size() == ng.v[n].size());
        scales.push_back(full_scale(en.v[n], ng.v[n]));
    }
    const auto events = discontinuities(en, scales);
    std::printf("  %s: %zu ngspice points in %.3f s, the engine at them in %.3f s; %zu mode events, %zu of them "
                "discontinuities\n",
                k.name.c_str(), ng.t.size(), ng.wall, en.wall, en.marks.size(), events.size());
    // A fourth argument names a folder for both series as CSV (for plots).
    if (!dump_dir.empty()) {
        std::string base = k.name;
        std::replace(base.begin(), base.end(), ' ', '_');
        std::ofstream f(dump_dir + "/" + base + ".csv");
        f.precision(12);
        f << "t";
        for (const auto& n : names) {
            f << ",engine " << n << ",ngspice " << n;
        }
        f << '\n';
        for (std::size_t i = 0; i < ng.t.size(); ++i) {
            f << ng.t[i];
            for (const auto& n : names) {
                f << "," << en.v[n][i] << "," << ng.v[n][i];
            }
            f << '\n';
        }
    }
    std::size_t windowed = 0;
    for (const double t : ng.t) {
        windowed += in_window(k, events, t) ? 1 : 0;
    }
    std::printf("    %.1f %% of the points inside windows\n", 100.0 * static_cast<double>(windowed) / static_cast<double>(ng.t.size()));
    for (const auto& n : k.vectors) {
        const auto& a = en.v[n];
        const auto& b = ng.v[n];
        REQUIRE(a.size() == b.size());
        const double scale = full_scale(a, b);
        double outside = 0.0;
        double inside = 0.0;
        double when = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            const double d = std::fabs(a[i] - b[i]);
            if (in_window(k, events, ng.t[i])) {
                inside = std::max(inside, d);
            } else if (d > outside) {
                outside = d;
                when = ng.t[i];
            }
        }
        const double limit = 1e-3 * scale;
        std::printf("    %-18s full scale %-10.4g outside windows %.3g (%.4f %%, at %.6g s), inside %.3g (%.3f %%)%s\n",
                    n.c_str(), scale, outside, 100.0 * outside / scale, when, inside, 100.0 * inside / scale,
                    outside <= limit ? "" : "  FAIL");
        CHECK(outside <= limit);
    }

    // G13a.4: the model error against the exponential diode.
    if (k.diode_current.empty()) {
        return;
    }
    Series ex;
    REQUIRE(run_ngspice(original_deck(k, x), names, ex));
    Series en2;
    REQUIRE(run_engine(circuit, k, ex.t, names, en2, error));
    std::vector<double> scales2;
    for (const auto& n : names) {
        REQUIRE(en2.v[n].size() == ex.v[n].size());
        scales2.push_back(full_scale(en2.v[n], ex.v[n]));
    }
    const auto events2 = discontinuities(en2, scales2);
    struct Range {
        const char* label;
        double lo;
        double hi;
        double dv = 0.0;   // worst voltage difference over the compared vectors
        double di = 0.0;   // worst relative current difference (from 1 uA)
        double da = 0.0;   // worst absolute current difference
        int points = 0;
    };
    std::vector<Range> ranges = {{"|i| < 1 uA", 0.0, 1e-6},      {"1 uA - 10 uA", 1e-6, 1e-5},
                                 {"10 uA - 1 mA", 1e-5, 1e-3},    {"1 mA - 10 mA", 1e-3, 1e-2},
                                 {"10 mA - 100 mA", 1e-2, 1e-1}, {">= 100 mA", 1e-1, 1e300}};
    const auto& iex = ex.v[k.diode_current];
    const auto& ien = en2.v[k.diode_current];
    for (std::size_t p = 0; p < ex.t.size(); ++p) {
        if (in_window(k, events2, ex.t[p])) {
            continue;
        }
        const double i = std::fabs(iex[p]);
        for (auto& r : ranges) {
            if (i >= r.lo && i < r.hi) {
                ++r.points;
                for (const auto& n : k.vectors) {
                    if (n.find('#') == std::string::npos) {
                        r.dv = std::max(r.dv, std::fabs(en2.v[n][p] - ex.v[n][p]));
                    }
                }
                r.da = std::max(r.da, std::fabs(ien[p] - iex[p]));
                if (i >= 1e-6) {
                    r.di = std::max(r.di, std::fabs(ien[p] - iex[p]) / i);
                }
            }
        }
    }
    std::printf("    model error against the exponential diode (G13a.4), outside the windows:\n");
    for (const auto& r : ranges) {
        if (r.points > 0) {
            std::printf("      %-15s %7d points: node voltages within %.3g V, diode current within %.3g A",
                        r.label, r.points, r.dv, r.da);
            if (r.lo >= 1e-6) {
                std::printf(" (%.1f %%)", 100.0 * r.di);
            }
            std::printf("\n");
        }
    }
}

std::vector<Edge> pwm_edges(const std::vector<std::string>& inputs, double period, double duty, double stop,
                            bool complementary)
{
    std::vector<Edge> edges;
    for (double t0 = 0.0; t0 < stop - 1e-15; t0 += period) {
        if (t0 > 0.0) {
            edges.push_back({t0, inputs[0], 1.0});
            if (complementary) {
                edges.push_back({t0, inputs[1], 0.0});
            }
        }
        edges.push_back({t0 + duty * period, inputs[0], 0.0});
        if (complementary) {
            edges.push_back({t0 + duty * period, inputs[1], 1.0});
        }
    }
    return edges;
}

} // namespace

TEST_CASE("analog-ngspice: RC with PULSE (G13a.3)")
{
    Case k;
    k.name = "RC with PULSE";
    k.deck = {"rc pulse", "V1 in 0 PULSE(0 3.3 100u 1u 1u 500u 1m)", "R1 in out 1k", "C1 out 0 1u"};
    k.stop = 3e-3;
    k.max_step = 1e-6;
    for (int p = 0; p < 3; ++p) {
        for (const double c : {100e-6, 101e-6, 601e-6, 602e-6}) {
            k.corners.push_back(c + p * 1e-3);
        }
    }
    k.vectors = {"out", "v1#branch"};
    run_case(k);
}

TEST_CASE("analog-ngspice: half-wave rectifier with the PWL diode (G13a.3, G13a.4)")
{
    Case k;
    k.name = "rectifier";
    k.deck = {"rectifier", "V1 in 0 SIN(0 5 50)", "Vmd in a DC 0", "D1 a out dmod", "C1 out 0 100u", "R1 out 0 1k",
              ".model dmod D(IS=7.02767n N=1.80488 RS=0.0341512)"};
    k.stop = 60e-3;
    k.max_step = 10e-6;
    k.vectors = {"out"};
    k.diode_current = "vmd#branch";
    run_case(k);
}

TEST_CASE("analog-ngspice: synchronous buck (G13a.3)")
{
    Case k;
    k.name = "synchronous buck";
    k.deck = {"buck sync",
              "Vin vin 0 DC 12",
              "Vc1 c1 0 DC 1 external",
              "Vc2 c2 0 DC 0 external",
              "S1 vin sw c1 0 swm",
              "S2 sw 0 c2 0 swm",
              "L1 sw out 100u",
              "C1 out 0 100u",
              "RL out 0 5",
              ".model swm SW(VT=0.5 VH=0 RON=0.05 ROFF=1e6)"};
    k.stop = 2e-3;
    k.max_step = 50e-9;
    k.edges = pwm_edges({"vc1", "vc2"}, 10e-6, 0.5, k.stop, true);
    k.vectors = {"out", "l1#branch", "sw"};
    run_case(k);
}

TEST_CASE("analog-ngspice: buck with the PWL diode (G13a.3, G13a.4)")
{
    Case k;
    k.name = "buck with diode";
    k.deck = {"buck diode",
              "Vin vin 0 DC 12",
              "Vc1 c1 0 DC 1 external",
              "S1 vin sw c1 0 swm",
              "Vmd 0 dn DC 0",
              "D1 dn sw dmod",
              "L1 sw out 100u",
              "C1 out 0 100u",
              "RL out 0 5",
              ".model swm SW(VT=0.5 VH=0 RON=0.05 ROFF=1e6)",
              ".model dmod D(IS=1e-14 N=1)"};
    k.stop = 2e-3;
    k.max_step = 50e-9;
    k.edges = pwm_edges({"vc1"}, 10e-6, 0.5, k.stop, false);
    k.vectors = {"out", "l1#branch", "sw"};
    k.diode_current = "vmd#branch";
    run_case(k);
}

TEST_CASE("analog-ngspice: a switch opening an inductor's path onto a freewheeling diode (G13a.2, G13a.3)")
{
    Case k;
    k.name = "freewheel";
    k.deck = {"freewheel",
              "V1 in 0 DC 10",
              "Vc c 0 DC 1 external",
              "S1 in sw c 0 swm",
              "L1 sw out 1m",
              "R1 out 0 10",
              "Vmd 0 dn DC 0",
              "D1 dn sw dmod",
              ".model swm SW(VT=0.5 VH=0 RON=0.01 ROFF=1e9)",
              ".model dmod D(IS=1e-14 N=1)"};
    k.stop = 3e-3;
    k.max_step = 1e-6;
    k.edges = {{1e-3, "vc", 0.0}};
    k.vectors = {"sw", "out", "l1#branch"};
    k.diode_current = "vmd#branch";
    run_case(k);
}

TEST_CASE("analog-ngspice: a saturating op-amp (G13a.3)")
{
    Case k;
    k.name = "saturating op-amp";
    k.deck = {"opamp",
              "V1 in 0 SIN(0 2 1k)",
              "R1 n 0 1k",
              "R2 n o 9k",
              "B1 x 0 V=max(-12,min(12,1e5*(V(in)-V(n))))",
              "Ro x o 100",
              "Co o 0 10n"};
    k.stop = 3e-3;
    k.max_step = 0.5e-6;
    k.vectors = {"o", "x"};
    run_case(k);
}

TEST_CASE("analog-ngspice: the potentiometer with control changes (G13a.3)")
{
    Case k;
    k.name = "potentiometer";
    k.deck = {"potentiometer",
              "V_BT1 int_BT1 0 DC 9",
              "R_int_BT1 int_BT1 n1 0.1",
              "B_a_RV1 n1 w I=V(n1,w)/(10000*max(V(ctl_RV1),0.001))",
              "B_b_RV1 w 0 I=V(w,0)/(10000*max(1-V(ctl_RV1),0.001))",
              "C1 w 0 1u",
              "R_VM1 w 0 1e9",
              "V_ctl_RV1 ctl_RV1 0 DC 0.5 external"};
    k.stop = 5e-3;
    k.max_step = 1e-6;
    k.edges = {{1e-3, "v_ctl_rv1", 0.2}, {2e-3, "v_ctl_rv1", 0.9}, {3e-3, "v_ctl_rv1", 0.0}, {4e-3, "v_ctl_rv1", 1.0}};
    k.vectors = {"w", "v_bt1#branch"};
    run_case(k);
}

TEST_CASE("analog-ngspice: a pin driver with edges into an LED and an RC (G13a.3, G13a.4)")
{
    Case k;
    k.name = "pin driver";
    // As the session writes it (example 10): conductance and current of the
    // driver are inputs; 25 ohm output resistance at 3.3 V.
    k.deck = {"pin driver",
              "R_U1_pa0 PA0 0 100Meg",
              "B_U1_pa0 0 PA0 I=V(ext_U1_pa0_i)-V(ext_U1_pa0_g)*(V(PA0)-V(0))",
              "R_R1 N038 PA0 330",
              "V_meas_LED1 N038 a_LED1 DC 0",
              "D_LED1 a_LED1 0 LED_red",
              "R_R2 RC PA0 10000",
              "C_C1 RC 0 1e-07 IC=0",
              "V_ext_U1_pa0_i ext_U1_pa0_i 0 DC 0 external",
              "V_ext_U1_pa0_g ext_U1_pa0_g 0 DC 0 external",
              ".model LED_red D(IS=1.2e-18 N=2 RS=5 BV=5 IBV=10u)"};
    k.stop = 5e-3;
    k.max_step = 1e-6;
    const double g = 1.0 / 25.0;
    k.edges = {{0.5e-3, "v_ext_u1_pa0_g", g}, {0.5e-3, "v_ext_u1_pa0_i", 3.3 * g},
               {2.0e-3, "v_ext_u1_pa0_i", 0.0},  {3.0e-3, "v_ext_u1_pa0_i", 3.3 * g},
               {3.5e-3, "v_ext_u1_pa0_g", 0.0},  {3.5e-3, "v_ext_u1_pa0_i", 0.0}};
    k.vectors = {"pa0", "rc", "v_meas_led1#branch"};
    k.diode_current = "v_meas_led1#branch";
    run_case(k);
}

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::printf("usage: analog_ngspice_tests <ngspice-library> <scripts-dir> [filter] [csv-folder]\n");
        return 2;
    }
    std::setvbuf(stdout, nullptr, _IONBF, 0); // the log survives a crash
    const NgspiceLocation location{argv[1], argv[2]};
    std::string error;
    session = NgspiceSession::open(location, error);
    if (!session) {
        std::printf("ngspice: %s\n", error.c_str());
        return 1;
    }
    if (argc > 4) {
        dump_dir = argv[4];
    }
    const int result = simnodus::test::run_all(argc > 3 ? argv[3] : "");
    session.reset();
    return result;
}
