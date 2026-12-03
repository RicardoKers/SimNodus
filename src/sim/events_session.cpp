// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// SimNodus's event engine in the simulation session (experiment E-13,
// SN-313). It is selected by the request (the window's Simulate > Event-Driven
// Analog Engine, SN-319) or by SIMNODUS_ANALOG_ENGINE=events; a circuit the
// engine cannot run goes to ngspice, with an Info diagnostic that lists why.
//
// The run reuses everything of the ngspice path but the engine: rings,
// latest_, controls (bounce, slew, detents), pacing, pause, pause_at, stop,
// value changes, serial links and the boards. What differs, by construction:
// - No segments: one continuous solution from the first segment's deck
//   (segment_deck at t0 = 0, the same initial conditions). A value change
//   compiles the circuit again and continues from the present charges and
//   fluxes, as the next ngspice segment would start from them.
// - Points come on the output grid (the maximum step) and on both sides of
//   every input change (board edges, controls), so a square wave stays
//   square and the extremes of an RC driven by it are points.
// - Exact edges (ADR 0093): the circuit goes from edge to edge and never past
//   the time up to which the firmware's edges are known (drive_changes);
//   drives_at gives the drive after each edge. Without exact edges, or for a
//   board that reports its edges late, the drive is its average over each
//   output step (ADR 0091), held over that step.
// - Schmitt inputs (MCU-04) are watches of the engine: a crossing stops the
//   flow at its instant, which reaches the firmware as changed_ns; a jump
//   across a threshold (an input change, a mode event) counts as well.
#include "simulation_session.hpp"

#include "analog/circuit.hpp"
#include "analog/deck.hpp"
#include "analog/engine.hpp"

#include <Eigen/Core>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace simnodus::sim {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

std::string environment(const char* name)
{
#ifdef _MSC_VER
    char* value = nullptr;
    std::size_t size = 0;
    std::string text;
    if (_dupenv_s(&value, &size, name) == 0 && value) {
        text = value;
    }
    std::free(value);
    return text;
#else
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
#endif
}

std::uint64_t to_ns(double seconds)
{
    return static_cast<std::uint64_t>(std::llround(std::max(0.0, seconds) * 1e9));
}

std::string joined(const std::vector<std::string>& items, std::size_t most)
{
    std::string text;
    for (std::size_t i = 0; i < items.size() && i < most; ++i) {
        text += (i ? "; " : "") + items[i];
    }
    if (items.size() > most) {
        text += "; and " + std::to_string(items.size() - most) + " more";
    }
    return text;
}

} // namespace

AnalogEngine analog_engine_from_environment()
{
    return analog::lower(environment("SIMNODUS_ANALOG_ENGINE")) == "events" ? AnalogEngine::Events : AnalogEngine::Ngspice;
}

bool uses_exact_edges(const model::SimulationSettings& settings, AnalogEngine engine)
{
    const AnalogEngine wanted = engine == AnalogEngine::FromEnvironment ? analog_engine_from_environment() : engine;
    return settings.exact_edges || wanted == AnalogEngine::Events;
}

std::vector<SimulationSession::SentInput> SimulationSession::sent_inputs() const
{
    std::lock_guard lock(mutex_);
    return {sent_inputs_.begin(), sent_inputs_.end()};
}

