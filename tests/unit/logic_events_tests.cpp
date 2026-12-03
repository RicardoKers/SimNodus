// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Logic parts on SimNodus's event engine (experiment E-14 phase 1, SN-321,
// gate G14a): the logic kinds of src/devices/logic.cpp, and every covered
// part's event model against its SPICE model, which these tests run on the
// ngspice SimNodus ships, so the references cannot drift from the models.
#include "test_support.hpp"

#include "circuit_builder.hpp"
#include "devices/logic.hpp"
#include "engine_fixture.hpp"
#include "io/project_file.hpp"
#include "sim/simulation_session.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace simnodus;
using namespace std::chrono_literals;

namespace {

library::ComponentLibrary& logic_library()
{
    static library::ComponentLibrary library = [] {
        library::ComponentLibrary l;
        l.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
        return l;
    }();
    return library;
}

std::unique_ptr<devices::LogicDevice> logic(const std::string& kind, const std::vector<std::string>& pins,
    const std::vector<std::string>& outputs, std::uint64_t delay_ns = 7)
{
    std::string error;
    auto device = devices::make_logic_device(kind, pins, outputs, {}, {{"@delay_ns", std::to_string(delay_ns)}}, error);
    if (!device) {
        std::printf("  %s: %s\n", kind.c_str(), error.c_str());
    }
    return device;
}

bool high(const devices::Device& d, std::size_t pin)
{
    const auto o = d.output(pin);
    return o.driven && o.high;
}

// A run of `seconds` on `engine` (speed 0); the samples of `vectors`.
std::map<std::string, std::vector<sim::Sample>> run(const model::Schematic& schematic,
    const std::vector<std::string>& vectors, sim::AnalogEngine engine, double seconds, bool* on_events = nullptr,
    std::string* note = nullptr)
{
    sim::RunRequest request;
    request.schematic = schematic;
    request.library = &logic_library();
    request.vectors = vectors;
    request.analog_engine = engine;
    std::string error;
    REQUIRE(sim::build_mcu_requests(request.schematic, logic_library(), {}, request.mcus, error));
    sim::SimulationSession session;
    const bool started = session.start(request, error);
    if (!started) {
        std::printf("  start: %s\n", error.c_str());
        for (const auto& d : session.diagnostics()) {
            std::printf("    %s: %s\n", d.code.c_str(), d.message.c_str());
        }
    }
    REQUIRE(started);
    if (on_events) {
        *on_events = session.status().events_engine;
    }
    if (note) {
        for (const auto& d : session.diagnostics()) {
            if (d.code == "analog-engine") {
                *note = d.message;
            }
        }
    }
    const auto begin = std::chrono::steady_clock::now();
    while (session.status().sim_time < seconds) {
        if (!session.active()) {
            std::printf("  stopped at %g s: %s\n", session.status().sim_time, session.status().message.c_str());
        }
        REQUIRE(session.active());
        REQUIRE(std::chrono::steady_clock::now() - begin < 300s);
        std::this_thread::sleep_for(2ms);
    }
    session.stop();
    std::map<std::string, std::vector<sim::Sample>> out;
    for (const auto& v : vectors) {
        out[v] = session.samples(v);
    }
    return out;
}

// The value at time t: the last sample at or before it.
double at(const std::vector<sim::Sample>& samples, double t)
{
    double v = std::nan("");
    for (const auto& s : samples) {
        if (s.time > t) {
            break;
        }
        v = s.value;
    }
    return v;
}

// The first time after `from` the samples cross `level` upwards (rising) or
// downwards, interpolated between the points around it; NaN if none.
double crossing(const std::vector<sim::Sample>& samples, double level, bool rising, double from)
{
    for (std::size_t i = 1; i < samples.size(); ++i) {
        const auto& a = samples[i - 1];
        const auto& b = samples[i];
        if (a.time < from) {
            continue;
        }
        const bool crossed = rising ? a.value < level && b.value >= level : a.value > level && b.value <= level;
        if (crossed) {
            return b.time == a.time ? b.time : a.time + (level - a.value) * (b.time - a.time) / (b.value - a.value);
        }
    }
    return std::nan("");
}

void set_interactive(model::Schematic& s, double max_step)
{
    auto settings = s.settings();
    settings.mode = model::SimulationMode::Interactive;
    settings.speed = 0.0;
    settings.max_step = max_step;
    s.set_settings(settings);
}

// A 0/5 V pulse source on `net` with 1 ns edges: its period `periods` x T,
// high for `duty` of it from the start of each period (inverted: low).
void pulse(test::CircuitBuilder& b, const std::string& net, double T, double periods, double duty,
    bool inverted = false)
{
    char f[64];
    char d[64];
    std::snprintf(f, sizeof f, "%.6f", 1.0 / (periods * T));
    std::snprintf(d, sizeof d, "%.6f", duty * 100.0);
    b.add("vpulse", {{"+", net}, {"-", "0"}},
        {{"f", f}, {"duty", d}, {"rise", "1n"}, {"Vlow", inverted ? "5" : "0"}, {"Vhigh", inverted ? "0" : "5"}});
}

// Runs `s` on both engines for `windows` x T and compares `nets` at 0.4 T
// and 0.9 T into each window, where the stimuli keep every edge away (their
// edges are at 0, 0.2, 0.3 and 0.5 T): the same logic level (G14a.1) and the
// same voltage within 1 mV (G14a.2's loads where the case has them).
void compare_settled(const std::string& what, model::Schematic s, const std::vector<std::string>& nets, double T,
    int windows, double max_step = 1e-6)
{
    set_interactive(s, max_step);
    bool on_events = false;
    const auto ev = run(s, nets, sim::AnalogEngine::Events, windows * T, &on_events);
    const auto ng = run(s, nets, sim::AnalogEngine::Ngspice, windows * T);
    CHECK(on_events);
    double worst = 0;
    std::string where = "-";
    int samples = 0;
    int levels = 0;
    for (int k = 0; k < windows; ++k) {
        for (const double o : {0.4, 0.9}) {
            const double t = (k + o) * T;
            for (const auto& n : nets) {
                const double a = at(ng.at(n), t);
                const double e = at(ev.at(n), t);
                const double d = std::abs(a - e);
                ++samples;
                levels += (a > 2.5) == (e > 2.5) ? 0 : 1;
                if (!(d <= worst)) {
                    worst = d;
                    where = n + " at " + std::to_string(t * 1e6) + " us: ngspice " + std::to_string(a) + " V, events "
                        + std::to_string(e) + " V";
                }
            }
        }
    }
    std::printf("  %s: %d samples, %d different levels, largest difference %.3g mV (%s)\n", what.c_str(), samples,
        levels, worst * 1e3, where.c_str());
    CHECK(levels == 0);
    CHECK(worst <= 1e-3);
}

} // namespace

