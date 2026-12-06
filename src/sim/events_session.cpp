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
#include "devices/logic.hpp"
#include "model/engineering.hpp"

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

bool SimulationSession::use_event_models(bool interactive) const
{
    const AnalogEngine choice = request_.analog_engine == AnalogEngine::FromEnvironment ? analog_engine_from_environment()
                                                                                        : request_.analog_engine;
    if (choice != AnalogEngine::Events || !interactive || !request_.library) {
        return false;
    }
    const auto& library = *request_.library;
    const auto& components = request_.schematic.components();
    bool any = false;
    for (const auto& c : components) {
        const auto* d = library.find(c.type);
        if (d && d->block) {
            return false; // the parts inside a block keep their SPICE models (not yet covered)
        }
        any = any || (d && d->events);
    }
    if (!any) {
        return false;
    }
    // The whole circuit with the event models, as compile_events_circuit
    // will read it: if the engine cannot run something else in it, the run
    // goes to ngspice with the SPICE models.
    const auto trial = netlist::generate_netlist(
        request_.schematic, library, {interactive, 0.0, request_.current_probes, true});
    if (!trial.ok()) {
        return false;
    }
    const double step = settings_.max_step > 0.0 ? settings_.max_step : 1e-4;
    const analog::Deck deck = analog::read_deck(netlist::build_deck(trial, "SimNodus",
        {".options method=gear", ".tran " + model::spice_number(step) + " " + model::spice_number(10 * step) + " 0 "
                + model::spice_number(step) + " uic"}));
    return deck.errors.empty() && analog::Circuit::compile(deck).supported();
}

bool SimulationSession::prepare_logic(std::string& error)
{
    const auto& library = *request_.library;
    auto lower_text = [](std::string s) { return analog::lower(s); };
    for (const auto& c : request_.schematic.components()) {
        const auto* d = library.find(c.type);
        if (!d || !d->events) {
            continue;
        }
        const auto& m = *d->events;
        auto parameters = d->default_parameters();
        for (const auto& [name, value] : c.parameters) {
            parameters[name] = value;
        }
        const auto delay_ns = static_cast<std::uint64_t>(std::llround(m.delay * 1e9));
        parameters["@delay_ns"] = std::to_string(delay_ns);
        LogicElement e;
        e.component = c.id;
        e.designator = c.designator;
        e.pins = m.pins;
        std::string why;
        e.device = devices::make_logic_device(m.kind, m.pins, m.outputs, m.bidirectional, parameters, why);
        if (!e.device) {
            error = c.designator + ": " + (why.empty() ? "SimNodus has no logic of kind \"" + m.kind + "\"" : why) + ".";
            return false;
        }
        auto net_of = [&](const std::string& pin) {
            const auto it = netlist_.pin_node.find({c.id, pin});
            return it == netlist_.pin_node.end() ? std::string() : lower_text(it->second);
        };
        auto source_of = [&](const std::string& name) {
            for (const auto& x : netlist_.externals) {
                if (x.component == c.id && x.name == name) {
                    return lower_text(x.source);
                }
            }
            return std::string();
        };
        const std::string ground = m.ground_pin.empty() ? std::string("0") : net_of(m.ground_pin);
        double supply_volts = 0.0;
        if (!m.supply_parameter.empty()) {
            const auto value = model::parse_engineering(parameters[m.supply_parameter]);
            supply_volts = value ? *value : 0.0;
        }
        const std::string supply_net = m.supply_pin.empty() ? std::string() : net_of(m.supply_pin);
        const std::size_t index = logic_.size();
        for (std::size_t i = 0; i < m.pins.size(); ++i) {
            const std::string& pin = m.pins[i];
            const bool output = m.is_output(pin);
            e.output.push_back(output);
            e.state_source.emplace_back();
            e.enable_source.emplace_back();
            if (output) {
                e.state_source.back() = source_of(lower_text(pin) + "_s");
                e.enable_source.back() = source_of(lower_text(pin) + "_e");
                for (const auto& s : {e.state_source.back(), e.enable_source.back()}) {
                    if (!s.empty()) {
                        logic_sources_.insert(s);
                    }
                }
                if (!m.is_input(pin)) {
                    continue;
                }
            }
            LogicInput in;
            in.element = index;
            in.pin = i;
            in.node = net_of(pin);
            in.ground = ground.empty() ? std::string("0") : ground;
            const auto& t = m.threshold_of(pin);
            if (t.volts) {
                in.reference_volts = 1.0; // the fractions are volts
            } else {
                in.reference = t.of.empty() ? supply_net : net_of(t.of);
                in.reference_volts = t.of.empty() && supply_net.empty() ? supply_volts : 0.0;
            }
            in.fall = t.fall;
            in.rise = t.rise;
            in.fall_offset = t.fall_offset;
            in.rise_offset = t.rise_offset;
            in.steps = t.steps;
            if (!in.node.empty() && in.node != "0") {
                logic_inputs_.push_back(std::move(in));
            }
        }
        logic_labels_.push_back(
            c.designator + " (" + d->name + (delay_ns > 0 ? ", " + std::to_string(delay_ns) + " ns" : std::string()) + ")");
        logic_.push_back(std::move(e));
    }
    return true;
}

