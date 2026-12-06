// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// The simulation session on SimNodus's event engine (experiment E-13,
// SN-313, gate G13b): the requests of the ngspice session tests, with
// RunRequest::analog_engine = Events.
#include "test_support.hpp"

#include "circuit_builder.hpp"
#include "engine_fixture.hpp"
#include "io/project_file.hpp"
#include "sim/process_memory.hpp"
#include "sim/simulation_session.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <thread>

using namespace simnodus;
using namespace std::chrono_literals;

extern bool test_soak; // engine_tests.cpp: the long soak cases run only when asked for

namespace {

library::ComponentLibrary& events_library()
{
    static library::ComponentLibrary library = [] {
        library::ComponentLibrary l;
        l.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
        return l;
    }();
    return library;
}

sim::McuEnvironment examples_environment()
{
    sim::McuEnvironment e;
    e.project_dir = std::filesystem::path(SIMNODUS_TEST_EXAMPLES_DIR) / "01_Analog_circuits";
    return e;
}

model::Schematic example(const char* path)
{
    const auto loaded = io::load_project(std::filesystem::path(SIMNODUS_TEST_EXAMPLES_DIR) / path);
    REQUIRE(loaded.schematic.has_value());
    return *loaded.schematic;
}

model::Id designator(const model::Schematic& s, const std::string& name)
{
    for (const auto& c : s.components()) {
        if (c.designator == name) {
            return c.id;
        }
    }
    return model::no_id;
}

sim::RunRequest board_request(const model::Schematic& s, std::vector<std::string> vectors, sim::AnalogEngine engine)
{
    sim::RunRequest request;
    request.schematic = s;
    request.library = &events_library();
    request.vectors = std::move(vectors);
    request.analog_engine = engine;
    std::string error;
    REQUIRE(sim::build_mcu_requests(request.schematic, events_library(), examples_environment(), request.mcus, error));
    return request;
}

void run_until(sim::SimulationSession& session, double t, std::chrono::steady_clock::time_point begin)
{
    while (session.status().sim_time < t) {
        REQUIRE(session.active());
        REQUIRE(std::chrono::steady_clock::now() - begin < 300s);
        std::this_thread::sleep_for(2ms);
    }
}

// Waits for a pause at or after `t` (an earlier pause may still show).
void wait_paused(sim::SimulationSession& session, double t, std::chrono::steady_clock::time_point begin)
{
    for (;;) {
        const auto status = session.status();
        if (status.state == sim::RunState::Paused && status.sim_time >= t) {
            return;
        }
        REQUIRE(session.active());
        REQUIRE(std::chrono::steady_clock::now() - begin < 300s);
        std::this_thread::sleep_for(2ms);
    }
}

bool has_note(const sim::SimulationSession& session, const std::string& text)
{
    for (const auto& d : session.diagnostics()) {
        if (d.code == "analog-engine" && d.severity == netlist::Severity::Info && d.message.find(text) != std::string::npos) {
            return true;
        }
    }
    return false;
}

// The average of a vector over [from, to] (trapezoids between its points).
double average(const std::vector<sim::Sample>& samples, double from, double to)
{
    double area = 0;
    double span = 0;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        if (samples[i - 1].time >= from && samples[i].time <= to) {
            const double dt = samples[i].time - samples[i - 1].time;
            area += dt * (samples[i].value + samples[i - 1].value) / 2;
            span += dt;
        }
    }
    return span > 0 ? area / span : 0.0;
}

} // namespace