TEST_CASE("logic: gate kinds give their truth tables after the delay, and drop shorter pulses")
{
    struct Case {
        const char* kind;
        bool table[4]; // Y for AB = 00, 01, 10, 11
    };
    for (const Case& c : {Case{"and", {false, false, false, true}}, Case{"or", {false, true, true, true}},
             Case{"nand", {true, true, true, false}}, Case{"nor", {true, false, false, false}},
             Case{"xor", {false, true, true, false}}, Case{"xnor", {true, false, false, true}}}) {
        auto d = logic(c.kind, {"A", "B", "Y"}, {"Y"});
        REQUIRE(d);
        d->initial_input(0, false);
        d->initial_input(1, false);
        CHECK(!high(*d, 2)); // every output starts low, as the SPICE models (UIC)
        d->advance(7);
        CHECK(high(*d, 2) == c.table[0]);
        std::uint64_t t = 1000;
        for (int ab = 1; ab < 4; ++ab) {
            d->set_input(0, (ab & 2) != 0, t);
            d->set_input(1, (ab & 1) != 0, t);
            d->advance(t + 6);
            CHECK(high(*d, 2) == c.table[ab - 1]); // not yet
            d->advance(t + 7);
            CHECK(high(*d, 2) == c.table[ab]);
            t += 1000;
        }
    }
    // Units: a hex inverter's six.
    auto hex = logic("not", {"1A", "1Y", "2A", "2Y"}, {"1Y", "2Y"});
    REQUIRE(hex);
    hex->initial_input(0, true);
    hex->initial_input(2, false);
    hex->advance(7);
    CHECK(!high(*hex, 1));
    CHECK(high(*hex, 3));
    // Inertial: a 5 ns pulse does not pass a 7 ns gate; a 9 ns pulse does, delayed.
    auto inv = logic("not", {"A", "Y"}, {"Y"});
    inv->initial_input(0, false);
    inv->advance(7);
    REQUIRE(high(*inv, 1));
    inv->set_input(0, true, 100);
    inv->set_input(0, false, 105);
    CHECK(inv->next_event_ns() == devices::no_event);
    inv->advance(200);
    CHECK(high(*inv, 1));
    inv->set_input(0, true, 300);
    CHECK(inv->next_event_ns() == 307);
    inv->advance(307);
    CHECK(!high(*inv, 1));
    inv->set_input(0, false, 309);
    CHECK(inv->next_event_ns() == 316);
    inv->advance(316);
    CHECK(high(*inv, 1));
    // A layout that is not units of inputs and an output is refused.
    std::string error;
    CHECK(!devices::make_logic_device("nand", {"A", "Y", "B"}, {"Y"}, {}, {}, error));
    CHECK(!error.empty());
    CHECK(!devices::make_logic_device("no-such-kind", {"A"}, {}, {}, {}, error));
    CHECK(error.empty());
}

TEST_CASE("logic-events: the gates' settled outputs equal their SPICE models' on ngspice (G14a.1, G14a.2)")
{
    REQUIRE(test::engine() != nullptr);
    // A at 500 Hz and B at 1 kHz go through 11, 10, 01 and 00 every 2 ms; each
    // gate drives an LED through 330 ohm, 10 kohm, or nothing.
    struct Part {
        const char* type;
        bool chip;   // VCC and GND pins, units "1A 1B 1Y" ...
        bool single; // one input
    };
    std::pair<double, std::string> worst_led{0.0, ""};
    std::pair<double, std::string> worst_other{0.0, ""};
    std::pair<double, std::string> worst_own{0.0, ""};
    for (const Part& p : {Part{"and_gate", false, false}, Part{"nand_gate", false, false}, Part{"or_gate", false, false},
             Part{"nor_gate", false, false}, Part{"xor_gate", false, false}, Part{"not_gate", false, true},
             Part{"74hc00", true, false}, Part{"74hc02", true, false}, Part{"74hc08", true, false},
             Part{"74hc32", true, false}, Part{"74hc86", true, false}, Part{"74hc04", true, true},
             Part{"74hc14", true, true}}) {
        test::CircuitBuilder b(logic_library());
        b.add("vpulse", {{"+", "a"}, {"-", "0"}}, {{"f", "500"}, {"rise", "1n"}});
        b.add("vpulse", {{"+", "b"}, {"-", "0"}}, {{"f", "1k"}, {"rise", "1n"}});
        std::vector<std::string> outputs;
        if (p.chip) {
            b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
            std::map<std::string, std::string> pins{{"VCC", "vcc"}, {"GND", "0"}};
            for (int u = 1; u <= 3; ++u) {
                const std::string n = std::to_string(u);
                pins[n + "A"] = "a";
                if (!p.single) {
                    pins[n + "B"] = "b";
                }
                pins[n + "Y"] = "y" + n;
                outputs.push_back("y" + n);
            }
            b.add(p.type, pins);
        } else {
            for (int u = 1; u <= 3; ++u) {
                const std::string n = std::to_string(u);
                std::map<std::string, std::string> pins{{"A", "a"}, {"Y", "y" + n}};
                if (!p.single) {
                    pins["B"] = "b";
                }
                b.add(p.type, pins);
                outputs.push_back("y" + n);
            }
        }
        b.add("resistor", {{"1", "y1"}, {"2", "led"}}, {{"R", "330"}});
        b.add("led", {{"A", "led"}, {"K", "0"}});
        b.add("resistor", {{"1", "y2"}, {"2", "0"}}, {{"R", "10k"}});
        set_interactive(b.schematic, 1e-5);
        auto vectors = outputs;
        vectors.push_back("led");
        bool on_events = false;
        const auto ev = run(b.schematic, vectors, sim::AnalogEngine::Events, 4.2e-3, &on_events);
        const auto ng = run(b.schematic, vectors, sim::AnalogEngine::Ngspice, 4.2e-3);
        CHECK(on_events);
        for (std::size_t u = 0; u < outputs.size(); ++u) {
            const auto& y = outputs[u];
            for (int k = 0; k < 8; ++k) {
                const double t = 0.25e-3 + 0.5e-3 * k; // the middle of each combination
                const double a = at(ng.at(y), t);
                const double e = at(ev.at(y), t);
                const double d = std::abs(a - e);
                // The current out of the output into its load: through 330 ohm and
                // the LED, 10 kohm, none.
                auto load = [&](const std::map<std::string, std::vector<sim::Sample>>& r, double v) {
                    return u == 0 ? (v - at(r.at("led"), t)) / 330 : u == 1 ? v / 10e3 : 0.0;
                };
                // The output is the supply or ground behind 50 ohm: the difference
                // its own law leaves once the load's current difference is
                // accounted for (the LED's is the PWL fit's, E-13 G13a.4).
                const double own = std::abs((a - e) + 50 * (load(ng, a) - load(ev, e)));
                const std::string where = std::string(p.type) + " " + y + " at " + std::to_string(t * 1e3) + " ms";
                auto& [largest, at_where] = u == 0 ? worst_led : worst_other;
                if (!(d <= largest)) {
                    largest = d;
                    at_where = where + ": ngspice " + std::to_string(a) + " V, events " + std::to_string(e) + " V";
                }
                if (!(own <= worst_own.first)) {
                    worst_own = {own, where};
                }
                // Same logic level (G14a.1); within 1 mV without the LED's fit (G14a.2).
                CHECK((a > 2.5) == (e > 2.5));
                CHECK(own <= 1e-3);
                if (u > 0) {
                    CHECK(d <= 1e-3);
                }
            }
        }
    }
    std::printf("  settled differences: with the LED %.3g mV (%s); 10 kohm or none %.3g mV (%s); the outputs' own "
                "law %.3g uV (%s)\n",
        worst_led.first * 1e3, worst_led.second.c_str(), worst_other.first * 1e3, worst_other.second.c_str(),
        worst_own.first * 1e6, worst_own.second.c_str());
}