std::unique_ptr<analog::Circuit> SimulationSession::compile_events_circuit(bool interactive,
    std::vector<std::string>& reasons)
{
    // The first segment's deck at t0 = 0, with the parts' initial conditions:
    // the engine's time is the run's time, so periodic sources need no shift.
    const double length = interactive ? std::max(settings_.segment, settings_.max_step * 10) : settings_.transient_stop;
    const analog::Deck deck = analog::read_deck(segment_deck(0.0, length, interactive));
    reasons = deck.errors;
    auto circuit = std::make_unique<analog::Circuit>(analog::Circuit::compile(deck));
    for (const auto& u : circuit->unsupported) {
        reasons.push_back(u.element + ": " + u.reason);
    }
    reasons.insert(reasons.end(), circuit->errors.begin(), circuit->errors.end());
    // A requested vector the deck has must be an unknown; one it does not
    // have (a probe's net that is gone) gives no points, as with ngspice.
    std::set<std::string> in_deck;
    for (const auto& e : deck.elements) {
        in_deck.insert(e.nodes.begin(), e.nodes.end());
        in_deck.insert(analog::lower(e.name) + "#branch");
    }
    for (const auto& name : save_vectors_) {
        if (circuit->find_unknown(name) < 0 && in_deck.count(name)) {
            reasons.push_back(name + ": not a value the engine computes");
        }
    }
    if (!reasons.empty()) {
        return nullptr;
    }
    return circuit;
}

void SimulationSession::choose_events_engine(bool interactive)
{
    events_circuit_.reset();
    const AnalogEngine choice = request_.analog_engine == AnalogEngine::FromEnvironment ? analog_engine_from_environment()
                                                                                        : request_.analog_engine;
    if (choice != AnalogEngine::Events) {
        return;
    }
    std::vector<std::string> reasons;
    auto circuit = compile_events_circuit(interactive, reasons);
    std::string note;
    if (!circuit) {
        note = "Analog engine: ngspice. SimNodus events (experimental) cannot run this circuit: " + joined(reasons, 6) + ".";
    } else {
        note = "Analog engine: SimNodus events (experimental).";
        if (!circuit->approximations.empty()) {
            note += " Approximate: " + joined(circuit->approximations, 6) + ".";
        }
    }
    if (interactive && !request_.mcus.empty()) {
        note += " Microcontroller edges are exact on this engine (DE13).";
    }
    diagnostics_.push_back({netlist::Severity::Info, "analog-engine", note, {}, std::nullopt});
    // The editor gets the note the way it gets the boards' messages.
    wifi_notes_.emplace_back(model::no_id, note);
    if (circuit) {
        events_circuit_ = std::move(circuit);
        std::lock_guard lock(mutex_);
        status_.events_engine = true;
    }
}

