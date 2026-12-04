// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Transistors on SimNodus's event engine against ngspice (experiment E-14
// phase 2, SN-322, gate G14b; docs/experiments/E-14-plan.md). The models
// are the library's own (resources/library/models/basic_models.lib) and the
// references come from the ngspice SimNodus ships, run in these tests, so
// neither can drift from what the application runs.
//
// G14b.1 bipolar DC and G14b.2 MOSFET DC. The examples measure the rest:
// G14b.3 switching (04, 74 and 80) and G14b.4 the common-emitter amplifier
// (81) with tools/compare_engines.py; G14b.5 with the soak of example 74 in
// session_events_tests.cpp and the speed with the baseline script.
#include "test_support.hpp"

#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"
#include "engine_fixture.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace simnodus;
using analog::EventEngine;

namespace {

constexpr double kPi = 3.14159265358979323846;

std::string lower_text(std::string s)
{
    for (auto& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

// A model of basic_models.lib as one line, renamed.
std::string library_model(const std::string& name, const std::string& type, const std::string& as)
{
    std::ifstream in(std::string(SIMNODUS_TEST_LIBRARY_DIR) + "/models/basic_models.lib");
    std::string line;
    std::string found;
    bool reading = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (reading) {
            if (!line.empty() && line[0] == '+') {
                found += " " + line.substr(1);
                continue;
            }
            break;
        }
        const auto key = lower_text(".model " + name + " " + type + "(");
        if (lower_text(line).rfind(key, 0) == 0) {
            found = ".model " + as + " " + type + line.substr(key.size() - 1);
            reading = true;
        }
    }
    REQUIRE(!found.empty());
    return found;
}

std::string num(double v)
{
    char b[40];
    std::snprintf(b, sizeof b, "%.12g", v);
    return b;
}

// The same deck on ngspice (operating points after "alter") and on the
// engine (inputs, then a settling time).
class DcPair {
public:
    // Lines without a title; `inputs` are the sources swept (DC 0, made
    // "external" for the engine).
    DcPair(const std::vector<std::string>& lines, const std::vector<std::string>& inputs)
        : inputs_(inputs)
    {
        std::vector<std::string> ng{"dc pair"};
        std::vector<std::string> en{"dc pair"};
        for (const auto& l : lines) {
            ng.push_back(l);
            bool input = false;
            for (const auto& i : inputs) {
                input = input || lower_text(l).rfind(lower_text(i) + " ", 0) == 0;
            }
            en.push_back(input ? l + " external" : l);
        }
        ng.push_back(".options gmin=1e-12");
        ng.push_back(".end");
        auto* s = test::engine();
        REQUIRE(s != nullptr);
        REQUIRE(s->load_circuit(ng));
        engine_ = std::make_unique<EventEngine>(analog::Circuit::compile(analog::read_deck(en)));
        if (!engine_->ok()) {
            std::printf("  engine: %s\n", engine_->error().c_str());
        }
        REQUIRE(engine_->ok());
        REQUIRE(engine_->start());
    }
    ~DcPair()
    {
        auto* s = test::engine();
        s->command("destroy all");
        s->command("remcirc");
        s->take_output();
    }
    // Sets the inputs on both, solves; false if either failed.
    bool set(const std::vector<double>& values, double settle = 5e-3)
    {
        auto* s = test::engine();
        std::vector<std::pair<int, double>> changes;
        for (std::size_t k = 0; k < inputs_.size(); ++k) {
            if (!s->command("alter " + lower_text(inputs_[k]) + " = " + num(values[k]))) {
                return false;
            }
            changes.emplace_back(engine_->circuit().find_input(inputs_[k]), values[k]);
        }
        if (!s->command("op")) {
            return false;
        }
        if (!engine_->set_inputs(changes)) {
            std::printf("  engine: %s\n", engine_->error().c_str());
            return false;
        }
        t_ += settle;
        if (engine_->advance(t_).kind != EventEngine::Stop::Kind::reached) {
            std::printf("  engine: %s\n", engine_->error().c_str());
            return false;
        }
        return true;
    }
    double ngspice(const std::string& vector) const
    {
        const auto v = test::engine()->vector(vector);
        return v.empty() ? std::nan("") : v.back();
    }
    double engine(const std::string& vector) const
    {
        const int k = engine_->circuit().find_unknown(lower_text(vector));
        return k < 0 ? std::nan("") : engine_->value(k);
    }
    const EventEngine& events() const { return *engine_; }

private:
    std::vector<std::string> inputs_;
    std::unique_ptr<EventEngine> engine_;
    double t_ = 0.0;
};

struct Bipolar {
    const char* name;
    const char* type;
    double ikf;
};

} // namespace

TEST_CASE("transistors: bipolar DC against ngspice (G14b.1)")
{
    const std::vector<Bipolar> parts{{"Generic", "NPN", 0.28}, {"2N2222A", "NPN", 0.3}, {"2N3904", "NPN", 0.066},
                                     {"BC547B", "NPN", 0.1},   {"Generic", "PNP", 0.65}, {"2N2907A", "PNP", 0.3},
                                     {"2N3906", "PNP", 0.08},  {"BC557B", "PNP", 0.1}};
    std::printf("  %-8s %-4s %12s %12s %12s %8s\n", "model", "type", "cutoff (A)", "sat dVce (V)", "active dIc", "points");
    for (const auto& part : parts) {
        const double s = std::string(part.type) == "NPN" ? 1.0 : -1.0;
        const auto model = library_model(part.name, part.type, "QM");
        // Cutoff: the base through 10 kohm at 0 and 0.3 V (at 0.4 V the
        // Generic PNP, IS = 650 fA, already conducts 3 uA on ngspice).
        double cutoff = 0.0;
        {
            DcPair p({"VB bb 0 DC 0", "RBB bb b 10k", "Q1 c b 0 QM", "VCE cc 0 DC 0", "VM cc c DC 0", model},
                     {"VB", "VCE"});
            for (const double vb : {0.0, 0.3}) {
                for (const double vce : {1.0, 5.0, 10.0}) {
                    REQUIRE(p.set({s * vb, s * vce}));
                    cutoff = std::max({cutoff, std::fabs(p.engine("vm#branch") - p.ngspice("vm#branch")),
                                       std::fabs(p.engine("vm#branch"))});
                }
            }
        }
        // Saturation at a forced beta of 10: Ic of 1 mA, 10 mA and IKF/4
        // from 5 V through a resistor.
        double saturation = 0.0;
        {
            for (const double ic : {1e-3, 10e-3, part.ikf / 4.0}) {
                // Ib = Ic / 10 at 1 mA per volt.
                const double rc = (5.0 - 0.2) / ic;
                DcPair q({"VCTL ctl 0 DC 0", s > 0 ? "G1 0 b ctl 0 1e-3" : "G1 b 0 ctl 0 1e-3", "Q1 c b 0 QM",
                          "VCC cc 0 DC " + num(5.0 * s), "RC cc c " + num(rc), model},
                         {"VCTL"});
                REQUIRE(q.set({ic / 10.0 / 1e-3}));
                const double dv = std::fabs(q.engine("c") - q.ngspice("c"));
                saturation = std::max(saturation, dv);
                if (dv > 0.1) {
                    std::printf("    %s %s saturation at %g A: Vce %.4g V on the engine, %.4g V on ngspice\n", part.name,
                                part.type, ic, q.engine("c"), q.ngspice("c"));
                }
            }
        }
        // Active: base currents a factor of two apart, Ic from 10 uA to
        // IKF/4 on ngspice, Vce 1, 2, 5 and 10 V.
        double active = 0.0;
        int points = 0;
        {
            DcPair p({"VCTL ctl 0 DC 0", s > 0 ? "G1 0 b ctl 0 1e-6" : "G1 b 0 ctl 0 1e-6", "Q1 c b 0 QM",
                      "VCE cc 0 DC 0", "VM cc c DC 0", model},
                     {"VCTL", "VCE"});
            for (const double vce : {1.0, 2.0, 5.0, 10.0}) {
                for (double ib = 1e-8; ib < 0.1; ib *= 2.0) {
                    REQUIRE(p.set({ib / 1e-6, s * vce}));
                    const double ng = s * p.ngspice("vm#branch");
                    if (ng < 10e-6) {
                        continue;
                    }
                    if (ng > part.ikf / 4.0) {
                        break;
                    }
                    const double en = s * p.engine("vm#branch");
                    const double rel = std::fabs(en - ng) / ng;
                    if (rel > active) {
                        active = rel;
                    }
                    if (rel > 0.10) {
                        std::printf("    %s %s active at Vce %g V, Ib %.3g A: Ic %.5g A on the engine, %.5g A on ngspice\n",
                                    part.name, part.type, vce, ib, en, ng);
                    }
                    ++points;
                }
            }
        }
        std::printf("  %-8s %-4s %12.3g %12.4f %11.2f%% %8d\n", part.name, part.type, cutoff, saturation, 100.0 * active,
                    points);
        CHECK(cutoff < 1e-6);
        CHECK(saturation <= 0.1);
        CHECK(active <= 0.10);
        CHECK(points >= 30);
    }
}

namespace {

struct Mos {
    const char* name;
    const char* type;
    double vto;  // magnitude
    double load; // drain current for the on-resistance (A)
};

} // namespace

TEST_CASE("transistors: MOSFET DC against ngspice (G14b.2)")
{
    const std::vector<Mos> parts{{"Generic", "NMOS", 2.1, 0.1},  {"2N7000", "NMOS", 2.1, 0.1},
                                 {"BS170", "NMOS", 2.0, 0.1},    {"IRF540N", "NMOS", 3.0, 2.0},
                                 {"IRLZ44N", "NMOS", 1.5, 2.0},  {"Generic", "PMOS", 2.0, 0.1},
                                 {"BS250", "PMOS", 2.0, 0.05},   {"IRF9540N", "PMOS", 3.0, 2.0}};
    std::printf("  %-8s %-4s %16s %8s   on-resistance at 3.3 / 5 / 10 V (engine against ngspice)\n", "model", "type",
                "worst dId/full", "points");
    for (const auto& part : parts) {
        const double s = std::string(part.type) == "NMOS" ? 1.0 : -1.0;
        const auto model = library_model(part.name, part.type, "MM");
        // Output curves: Vgs from VTO to 10 V in 0.25 V steps (on the
        // mesh's knots and between them), Vds from 0 to 12 V in 0.5 V steps;
        // the error against each curve's full scale.
        double worst = 0.0;
        int points = 0;
        {
            DcPair p({"VGS g 0 DC 0", "VDS dd 0 DC 0", "VM dd d DC 0", "M1 d g 0 0 MM", model}, {"VGS", "VDS"});
            for (double vgs = part.vto; vgs <= 10.0 + 1e-9; vgs += 0.25) {
                std::vector<double> ng;
                std::vector<double> en;
                for (double vds = 0.0; vds <= 12.0 + 1e-9; vds += 0.5) {
                    REQUIRE(p.set({s * vgs, s * vds}));
                    ng.push_back(s * p.ngspice("vm#branch"));
                    en.push_back(s * p.engine("vm#branch"));
                }
                double full = 0.0;
                for (const double v : ng) {
                    full = std::max(full, std::fabs(v));
                }
                for (std::size_t k = 0; k < ng.size(); ++k) {
                    const double err = std::fabs(en[k] - ng[k]) / std::max(full, 1e-12);
                    if (err > 0.05) {
                        std::printf("    %s %s at Vgs %g V, Vds %g V: Id %.5g A on the engine, %.5g A on ngspice "
                                    "(full scale %.4g A)\n",
                                    part.name, part.type, vgs, 0.5 * static_cast<double>(k), en[k], ng[k], full);
                    }
                    worst = std::max(worst, err);
                    ++points;
                }
            }
        }
        // On-resistance: a load from 12 V for the part's current, the gate
        // at the drives of the examples (where the channel is in its linear
        // region at that current).
        std::string on;
        double worst_on = 0.0;
        for (const double drive : {3.3, 5.0, 10.0}) {
            const double rl = 12.0 / part.load;
            DcPair q({"VGS g 0 DC 0", "VDD dd 0 DC " + num(12.0 * s), "RL dd d " + num(rl), "M1 d g 0 0 MM", model},
                     {"VGS"});
            REQUIRE(q.set({s * drive}));
            const double vng = s * q.ngspice("d");
            const double ven = s * q.engine("d");
            char text[64];
            if (drive - part.vto <= vng) {
                std::snprintf(text, sizeof text, "  (saturated)");
                on += text;
                continue;
            }
            const double rng = vng / ((12.0 - vng) / rl);
            const double ren = ven / ((12.0 - ven) / rl);
            const double err = std::fabs(ren - rng) / rng;
            worst_on = std::max(worst_on, err);
            std::snprintf(text, sizeof text, "  %.4g/%.4g ohm", ren, rng);
            on += text;
        }
        std::printf("  %-8s %-4s %15.2f%% %8d %s\n", part.name, part.type, 100.0 * worst, points, on.c_str());
        CHECK(worst <= 0.05);
        CHECK(worst_on <= 0.05);
    }
}