TEST_CASE("logic-events: a gate's output crosses 50 % within 10 ns of ngspice's, four in a chain within 40 ns (G14a.3)")
{
    REQUIRE(test::engine() != nullptr);
    for (const char* chip : {"74hc04", "not_gate"}) {
        // A 1 ns edge at 1 MHz into four inverters in a chain.
        test::CircuitBuilder b(logic_library());
        b.add("vpulse", {{"+", "in"}, {"-", "0"}}, {{"f", "1M"}, {"rise", "1n"}});
        if (std::string(chip) == "74hc04") {
            b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
            b.add(chip, {{"VCC", "vcc"}, {"GND", "0"}, {"1A", "in"}, {"1Y", "n1"}, {"2A", "n1"}, {"2Y", "n2"},
                            {"3A", "n2"}, {"3Y", "n3"}, {"4A", "n3"}, {"4Y", "n4"}});
        } else {
            b.add(chip, {{"A", "in"}, {"Y", "n1"}});
            b.add(chip, {{"A", "n1"}, {"Y", "n2"}});
            b.add(chip, {{"A", "n2"}, {"Y", "n3"}});
            b.add(chip, {{"A", "n3"}, {"Y", "n4"}});
        }
        set_interactive(b.schematic, 1e-8);
        const std::vector<std::string> nets{"in", "n1", "n4"};
        const auto ev = run(b.schematic, nets, sim::AnalogEngine::Events, 3.2e-6);
        const auto ng = run(b.schematic, nets, sim::AnalogEngine::Ngspice, 3.2e-6);
        for (const bool rising : {true, false}) {
            // The second period's edge (the first starts from the outputs' low start).
            const double from = rising ? 2e-6 : 2.5e-6 - 1e-9;
            // The source is the same function of time on both engines; ngspice
            // records its corners, the event engine its grid and its steps (a
            // corner between grid points is drawn as a line to the next point).
            const double in_n = crossing(ng.at("in"), 2.5, rising, from);
            const double in_e = in_n;
            const double n1_e = crossing(ev.at("n1"), 2.5, !rising, from) - in_e;
            const double n1_n = crossing(ng.at("n1"), 2.5, !rising, from) - in_n;
            const double n4_e = crossing(ev.at("n4"), 2.5, rising, from) - in_e;
            const double n4_n = crossing(ng.at("n4"), 2.5, rising, from) - in_n;
            std::printf("  %s %s input: one gate %.2f ns (ngspice %.2f ns), four %.2f ns (ngspice %.2f ns)\n", chip,
                rising ? "rising" : "falling", n1_e * 1e9, n1_n * 1e9, n4_e * 1e9, n4_n * 1e9);
            CHECK(std::abs(n1_e - n1_n) <= 10e-9);
            CHECK(std::abs(n4_e - n4_n) <= 40e-9);
        }
    }
}

TEST_CASE("logic-events: the phase's examples run their logic on the event engine, labeled (G14a.4)")
{
    REQUIRE(test::engine() != nullptr);
    for (const char* path : {"02_Digital_logic/17_Logic_gates_half_adder.snx",
             "02_Digital_logic/21_Counter_with_push_button.snx", "02_Digital_logic/23_Seven_segment_counter.snx",
             "02_Digital_logic/31_AD_and_DA_converters.snx", "02_Digital_logic/32_ROM_lookup_seven_segment.snx",
             "01_Analog_circuits/34_Timer_555_astable_and_monostable.snx",
             "02_Digital_logic/37_Logic_chips_74HC14_CD4017_chaser.snx",
             "02_Digital_logic/72_Digital_inputs_and_keys.snx",
             "02_Digital_logic/75_RAM_16x4_with_digital_inputs_and_outputs.snx"}) {
        const auto loaded = io::load_project(std::filesystem::path(SIMNODUS_TEST_EXAMPLES_DIR) / path);
        REQUIRE(loaded.schematic.has_value());
        auto s = *loaded.schematic;
        set_interactive(s, 1e-4);
        bool on_events = false;
        std::string note;
        run(s, {}, sim::AnalogEngine::Events, 0.01, &on_events, &note);
        std::printf("  %s: %s\n", path, on_events ? "event engine" : "ngspice");
        CHECK(on_events);
        CHECK(note.find("Digital elements (outputs step after their delay): ") != std::string::npos);
    }
}