TEST_CASE("session-events: lesson 1's RC ripple is the formula's 0.805 V from the 100 us points (G13b.2)")
{
    auto s = example("03_Blue_Pill_STM32F103/10_Lesson1_GPIO_output.snx");
    auto settings = s.settings();
    settings.speed = 0.0;
    settings.max_step = 1e-4;
    settings.exact_edges = true;
    s.set_settings(settings);
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(board_request(s, {"pa1", "rc"}, sim::AnalogEngine::Events), error));
    CHECK(session.status().events_engine);
    CHECK(has_note(session, "Analog engine: SimNodus events (experimental)"));
    const auto begin = std::chrono::steady_clock::now();
    constexpr double run_to = 0.1;
    run_until(session, run_to, begin);
    session.stop();
    const double from = run_to - 0.02;
    int between = 0;
    int points = 0;
    for (const auto& p : session.samples("pa1")) {
        if (p.time >= from && p.time <= run_to) {
            between += p.value > 0.3 && p.value < 3.0 ? 1 : 0;
            ++points;
        }
    }
    double low = 9;
    double high = -9;
    for (const auto& p : session.samples("rc")) {
        if (p.time >= from && p.time <= run_to) {
            low = std::min(low, p.value);
            high = std::max(high, p.value);
        }
    }
    // The pin's 40 ohm output resistance adds to the 10 kohm (ADRs 0091, 0093).
    const double expected = 3.3 * std::tanh(1e-3 / (4 * 10040.0 * 100e-9));
    std::printf("  %d PA1 points in 20 ms, %d between the levels; ripple %.5f V (formula %.5f V, %.3f %%)\n", points,
        between, high - low, expected, 100 * ((high - low) / expected - 1));
    CHECK(between == 0);
    CHECK(std::abs((high - low) / expected - 1) <= 0.005);
}

TEST_CASE("session-events: the event engine takes exact edges without the project's setting (DE13 B)")
{
    auto s = example("03_Blue_Pill_STM32F103/10_Lesson1_GPIO_output.snx");
    auto settings = s.settings();
    settings.speed = 0.0;
    settings.max_step = 1e-4;
    settings.exact_edges = false;
    s.set_settings(settings);
    CHECK(sim::uses_exact_edges(settings, sim::AnalogEngine::Events));
    CHECK(!sim::uses_exact_edges(settings, sim::AnalogEngine::Ngspice));
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(board_request(s, {"pa1"}, sim::AnalogEngine::Events), error));
    CHECK(session.status().events_engine);
    CHECK(has_note(session, "Microcontroller edges are exact"));
    const auto begin = std::chrono::steady_clock::now();
    run_until(session, 0.05, begin);
    session.stop();
    int between = 0;
    int points = 0;
    for (const auto& p : session.samples("pa1")) {
        if (p.time >= 0.03 && p.time <= 0.05) {
            between += p.value > 0.3 && p.value < 3.0 ? 1 : 0;
            ++points;
        }
    }
    std::printf("  %d PA1 points in 20 ms, %d between the levels\n", points, between);
    CHECK(points > 100);
    CHECK(between == 0);
}

TEST_CASE("session-events: example 13's RC averages duty x 3.3 V (G13b.2)")
{
    auto s = example("03_Blue_Pill_STM32F103/13_Blue_Pill_timer_PWM.snx");
    auto settings = s.settings();
    settings.speed = 0.0;
    settings.exact_edges = true;
    s.set_settings(settings);
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(board_request(s, {"pa0", "rc"}, sim::AnalogEngine::Events), error));
    REQUIRE(session.status().events_engine);
    const auto begin = std::chrono::steady_clock::now();
    constexpr double run_to = 1.2;
    run_until(session, run_to, begin);
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    session.stop();
    const double mean = average(session.samples("rc"), run_to - 0.02, run_to);
    std::printf("  V(RC) mean %.5f V over 20 ms (duty x 3.3 V = 0.825 V, %.3f %%); %.1f s in %.2f s\n", mean,
        100 * (mean / 0.825 - 1), run_to, wall);
    CHECK(std::abs(mean / 0.825 - 1) <= 0.005);
    // TIM4's capture measured the 1 kHz period: PB12 lights the LED.
    const auto log = session.mcu_pin_log(designator(s, "U1"), "PB12", 0);
    REQUIRE(!log.changes.empty());
    CHECK(log.changes.back().second);
}