std::unique_ptr<analog::Circuit> SimulationSession::compile_events_circuit(bool interactive,
    std::vector<std::string>& reasons)
{
    // The first segment's deck at t0 = 0, with the parts' initial conditions:
    // the engine's time is the run's time, so periodic sources need no shift.
    const double length = interactive ? std::max(settings_.segment, settings_.max_step * 10) : settings_.transient_stop;
    const analog::Deck deck = analog::read_deck(segment_deck(0.0, length, interactive));
    reasons = deck.errors;
    analog::CircuitOptions options;
    // The sampled sources' longest interval (E-14 phase 3); the environment
    // may change it for the experiment's measurements.
    if (const auto hold = analog::parse_number(environment("SIMNODUS_EVENTS_HOLD_STEP")); hold && *hold > 0.0) {
        options.hold_step = *hold;
    }
    auto circuit = std::make_unique<analog::Circuit>(analog::Circuit::compile(deck, options));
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
        if (!logic_labels_.empty()) {
            // E-14: the logic runs as events; its outputs step instead of ramping.
            note += " Digital elements (outputs step after their delay): " + joined(logic_labels_, 6) + ".";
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
    // Logic elements (E-14): an output's state and enable inputs of the
    // engine, and each logic input's unknowns and its two watches (rising
    // through its rise threshold, falling through its fall threshold).
    struct LogicOut {
        std::size_t element = 0;
        std::size_t pin = 0;
        int state = -1;
        int enable = -1;
    };
    struct LogicWatch {
        int node = -1;
        int ground = -1;
        int reference = -1;
        int rise_id = -1;
        int fall_id = -1;
    };
    std::vector<LogicOut> logic_outs;
    std::vector<LogicWatch> logic_watches(logic_inputs_.size());
    std::vector<long long> logic_owner; // engine watch -> logic input, -1 for none
    std::vector<int> needed; // the unknowns the loop reads (recorded, watched)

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
            if (!external_refs_.count(input.name) && !logic_sources_.count(input.name)) {
                controls.push_back({c.find_input(input.name), input.name});
            }
        }
        for (std::size_t i = 0; i < input_watches_.size(); ++i) {
            const auto& w = input_watches_[i];
            watches[i].node = w.node == "0" ? -1 : c.find_unknown(w.node);
            watches[i].ground = w.ground == "0" ? -1 : c.find_unknown(w.ground);
            watches[i].points = &analog_points_[w.runner];
        }
        logic_outs.clear();
        for (std::size_t e = 0; e < logic_.size(); ++e) {
            for (std::size_t p = 0; p < logic_[e].pins.size(); ++p) {
                if (!logic_[e].output[p]) {
                    continue;
                }
                LogicOut o{e, p, -1, -1};
                if (!logic_[e].state_source[p].empty()) {
                    o.state = c.find_input(logic_[e].state_source[p]);
                }
                if (!logic_[e].enable_source[p].empty()) {
                    o.enable = c.find_input(logic_[e].enable_source[p]);
                }
                if (o.state >= 0 || o.enable >= 0) {
                    logic_outs.push_back(o);
                }
            }
        }
        auto unknown = [&](const std::string& net) { return net.empty() || net == "0" ? -1 : c.find_unknown(net); };
        for (std::size_t i = 0; i < logic_inputs_.size(); ++i) {
            logic_watches[i].node = unknown(logic_inputs_[i].node);
            logic_watches[i].ground = unknown(logic_inputs_[i].ground);
            logic_watches[i].reference = unknown(logic_inputs_[i].reference);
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
        needed.clear();
        for (const auto& s : slots) {
            needed.push_back(s.unknown);
        }
        for (const auto& w : watches) {
            needed.insert(needed.end(), {w.node, w.ground});
        }
        for (const auto& w : logic_watches) {
            needed.insert(needed.end(), {w.node, w.ground, w.reference});
        }
        std::erase(needed, -1);
        std::sort(needed.begin(), needed.end());
        needed.erase(std::unique(needed.begin(), needed.end()), needed.end());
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
    // A logic output's state (0 low, 1 high, a fraction for an analog level)
    // and enable (0 released).
    auto logic_state = [&](const LogicOut& o) {
        const auto out = logic_[o.element].device->output(o.pin);
        return out.driven && out.high ? out.strength : 0.0;
    };
    auto logic_enable = [&](const LogicOut& o) {
        return logic_[o.element].device->output(o.pin).driven ? 1.0 : 0.0;
    };
    for (const auto& o : logic_outs) {
        if (o.state >= 0) {
            circuit.inputs[static_cast<std::size_t>(o.state)].initial = logic_state(o);
        }
        if (o.enable >= 0) {
            circuit.inputs[static_cast<std::size_t>(o.enable)].initial = logic_enable(o);
        }
    }
    analog::EngineOptions options;
    // Both sides of every mode event go to the history: a switch that turns
    // inside a step (a diode that conducts picoseconds after an edge) is not
    // drawn as a ramp to the next point. The loop places the others.
    options.event_samples = true;
    options.settle_samples = true;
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
    // Logic inputs (E-14): g = V(in) - V(gnd) - r (V(ref) - V(gnd)) - r volts,
    // with r the rise or the fall fraction.
    auto logic_terms = [&](const LogicWatch& w, double r) {
        std::map<int, double> sum;
        if (w.node >= 0) {
            sum[w.node] += 1.0;
        }
        if (w.ground >= 0) {
            sum[w.ground] += r - 1.0;
        }
        if (w.reference >= 0) {
            sum[w.reference] -= r;
        }
        std::vector<std::pair<int, double>> terms;
        for (const auto& [k, a] : sum) {
            if (a != 0.0) {
                terms.emplace_back(k, a);
            }
        }
        return terms;
    };
    // A code input's (steps > 0) watches are the steps above and below its code.
    // Each fires a nanovolt past its threshold: an input resting exactly on a
    // threshold (a converter's input at a code boundary) would otherwise read
    // its rounding noise as crossings back and forth at one instant.
    constexpr double kLogicMargin = 1e-9;
    auto arm_logic = [&](std::size_t i) {
        const auto& in = logic_inputs_[i];
        auto& w = logic_watches[i];
        const bool code = in.steps > 0;
        const double up = code ? in.rise * (in.code + 1.0) / in.steps : in.rise;
        const double down = code ? in.rise * static_cast<double>(in.code) / in.steps : in.fall;
        const bool rise_on = code ? in.code + 1 < static_cast<std::uint32_t>(in.steps) : !in.level;
        const bool fall_on = code ? in.code > 0 : in.level;
        const double c_up = -up * in.reference_volts - in.rise_offset - kLogicMargin;
        const double c_down = -down * in.reference_volts - in.fall_offset + kLogicMargin;
        if (w.rise_id < 0) {
            w.rise_id = engine.add_watch(logic_terms(w, up), c_up, 1);
            w.fall_id = engine.add_watch(logic_terms(w, down), c_down, -1);
            const auto most = static_cast<std::size_t>(std::max(w.rise_id, w.fall_id)) + 1;
            if (logic_owner.size() < most) {
                logic_owner.resize(most, -1);
            }
            logic_owner[static_cast<std::size_t>(w.rise_id)] = static_cast<long long>(i);
            logic_owner[static_cast<std::size_t>(w.fall_id)] = static_cast<long long>(i);
        }
        if (code) {
            engine.set_watch(w.rise_id, logic_terms(w, up), c_up, 1, rise_on);
            engine.set_watch(w.fall_id, logic_terms(w, down), c_down, -1, fall_on);
        } else {
            engine.set_watch(w.rise_id, c_up, 1, rise_on);
            engine.set_watch(w.fall_id, c_down, -1, fall_on);
        }
    };
    // Input i's voltage and its reference's in `state`.
    auto logic_volts = [&](std::size_t i, const Eigen::VectorXd& state) {
        const auto& in = logic_inputs_[i];
        const auto& w = logic_watches[i];
        auto volts = [&](int k) { return k >= 0 ? state(k) : 0.0; };
        const double v = volts(w.node) - volts(w.ground);
        const double reference = w.reference >= 0 ? volts(w.reference) - volts(w.ground) : in.reference_volts;
        return std::pair{v, reference};
    };
    // The level input i reads from `state`, from its present level (hysteresis).
    auto logic_level = [&](std::size_t i, const Eigen::VectorXd& state) {
        const auto& in = logic_inputs_[i];
        const auto [v, reference] = logic_volts(i, state);
        return in.level ? v > in.fall * reference + in.fall_offset : v > in.rise * reference + in.rise_offset;
    };
    // The code input i reads (as the A/D converters' SPICE models: the
    // reference at least 1 uV, the code limited to 0..steps-1); its present
    // code while within a millionth of a step of it, so a crossing just
    // reached is not read back as the code before it. Otherwise a voltage
    // within rounding of a boundary reads the code above it, as exact
    // arithmetic would (an input of exactly half the reference reads half the codes).
    auto logic_code = [&](std::size_t i, const Eigen::VectorXd& state) {
        const auto& in = logic_inputs_[i];
        const auto [v, reference] = logic_volts(i, state);
        const double unit = in.rise * std::max(reference, 1e-6) / in.steps;
        const double tolerance = 1e-6 * unit;
        if (v >= in.code * unit - tolerance && v < (in.code + 1.0) * unit + tolerance) {
            return in.code;
        }
        const double x = std::min(std::max(std::floor(v / unit + 1e-9), 0.0), in.steps - 1.0);
        return static_cast<std::uint32_t>(x);
    };
    // The level inputs that change at this instant (from `state`; `crossed`,
    // whose watch fired, changes in any case), each part's together.
    auto logic_inputs_at = [&](double at, const Eigen::VectorXd& state, long long crossed) {
        std::map<std::size_t, std::vector<std::pair<std::size_t, bool>>> by_element;
        std::vector<std::size_t> changed;
        for (std::size_t i = 0; i < logic_inputs_.size(); ++i) {
            auto& in = logic_inputs_[i];
            if (logic_watches[i].rise_id < 0 || in.steps > 0) {
                continue;
            }
            const bool level = static_cast<long long>(i) == crossed ? !in.level : logic_level(i, state);
            if (level != in.level) {
                in.level = level;
                by_element[in.element].emplace_back(in.pin, level);
                changed.push_back(i);
            }
        }
        for (const auto& [element, levels] : by_element) {
            logic_[element].device->set_inputs(levels, to_ns(at));
        }
        for (const std::size_t i : changed) {
            arm_logic(i);
        }
    };
    auto logic_step = [&](std::size_t i, std::uint32_t code, double at) {
        auto& in = logic_inputs_[i];
        in.code = code;
        logic_[in.element].device->set_code(in.pin, code, to_ns(at));
        arm_logic(i);
    };
    // After an input jump: levels the jump moved across a threshold (x
    // read again unless the caller has just read it).
    auto check_levels = [&](double at, bool fresh) {
        if (!fresh) {
            engine.state(x, needed);
        }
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
        for (std::size_t i = 0; i < logic_inputs_.size(); ++i) {
            if (logic_watches[i].rise_id >= 0 && logic_inputs_[i].steps > 0) {
                if (const auto code = logic_code(i, x); code != logic_inputs_[i].code) {
                    logic_step(i, code, at);
                }
            }
        }
        logic_inputs_at(at, x, -1);
    };
    // The engine's own samples (both sides of a mode event, a fast step
    // settled), t and then one value per slot: written with the loop's next
    // point, under its lock. A side after an event that repeats the side
    // before (the knee of a diode is continuous) is left out.
    std::vector<double> engine_samples;
    auto flush_engine_samples = [&] { // with mutex_ held
        const std::size_t k = slots.size();
        for (std::size_t at = 0; k > 0 && at + k < engine_samples.size(); at += k + 1) {
            for (std::size_t i = 0; i < k; ++i) {
                if (slots[i].ring) {
                    slots[i].ring->push(engine_samples[at], engine_samples[at + 1 + i]);
                }
            }
        }
        engine_samples.clear();
    };
    auto record = [&](double t, const Eigen::VectorXd& state, bool latest) {
        std::lock_guard lock(mutex_);
        flush_engine_samples();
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
    std::vector<int> recorded; // the slots' unknowns
    auto record_events = [&] {
        recorded.clear();
        for (const auto& s : slots) {
            recorded.push_back(s.unknown);
        }
        std::sort(recorded.begin(), recorded.end());
        recorded.erase(std::unique(recorded.begin(), recorded.end()), recorded.end());
        engine.set_sink(
            [&](double t, const Eigen::VectorXd& state, bool) {
                const std::size_t k = slots.size();
                const std::size_t n = engine_samples.size();
                if (k == 0) {
                    return;
                }
                if (n >= k + 1 && engine_samples[n - k - 1] == t) {
                    bool same = true;
                    for (std::size_t i = 0; i < k && same; ++i) {
                        const double before = engine_samples[n - k + i];
                        same = std::fabs(state(slots[i].unknown) - before) <= 1e-9 * (1.0 + std::fabs(before));
                    }
                    if (same) {
                        return;
                    }
                }
                engine_samples.push_back(t);
                for (const auto& s : slots) {
                    engine_samples.push_back(state(s.unknown));
                }
            },
            recorded);
    };
    record_events();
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
    engine.state(x, needed);
    for (std::size_t i = 0; i < watches.size(); ++i) {
        if (watches[i].node < 0) {
            continue;
        }
        send(i, mcu::schmitt(false, volts_of(watches[i], x), input_watches_[i].model), 0.0);
        arm(i);
    }
    // The logic's inputs at 0, each part's all at once: not edges; the
    // outputs follow one delay later, as the SPICE models start (UIC). An
    // input on ground reads low.
    {
        std::vector<std::vector<bool>> levels(logic_.size());
        std::vector<std::vector<std::uint32_t>> codes(logic_.size());
        for (std::size_t e = 0; e < logic_.size(); ++e) {
            levels[e].assign(logic_[e].pins.size(), false);
            codes[e].assign(logic_[e].pins.size(), 0);
        }
        for (std::size_t i = 0; i < logic_inputs_.size(); ++i) {
            auto& in = logic_inputs_[i];
            if (in.steps > 0) {
                in.code = logic_code(i, x);
                codes[in.element][in.pin] = in.code;
                levels[in.element][in.pin] = in.code != 0;
            } else {
                in.level = logic_level(i, x);
                levels[in.element][in.pin] = in.level;
            }
            arm_logic(i);
        }
        for (std::size_t e = 0; e < logic_.size(); ++e) {
            logic_[e].device->initial_levels(levels[e], codes[e]);
        }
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
                // From the last nanosecond read, which it includes: a circuit
                // input applies at the runner's time, the end of the window
                // already read, and a chip answers at that instant (a CD4017
                // on no board pin never counted). One read twice is no change.
                const std::uint64_t from = f->done_ns > 0 ? f->done_ns - 1 : 0;
                for (const std::uint64_t e : f->runner->drive_changes(f->pins, from, horizon)) {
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
    std::uint64_t logic_instant_ns = 0;
    long long logic_instant_steps = 0;
    double logic_cross_t = -1.0;
    long long logic_crossings = 0;
    while (running && !stop_requested_) {
        const double t = engine.time();
        const bool at_grid = t >= grid;
        if (at_grid) {
            engine.state(x, needed);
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
            {
                std::lock_guard lock(mutex_);
                flush_engine_samples(); // with the slots they were taken for
            }
            bind(engine.circuit());
            record_events();
            {
                std::lock_guard lock(mutex_);
                status_.segments += 1;
            }
            check_levels(t, false);
        }

        // Inputs that change now: logic outputs, board edges, controls, averaged drives.
        changes.clear();
        bool sharp = false; // a real step: points on both sides of it
        {
            const std::uint64_t now_ns = to_ns(t);
            bool due = false;
            for (auto& e : logic_) {
                if (e.device->next_event_ns() <= now_ns) {
                    e.device->advance(now_ns);
                    due = true;
                }
            }
            for (std::size_t n = 0; due && n < logic_outs.size(); ++n) {
                const auto& o = logic_outs[n];
                if (o.state >= 0 && logic_state(o) != engine.input(o.state)) {
                    changes.emplace_back(o.state, logic_state(o));
                    sharp = true;
                }
                if (o.enable >= 0 && logic_enable(o) != engine.input(o.enable)) {
                    changes.emplace_back(o.enable, logic_enable(o));
                    sharp = true;
                }
            }
            // A loop of logic without delay never leaves its instant.
            if (due && to_ns(t) == logic_instant_ns && ++logic_instant_steps > 100000) {
                fail("Logic parts keep changing at " + model::format_engineering(t, 6)
                        + " s without time passing (a loop without delay).",
                    nullptr);
                break;
            }
            if (due && now_ns != logic_instant_ns) {
                logic_instant_ns = now_ns;
                logic_instant_steps = 0;
            }
        }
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
                engine.state(before, needed);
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
                engine.state(x, needed);
                record(t, x, true);
                send_analog(ns, x);
            }
            check_levels(t, sharp);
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
        for (const auto& e : logic_) {
            if (const std::uint64_t next = e.device->next_event_ns(); next != devices::no_event) {
                target = std::min(target, static_cast<double>(next) * 1e-9);
            }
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
            const auto fired = static_cast<std::size_t>(stop.watch);
            if (fired < logic_owner.size() && logic_owner[fired] >= 0) {
                // A logic input crossed its threshold (E-14). Crossings that
                // never leave their instant stop the run instead of hanging it.
                if (engine.time() != logic_cross_t) {
                    logic_cross_t = engine.time();
                    logic_crossings = 0;
                } else if (++logic_crossings > 100000) {
                    fail("Logic inputs keep crossing their thresholds at " + model::format_engineering(logic_cross_t, 6)
                            + " s without time passing.",
                        nullptr);
                    running = false;
                    break;
                }
                const auto i = static_cast<std::size_t>(logic_owner[fired]);
                auto& in = logic_inputs_[i];
                if (in.steps > 0) {
                    const bool up = stop.watch == logic_watches[i].rise_id;
                    logic_step(i, up ? in.code + 1 : in.code - 1, engine.time());
                } else {
                    // With the inputs that cross at this same instant.
                    engine.state(x, needed);
                    logic_inputs_at(engine.time(), x, static_cast<long long>(i));
                }
            } else {
                // An input crossed its threshold: the level goes to the firmware
                // with the crossing's instant.
                const std::size_t i = watch_owner[fired];
                send(i, !input_watches_[i].level, engine.time());
                arm(i);
            }
            if (!logic_.empty()) {
                // The engine stops at one watch at a time: inputs that crossed at
                // the same instant (two inputs on one edge) are found from the
                // state. A logic part may now change an output before the
                // target, so the next instant is chosen again.
                check_levels(engine.time(), false);
                break;
            }
        }
    }
    {
        std::lock_guard lock(mutex_);
        flush_engine_samples();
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
    options.settle_samples = true; // and where a step through a fast mode settles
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