// Stimuli of the sequential parts (T = 20 us): the clock rises half way
// through each window, data change at whole windows, so no case depends on
// which of two simultaneous edges comes first.
TEST_CASE("logic-events: latches, flip-flops, counters and the shift register follow their SPICE models (G14a.1)")
{
    REQUIRE(test::engine() != nullptr);
    const double T = 20e-6;
    struct Case {
        const char* type;
        std::map<std::string, std::string> pins;
        int windows;
    };
    const std::map<std::string, std::string> q{{"Q", "q"}, {"QN", "qn"}};
    const std::map<std::string, std::string> q4{{"Q0", "q0"}, {"Q1", "q1"}, {"Q2", "q2"}, {"Q3", "q3"}};
    auto with = [](std::map<std::string, std::string> a, const std::map<std::string, std::string>& b) {
        a.insert(b.begin(), b.end());
        return a;
    };
    for (const Case& c : {Case{"d_latch", with({{"D", "d2"}, {"EN", "en"}}, q), 16},
             Case{"sr_latch", with({{"S", "d1"}, {"R", "d3"}}, q), 16},
             Case{"d_flipflop", with({{"D", "d2"}, {"CLK", "clk"}}, q), 16},
             Case{"jk_flipflop", with({{"J", "d1"}, {"K", "d2"}, {"CLK", "clk"}}, q), 31},
             Case{"t_flipflop", with({{"T", "d2"}, {"CLK", "clk"}}, q), 16},
             Case{"counter4", with({{"CLK", "clk"}, {"CLR", "clr"}}, q4), 30},
             Case{"counter10", with({{"CLK", "clk"}, {"CLR", "clr"}}, q4), 30},
             Case{"shift4", with({{"D", "d2"}, {"CLK", "clk"}, {"CLR", "clr"}}, q4), 30}}) {
        test::CircuitBuilder b(logic_library());
        pulse(b, "clk", T, 1, 0.5, true); // rising at 0.5 T
        pulse(b, "en", T, 1, 0.5);        // a latch's enable falls at 0.5 T
        pulse(b, "d1", T, 2, 0.5);
        pulse(b, "d2", T, 3, 1.0 / 3);
        pulse(b, "d3", T, 5, 0.4);
        pulse(b, "clr", T, 23, 0.3 / 23); // high for 0.3 T every 23 T
        b.add(c.type, c.pins);
        std::vector<std::string> outputs;
        for (const auto& [pin, net] : c.pins) {
            if (pin[0] == 'Q') {
                outputs.push_back(net);
            }
        }
        compare_settled(c.type, b.schematic, outputs, T, c.windows);
    }
}

TEST_CASE("logic-events: the 74HC74, 74HC138, 74HC157 and 74HC245 follow their SPICE models (G14a.1)")
{
    REQUIRE(test::engine() != nullptr);
    const double T = 20e-6;
    {
        // Preset and clear never low together (both low leaves the SPICE
        // model's master between 0 and 1: the chip's undefined state).
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
        pulse(b, "clk", T, 1, 0.5, true);
        pulse(b, "d1", T, 2, 0.5);
        pulse(b, "d2", T, 3, 1.0 / 3);
        pulse(b, "pren", T, 6, 0.3 / 6, true); // low for 0.3 T every 6 T
        pulse(b, "clrn", T, 4, 0.8);           // low from 3.2 T to 4 T every 4 T
        b.add("74hc74", {{"VCC", "vcc"}, {"GND", "0"}, {"1CLRN", "clrn"}, {"1D", "d2"}, {"1CLK", "clk"},
                            {"1PREN", "pren"}, {"1Q", "q1"}, {"1QN", "qn1"}, {"2CLRN", "vcc"}, {"2D", "d1"},
                            {"2CLK", "clk"}, {"2PREN", "vcc"}, {"2Q", "q2"}, {"2QN", "qn2"}});
        compare_settled("74hc74", b.schematic, {"q1", "qn1", "q2", "qn2"}, T, 19);
    }
    {
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
        const char* inputs[] = {"A0", "A1", "A2", "E1N", "E2N", "E3"};
        std::map<std::string, std::string> pins{{"VCC", "vcc"}, {"GND", "0"}};
        for (int i = 0; i < 6; ++i) {
            pulse(b, "i" + std::to_string(i), T, 2 << i, 0.5); // all 64 combinations
            pins[inputs[i]] = "i" + std::to_string(i);
        }
        std::vector<std::string> outputs;
        for (int n = 0; n < 8; ++n) {
            pins["Y" + std::to_string(n) + "N"] = "y" + std::to_string(n);
            outputs.push_back("y" + std::to_string(n));
        }
        b.add("74hc138", pins);
        compare_settled("74hc138", b.schematic, outputs, T, 64);
    }
    {
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
        pulse(b, "s", T, 2, 0.5);
        pulse(b, "a", T, 4, 0.5);
        pulse(b, "b", T, 8, 0.5);
        pulse(b, "en", T, 16, 0.5);
        b.add("74hc157", {{"VCC", "vcc"}, {"GND", "0"}, {"S", "s"}, {"EN", "en"}, {"1I0", "a"}, {"1I1", "b"},
                             {"1Y", "y1"}, {"2I0", "b"}, {"2I1", "a"}, {"2Y", "y2"}, {"3I0", "b"}, {"3I1", "b"},
                             {"3Y", "y3"}, {"4I0", "a"}, {"4I1", "vcc"}, {"4Y", "y4"}});
        compare_settled("74hc157", b.schematic, {"y1", "y2", "y3", "y4"}, T, 16);
    }
    {
        // Each A pin through 1 kohm to one source and each B pin to another:
        // released, a pin shows its source; driven, the chip's 50 ohm wins.
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
        pulse(b, "dir", T, 4, 0.5);
        pulse(b, "oen", T, 6, 1.0 / 3); // high (released) for 2 T every 6 T
        pulse(b, "sa", T, 2, 0.5);
        pulse(b, "sb", T, 3, 1.0 / 3);
        pulse(b, "sc", T, 5, 0.4);
        pulse(b, "sd", T, 7, 3.0 / 7);
        std::map<std::string, std::string> pins{{"VCC", "vcc"}, {"GND", "0"}, {"DIR", "dir"}, {"OEN", "oen"}};
        std::vector<std::string> nets;
        for (int i = 1; i <= 8; ++i) {
            const std::string n = std::to_string(i);
            pins["A" + n] = "a" + n;
            pins["B" + n] = "b" + n;
            b.add("resistor", {{"1", "a" + n}, {"2", i % 2 ? "sa" : "sb"}}, {{"R", "1k"}});
            b.add("resistor", {{"1", "b" + n}, {"2", i % 2 ? "sc" : "sd"}}, {{"R", "1k"}});
            nets.push_back("a" + n);
            nets.push_back("b" + n);
        }
        b.add("74hc245", pins);
        compare_settled("74hc245", b.schematic, nets, T, 24);
    }
}