TEST_CASE("session-events: example 14's ADC codes equal the ngspice path's (G13b.2)")
{
    REQUIRE(test::engine() != nullptr);
    auto s = example("03_Blue_Pill_STM32F103/14_Blue_Pill_ADC_to_PWM.snx");
    auto settings = s.settings();
    settings.speed = 0.0;
    settings.exact_edges = true;
    s.set_settings(settings);
    const model::Id board = designator(s, "U1");
    const model::Id pot = designator(s, "RV1");
    std::vector<int> codes[2];
    const sim::AnalogEngine engines[2] = {sim::AnalogEngine::Ngspice, sim::AnalogEngine::Events};
    for (int e = 0; e < 2; ++e) {
        sim::SimulationSession session;
        std::string error;
        REQUIRE(session.start(board_request(s, {"pot", "rc"}, engines[e]), error));
        CHECK(session.status().events_engine == (e == 1));
        const auto begin = std::chrono::steady_clock::now();
        // The firmware reports "ADC <code> = <mV> mV" every 500 ms.
        auto code = [&] {
            std::string text;
            session.mcu_uart_received(board, "usart1", 0, text);
            const auto at = text.rfind("ADC ");
            REQUIRE(at != std::string::npos);
            return std::atoi(text.c_str() + at + 4);
        };
        run_until(session, 0.55, begin);
        codes[e].push_back(code());
        session.set_control(pot, 0.2);
        run_until(session, 1.05, begin);
        codes[e].push_back(code());
        session.set_control(pot, 0.9);
        run_until(session, 1.55, begin);
        codes[e].push_back(code());
        CHECK(session.mcu_status(board)->late_analog_samples == 0);
        session.stop();
    }
    for (std::size_t i = 0; i < codes[0].size(); ++i) {
        std::printf("  position %zu: ngspice code %d, events code %d\n", i, codes[0][i], codes[1][i]);
        CHECK(std::abs(codes[0][i] - codes[1][i]) <= 1);
    }
}

TEST_CASE("session-events: lesson 2's input reaches the firmware at the threshold crossing within 1 ns (G13b.3)")
{
    auto s = example("03_Blue_Pill_STM32F103/11_Lesson2_button_and_EXTI.snx");
    const model::Id board = designator(s, "U1");
    const model::Id button = designator(s, "SW1");
    const model::Id debounce = designator(s, "SW2");
    {
        auto c = *s.component(button);
        c.parameters["bounce"] = "no";
        s.put(c);
    }
    auto settings = s.settings();
    settings.speed = 0.0;
    s.set_settings(settings);
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(board_request(s, {"btn"}, sim::AnalogEngine::Events), error));
    REQUIRE(session.status().events_engine);
    const auto begin = std::chrono::steady_clock::now();
    // Controls change while paused: they act at the instant of the pause.
    session.pause_at(0.1);
    wait_paused(session, 0.1, begin);
    session.set_control(debounce, 1.0);
    session.set_control(button, 1.0);
    session.pause_at(0.3);
    session.resume();
    wait_paused(session, 0.3, begin);
    const double released = session.status().sim_time;
    session.set_control(button, 0.0);
    session.resume();
    run_until(session, released + 0.05, begin);
    session.stop();

    // The released node charges C1 (1 uF, through SW2's 0.01 ohm) from the
    // board's 3.3 V (0.101 ohm) through R2 (10 kohm), with PA1's 100 Mohm and
    // the open SW1 (1e15 ohm) to ground; PA1 is a floating input.
    const double source = 0.1 + 1e-3 + 10e3;
    const double load = 1.0 / (1.0 / 100e6 + 1.0 / 1e15);
    const double ron = 0.01;
    const double vth = 3.3 * load / (source + load);
    const double rth = source * load / (source + load);
    const double tau = (rth + ron) * 1e-6;
    // While pressed C1 settled at the node's voltage with SW1 closed.
    const double low = 1.0 / (1.0 / ron + 1.0 / 100e6);
    const double v0 = 3.3 * low / (source + low);
    // v(BTN) = vC + (vth - vC) ron / (rth + ron) reaches the 1.83 V threshold.
    const double k = ron / (rth + ron);
    const double vc = (1.83 - k * vth) / (1 - k);
    const double crossing = released + tau * std::log((vth - v0) / (vth - vc));

    const sim::SimulationSession::SentInput* rise = nullptr;
    int falls = 0;
    for (const auto& in : session.sent_inputs()) {
        if (in.board == board && in.pin == "PA1") {
            falls += !in.level && in.changed_ns > 50000000 ? 1 : 0;
            if (in.level && static_cast<double>(in.changed_ns) * 1e-9 > released && !rise) {
                rise = &in;
            }
        }
    }
    REQUIRE(rise != nullptr);
    const double error_ns = static_cast<double>(rise->changed_ns) - crossing * 1e9;
    std::printf("  released at %.6f s; PA1 high at changed_ns %llu, analytic %.3f ns: %.3f ns off; shown at %llu\n", released,
        static_cast<unsigned long long>(rise->changed_ns), crossing * 1e9, error_ns,
        static_cast<unsigned long long>(rise->time_ns));
    CHECK(std::abs(error_ns) <= 1.0);
    CHECK(falls == 1); // the press: one falling edge, without bounce
    // The delay to the firmware stays within the quantum (ADR 0085).
    const auto status = session.mcu_status(board);
    REQUIRE(status.has_value());
    std::printf("  largest input delay %llu us (quantum %.0f us)\n",
        static_cast<unsigned long long>(status->max_input_delay_ns / 1000), settings.mcu_quantum * 1e6);
    CHECK(static_cast<double>(status->max_input_delay_ns) <= settings.mcu_quantum * 1e9);
}