void SimulationSession::run_events_interactive()
{
    // The boards start first; the circuit waits for the firmware.
    if (!start_mcus()) {
        stop_mcus();
        std::lock_guard lock(mutex_);
        if (status_.state != RunState::Failed) {
            status_.state = RunState::Stopped;
        }
        return;
    }
    const double h = settings_.max_step > 0.0 ? settings_.max_step : 1e-4;
    const double segment = std::max(settings_.segment, h * 10);
    const std::uint64_t lead_ns = request_.mcu_lead_us * 1000;

    // The engine's inputs: controls (lower-case source names) and board pins,
    // grouped by board.
    struct ControlInput {
        int index = 0;
        std::string key;
    };
    struct DriveInput {
        int index = 0;
        std::size_t pin = 0;
        bool conductance = false;
    };
    struct Board {
        mcu::McuBackend* runner = nullptr;
        EdgeFeed* feed = nullptr; // exact edges; null: the drive averaged over each output step
        std::vector<DriveInput> inputs;
    };
    // A saved vector: its unknown, latest_'s entry and its ring, if any.
    struct Slot {
        int unknown = 0;
        double* latest = nullptr;
        SampleRing* ring = nullptr;
    };
    // An input watch's unknowns (-1: ground) and the engine's watch (-1: none,
    // a pin on ground, which the ngspice path does not read either).
    struct PinWatch {
        int node = -1;
        int ground = -1;
        int id = -1;
        std::vector<double>* points = nullptr; // analog_points_'s entry of its board
    };
    std::vector<ControlInput> controls;
    std::vector<Board> boards;
    std::vector<Slot> slots;
    std::vector<PinWatch> watches(input_watches_.size());
    std::vector<std::size_t> watch_owner; // engine watch -> input watch

    auto bind = [&](const analog::Circuit& c) {
        controls.clear();
        boards.clear();
        for (const auto& [source, ref] : external_refs_) {
            const int index = c.find_input(source);
            if (index < 0) {
                continue;
            }
            mcu::McuBackend* runner = ref.cache->runner;
            auto board = std::find_if(boards.begin(), boards.end(), [&](const Board& b) { return b.runner == runner; });
            if (board == boards.end()) {
                Board b;
                b.runner = runner;
                for (auto& feed : edge_feeds_) {
                    if (feed.runner == runner) {
                        b.feed = &feed;
                    }
                }
                boards.push_back(std::move(b));
                board = std::prev(boards.end());
            }
            board->inputs.push_back({index, ref.pin, ref.conductance});
        }
        for (const auto& input : c.inputs) {
            if (!external_refs_.count(input.name)) {
                controls.push_back({c.find_input(input.name), input.name});
            }
        }
        for (std::size_t i = 0; i < input_watches_.size(); ++i) {
            const auto& w = input_watches_[i];
            watches[i].node = w.node == "0" ? -1 : c.find_unknown(w.node);
            watches[i].ground = w.ground == "0" ? -1 : c.find_unknown(w.ground);
            watches[i].points = &analog_points_[w.runner];
        }
        std::lock_guard lock(mutex_);
        slots.clear();
        for (const auto& name : save_vectors_) {
            Slot s;
            s.unknown = c.find_unknown(name);
            if (s.unknown < 0) {
                continue; // not in this circuit (see compile_events_circuit)
            }
            s.latest = &latest_[name];
            if (const auto ring = rings_.find(name); ring != rings_.end()) {
                s.ring = ring->second.get();
            }
            slots.push_back(s);
        }
    };

    analog::Circuit circuit = std::move(*events_circuit_);
    events_circuit_.reset();
    bind(circuit);
    // The inputs at 0: the controls' values and the boards' drives.
    {
        std::lock_guard lock(mutex_);
        for (const auto& ci : controls) {
            const auto it = controls_.find(ci.key);
            circuit.inputs[static_cast<std::size_t>(ci.index)].initial = it == controls_.end() ? 0.0 : it->second;
        }
    }
    for (const auto& b : boards) {
        const auto drives = b.runner->drives_at(0);
        for (const auto& d : b.inputs) {
            if (d.pin < drives.size()) {
                circuit.inputs[static_cast<std::size_t>(d.index)].initial =
                    d.conductance ? drives[d.pin].conductance : drives[d.pin].current;
            }
        }
    }
    analog::EngineOptions options;
    options.event_samples = false; // the loop places its own points
    analog::EventEngine engine(std::move(circuit), options);
    if (!engine.ok() || !engine.start()) {
        stop_mcus();
        fail("The analog engine could not start the circuit: " + engine.error(), nullptr);
        return;
    }

    wall_origin_ = std::chrono::steady_clock::now();
    sim_origin_ = 0.0;
    history_.clear();
    double last_speed = speed_;
    bool running = true;
    Eigen::VectorXd x;
    Eigen::VectorXd before;
    std::vector<std::pair<int, double>> changes;
    std::map<mcu::McuBackend*, std::uint64_t> base_ns; // circuit time each board's limit was last set from

    auto set_limit = [&](mcu::McuBackend* runner, std::uint64_t limit) {
        runner->set_limit_ns(limit);
        auto& base = base_ns[runner];
        base = std::max(base, limit > lead_ns ? limit - lead_ns : 0);
    };
    auto wait_for = [&](mcu::McuBackend* runner, std::uint64_t time) {
        if (runner->wait_time_ns(time, stop_requested_)) {
            return true;
        }
        if (!stop_requested_) {
            const auto failure = mcu_failure();
            fail(failure ? *failure : std::string("A microcontroller stopped before the circuit's time."), nullptr);
        }
        running = false;
        return false;
    };
    auto volts_of = [](const PinWatch& w, const Eigen::VectorXd& state) {
        return (w.node >= 0 ? state(w.node) : 0.0) - (w.ground >= 0 ? state(w.ground) : 0.0);
    };
    std::map<mcu::McuBackend*, model::Id> board_of;
    for (const auto& [id, runner] : mcus_) {
        board_of[runner.get()] = id;
    }
    {
        std::lock_guard lock(mutex_);
        sent_inputs_.clear();
    }
    // A level change of input watch i at time `at` (the crossing's instant).
    auto send = [&](std::size_t i, bool level, double at) {
        auto& iw = input_watches_[i];
        const std::uint64_t changed = to_ns(at);
        // Shown at the crossing, or where the board's limit already let the
        // firmware run (as the ngspice path's accepted point after it).
        const std::uint64_t shown = std::max(changed, base_ns[iw.runner]);
        {
            std::lock_guard lock(mutex_);
            iw.level = level;
            iw.sent = true;
            iw.time = at;
            const auto& names = iw.runner->pin_names();
            sent_inputs_.push_back({board_of[iw.runner], iw.pin < names.size() ? names[iw.pin] : std::string(), level,
                shown, changed});
            if (sent_inputs_.size() > 1024) {
                sent_inputs_.pop_front();
            }
        }
        iw.runner->set_input(iw.pin, level, shown, changed);
    };
    // The watch for the next change of input watch i: rising through the
    // high threshold while low, falling through the low one while high.
    auto arm = [&](std::size_t i) {
        const auto& iw = input_watches_[i];
        auto& w = watches[i];
        const double threshold = iw.level ? iw.model.input_low : iw.model.input_high;
        const int direction = iw.level ? -1 : 1;
        if (w.id >= 0) {
            engine.set_watch(w.id, -threshold, direction, true);
            return;
        }
        std::vector<std::pair<int, double>> terms;
        if (w.node >= 0) {
            terms.emplace_back(w.node, 1.0);
        }
        if (w.ground >= 0) {
            terms.emplace_back(w.ground, -1.0);
        }
        w.id = engine.add_watch(std::move(terms), -threshold, direction);
        if (watch_owner.size() <= static_cast<std::size_t>(w.id)) {
            watch_owner.resize(static_cast<std::size_t>(w.id) + 1);
        }
        watch_owner[static_cast<std::size_t>(w.id)] = i;
    };
    // After an input jump: levels the jump moved across a threshold.
    auto check_levels = [&](double at) {
        engine.state(x);
        for (std::size_t i = 0; i < watches.size(); ++i) {
            if (watches[i].id < 0) {
                continue;
            }
            const auto& iw = input_watches_[i];
            const bool level = mcu::schmitt(iw.level, volts_of(watches[i], x), iw.model);
            if (level != iw.level) {
                send(i, level, at);
                arm(i);
            }
        }
    };
    auto record = [&](double t, const Eigen::VectorXd& state, bool latest) {
        std::lock_guard lock(mutex_);
        for (const auto& s : slots) {
            const double v = state(s.unknown);
            if (latest) {
                *s.latest = v;
            }
            if (s.ring) {
                s.ring->push(t, v);
            }
        }
    };
    // Pin voltages for the ADC (ADR 0092: the firmware reads them with its lag).
    auto send_analog = [&](std::uint64_t ns, const Eigen::VectorXd& state) {
        for (auto& [runner, volts] : analog_points_) {
            std::fill(volts.begin(), volts.end(), std::nan(""));
        }
        for (std::size_t i = 0; i < watches.size(); ++i) {
            const auto& w = watches[i];
            if (w.id >= 0 && input_watches_[i].pin < w.points->size()) {
                (*w.points)[input_watches_[i].pin] = volts_of(w, state);
            }
        }
        for (const auto& [runner, volts] : analog_points_) {
            runner->set_analog(ns, volts);
        }
    };

    // Input levels at 0, as the ngspice path's first point sends them.
    engine.state(x);
    for (std::size_t i = 0; i < watches.size(); ++i) {
        if (watches[i].node < 0) {
            continue;
        }
        send(i, mcu::schmitt(false, volts_of(watches[i], x), input_watches_[i].model), 0.0);
        arm(i);
    }

    bool exact = false;
    for (const auto& b : boards) {
        exact = exact || b.feed;
    }
    // Edges ahead (ns, board), in time order from edge_next on; every exact
    // board's edges are known up to known_ns.
    std::vector<std::pair<std::uint64_t, std::size_t>> edges;
    std::size_t edge_next = 0;
    std::uint64_t known_ns = 0;
    auto feed = [&](double t) {
        const std::uint64_t now = to_ns(t);
        std::uint64_t known = std::numeric_limits<std::uint64_t>::max();
        bool added = false;
        for (std::size_t b = 0; b < boards.size(); ++b) {
            EdgeFeed* f = boards[b].feed;
            if (!f) {
                continue;
            }
            // The firmware runs to the window boundary below its limit. The
            // limit leads by at least a window, or no edge would ever be known.
            const std::uint64_t limit = now + std::max(lead_ns, f->window_ns);
            const std::uint64_t horizon = limit / f->window_ns * f->window_ns;
            if (horizon > f->done_ns) {
                set_limit(f->runner, limit);
                if (!wait_for(f->runner, horizon)) {
                    return;
                }
                for (const std::uint64_t e : f->runner->drive_changes(f->pins, f->done_ns, horizon)) {
                    edges.emplace_back(e, b);
                    added = true;
                }
                f->done_ns = horizon;
            }
            known = std::min(known, f->done_ns);
        }
        if (added) {
            edges.erase(edges.begin(), edges.begin() + static_cast<std::ptrdiff_t>(edge_next));
            edge_next = 0;
            std::sort(edges.begin(), edges.end());
        }
        known_ns = known;
    };
    auto grid_time = [h](std::int64_t k) {
        return static_cast<double>(std::llround(static_cast<double>(k) * h * 1e9)) * 1e-9;
    };

    std::int64_t k = 0;
    double grid = 0.0;
    double next_segment = segment;
    double next_control = kInf;
    while (running && !stop_requested_) {
        const double t = engine.time();
        const bool at_grid = t >= grid;
        if (at_grid) {
            engine.state(x);
            record(t, x, true);
            {
                std::lock_guard lock(mutex_);
                status_.sim_time = t;
            }
            send_analog(to_ns(t), x);
            // Lockstep window: the firmware stays within mcu_lead_us of the
            // circuit in both directions (as the ngspice path's data handler).
            const auto analog_us = static_cast<std::uint64_t>(t * 1e6);
            for (auto& [id, runner] : mcus_) {
                set_limit(runner.get(), (analog_us + request_.mcu_lead_us) * 1000);
                if (analog_us > request_.mcu_lead_us && !wait_for(runner.get(), (analog_us - request_.mcu_lead_us) * 1000)) {
                    break;
                }
            }
            if (!running) {
                break;
            }
            pass_serial_bytes();
            pace_and_pause(t, last_speed);
            if (stop_requested_) {
                break;
            }
            grid = grid_time(++k);
            if (t >= next_segment) {
                next_segment += segment;
                {
                    std::lock_guard lock(mutex_);
                    status_.segments += 1;
                }
                if (const auto failure = mcu_failure()) {
                    fail(*failure, nullptr);
                    break;
                }
            }
        }
        // A value changed (SN-232): the circuit is compiled again and goes on
        // from here. A paused run takes it when it resumes.
        if (resegment_requested_ && !pause_requested_) {
            resegment_requested_ = false;
            std::vector<std::string> reasons;
            auto next = compile_events_circuit(true, reasons);
            if (!next) {
                fail("After the value change SimNodus events cannot run the circuit (" + joined(reasons, 3)
                        + "); start the run again, it will use ngspice.",
                    nullptr);
                break;
            }
            if (next->names != engine.circuit().names) {
                fail("The value change altered the circuit's nodes; start the run again.", nullptr);
                break;
            }
            if (!engine.replace_circuit(std::move(*next))) {
                fail("The analog engine stopped after the value change: " + engine.error(), nullptr);
                break;
            }
            bind(engine.circuit());
            {
                std::lock_guard lock(mutex_);
                status_.segments += 1;
            }
            check_levels(t);
        }

        // Inputs that change now: board edges, controls, averaged drives.
        changes.clear();
        bool sharp = false; // a real step: points on both sides of it
        while (edge_next < edges.size() && static_cast<double>(edges[edge_next].first) * 1e-9 <= t) {
            const auto edge = edges[edge_next];
            while (edge_next < edges.size() && edges[edge_next] == edge) {
                ++edge_next; // a board's edges on several pins at one instant
            }
            const Board& b = boards[edge.second];
            const auto drives = b.runner->drives_at(edge.first);
            for (const auto& d : b.inputs) {
                if (d.pin < drives.size()) {
                    const double v = d.conductance ? drives[d.pin].conductance : drives[d.pin].current;
                    if (v != engine.input(d.index)) {
                        changes.emplace_back(d.index, v);
                        sharp = true;
                    }
                }
            }
        }
        next_control = kInf;
        {
            std::lock_guard lock(mutex_);
            for (const auto& ci : controls) {
                const auto it = controls_.find(ci.key);
                double v = 0.0;
                bool slewing = false;
                if (it != controls_.end()) {
                    v = it->second;
                    if (const auto s = slews_.find(ci.key); s != slews_.end()) {
                        // Held over each step: a knob turned at a rate moves in steps of the output grid.
                        v = slewed(s->second, it->second, t);
                        slewing = true;
                    } else if (const auto bounce = bounces_.find(ci.key); bounce != bounces_.end()) {
                        // A boundary just reached counts as passed.
                        const double since = t - bounce->second.start + 1e-12;
                        if (since >= 0 && since < 3.5e-3) {
                            v = bounce_value(since, it->second, bounce->second.previous);
                            next_control = std::min(next_control, bounce->second.start + bounce_next(since));
                        }
                    }
                }
                if (v != engine.input(ci.index)) {
                    changes.emplace_back(ci.index, v);
                    sharp = sharp || !slewing;
                }
            }
        }
        if (at_grid) {
            // Boards without exact edges: their average over the coming step.
            for (const auto& b : boards) {
                if (b.feed) {
                    continue;
                }
                const std::uint64_t from = to_ns(t);
                const std::uint64_t to = to_ns(grid);
                set_limit(b.runner, to + lead_ns);
                if (!wait_for(b.runner, to)) {
                    break;
                }
                const auto drives = b.runner->average_drives(from, to);
                for (const auto& d : b.inputs) {
                    if (d.pin < drives.size()) {
                        const double v = d.conductance ? drives[d.pin].conductance : drives[d.pin].current;
                        if (v != engine.input(d.index)) {
                            changes.emplace_back(d.index, v);
                        }
                    }
                }
            }
            if (!running) {
                break;
            }
        }
        if (!changes.empty()) {
            const std::uint64_t ns = to_ns(t);
            if (sharp) {
                // The value just before (a grid point has recorded it already);
                // the ADC sees the old value up to 1 ns before the step.
                engine.state(before);
                if (!at_grid) {
                    record(t, before, false);
                }
                send_analog(ns > 0 ? ns - 1 : 0, before);
            }
            if (!engine.set_inputs(changes)) {
                fail("The analog engine stopped: " + engine.error(), nullptr);
                break;
            }
            if (sharp) {
                engine.state(x);
                record(t, x, true);
                send_analog(ns, x);
            }
            check_levels(t);
        }

        // The next instant: the grid, an edge, a bounce boundary, or where the
        // firmware's edges stop being known.
        if (exact && static_cast<double>(known_ns) * 1e-9 <= t) {
            feed(t);
            if (!running) {
                break;
            }
        }
        double target = grid;
        if (edge_next < edges.size()) {
            target = std::min(target, static_cast<double>(edges[edge_next].first) * 1e-9);
        }
        target = std::min(target, next_control);
        if (exact) {
            target = std::min(target, static_cast<double>(known_ns) * 1e-9);
        }
        for (;;) {
            const auto stop = engine.advance(target);
            if (stop.kind == analog::EventEngine::Stop::Kind::error) {
                fail("The analog engine stopped: " + engine.error(), nullptr);
                running = false;
                break;
            }
            if (stop.kind != analog::EventEngine::Stop::Kind::watch) {
                break;
            }
            // An input crossed its threshold: the level goes to the firmware
            // with the crossing's instant.
            const std::size_t i = watch_owner[static_cast<std::size_t>(stop.watch)];
            send(i, !input_watches_[i].level, engine.time());
            arm(i);
        }
    }
    stop_mcus();
    std::lock_guard lock(mutex_);
    if (status_.state != RunState::Failed) {
        status_.state = RunState::Stopped;
    }
}