TEST_CASE("logic-events: the 7-segment decoders follow their SPICE models (G14a.1)")
{
    REQUIRE(test::engine() != nullptr);
    const double T = 20e-6;
    const std::vector<std::string> segments{"a", "b", "c", "d", "e", "f", "g"};
    auto code = [&](test::CircuitBuilder& b, std::map<std::string, std::string>& pins) {
        for (int i = 0; i < 4; ++i) {
            const std::string bit(1, static_cast<char>('A' + i));
            pulse(b, "x" + bit, T, 2 << i, 0.5);
            pins[bit] = "x" + bit;
        }
        for (const auto& s : segments) {
            pins[s] = "s" + s;
        }
    };
    std::vector<std::string> outputs;
    for (const auto& s : segments) {
        outputs.push_back("s" + s);
    }
    {
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vdd"}, {"-", "0"}}, {{"V", "5"}});
        std::map<std::string, std::string> pins{{"VDD", "vdd"}, {"VSS", "0"}, {"LT", "lt"}, {"BI", "bi"}, {"LE", "le"}};
        code(b, pins);
        pulse(b, "lt", T, 13, 1.0 / 13, true); // low for T every 13 T
        pulse(b, "bi", T, 11, 1.0 / 11, true); // low for T every 11 T
        pulse(b, "le", T, 9, 4.5 / 9, true);   // holds from 4.5 T to 9 T
        b.add("decoder_4511", pins);
        compare_settled("decoder_4511", b.schematic, outputs, T, 32);
    }
    {
        // Open collectors with 1 kohm to the supply; BI/RBO open (its pull-up).
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
        std::map<std::string, std::string> pins{
            {"VCC", "vcc"}, {"GND", "0"}, {"LT", "lt"}, {"RBI", "rbi"}, {"BI/RBO", "rbo"}};
        code(b, pins);
        pulse(b, "lt", T, 13, 1.0 / 13, true);
        pulse(b, "rbi", T, 3, 0.5, true); // low for 1.5 T every 3 T
        for (const auto& s : segments) {
            b.add("resistor", {{"1", "s" + s}, {"2", "vcc"}}, {{"R", "1k"}});
        }
        b.add("decoder_7447", pins);
        auto nets = outputs;
        nets.push_back("rbo");
        compare_settled("decoder_7447", b.schematic, nets, T, 32);
    }
    for (const char* type : {"decoder_hex_cc", "decoder_hex_ca"}) {
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
        std::map<std::string, std::string> pins{{"VCC", "vcc"}, {"GND", "0"}};
        code(b, pins);
        b.add(type, pins);
        compare_settled(type, b.schematic, outputs, T, 16);
    }
}

TEST_CASE("logic-events: flip-flops and counters change within 10 ns of ngspice after their clock (G14a.3)")
{
    REQUIRE(test::engine() != nullptr);
    // A 1 MHz clock with 1 ns edges; each output's second change, measured
    // from the clock's 50 % crossing (the same function of time on both).
    test::CircuitBuilder b(logic_library());
    b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "5"}});
    b.add("vpulse", {{"+", "clk"}, {"-", "0"}}, {{"f", "1M"}, {"rise", "1n"}, {"Vlow", "5"}, {"Vhigh", "0"}});
    b.add("t_flipflop", {{"T", "vcc"}, {"CLK", "clk"}, {"Q", "tq"}});
    b.add("counter4", {{"CLK", "clk"}, {"CLR", "0"}, {"Q0", "c0"}, {"Q1", "c1"}});
    b.add("74hc74", {{"VCC", "vcc"}, {"GND", "0"}, {"1CLRN", "vcc"}, {"1PREN", "vcc"}, {"1CLK", "clk"},
                        {"1D", "ffn"}, {"1Q", "ff"}, {"1QN", "ffn"}, {"2CLRN", "vcc"}, {"2PREN", "vcc"}, {"2CLK", "0"},
                        {"2D", "0"}});
    set_interactive(b.schematic, 1e-8);
    auto settings = b.schematic.settings();
    settings.segment = 1e-5; // ngspice keeps every point of a segment: short ones at 10 ns steps
    b.schematic.set_settings(settings);
    const std::vector<std::string> nets{"clk", "tq", "c0", "c1", "ff"};
    const auto ev = run(b.schematic, nets, sim::AnalogEngine::Events, 4.2e-6);
    const auto ng = run(b.schematic, nets, sim::AnalogEngine::Ngspice, 4.2e-6);
    for (const char* q : {"tq", "c0", "c1", "ff"}) {
        // The clock rises at 0.5 us into each period; c1 changes every second clock.
        const double from = std::string(q) == "c1" ? 3e-6 : 2e-6;
        const double clock = crossing(ng.at("clk"), 2.5, true, from);
        double e = std::nan("");
        double n = std::nan("");
        for (const bool rising : {true, false}) {
            const double ce = crossing(ev.at(q), 2.5, rising, clock);
            const double cn = crossing(ng.at(q), 2.5, rising, clock);
            if (!std::isnan(cn) && (std::isnan(n) || cn < n)) {
                n = cn;
                e = ce;
            }
        }
        std::printf("  %s: %.2f ns after the clock (ngspice %.2f ns)\n", q, (e - clock) * 1e9, (n - clock) * 1e9);
        CHECK(std::abs(e - n) <= 10e-9);
    }
}