TEST_CASE("session-events: a circuit the engine cannot run goes to ngspice with an Info note")
{
    REQUIRE(test::engine() != nullptr);
    // A solar panel's model (exp of unknowns with parameters, products and
    // divisions) is left for after 1.0 (DE14 (C2)).
    test::CircuitBuilder b(events_library());
    b.add("solar_1w_6v", {{"+", "P"}, {"-", "0"}});
    b.add("resistor", {{"1", "P"}, {"2", "0"}}, {{"R", "100"}});
    sim::RunRequest request;
    request.schematic = b.schematic;
    request.library = &events_library();
    request.analog_engine = sim::AnalogEngine::Events;
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(request, error));
    CHECK(!session.status().events_engine);
    CHECK(has_note(session, "nonlinear function of an unknown: exp"));
    const auto begin = std::chrono::steady_clock::now();
    run_until(session, 0.05, begin);
    session.stop();
    CHECK(session.status().state == sim::RunState::Stopped);
}

TEST_CASE("session-events: the regulators run on the engine with tanh and the TL431 as segments (E-14 SN-326)")
{
    REQUIRE(test::engine() != nullptr);
    auto s = example("01_Analog_circuits/22_Regulators_and_reference.snx");
    sim::RunRequest request;
    request.schematic = s;
    request.library = &events_library();
    request.vectors = {"n001", "n002", "n004"};
    request.analog_engine = sim::AnalogEngine::Events;
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(request, error));
    CHECK(session.status().events_engine);
    CHECK(has_note(session, "tanh of an unknown as 40 linear pieces (within 0.1 %)"));
    CHECK(has_note(session, "a product of V(n004) as"));
    const auto begin = std::chrono::steady_clock::now();
    run_until(session, 0.05, begin);
    session.stop();
    // The 7805's, the LM317's and the TL431's outputs settle where ngspice's
    // do (4.9995 V, 6.5082 V and 2.4963 V after 0.1 s there).
    const std::pair<const char*, double> expected[] = {{"n001", 4.9995}, {"n002", 6.5082}, {"n004", 2.4963}};
    for (const auto& [name, v] : expected) {
        const auto samples = session.samples(name);
        REQUIRE(!samples.empty());
        std::printf("  %s: %.5f V at %.3f s\n", name, samples.back().value, samples.back().time);
        CHECK(std::fabs(samples.back().value - v) < 1e-3);
    }
}

TEST_CASE("session-events: transient mode keeps the complete result")
{
    test::CircuitBuilder b(events_library());
    b.add("vdc", {{"+", "IN"}, {"-", "0"}}, {{"V", "3.3"}});
    b.add("resistor", {{"1", "IN"}, {"2", "OUT"}});
    b.add("capacitor", {{"1", "OUT"}, {"2", "0"}}, {{"C", "1u"}});
    auto settings = b.schematic.settings();
    settings.mode = model::SimulationMode::Transient;
    settings.transient_stop = 5e-3;
    settings.transient_max_step = 1e-6;
    b.schematic.set_settings(settings);
    sim::RunRequest request;
    request.schematic = b.schematic;
    request.library = &events_library();
    request.vectors = {"OUT"};
    request.analog_engine = sim::AnalogEngine::Events;
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(request, error));
    for (int i = 0; i < 400 && session.active(); ++i) {
        std::this_thread::sleep_for(10ms);
    }
    const auto status = session.status();
    CHECK(status.events_engine);
    CHECK(status.state == sim::RunState::Finished);
    CHECK(status.progress > 0.999);
    const auto result = session.transient_result();
    REQUIRE(result.vectors.count("out"));
    const auto& out = result.vectors.at("out");
    REQUIRE(out.size() == result.time.size());
    double worst = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        // R is 1 kohm (the resistor's default); C starts at 0 V.
        worst = std::max(worst, std::abs(out[i] - 3.3 * (1 - std::exp(-result.time[i] / 1e-3))));
    }
    std::printf("  %zu points, max error %.3g V\n", out.size(), worst);
    CHECK(out.size() == 5001);
    CHECK(worst < 1e-9);
    CHECK(std::abs(result.time.back() - 5e-3) < 1e-12);
}