void SimulationSession::run_events_transient()
{
    const double stop_time = settings_.transient_stop;
    analog::EngineOptions options;
    options.output_step = settings_.transient_max_step > 0.0 ? settings_.transient_max_step : stop_time / 1000.0;
    options.event_samples = true; // both sides of every switching instant
    analog::Circuit circuit = std::move(*events_circuit_);
    events_circuit_.reset();
    struct Slot {
        int unknown = 0;
        double* latest = nullptr;
        SampleRing* ring = nullptr;
        std::vector<double>* kept = nullptr;
    };
    std::vector<Slot> slots;
    {
        std::lock_guard lock(mutex_);
        for (const auto& name : save_vectors_) {
            Slot s;
            s.unknown = circuit.find_unknown(name);
            if (s.unknown < 0) {
                continue; // not in this circuit (see compile_events_circuit)
            }
            s.latest = &latest_[name];
            if (const auto ring = rings_.find(name); ring != rings_.end()) {
                s.ring = ring->second.get();
                s.kept = &transient_.vectors[name];
            }
            slots.push_back(s);
        }
    }
    double last = -1.0; // time of the last point
    auto keep_point = [&](double t, const Eigen::VectorXd& x) {
        last = t;
        std::lock_guard lock(mutex_);
        const bool keep = transient_.time.size() < request_.transient_limit;
        if (keep) {
            transient_.time.push_back(t);
        } else {
            transient_.truncated = true;
        }
        for (const auto& s : slots) {
            const double v = x(s.unknown);
            *s.latest = v;
            if (s.ring) {
                s.ring->push(t, v);
                if (keep) {
                    s.kept->push_back(v);
                }
            }
        }
        status_.sim_time = t;
        status_.progress = stop_time > 0 ? std::min(1.0, t / stop_time) : 0.0;
    };
    analog::EventEngine engine(std::move(circuit), options);
    engine.set_sink([&](double t, const Eigen::VectorXd& x, bool) { keep_point(t, x); });
    if (!engine.ok() || !engine.start()) {
        fail("The analog engine could not start the circuit: " + engine.error(), nullptr);
        return;
    }
    // Slices, so that Stop is seen while it runs.
    const double slice = std::max(stop_time / 1000.0, options.output_step);
    for (long long n = 1; !stop_requested_ && engine.time() < stop_time; ++n) {
        const auto stop = engine.advance(std::min(stop_time, static_cast<double>(n) * slice));
        if (stop.kind == analog::EventEngine::Stop::Kind::error) {
            fail("The analog engine stopped: " + engine.error(), nullptr);
            return;
        }
    }
    if (engine.time() >= stop_time && last < stop_time - (1e-15 + 1e-13 * stop_time)) {
        // The last point is the stop time, as ngspice's, also off the grid.
        Eigen::VectorXd x;
        engine.state(x);
        keep_point(engine.time(), x);
    }
    std::lock_guard lock(mutex_);
    if (status_.state != RunState::Failed) {
        status_.state = engine.time() >= stop_time ? RunState::Finished : RunState::Stopped;
    }
}

} // namespace simnodus::sim