TEST_CASE("library: the 4511 holds its code while LE is high, for seconds (SN-321)")
{
    REQUIRE(test::engine() != nullptr);
    // Code 1 (segments b and c) latched at 0.1 s; the inputs then show 8 (every
    // segment) for a second while LE stays high.
    test::CircuitBuilder b(logic_library());
    b.add("vdc", {{"+", "vdd"}, {"-", "0"}}, {{"V", "5"}});
    b.add("vpulse", {{"+", "le"}, {"-", "0"}}, {{"f", "0.5"}, {"duty", "5"}, {"rise", "1u"}, {"Vlow", "5"}, {"Vhigh", "0"}});
    b.add("vpulse", {{"+", "a"}, {"-", "0"}}, {{"f", "0.5"}, {"duty", "10"}, {"rise", "1u"}});
    b.add("vpulse", {{"+", "dd"}, {"-", "0"}}, {{"f", "0.5"}, {"duty", "10"}, {"rise", "1u"}, {"Vlow", "5"}, {"Vhigh", "0"}});
    b.add("decoder_4511", {{"VDD", "vdd"}, {"VSS", "0"}, {"A", "a"}, {"B", "0"}, {"C", "0"}, {"D", "dd"},
                              {"LT", "vdd"}, {"BI", "vdd"}, {"LE", "le"}, {"a", "sa"}, {"b", "sb"}});
    set_interactive(b.schematic, 1e-3);
    const auto r = run(b.schematic, {"sa", "sb"}, sim::AnalogEngine::Ngspice, 1.2);
    std::printf("  4511 on ngspice, LE high since 0.1 s: segment a %.4f V at 0.15 s, %.4f V at 1.15 s\n",
        at(r.at("sa"), 0.15), at(r.at("sa"), 1.15));
    CHECK(at(r.at("sb"), 1.15) > 4.99);
    CHECK(at(r.at("sa"), 0.15) < 0.01);
    CHECK(at(r.at("sa"), 1.15) < 0.01);
}

TEST_CASE("logic-events: the 555's astable period and duty and its monostable pulse within 0.5 % of ngspice's (G14a.3)")
{
    REQUIRE(test::engine() != nullptr);
    // Astable as in the datasheet: 1 kohm, 10 kohm, 10 nF (about 6.9 kHz).
    // Monostable: 10 kohm and 10 nF (about 110 us), triggered by a short low
    // pulse every 400 us.
    test::CircuitBuilder b(logic_library());
    b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", "9"}});
    b.add("resistor", {{"1", "vcc"}, {"2", "dis"}}, {{"R", "1k"}});
    b.add("resistor", {{"1", "dis"}, {"2", "thr"}}, {{"R", "10k"}});
    b.add("capacitor", {{"1", "thr"}, {"2", "0"}}, {{"C", "10n"}});
    b.add("capacitor", {{"1", "ctrl"}, {"2", "0"}}, {{"C", "10n"}});
    b.add("timer_555", {{"VCC", "vcc"}, {"GND", "0"}, {"TRIG", "thr"}, {"THR", "thr"}, {"DIS", "dis"},
                           {"OUT", "out"}, {"RESET", "vcc"}, {"CTRL", "ctrl"}});
    b.add("resistor", {{"1", "vcc"}, {"2", "mt"}}, {{"R", "10k"}});
    b.add("capacitor", {{"1", "mt"}, {"2", "0"}}, {{"C", "10n"}});
    b.add("vpulse", {{"+", "trig"}, {"-", "0"}},
        {{"f", "2.5k"}, {"duty", "2"}, {"rise", "1n"}, {"Vlow", "9"}, {"Vhigh", "0"}});
    b.add("timer_555", {{"VCC", "vcc"}, {"GND", "0"}, {"TRIG", "trig"}, {"THR", "mt"}, {"DIS", "mt"},
                           {"OUT", "mout"}, {"RESET", "vcc"}});
    set_interactive(b.schematic, 1e-7);
    const std::vector<std::string> nets{"out", "mout"};
    bool on_events = false;
    const auto ev = run(b.schematic, nets, sim::AnalogEngine::Events, 2e-3, &on_events);
    const auto ng = run(b.schematic, nets, sim::AnalogEngine::Ngspice, 2e-3);
    CHECK(on_events);
    // Edges at half of OUT's high level (9 V less the 1.7 V drop).
    const double half = (9.0 - 1.7) / 2;
    auto edges = [&](const std::vector<sim::Sample>& s, bool rising) {
        std::vector<double> t;
        for (double from = 0.8e-3;;) {
            const double c = crossing(s, half, rising, from);
            if (std::isnan(c)) {
                break;
            }
            t.push_back(c);
            from = c + 1e-9;
        }
        return t;
    };
    auto astable = [&](const std::map<std::string, std::vector<sim::Sample>>& r) {
        const auto up = edges(r.at("out"), true);
        const auto down = edges(r.at("out"), false);
        REQUIRE(up.size() >= 4);
        const double period = (up[3] - up[0]) / 3;
        const auto fall = std::upper_bound(down.begin(), down.end(), up[0]);
        REQUIRE(fall != down.end());
        return std::pair{period, (*fall - up[0]) / period};
    };
    auto width = [&](const std::map<std::string, std::vector<sim::Sample>>& r) {
        const auto up = edges(r.at("mout"), true);
        const auto down = edges(r.at("mout"), false);
        REQUIRE(!up.empty());
        const auto fall = std::upper_bound(down.begin(), down.end(), up[0]);
        REQUIRE(fall != down.end());
        return *fall - up[0];
    };
    const auto [period_e, duty_e] = astable(ev);
    const auto [period_n, duty_n] = astable(ng);
    const double width_e = width(ev);
    const double width_n = width(ng);
    std::printf("  555 astable: period %.4f us (ngspice %.4f us), duty %.4f %% (ngspice %.4f %%); monostable %.4f us "
                "(ngspice %.4f us)\n",
        period_e * 1e6, period_n * 1e6, duty_e * 100, duty_n * 100, width_e * 1e6, width_n * 1e6);
    CHECK(std::abs(period_e - period_n) <= 0.005 * period_n);
    CHECK(std::abs(duty_e - duty_n) <= 0.005 * duty_n);
    CHECK(std::abs(width_e - width_n) <= 0.005 * width_n);
}