TEST_CASE("session-events: a new resistor value reaches the running circuit, which keeps its state")
{
    test::CircuitBuilder b(events_library());
    b.add("vdc", {{"+", "IN"}, {"-", "0"}}, {{"V", "10"}});
    const model::Id top = b.add("resistor", {{"1", "IN"}, {"2", "MID"}}, {{"R", "1k"}});
    b.add("resistor", {{"1", "MID"}, {"2", "0"}}, {{"R", "1k"}});
    b.add("capacitor", {{"1", "MID"}, {"2", "0"}}, {{"C", "100u"}}); // tau 50 ms
    auto settings = b.schematic.settings();
    settings.speed = 0.0;
    settings.max_step = 1e-4;
    b.schematic.set_settings(settings);
    sim::RunRequest request;
    request.schematic = b.schematic;
    request.library = &events_library();
    request.vectors = {"MID"};
    request.analog_engine = sim::AnalogEngine::Events;
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(request, error));
    REQUIRE(session.status().events_engine);
    const auto begin = std::chrono::steady_clock::now();
    session.pause_at(1.0);
    wait_paused(session, 1.0, begin);
    const double changed_at = session.status().sim_time;
    const double before = session.latest("mid").value_or(-1);
    session.set_device_parameter(top, "R", "3k");
    session.pause_at(changed_at + 0.02);
    session.resume();
    wait_paused(session, changed_at + 0.02, begin);
    const double t = session.status().sim_time;
    const double after = session.latest("mid").value_or(-1);
    session.stop();
    // From 5 V towards 2.5 V with tau = 750 ohm x 100 uF; no jump at the change.
    const double expected = 2.5 + (before - 2.5) * std::exp(-(t - changed_at) / 75e-3);
    std::printf("  before %.6f V at %.4f s, after %.6f V at %.4f s (expected %.6f V)\n", before, changed_at, after, t,
        expected);
    CHECK(std::abs(before - 5.0) < 1e-6);
    CHECK(std::abs(after - expected) < 1e-6);
    CHECK(session.status().segments >= 1);
}

// Gate G13b.5: ten minutes of example 13 at speed 1 with memory flat (RSS
// within +-5 MB of the first minute), pause, resume and stop. Not part of
// the regular suites; run it explicitly:
//   engine_tests <ngspice> <scripts> "soak-events:" soak
TEST_CASE("soak-events: ten minutes of example 13 at speed 1 keep memory flat (G13b.5)")
{
    if (!test_soak) {
        std::printf("  skipped: run explicitly with \"soak-events:\" soak\n");
        return;
    }
    auto s = example("03_Blue_Pill_STM32F103/13_Blue_Pill_timer_PWM.snx");
    auto settings = s.settings();
    settings.speed = 1.0;
    settings.exact_edges = true;
    s.set_settings(settings);
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(board_request(s, {"pa0", "rc"}, sim::AnalogEngine::Events), error));
    REQUIRE(session.status().events_engine);
    const auto begin = std::chrono::steady_clock::now();
    std::uint64_t warm = 0;
    double low = 0;
    double high = 0;
    double next_report = 60.0;
    bool paused = false;
    while (session.status().sim_time < 600.0) {
        REQUIRE(session.active());
        REQUIRE(std::chrono::steady_clock::now() - begin < 900s);
        std::this_thread::sleep_for(200ms);
        const auto status = session.status();
        if (!paused && status.sim_time >= 300.0) {
            // Pause for 5 s of wall time: the circuit's time stands still.
            paused = true;
            session.pause();
            // The helpers' time limit counts from here, not from the soak's start.
            wait_paused(session, 300.0, std::chrono::steady_clock::now());
            const double at = session.status().sim_time;
            std::this_thread::sleep_for(5s);
            CHECK(session.status().state == sim::RunState::Paused);
            CHECK(session.status().sim_time == at);
            session.resume();
            run_until(session, at + 1.0, std::chrono::steady_clock::now());
            std::printf("  paused at %.4f s for 5 s, resumed\n", at);
        }
        if (status.sim_time >= next_report) {
            const auto memory = sim::current_process_memory();
            if (warm == 0) {
                warm = memory.resident_bytes;
            }
            const double change = (static_cast<double>(memory.resident_bytes) - static_cast<double>(warm)) / 1e6;
            low = std::min(low, change);
            high = std::max(high, change);
            std::printf("  %6.0f s simulated after %6.0f s: resident %.1f MB (%+.2f MB since 60 s), %.3fx\n",
                status.sim_time, std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count(),
                static_cast<double>(memory.resident_bytes) / 1e6, change, status.achieved_factor);
            std::fflush(stdout);
            next_report += 60.0;
        }
    }
    session.stop();
    CHECK(session.status().state == sim::RunState::Stopped);
    CHECK(!session.active());
    std::printf("  resident set within %+.2f .. %+.2f MB of the first minute\n", low, high);
    CHECK(low >= -5.0);
    CHECK(high <= 5.0);
}