TEST_CASE("logic-events: the A/D and D/A converters follow their SPICE models (G14a.1)")
{
    REQUIRE(test::engine() != nullptr);
    // Fixed inputs inside, below and above the range, away from the codes'
    // boundaries; each A/D converter's code into a D/A converter of its size.
    test::CircuitBuilder b(logic_library());
    b.add("vdc", {{"+", "ref"}, {"-", "0"}}, {{"V", "5"}});
    std::vector<std::string> nets;
    int n = 0;
    for (const int bits : {4, 8, 10, 12}) {
        for (const char* volts : {"-0.5", "0.3", "1.234", "3.3", "4.97", "5.5"}) {
            const std::string k = std::to_string(n++);
            b.add("vdc", {{"+", "in" + k}, {"-", "0"}}, {{"V", volts}});
            std::map<std::string, std::string> adc{{"VIN", "in" + k}, {"VREF", "ref"}};
            std::map<std::string, std::string> dac{{"VREF", "ref"}, {"OUT", "out" + k}};
            for (int i = 0; i < bits; ++i) {
                adc["D" + std::to_string(i)] = "d" + k + "_" + std::to_string(i);
                dac["D" + std::to_string(i)] = "d" + k + "_" + std::to_string(i);
            }
            b.add("adc_" + std::to_string(bits), adc);
            b.add("dac_" + std::to_string(bits), dac);
            nets.push_back("out" + k);
            nets.push_back("d" + k + "_0");
        }
    }
    compare_settled("converters, fixed inputs", b.schematic, nets, 20e-6, 3);

    // A sine through an 8-bit pair: the code changes on its own time on each
    // engine, so the outputs may differ by one step right after a change.
    test::CircuitBuilder s(logic_library());
    s.add("vdc", {{"+", "ref"}, {"-", "0"}}, {{"V", "5"}});
    s.add("vsine", {{"+", "in"}, {"-", "0"}}, {{"amplitude", "2.4"}, {"offset", "2.5"}, {"f", "1k"}});
    std::map<std::string, std::string> adc{{"VIN", "in"}, {"VREF", "ref"}};
    std::map<std::string, std::string> dac{{"VREF", "ref"}, {"OUT", "out"}};
    for (int i = 0; i < 8; ++i) {
        adc["D" + std::to_string(i)] = "d" + std::to_string(i);
        dac["D" + std::to_string(i)] = "d" + std::to_string(i);
    }
    s.add("adc_8", adc);
    s.add("dac_8", dac);
    set_interactive(s.schematic, 1e-6);
    bool on_events = false;
    const auto ev = run(s.schematic, {"in", "out"}, sim::AnalogEngine::Events, 2e-3, &on_events);
    const auto ng = run(s.schematic, {"in", "out"}, sim::AnalogEngine::Ngspice, 2e-3);
    CHECK(on_events);
    const double lsb = 5.0 / 256;
    int same = 0;
    int one = 0;
    int samples = 0;
    for (int k = 1; k < 2000; ++k) {
        const double t = k * 1e-6 + 0.5e-6;
        const double steps = std::abs(at(ev.at("out"), t) - at(ng.at("out"), t)) / lsb;
        ++samples;
        same += steps < 1e-3 ? 1 : 0;
        one += steps >= 1e-3 && steps < 1 + 1e-3 ? 1 : 0;
        // The code the event engine shows is the input's, or the one next to it.
        const double expected = std::floor(std::clamp(at(ng.at("in"), t) / 5 * 256, 0.0, 255.0)) * lsb;
        CHECK(std::abs(at(ev.at("out"), t) - expected) <= lsb + 1e-3);
    }
    std::printf("  converters, 1 kHz sine through 8 bits: %d samples, %d the same, %d one step apart\n", samples,
        same, one);
    CHECK(same + one == samples);
}

TEST_CASE("logic-events: a CD4017 without a board counts on the event engine as on ngspice (SN-321)")
{
    // The chips on no board pin run in a group of their own (SN-212); their
    // clock is read from the circuit, here a pulse and a 74HC14's output.
    for (const bool schmitt : {false, true}) {
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vdd"}, {"-", "0"}}, {{"V", "5"}});
        if (schmitt) {
            b.add("vpulse", {{"+", "in"}, {"-", "0"}}, {{"f", "100"}, {"rise", "1u"}});
            b.add("74hc14", {{"VCC", "vdd"}, {"GND", "0"}, {"1A", "in"}, {"1Y", "clk"}, {"2A", "0"}, {"3A", "0"},
                                {"4A", "0"}, {"5A", "0"}, {"6A", "0"}});
        } else {
            b.add("vpulse", {{"+", "clk"}, {"-", "0"}}, {{"f", "100"}, {"rise", "1u"}});
        }
        b.add("cd4017", {{"VDD", "vdd"}, {"VSS", "0"}, {"CP0", "clk"}, {"CP1", "0"}, {"MR", "0"}, {"Q0", "q0"},
                            {"Q1", "q1"}, {"Q2", "q2"}});
        for (const char* q : {"q0", "q1", "q2"}) {
            b.add("resistor", {{"1", q}, {"2", "0"}}, {{"R", "10k"}});
        }
        set_interactive(b.schematic, 1e-5);
        const std::vector<std::string> nets = {"clk", "q0", "q1", "q2"};
        bool on_events = false;
        const auto ev = run(b.schematic, nets, sim::AnalogEngine::Events, 0.05, &on_events);
        const auto ng = run(b.schematic, nets, sim::AnalogEngine::Ngspice, 0.05);
        CHECK(on_events);
        int differ = 0;
        int changes = 0; // of Q0, Q1 and Q2 on events: Q1 off and Q2 on at 10 ms, Q2 off at 20 ms
        std::map<std::string, bool> previous;
        for (int k = 1; k < 100; ++k) {
            const double t = k * 0.0005;
            for (const char* q : {"q0", "q1", "q2"}) {
                const bool level = at(ev.at(q), t) > 2.5;
                if (level != (at(ng.at(q), t) > 2.5)) {
                    ++differ;
                }
                if (previous.count(q) && previous[q] != level) {
                    ++changes;
                }
                previous[q] = level;
            }
        }
        std::printf("  cd4017 %s: %d level differences in 297 samples, %d output changes on events\n",
            schmitt ? "after a 74HC14" : "on a pulse", differ, changes);
        CHECK(changes >= 3);
        CHECK(differ <= 6); // the clock's edges: inputs reach the chip up to 0.1 ms late on both engines
    }
}

TEST_CASE("logic-events: converter inputs exactly on a code boundary read the code above it, without hanging (SN-321)")
{
    REQUIRE(test::engine() != nullptr);
    // Example 31's knob at half its range put 2.5 V on an 8-bit converter of
    // 5 V: the crossings up and down at that instant never ended.
    test::CircuitBuilder b(logic_library());
    b.add("vdc", {{"+", "ref"}, {"-", "0"}}, {{"V", "5"}});
    std::vector<std::string> nets;
    int n = 0;
    for (const auto& [bits, volts] : std::vector<std::pair<int, const char*>>{
             {8, "2.5"}, {4, "2.5"}, {4, "1.25"}, {8, "0"}, {10, "3.75"}}) {
        const std::string k = std::to_string(n++);
        b.add("vdc", {{"+", "in" + k}, {"-", "0"}}, {{"V", volts}});
        std::map<std::string, std::string> adc{{"VIN", "in" + k}, {"VREF", "ref"}};
        std::map<std::string, std::string> dac{{"VREF", "ref"}, {"OUT", "out" + k}};
        for (int i = 0; i < bits; ++i) {
            adc["D" + std::to_string(i)] = "d" + k + "_" + std::to_string(i);
            dac["D" + std::to_string(i)] = "d" + k + "_" + std::to_string(i);
        }
        b.add("adc_" + std::to_string(bits), adc);
        b.add("dac_" + std::to_string(bits), dac);
        nets.push_back("out" + k);
    }
    compare_settled("converters, inputs on a boundary", b.schematic, nets, 20e-6, 3);
}

TEST_CASE("logic-events: a 74HC14 RC oscillator's period within 0.5 % of ngspice's at 5 V and 3.3 V (SN-321)")
{
    REQUIRE(test::engine() != nullptr);
    // The Schmitt model switches where its state's feedback snaps over, a
    // little before its nominal 0.53 and 0.31 VCC (2.618 V, not 2.65 V, at
    // 5 V): the event model's thresholds are those points.
    for (const char* vcc : {"5", "3.3"}) {
        test::CircuitBuilder b(logic_library());
        b.add("vdc", {{"+", "vcc"}, {"-", "0"}}, {{"V", vcc}});
        b.add("74hc14", {{"VCC", "vcc"}, {"GND", "0"}, {"1A", "a"}, {"1Y", "y"}, {"2A", "0"}, {"3A", "0"},
                            {"4A", "0"}, {"5A", "0"}, {"6A", "0"}});
        b.add("resistor", {{"1", "y"}, {"2", "a"}}, {{"R", "10k"}});
        b.add("capacitor", {{"1", "a"}, {"2", "0"}}, {{"C", "100n"}});
        set_interactive(b.schematic, 1e-6);
        bool on_events = false;
        const auto ev = run(b.schematic, {"y", "a"}, sim::AnalogEngine::Events, 8e-3, &on_events);
        const auto ng = run(b.schematic, {"y", "a"}, sim::AnalogEngine::Ngspice, 8e-3);
        CHECK(on_events);
        const double half = std::stod(vcc) / 2;
        auto period = [&](const std::vector<sim::Sample>& y, double& duty) {
            // From the second rising edge over five periods.
            std::vector<double> rises;
            double from = 0;
            while (rises.size() < 7) {
                const double t = crossing(y, half, true, from);
                if (std::isnan(t)) {
                    break;
                }
                rises.push_back(t);
                from = t + 1e-6;
            }
            REQUIRE(rises.size() == 7);
            const double fall = crossing(y, half, false, rises[1]);
            duty = (fall - rises[1]) / (rises[2] - rises[1]);
            return (rises[6] - rises[1]) / 5;
        };
        double duty_ev = 0;
        double duty_ng = 0;
        const double t_ev = period(ev.at("y"), duty_ev);
        const double t_ng = period(ng.at("y"), duty_ng);
        std::printf("  74hc14 oscillator at %s V: period %.4f us on events, %.4f us on ngspice (%.3f %%); "
                    "duty %.4f %%, %.4f %%\n",
            vcc, t_ev * 1e6, t_ng * 1e6, 100 * (t_ev / t_ng - 1), 100 * duty_ev, 100 * duty_ng);
        CHECK(std::fabs(t_ev / t_ng - 1) < 0.005);
        CHECK(std::fabs(duty_ev - duty_ng) < 0.005);
    }
}

TEST_CASE("logic-events: a digital output's level follows its SPICE model (G14a.1)")
{
    REQUIRE(test::engine() != nullptr);
    // Its input is a 1 Gohm load on both engines; its level (the internal
    // node s_OUT1, 0 or 1) is a buffer at half of Vhigh on the event engine
    // and a steep tanh around it in the SPICE model.
    const double T = 20e-6;
    test::CircuitBuilder b(logic_library());
    pulse(b, "in", T, 2, 0.5);
    b.add("digital_output", {{"1", "in"}});
    auto s = b.schematic;
    set_interactive(s, 1e-6);
    bool on_events = false;
    const auto ev = run(s, {"s_out1"}, sim::AnalogEngine::Events, 8 * T, &on_events);
    const auto ng = run(s, {"s_out1"}, sim::AnalogEngine::Ngspice, 8 * T);
    CHECK(on_events);
    int samples = 0;
    int levels = 0;
    for (int k = 0; k < 8; ++k) {
        for (const double o : {0.4, 0.9}) {
            const double a = at(ng.at("s_out1"), (k + o) * T);
            const double e = at(ev.at("s_out1"), (k + o) * T);
            REQUIRE(!std::isnan(a));
            REQUIRE(!std::isnan(e));
            ++samples;
            levels += (a > 0.5) == (e > 0.5) ? 0 : 1;
        }
    }
    std::printf("  digital output: %d samples, %d different levels\n", samples, levels);
    CHECK(levels == 0);
}

TEST_CASE("library: every part with an event model is checked against its SPICE model (E-14)")
{
    // The types the G14a.1 tests above run on both engines (E-14's plan,
    // risk 3): a part that gains an event model joins one of them, or a test
    // of its own, and this list, before it ships.
    const std::set<std::string> checked{"and_gate", "nand_gate", "or_gate", "nor_gate", "xor_gate", "not_gate",
        "74hc00", "74hc02", "74hc04", "74hc08", "74hc14", "74hc32", "74hc86", "74hc74", "74hc138", "74hc157",
        "74hc245", "sr_latch", "d_latch", "d_flipflop", "jk_flipflop", "t_flipflop", "counter4", "counter10",
        "shift4", "decoder_4511", "decoder_7447", "decoder_hex_ca", "decoder_hex_cc", "timer_555", "adc_4", "adc_8",
        "adc_10", "adc_12", "dac_4", "dac_8", "dac_10", "dac_12", "digital_output"};
    int with_events = 0;
    for (const auto& d : logic_library().definitions()) {
        if (d.events) {
            ++with_events;
            if (checked.count(d.type) == 0) {
                std::printf("  %s has an event model that no test compares\n", d.type.c_str());
            }
            CHECK(checked.count(d.type) == 1);
        }
    }
    std::printf("  %d parts with an event model, all checked\n", with_events);
    CHECK(with_events == static_cast<int>(checked.size()));
}