// Gate G14b.5: ten minutes of example 74 at speed 1, its 200 Hz pulse
// switching the 4N25's phototransistor and IN1 toggled every 30 s through
// the PC817's: the run stays on the event engine with no chattering
// diagnostic (a Zeno stop would end it) and memory flat (RSS within +-5 MB
// of the first minute). Run it explicitly:
//   engine_tests <ngspice> <scripts> "soak-events:" soak
TEST_CASE("soak-events: ten minutes of example 74 with its pulse keep running and memory flat (G14b.5)")
{
    if (!test_soak) {
        std::printf("  skipped: run explicitly with \"soak-events:\" soak\n");
        return;
    }
    auto s = example("01_Analog_circuits/74_Optocoupler_PC817_and_4N25.snx");
    auto settings = s.settings();
    settings.speed = 1.0;
    s.set_settings(settings);
    const auto in1 = designator(s, "IN1");
    REQUIRE(in1 != model::no_id);
    sim::SimulationSession session;
    std::string error;
    REQUIRE(session.start(board_request(s, {"out", "out2"}, sim::AnalogEngine::Events), error));
    REQUIRE(session.status().events_engine);
    const auto begin = std::chrono::steady_clock::now();
    std::uint64_t warm = 0;
    double low = 0;
    double high = 0;
    double next_report = 60.0;
    double next_toggle = 30.0;
    bool in1_on = false;
    while (session.status().sim_time < 600.0) {
        REQUIRE(session.active());
        REQUIRE(std::chrono::steady_clock::now() - begin < 900s);
        std::this_thread::sleep_for(200ms);
        const auto status = session.status();
        if (status.sim_time >= next_toggle) {
            in1_on = !in1_on;
            session.set_control(in1, in1_on ? 1.0 : 0.0);
            next_toggle += 30.0;
        }
        if (status.sim_time >= next_report) {
            const auto memory = sim::current_process_memory();
            if (warm == 0) {
                warm = memory.resident_bytes;
            }
            const double change = (static_cast<double>(memory.resident_bytes) - static_cast<double>(warm)) / 1e6;
            low = std::min(low, change);
            high = std::max(high, change);
            std::printf("  %6.0f s simulated after %6.0f s: resident %.1f MB (%+.2f MB since 60 s), %.3fx\n",
                status.sim_time, std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count(),
                static_cast<double>(memory.resident_bytes) / 1e6, change, status.achieved_factor);
            std::fflush(stdout);
            next_report += 60.0;
        }
    }
    REQUIRE(session.status().events_engine);
    for (const auto& d : session.diagnostics()) {
        CHECK(d.message.find("Zeno") == std::string::npos);
    }
    session.stop();
    CHECK(!session.active());
    std::printf("  resident set within %+.2f .. %+.2f MB of the first minute\n", low, high);
    CHECK(low >= -5.0);
    CHECK(high <= 5.0);
}
