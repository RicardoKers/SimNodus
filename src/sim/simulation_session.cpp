// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "simulation_session.hpp"

#include "engine_host.hpp"
#include "analog/circuit.hpp"
#include "emu/wifi_air.hpp"
#include "mcu/mcu_machine.hpp"
#include "ngspice_runtime.hpp"

#include "model/engineering.hpp"
#include "io/memory_file.hpp"
#include "netlist/connectivity.hpp"

#include <algorithm>
#include <limits>
#include <cctype>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <set>
#include <sstream>
#include <string_view>

namespace simnodus::sim {
namespace {

using Clock = std::chrono::steady_clock;

std::string lower(std::string s)
{
    for (auto& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

double seconds_since(Clock::time_point origin)
{
    return std::chrono::duration<double>(Clock::now() - origin).count();
}

// Plain-language reason for an engine failure (SIM-05).
std::string explain(const std::vector<std::string>& lines, double at)
{
    std::string joined;
    for (const auto& l : lines) {
        joined += lower(l) + "\n";
    }
    const std::string when = " at t = " + model::format_engineering(at) + "s";
    if (joined.find("timestep too small") != std::string::npos) {
        return "The simulation did not converge" + when
            + " (time step too small). Look for ideal switches or sources in a loop, or extreme component values.";
    }
    if (joined.find("singular matrix") != std::string::npos) {
        return "The circuit equations cannot be solved" + when
            + " (singular matrix): a node may be floating or two ideal sources conflict.";
    }
    if (joined.find("memory required") != std::string::npos) {
        return "The engine refused the run: not enough memory for the requested time span and step.";
    }
    return "The simulation stopped" + when + " because the engine reported an error.";
}

} // namespace

const char* to_string(RunState state)
{
    switch (state) {
    case RunState::Idle:
        return "Idle";
    case RunState::Running:
        return "Running";
    case RunState::Paused:
        return "Paused";
    case RunState::Finished:
        return "Finished";
    case RunState::Stopped:
        return "Stopped";
    case RunState::Failed:
        return "Failed";
    }
    return "?";
}

SimulationSession::SimulationSession() = default;

SimulationSession::~SimulationSession()
{
    stop();
}

bool SimulationSession::start(RunRequest request, std::string& error)
{
    stop();
    if (!request.library) {
        error = "No component library.";
        return false;
    }
    request_ = std::move(request);
    settings_ = request_.schematic.settings();
    // Before the boards are set up, which the choice of edges shapes; the
    // engine itself is chosen at the end, once the vectors are known.
    settings_.exact_edges = uses_exact_edges(settings_, request_.analog_engine);
    const bool interactive = settings_.mode == model::SimulationMode::Interactive;
    logic_.clear();
    logic_inputs_.clear();
    logic_sources_.clear();
    logic_labels_.clear();
    event_models_ = use_event_models(interactive);
    netlist_ = netlist::generate_netlist(
        request_.schematic, *request_.library, {interactive, 0.0, request_.current_probes, event_models_});
    diagnostics_ = netlist_.diagnostics;
    if (!netlist_.ok()) {
        error = "The circuit has errors; see the Messages panel.";
        return false;
    }
    if (netlist_.elements.empty()) {
        error = "The schematic is empty.";
        return false;
    }
    if (!interactive && !request_.mcus.empty()) {
        error = "Transient mode does not run microcontrollers yet; use interactive mode.";
        return false;
    }
    mcus_.clear();
    external_refs_.clear();
    mcu_caches_.clear();
    drive_time_ = drive_from_ = -1.0;
    serial_links_.clear();
    debug_resumes_ = 0;
    analog_points_.clear();
    edge_feeds_.clear();
    last_edge_point_ = -1.0;
    mcu_stale_ = false;
    input_watches_.clear();
    request_.mcu_lead_us = std::max<std::uint64_t>(static_cast<std::uint64_t>(std::llround(settings_.mcu_quantum * 1e6)), 1);
    // The firmware leads by its window, which the deterministic coupling needs
    // (NativeMcuRunner, SN-173).
    for (const auto& m : request_.mcus) {
        request_.mcu_lead_us = std::min(request_.mcu_lead_us, m.options.chunk_us);
    }
    // Serial links between boards: a TX pin and an RX pin on one net.
    for (const auto& a : request_.mcus) {
        for (const auto& b : request_.mcus) {
            if (a.component == b.component) {
                continue;
            }
            for (const auto& [ua, pins_a] : a.uart_pins) {
                for (const auto& [ub, pins_b] : b.uart_pins) {
                    const auto tx = netlist_.pin_node.find({a.component, pins_a.first});
                    const auto rx = netlist_.pin_node.find({b.component, pins_b.second});
                    if (tx != netlist_.pin_node.end() && rx != netlist_.pin_node.end() && tx->second == rx->second) {
                        serial_links_.push_back({a.component, ua, b.component, ub, 0});
                    }
                }
            }
        }
    }
    request_.debugging = std::any_of(request_.mcus.begin(), request_.mcus.end(),
        [](const McuRequest& m) { return m.options.gdb_port >= 0; });
    // The ESP32-C3 boards' Wi-Fi network (E-09, SN-269): SimNodus's access
    // point, and its gateway to this computer when the project turns it on.
    wifi_.reset();
    wifi_notes_.clear();
    const auto first_c3 = std::find_if(request_.mcus.begin(), request_.mcus.end(),
        [](const McuRequest& m) { return m.options.chip == "esp32c3"; });
    if (first_c3 != request_.mcus.end() && settings_.wifi.access_point) {
        const model::WifiSettings& w = settings_.wifi;
        emu::WifiApConfig config;
        config.ssid = w.ssid;
        config.channel = w.channel;
        config.wpa2 = w.wpa2;
        config.passphrase = w.passphrase;
        config.gateway = w.gateway;
        for (const auto& f : w.forwards) {
            emu::WifiForward forward;
            unsigned a = 0, b = 0, c = 0, d = 0;
            char dot1 = 0, dot2 = 0, dot3 = 0;
            std::istringstream address(f.station);
            address >> a >> dot1 >> b >> dot2 >> c >> dot3 >> d;
            if (!address || dot1 != '.' || dot2 != '.' || dot3 != '.' || a > 255 || b > 255 || c > 255 || d > 255) {
                wifi_notes_.emplace_back(first_c3->component, "Wi-Fi: the forwarded port " + std::to_string(f.host_port)
                    + " names no address (\"" + f.station + "\"); skipped.");
                continue;
            }
            forward.host_port = static_cast<std::uint16_t>(f.host_port);
            forward.station = {static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(b), static_cast<std::uint8_t>(c),
                static_cast<std::uint8_t>(d)};
            forward.station_port = static_cast<std::uint16_t>(f.station_port);
            config.forwards.push_back(forward);
        }
        wifi_ = std::make_shared<emu::WifiAir>(config);
        if (!wifi_->gateway_error().empty()) {
            wifi_notes_.emplace_back(first_c3->component, "Wi-Fi: the gateway to this computer did not start: "
                + wifi_->gateway_error() + ". The boards' network stays inside the simulation.");
        } else if (w.gateway) {
            std::string note = "Wi-Fi: the gateway connects the boards to this computer's network; host.simnodus is this "
                               "computer.";
            for (const auto& f : config.forwards) {
                note += " 127.0.0.1:" + std::to_string(f.host_port) + " goes to " + std::to_string(f.station[0]) + "."
                    + std::to_string(f.station[1]) + "." + std::to_string(f.station[2]) + "." + std::to_string(f.station[3])
                    + ":" + std::to_string(f.station_port) + ".";
            }
            wifi_notes_.emplace_back(first_c3->component, note);
        }
    }
    std::map<std::string, int> chip_boards; // boards of each chip so far
    for (const auto& m : request_.mcus) {
        std::unique_ptr<mcu::McuBackend> runner;
        {
            auto options = m.options;
            options.cortex_m3_timing = settings_.cortex_m3_timing;
            options.board_index = chip_boards[options.chip]++;
            for (const auto& [component, pin] : netlist_.open_drivers) {
                if (component == m.component) {
                    options.open_pins.insert(pin);
                }
            }
            if (options.chip == "esp32c3") {
                options.wifi = wifi_;
            }
            if (options.chip == "esp32c3" && options.rom.empty()) {
                options.rom = mcu::find_esp32c3_rom(EngineHost::instance().application_dir());
            }
            if (const auto boot = options.parameters.find("bootloader"); boot != options.parameters.end() && options.rom.empty()) {
                options.rom = mcu::find_bootloader(EngineHost::instance().application_dir(), boot->second);
            }
            // ADC samples read the circuit at a time it has passed (SN-178).
            options.analog_lag_ns = request_.mcu_lead_us * 1000
                + static_cast<std::uint64_t>(std::llround(std::max(settings_.max_step, 0.0) * 1e9));
            // RX from the pin (SN-192): a linked board's bytes come directly, so its
            // pin is not decoded twice; without exact edges a bit must span four
            // circuit steps to show on the pin.
            for (const auto& link : serial_links_) {
                if (link.to == m.component) {
                    options.uart_rx_byte_links.insert(link.to_uart);
                }
            }
            if (!settings_.exact_edges) {
                options.uart_rx_min_bit_ns =
                    static_cast<std::uint64_t>(std::llround(4 * std::max(settings_.max_step, 0.0) * 1e9));
            }
            runner = std::make_unique<mcu::NativeMcuRunner>(options);
        }
        // Circuit-to-firmware direction (MCU-04): every GPIO pin's voltage to the board ground.
        const auto ground = netlist_.pin_node.find({m.component, m.ground_pin});
        const auto& names = runner->pin_names();
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto node = netlist_.pin_node.find({m.component, names[i]});
            // A pin connected to nothing has no driver and nothing to read (SN-283).
            if (node != netlist_.pin_node.end() && !netlist_.open_drivers.count({m.component, names[i]})) {
                input_watches_.push_back({runner.get(), i, lower(node->second),
                    ground == netlist_.pin_node.end() ? std::string("0") : lower(ground->second), m.options.pin_model});
            }
        }
        // Chip pins on nets without a board pin (SN-205): the net's voltage, read
        // like a board input, decides when no output drives the net.
        for (const auto& net : m.options.nets) {
            if (!net.circuit || net.device_pins.empty()) {
                continue;
            }
            const auto& [index, pin] = net.device_pins.front();
            const auto& device = m.options.devices[index];
            const auto node = netlist_.pin_node.find({device.component, pin});
            const auto name = std::find(names.begin(), names.end(), device.designator + "." + pin);
            if (node != netlist_.pin_node.end() && name != names.end()) {
                input_watches_.push_back({runner.get(), static_cast<std::size_t>(name - names.begin()),
                    lower(node->second), std::string("0"), device.pin_model});
            }
        }
        // Analog pins of chips (SN-224): their voltages too, also on nets read only as levels.
        for (const auto& device : m.options.devices) {
            const auto* c = request_.schematic.component(device.component);
            const auto* d = c ? request_.library->find(c->type) : nullptr;
            if (!d || !d->device) {
                continue;
            }
            for (const auto& pin : d->device->analog_pins) {
                const auto node = netlist_.pin_node.find({device.component, pin});
                const auto name = std::find(names.begin(), names.end(), device.designator + "." + pin);
                if (node == netlist_.pin_node.end() || name == names.end()) {
                    continue;
                }
                const auto index = static_cast<std::size_t>(name - names.begin());
                const bool watched = std::any_of(input_watches_.begin(), input_watches_.end(),
                    [&](const InputWatch& w) { return w.runner == runner.get() && w.pin == index; });
                if (!watched) {
                    input_watches_.push_back({runner.get(), index, lower(node->second), std::string("0"), device.pin_model});
                }
            }
        }
        analog_points_[runner.get()].assign(names.size(), std::nan(""));
        mcus_[m.component] = std::move(runner);
    }
    // Digital devices (SN-203) drive the circuit through their board's runner, as "U2.Q0".
    std::map<model::Id, std::pair<model::Id, std::string>> device_owner; // device -> board, designator
    for (const auto& m : request_.mcus) {
        for (const auto& d : m.options.devices) {
            device_owner[d.component] = {m.component, d.designator};
        }
    }
    // Pin driver sources of the boards: "pa0_g" / "pa0_i" -> pin PA0, conductance / current.
    for (const auto& e : netlist_.externals) {
        model::Id board = e.component;
        std::string prefix;
        if (const auto owner = device_owner.find(e.component); owner != device_owner.end()) {
            board = owner->second.first;
            prefix = owner->second.second + ".";
        }
        const auto runner = mcus_.find(board);
        const auto split = e.name.rfind('_');
        if (runner == mcus_.end() || split == std::string::npos) {
            continue;
        }
        std::string pin = e.name.substr(0, split);
        for (auto& ch : pin) {
            ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        }
        pin = prefix + pin;
        const auto& names = runner->second->pin_names();
        const auto index = std::find(names.begin(), names.end(), pin);
        if (index == names.end()) {
            continue;
        }
        McuCache& cache = mcu_caches_[board];
        cache.runner = runner->second.get();
        external_refs_[lower(e.source)] = {board, static_cast<std::size_t>(index - names.begin()),
            e.name.substr(split + 1) == "g", &cache};
    }
    for (const auto& m : request_.mcus) {
        auto* runner = mcus_.at(m.component).get();
        if (!settings_.exact_edges || !runner->reports_edges_ahead()) {
            continue;
        }
        EdgeFeed feed;
        feed.runner = runner;
        feed.window_ns = std::max<std::uint64_t>(m.options.chunk_us, 1) * 1000;
        for (const auto& [source, ref] : external_refs_) {
            if (ref.component == m.component
                && std::find(feed.pins.begin(), feed.pins.end(), ref.pin) == feed.pins.end()) {
                feed.pins.push_back(ref.pin);
            }
        }
        if (!feed.pins.empty()) {
            edge_feeds_.push_back(std::move(feed));
        }
    }
    if (event_models_ && !prepare_logic(error)) {
        return false;
    }

    // Vectors: requested ones plus the state carried across segments.
    std::set<std::string> seen;
    save_vectors_.clear();
    auto add = [&](const std::string& name) {
        const std::string key = lower(name);
        if (key.empty() || key == "0" || !seen.insert(key).second) {
            return;
        }
        save_vectors_.push_back(key);
    };
    for (const auto& [pin, vector] : netlist_.pin_current) {
        request_.vectors.push_back(vector);
    }
    for (const auto& v : request_.vectors) {
        add(v);
    }
    for (const auto& w : input_watches_) {
        add(w.node);
        add(w.ground);
    }
    for (const auto& e : netlist_.elements) {
        if (e.letter == 'C' && e.nodes.size() == 2) {
            add(e.nodes[0]);
            add(e.nodes[1]);
        } else if (e.letter == 'L') {
            add(e.name + "#branch");
        }
    }

    {
        std::lock_guard lock(mutex_);
        rings_.clear();
        for (const auto& v : request_.vectors) {
            rings_[lower(v)] = std::make_unique<SampleRing>(request_.ring_capacity);
        }
        latest_.clear();
        transient_ = {};
        controls_.clear();
        control_source_.clear();
        bouncing_sources_.clear();
        bounces_.clear();
        control_rates_.clear();
        control_detents_.clear();
        slews_.clear();
        for (const auto& c : netlist_.controls) {
            controls_[lower(c.source)] = c.initial;
            if (c.rate > 0) {
                control_rates_[lower(c.source)] = c.rate;
            }
            if (c.detents > 0) {
                control_detents_[lower(c.source)] = c.detents;
            }
            control_source_[{c.component, c.slot}] = lower(c.source);
            if (c.bounce) {
                bouncing_sources_.insert(lower(c.source));
            }
        }
        status_ = {};
        status_.mode = settings_.mode;
        status_.state = RunState::Running;
        status_.speed = interactive ? settings_.speed : 0.0;
    }
    carry_.clear();
    carry_nodes_.clear();
    speed_ = interactive ? settings_.speed : 0.0;
    stop_requested_ = false;
    pause_requested_ = false;
    resegment_requested_ = false;
    pause_at_ = -1.0;
    choose_events_engine(interactive);
    if (event_models_ && !events_circuit_) {
        // use_event_models found the circuit supported; only an inconsistency gets here.
        error = "SimNodus events could not run the logic parts' event models; turn Simulate > Event-Driven Analog "
                "Engine off to run the circuit on ngspice.";
        return false;
    }
    if (events_circuit_) {
        worker_ = std::thread([this, interactive] { interactive ? run_events_interactive() : run_events_transient(); });
        return true;
    }
    worker_ = std::thread([this, interactive] { interactive ? run_interactive() : run_transient(); });
    return true;
}

void SimulationSession::pause()
{
    if (active()) {
        pause_requested_ = true;
    }
}

void SimulationSession::pause_at(double time)
{
    pause_at_ = time;
}

void SimulationSession::resume()
{
    {
        // Under the lock the paused thread waits with: between its check and
        // its sleep the notification would otherwise find nobody waiting.
        std::lock_guard lock(mutex_);
        pause_requested_ = false;
    }
    pause_changed_.notify_all();
}

void SimulationSession::stop()
{
    stop_requested_ = true;
    pause_requested_ = false;
    pause_changed_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

bool SimulationSession::active() const
{
    std::lock_guard lock(mutex_);
    return status_.state == RunState::Running || status_.state == RunState::Paused;
}

void SimulationSession::set_speed(double speed)
{
    speed_ = std::max(0.0, speed);
    std::lock_guard lock(mutex_);
    status_.speed = speed_;
}

void SimulationSession::set_control(model::Id component, double value, int slot)
{
    std::string parameter;
    std::string text;
    {
        std::lock_guard lock(mutex_);
        const auto it = control_source_.find({component, slot});
        if (it != control_source_.end()) {
            if (const auto d = control_detents_.find(it->second); d != control_detents_.end()) {
                value = std::clamp(std::round(value * d->second) / d->second, 0.0, 1.0);
            }
            const double previous = controls_[it->second];
            if (bouncing_sources_.count(it->second) && previous != value) {
                bounces_[it->second] = {status_.sim_time, previous};
            }
            if (const auto rate = control_rates_.find(it->second); rate != control_rates_.end()) {
                // From where the knob is now, not from the last target.
                const auto slew = slews_.find(it->second);
                const double now = slew == slews_.end() ? previous : slewed(slew->second, previous, status_.sim_time);
                slews_[it->second] = {now, status_.sim_time, rate->second};
            }
            controls_[it->second] = value;
        }
        // A chip's live parameter worked with the mouse (a DS18B20's
        // temperature, an HC-SR04's distance): the chip takes the value.
        const auto* c = request_.schematic.component(component);
        const auto* d = c && request_.library ? request_.library->find(c->type) : nullptr;
        if (d && d->device && d->interactive && slot < d->interactive->slot_count()
            && d->interactive->slot_kind(slot) == library::Interactive::Kind::Potentiometer) {
            const auto* p = d->parameter(d->interactive->slot_parameter(slot));
            if (p && p->live) {
                parameter = p->name;
                text = model::format_engineering(
                    library::potentiometer_value(*p, d->interactive->slot_logarithmic(slot), std::clamp(value, 0.0, 1.0)), 3);
            }
        }
    }
    if (!parameter.empty()) {
        set_device_parameter(component, parameter, text);
    }
}

double SimulationSession::slewed(const Slew& slew, double target, double time)
{
    const double travel = std::max(0.0, time - slew.start) * slew.rate;
    return target >= slew.from ? std::min(target, slew.from + travel) : std::max(target, slew.from - travel);
}

// Intervals (ms after the change) in which the contact is back in its previous
// state: a fixed pattern, so runs are reproducible.
static constexpr double bounce_open[][2] = {{0.3, 0.6}, {1.0, 1.5}, {2.1, 2.4}, {3.0, 3.2}};

double SimulationSession::bounce_value(double since_change, double value, double previous)
{
    const double ms = since_change * 1e3;
    for (const auto& interval : bounce_open) {
        if (ms >= interval[0] && ms < interval[1]) {
            return previous;
        }
    }
    return value;
}

double SimulationSession::bounce_next(double since_change)
{
    for (const auto& interval : bounce_open) {
        for (const double ms : interval) {
            if (ms * 1e-3 > since_change) {
                return ms * 1e-3;
            }
        }
    }
    return std::numeric_limits<double>::infinity();
}

std::optional<double> SimulationSession::control(model::Id component, int slot) const
{
    std::lock_guard lock(mutex_);
    const auto it = control_source_.find({component, slot});
    if (it == control_source_.end()) {
        return std::nullopt;
    }
    return controls_.at(it->second);
}

RunStatus SimulationSession::status() const
{
    RunStatus status;
    {
        std::lock_guard lock(mutex_);
        status = status_;
    }
    if (status.state == RunState::Running || status.state == RunState::Paused) {
        for (const auto& [id, runner] : mcus_) {
            const auto mcu = runner->status();
            status.debugger_waiting = status.debugger_waiting || mcu.debug_waiting;
            status.debugger_halted = status.debugger_halted || mcu.debug_halted;
            if (status.gdb_port < 0) {
                status.gdb_port = mcu.gdb_port;
            }
        }
    }
    return status;
}

std::vector<Sample> SimulationSession::samples(const std::string& vector) const
{
    std::lock_guard lock(mutex_);
    const auto it = rings_.find(lower(vector));
    return it == rings_.end() ? std::vector<Sample>{} : it->second->snapshot();
}

std::vector<Sample> SimulationSession::samples_since(const std::string& vector, double from, double bucket) const
{
    std::lock_guard lock(mutex_);
    const auto it = rings_.find(lower(vector));
    return it == rings_.end() ? std::vector<Sample>{} : it->second->since(from, bucket);
}

std::vector<Sample> SimulationSession::plot_samples_since(const std::string& vector, double from, double bucket) const
{
    std::lock_guard lock(mutex_);
    const auto it = rings_.find(lower(vector));
    if (it == rings_.end()) {
        return {};
    }
    it->second->keep_envelope();
    return it->second->envelope_since(from, bucket);
}

std::vector<std::pair<double, bool>> SimulationSession::transitions_since(const std::string& vector, double from,
    double threshold, bool& initial) const
{
    std::lock_guard lock(mutex_);
    initial = false;
    const auto it = rings_.find(lower(vector));
    return it == rings_.end() ? std::vector<std::pair<double, bool>>{} : it->second->transitions(from, threshold, initial);
}

std::optional<double> SimulationSession::latest(const std::string& vector) const
{
    std::lock_guard lock(mutex_);
    const auto key = lower(vector);
    if (key == "0") {
        return 0.0;
    }
    const auto it = latest_.find(key);
    return it == latest_.end() ? std::nullopt : std::optional<double>(it->second);
}

std::map<std::string, double> SimulationSession::latest_all() const
{
    std::lock_guard lock(mutex_);
    return latest_;
}

std::vector<Sample> SimulationSession::take_new_samples(const std::string& vector, std::size_t& count) const
{
    std::lock_guard lock(mutex_);
    const auto it = rings_.find(lower(vector));
    return it == rings_.end() ? std::vector<Sample>{} : it->second->take_new(count);
}

std::vector<std::string> SimulationSession::acquired_vectors() const
{
    std::lock_guard lock(mutex_);
    std::vector<std::string> names;
    for (const auto& [name, ring] : rings_) {
        names.push_back(name);
    }
    return names;
}

TransientResult SimulationSession::transient_result() const
{
    std::lock_guard lock(mutex_);
    return transient_;
}

void SimulationSession::set_state(RunState state)
{
    std::lock_guard lock(mutex_);
    status_.state = state;
}

void SimulationSession::fail(const std::string& message, NgspiceSession* engine)
{
    std::lock_guard lock(mutex_);
    status_.state = RunState::Failed;
    status_.message = message;
    if (engine) {
        for (auto& line : engine->take_output()) {
            if (line.rfind("stderr", 0) == 0) {
                status_.engine_output.push_back(line.substr(7));
                // ngspice refuses every later circuit until the library is loaded again.
                if (line.find("cannot recover") != std::string::npos) {
                    status_.message += " The analog engine stopped after this error; it is loaded again for "
                                       "the next run.";
                }
            }
        }
    }
}

std::vector<std::string> SimulationSession::segment_deck(double t0, double length, bool interactive)
{
    // Periodic sources depend on t0, so the netlist is generated per segment
    // (from the run's schematic, whose values may change while running).
    model::Schematic schematic;
    {
        std::lock_guard lock(mutex_);
        schematic = request_.schematic;
    }
    const auto n = netlist::generate_netlist(
        schematic, *request_.library, {interactive, t0, request_.current_probes, event_models_});
    std::vector<std::string> lines;
    for (const auto& line : n.lines) {
        std::string out = line;
        const std::string name = lower(line.substr(0, line.find(' ')));
        if (const auto it = carry_.find(name); it != carry_.end()) {
            // The carried state replaces the part's initial condition (a
            // capacitor's initial voltage), which only the first segment uses.
            if (const auto ic = lower(out).find(" ic="); ic != std::string::npos) {
                out.erase(ic);
            }
            out += " IC=" + model::spice_number(it->second);
        }
        lines.push_back(out);
    }
    netlist::Netlist with_ic = n;
    with_ic.lines = lines;
    std::vector<std::string> extra;
    for (std::size_t i = 0; i < save_vectors_.size(); i += 16) {
        std::string save = ".save";
        for (std::size_t j = i; j < std::min(save_vectors_.size(), i + 16); ++j) {
            // A net named like a number ("3V3") is a node only inside v().
            const std::string& name = save_vectors_[j];
            const bool digit = !name.empty() && name[0] >= '0' && name[0] <= '9' && name.find('(') == std::string::npos;
            save += digit ? " v(" + name + ")" : " " + name;
        }
        extra.push_back(save);
    }
    // With uic, ngspice starts the segment from these node voltages instead of
    // 0 V; a latch with positive feedback would otherwise settle in the state
    // nearer 0 V whatever its capacitor carried (SN-213).
    std::string ic;
    for (const auto& [node, volts] : carry_nodes_) {
        ic += " v(" + node + ")=" + model::spice_number(volts);
        if (ic.size() > 200) {
            extra.push_back(".ic" + ic);
            ic.clear();
        }
    }
    if (!ic.empty()) {
        extra.push_back(".ic" + ic);
    }
    if (interactive) {
        // Gear integration: switches, buttons (with bounce) and GPIO edges change
        // abruptly; the trapezoidal default rings there (a bouncing button over
        // 1 uF swung its node to -2.4 V). Transient mode keeps the default.
        extra.push_back(".options method=gear");    }
    const double step = interactive ? settings_.max_step : settings_.transient_max_step;
    // Output step = maximum step keeps ngspice's preallocation small (S1).
    extra.push_back(".tran " + model::spice_number(step) + " " + model::spice_number(length) + " 0 "
        + model::spice_number(step) + " uic");
    return netlist::build_deck(with_ic, "SimNodus", extra);
}

bool SimulationSession::run_segment(NgspiceSession& engine, const std::vector<std::string>& deck, double t0,
    double length, bool can_cut)
{
    segment_t0_ = t0;
    last_time_ = 0.0;
    source_cache_.clear(); // a new deck: new instance names
    source_order_.clear();
    source_next_ = 0;
    for (auto& feed : edge_feeds_) {
        feed.done_ns = static_cast<std::uint64_t>(std::llround(t0 * 1e9)); // a new transient has no breakpoints
    }
    step_limit_ = std::numeric_limits<double>::infinity();
    edge_breakpoints_.clear();
    index_valid_ = false;
    engine.take_output();
    if (!engine.load_circuit(deck)) {
        fail("The engine rejected the circuit.", &engine);
        engine.command("remcirc");
        return false;
    }
    if (!engine.start_background()) {
        fail("The engine could not start the simulation.", &engine);
        engine.command("remcirc");
        return false;
    }
    bool cut = false;
    while (!engine.wait_background(std::chrono::milliseconds(50))) {
        if (stop_requested_) {
            pause_changed_.notify_all();
            engine.halt_background(std::chrono::seconds(10));
            break;
        }
        // A new value: end the segment here; the next one starts from this
        // state with it. A paused run takes it when it resumes (the engine
        // thread waits inside the callback and cannot be halted).
        if (can_cut && resegment_requested_ && !pause_requested_) {
            resegment_requested_ = false;
            engine.halt_background(std::chrono::seconds(10));
            cut = !stop_requested_;
            break;
        }
    }
    const bool complete = cut || last_time_ >= length * (1.0 - 1e-9);
    segment_ran_ = cut ? last_time_ : length;
    if (!complete && !stop_requested_) {
        auto output = engine.take_output();
        fail(explain(output, t0 + last_time_), nullptr);
        std::lock_guard lock(mutex_);
        for (const auto& line : output) {
            if (line.rfind("stderr", 0) == 0) {
                status_.engine_output.push_back(line.substr(7));
            }
        }
    }
    // Carry capacitor voltages and inductor currents to the next segment.
    if (complete) {
        std::lock_guard lock(mutex_);
        auto value = [this](const std::string& node) {
            if (node == "0") {
                return 0.0;
            }
            const auto it = latest_.find(lower(node));
            return it == latest_.end() ? 0.0 : it->second;
        };
        for (const auto& e : netlist_.elements) {
            if (e.letter == 'C' && e.nodes.size() == 2) {
                carry_[lower(e.name)] = value(e.nodes[0]) - value(e.nodes[1]);
                for (const auto& node : e.nodes) {
                    if (node != "0") {
                        carry_nodes_[lower(node)] = value(node);
                    }
                }
            } else if (e.letter == 'L') {
                carry_[lower(e.name)] = value(e.name + "#branch");
            }
        }
        // Nodes held only through junctions, resistors, capacitors and
        // switches (an open switch's transistor base) started each segment
        // from 0 V and settled again: a pulse every segment (owner's test of
        // example 4). Nodes on inductors, sources or subcircuits keep starting
        // as before (with them, fixing the voltage broke convergence).
        std::map<std::string, bool> quiet; // node -> only such parts
        for (const auto& e : netlist_.elements) {
            const bool calm = std::string_view("RCSWDQMJ").find(e.letter) != std::string_view::npos;
            for (const auto& node : e.nodes) {
                const auto [it, added] = quiet.try_emplace(lower(node), calm);
                it->second = it->second && calm;
            }
        }
        for (const auto& e : netlist_.elements) {
            if (std::string_view("DQMJ").find(e.letter) == std::string_view::npos) {
                continue;
            }
            for (const auto& node : e.nodes) {
                if (node != "0" && quiet[lower(node)]) {
                    carry_nodes_[lower(node)] = value(node);
                }
            }
        }
    }
    engine.command("destroy all");
    engine.command("remcirc");
    engine.take_output();
    return complete;
}

namespace {

// Digital devices (SN-203, ADR 0102): each joins the board one of whose GPIO
// pins shares a net with it, directly or through another device of that board.
// Nets on ground or on a supply are constants, never digital nets, so devices
// do not join through their power pins.
void attach_devices(const model::Schematic& schematic, const library::ComponentLibrary& library,
    std::vector<McuRequest>& requests, std::vector<std::string>* warnings, const std::filesystem::path& project_dir)
{
    struct Candidate {
        const model::Component* component;
        const library::ComponentDefinition* definition;
        std::vector<std::string> signals; // signal pins
    };
    std::vector<Candidate> devices;
    for (const auto& c : schematic.components()) {
        const auto* d = library.find(c.type);
        if (d && d->device) {
            Candidate candidate{&c, d, {}};
            for (const auto& pin : d->pins) {
                if (pin.name != d->device->supply_pin && pin.name != d->device->ground_pin) {
                    candidate.signals.push_back(pin.name);
                }
            }
            // Outputs inside the part (SN-224): device pins on no net.
            candidate.signals.insert(candidate.signals.end(), d->device->internal_pins.begin(), d->device->internal_pins.end());
            devices.push_back(std::move(candidate));
        }
    }
    if (devices.empty()) {
        return;
    }
    auto warn = [&](const std::string& text) {
        if (warnings) {
            warnings->push_back(text);
        }
    };
    const auto connectivity = netlist::build_connectivity(schematic, library);
    const std::set<netlist::PinRef> open(connectivity.unconnected_pins.begin(), connectivity.unconnected_pins.end());
    // -1 for a pin connected to nothing (optional pins are not listed as unconnected).
    auto net_of = [&](model::Id id, const std::string& pin) {
        const auto it = connectivity.pin_net.find({id, pin});
        if (it == connectivity.pin_net.end() || open.count({id, pin})) {
            return -1;
        }
        const auto& net = connectivity.nets[static_cast<std::size_t>(it->second)];
        return net.pins.size() == 1 && net.wires.empty() && net.labels.empty() ? -1 : it->second;
    };
    auto is_ground = [&](int net) { return net >= 0 && connectivity.nets[static_cast<std::size_t>(net)].ground; };
    // Volts on a net from a DC source or battery to ground, or a board's 3.3 V pin; 0 if none.
    auto supply_of = [&](int net) {
        if (net < 0 || is_ground(net)) {
            return 0.0;
        }
        for (const auto& [id, pin] : connectivity.nets[static_cast<std::size_t>(net)].pins) {
            const auto* c = schematic.component(id);
            const auto* d = c ? library.find(c->type) : nullptr;
            if (!d) {
                continue;
            }
            if (d->mcu && pin.rfind("3V3", 0) == 0) {
                return 3.3;
            }
            if ((c->type == "vdc" || c->type == "battery") && pin == "+" && is_ground(net_of(id, "-"))) {
                const auto v = c->parameters.find("V");
                const auto volts = v == c->parameters.end() ? std::nullopt : model::parse_engineering(v->second);
                if (volts && *volts > 0) {
                    return *volts;
                }
            }
        }
        return 0.0;
    };
    auto constant = [&](int net) { return is_ground(net) || supply_of(net) > 0; };

    std::vector<int> owner(devices.size(), -1);
    // Gives board (or group) `b` every device sharing one of `nets`, directly or
    // through another device it takes.
    auto take = [&](std::size_t b, std::set<int> nets) {
        for (bool grew = true; grew;) {
            grew = false;
            for (std::size_t i = 0; i < devices.size(); ++i) {
                if (owner[i] >= 0) {
                    continue;
                }
                const bool shares = std::any_of(devices[i].signals.begin(), devices[i].signals.end(),
                    [&](const std::string& pin) { return nets.count(net_of(devices[i].component->id, pin)) > 0; });
                if (!shares) {
                    continue;
                }
                owner[i] = static_cast<int>(b);
                grew = true;
                for (const auto& pin : devices[i].signals) {
                    const int n = net_of(devices[i].component->id, pin);
                    if (n >= 0 && !constant(n)) {
                        nets.insert(n);
                    }
                }
            }
        }
    };
    for (std::size_t b = 0; b < requests.size(); ++b) {
        std::set<int> nets;
        for (const auto& pin : requests[b].options.pins) {
            const int n = net_of(requests[b].component, pin);
            if (n >= 0 && !constant(n)) {
                nets.insert(n);
            }
        }
        take(b, std::move(nets));
    }
    // Chips on no board pin (SN-212) run as groups of their own: the chips
    // joined by nets, with an idle core that only keeps time, their inputs read
    // from the circuit. The group is named after its first chip.
    for (std::size_t i = 0; i < devices.size(); ++i) {
        if (owner[i] >= 0) {
            continue;
        }
        McuRequest group;
        group.component = devices[i].component->id;
        group.options.chips_only = true;
        group.options.chunk_us = native_window_us;
        requests.push_back(std::move(group));
        const std::size_t b = requests.size() - 1;
        owner[i] = static_cast<int>(b);
        std::set<int> nets;
        for (const auto& pin : devices[i].signals) {
            const int n = net_of(devices[i].component->id, pin);
            if (n >= 0 && !constant(n)) {
                nets.insert(n);
            }
        }
        take(b, std::move(nets));
    }
    for (std::size_t b = 0; b < requests.size(); ++b) {
        auto& options = requests[b].options;
        std::map<int, std::size_t> digital; // net -> index in options.nets
        for (std::size_t i = 0; i < devices.size(); ++i) {
            if (owner[i] != static_cast<int>(b)) {
                continue;
            }
            const auto& candidate = devices[i];
            const auto& device = *candidate.definition->device;
            mcu::DeviceRequest request;
            request.component = candidate.component->id;
            request.designator = candidate.component->designator;
            request.kind = device.kind;
            request.parameters = candidate.component->parameters;
            request.pins = candidate.signals;
            if (device.powerless) {
                // No power pins (SN-303): it only reads levels, against its logic level.
                request.supply = device.logic_volts;
            } else if (device.supply_parameter.empty()) {
                request.supply = supply_of(net_of(request.component, device.supply_pin));
            } else {
                // A fixed level chosen in the properties ("3.3 V"), not a pin (SN-237).
                const auto chosen = request.parameters.find(device.supply_parameter);
                const auto* fallback = candidate.definition->parameter(device.supply_parameter);
                const std::string level = chosen != request.parameters.end() ? chosen->second
                    : fallback                                       ? fallback->default_value
                                                                     : std::string();
                request.supply = std::strtod(level.c_str(), nullptr);
            }
            request.parameters["@supply"] = model::spice_number(request.supply); // for chips that measure against it
            request.parameters["@designator"] = request.designator; // a 1-Wire serial number (SN-225)
            if (request.supply <= 0) {
                warn(request.designator + " has no supply on " + device.supply_pin
                    + " (a DC source or the board's 3.3 V); it does nothing.");
            } else if (!device.powerless && !device.ground_pin.empty()
                && !is_ground(net_of(request.component, device.ground_pin))) {
                warn(request.designator + "." + device.ground_pin + " is not connected to ground; it does nothing.");
                request.supply = 0;
            }
            // Memory chips (SN-208): the contents file they start with.
            const std::size_t memory_bytes = device.memory_bytes(candidate.component->parameters);
            if (memory_bytes > 0 && !device.contents_parameter.empty()) {
                const auto file = candidate.component->parameters.find(device.contents_parameter);
                if (file != candidate.component->parameters.end() && !file->second.empty()) {
                    std::filesystem::path path(std::u8string(file->second.begin(), file->second.end()));
                    if (path.is_relative()) {
                        path = project_dir / path;
                    }
                    std::string why;
                    if (auto bytes = io::read_memory_file(path, memory_bytes, device.memory_fill, why)) {
                        request.memory = std::move(*bytes);
                    } else {
                        warn(request.designator + ": the contents file " + file->second + " cannot be read (" + why
                            + "); the memory starts erased.");
                    }
                }
            }
            request.pin_model.supply = request.supply;
            request.pin_model.output_resistance = device.output_resistance;
            request.pin_model.input_high = 0.7 * request.supply;
            request.pin_model.input_low = 0.3 * request.supply;
            const std::size_t index = options.devices.size();
            // The board's high output level: a chip on a higher supply may need more as a
            // high input (CMOS: 0.7 of its supply, 3.5 V at 5 V) than a 3.3 V board gives.
            const double needed_high = device.input_high_ratio * request.supply;
            double board_high = 0.0;
            if (const auto* board = schematic.component(requests[b].component)) {
                if (const auto* d = library.find(board->type); d && d->mcu) {
                    board_high = d->mcu->pin_model.supply;
                }
            }
            std::vector<std::string> short_of_high; // input pins the board drives below the chip's high level
            for (const auto& pin : candidate.signals) {
                const int n = net_of(request.component, pin);
                if (n < 0 || constant(n)) {
                    request.tied[pin] = n >= 0 && !is_ground(n);
                    if (n < 0) {
                        request.floating.insert(pin);
                    }
                    const auto* definition = candidate.definition->pin(pin);
                    // A powerless part's open pin floats (its dots stay dark); the pre-run check names it.
                    if (n < 0 && definition && !definition->optional && !device.powerless) {
                        warn(request.designator + "." + pin + " is not connected; SimNodus reads it as low.");
                    }
                    continue;
                }
                auto [it, added] = digital.try_emplace(n, options.nets.size());
                if (added) {
                    mcu::DigitalNet net;
                    net.name = connectivity.nets[static_cast<std::size_t>(n)].name;
                    for (const auto& board_pin : options.pins) {
                        if (net_of(requests[b].component, board_pin) == n) {
                            net.board_pins.push_back(board_pin);
                        }
                    }
                    // A resistor to a supply or to ground: a pull-up or pull-down.
                    for (const auto& [id, other_pin] : connectivity.nets[static_cast<std::size_t>(n)].pins) {
                        const auto* c = schematic.component(id);
                        if (!c || c->type != "resistor") {
                            continue;
                        }
                        const int far = net_of(id, other_pin == "1" ? "2" : "1");
                        if (supply_of(far) > 0) {
                            net.pull = 1;
                        } else if (is_ground(far) && net.pull == 0) {
                            net.pull = -1;
                        }
                    }
                    // Read from the circuit only when something besides chips is on the net
                    // (a push button, an LED): a net between two chips stays digital.
                    // A net with an output that always drives never needs it either.
                    const auto& net_pins = connectivity.nets[static_cast<std::size_t>(n)].pins;
                    auto definition_of = [&](const netlist::PinRef& p) {
                        const auto* c = schematic.component(p.first);
                        return c ? library.find(c->type) : nullptr;
                    };
                    const bool other_parts = std::any_of(net_pins.begin(), net_pins.end(), [&](const netlist::PinRef& p) {
                        const auto* d = definition_of(p);
                        return !d || !d->device;
                    });
                    const bool always_driven = std::any_of(net_pins.begin(), net_pins.end(), [&](const netlist::PinRef& p) {
                        const auto* d = definition_of(p);
                        return d && d->device
                            && std::find(d->device->driven_pins.begin(), d->device->driven_pins.end(), p.second)
                                != d->device->driven_pins.end();
                    });
                    net.circuit = net.board_pins.empty() && other_parts && !always_driven;
                    options.nets.push_back(std::move(net));
                }
                options.nets[it->second].device_pins.emplace_back(index, pin);
                // A pull-up decides the high level itself; outputs need no check.
                const auto& net = options.nets[it->second];
                const auto& driven = device.driven_pins;
                if (!net.board_pins.empty() && net.pull <= 0 && board_high > 0 && needed_high > board_high + 1e-9
                    && std::find(driven.begin(), driven.end(), pin) == driven.end()) {
                    short_of_high.push_back(pin);
                }
            }
            if (!short_of_high.empty()) {
                std::string pins;
                for (const auto& pin : short_of_high) {
                    pins += (pins.empty() ? "" : ", ") + pin;
                }
                warn(request.designator + " runs on " + (model::format_engineering(request.supply, 3) + " V")
                    + " and needs " + (model::format_engineering(needed_high, 3) + " V")
                    + " as a high input; the board drives " + pins + " with "
                    + (model::format_engineering(board_high, 3) + " V")
                    + ". Many chips still work like this, but it is outside their datasheet; SimNodus reads the "
                      "pins as high. A level shifter (a 74HCT buffer on the chip's supply) makes it safe.");
            }
            options.devices.push_back(std::move(request));
        }
    }
}

// The frequency of a Crystal part between two pins of a chip, as text in Hz.
// A chip's oscillator is not simulated in the circuit: the crystal's
// frequency is the clock when the chip selects the crystal.
std::optional<std::string> crystal_frequency(const model::Schematic& schematic, const library::ComponentLibrary& library,
    const netlist::Connectivity& connectivity, model::Id chip, const char* pin1, const char* pin2)
{
    auto net_of = [&](model::Id id, const std::string& pin) {
        const auto it = connectivity.pin_net.find({id, pin});
        return it == connectivity.pin_net.end() ? -1 : it->second;
    };
    const int x1 = net_of(chip, pin1);
    const int x2 = net_of(chip, pin2);
    for (const auto& other : schematic.components()) {
        if (other.type != "crystal" || x1 < 0 || x2 < 0) {
            continue;
        }
        const int a = net_of(other.id, "1");
        const int b = net_of(other.id, "2");
        if ((a == x1 && b == x2) || (a == x2 && b == x1)) {
            const auto f = other.parameters.find("frequency");
            const auto* d = library.find(other.type);
            const std::string text = f != other.parameters.end() ? f->second
                                     : d && d->parameter("frequency") ? d->parameter("frequency")->default_value
                                                                      : std::string();
            if (const auto hz = model::parse_engineering(text); hz && *hz > 0) {
                return std::to_string(std::llround(*hz));
            }
        }
    }
    return std::nullopt;
}

// The STM32F407's crystals (E-12, SN-295): the HSE's between PH0 (OSC_IN) and
// PH1 (OSC_OUT), and the 32.768 kHz one between PC14 and PC15.
void stm32f407_options(const model::Schematic& schematic, const library::ComponentLibrary& library, const model::Component& c,
    mcu::McuRunOptions& options)
{
    const auto connectivity = netlist::build_connectivity(schematic, library);
    if (const auto hz = crystal_frequency(schematic, library, connectivity, c.id, "PH0", "PH1")) {
        options.parameters["crystal_hz"] = *hz;
    }
    if (const auto hz = crystal_frequency(schematic, library, connectivity, c.id, "PC14", "PC15")) {
        options.parameters["lse_hz"] = *hz;
    }
}

// An AVR chip's settings that are not GPIO (E-10, SN-258): its fuses and lock
// bits, the EEPROM file the project kept, and the frequency of a Crystal part
// between XTAL1 and XTAL2 (the chip's oscillator is not simulated in the
// circuit: the crystal's frequency is the clock when the fuses select it).
void avr_options(const model::Schematic& schematic, const library::ComponentLibrary& library, const model::Component& c,
    const std::filesystem::path& project_dir, mcu::McuRunOptions& options)
{
    const auto* board = library.find(c.type);
    if (board && board->mcu) { // what the board fixes (the Arduino UNO's fuses, crystal, bootloader)
        for (const auto& [name, value] : board->mcu->parameters) {
            options.parameters[name] = value;
        }
    }
    for (const char* name : {"fuse_low", "fuse_high", "fuse_extended", "lock"}) {
        if (options.parameters.count(name)) {
            continue;
        }
        const auto it = c.parameters.find(name);
        if (it != c.parameters.end()) {
            options.parameters[name] = it->second;
        } else if (const auto* p = library.find(c.type) ? library.find(c.type)->parameter(name) : nullptr) {
            options.parameters[name] = p->default_value;
        }
    }
    if (const auto it = c.parameters.find("eeprom"); it != c.parameters.end() && !it->second.empty()) {
        std::filesystem::path path(std::u8string(it->second.begin(), it->second.end()));
        if (path.is_relative()) {
            path = project_dir / path;
        }
        const auto text = path.u8string();
        options.parameters["eeprom_file"] = std::string(text.begin(), text.end());
    }
    const auto connectivity = netlist::build_connectivity(schematic, library);
    if (options.parameters.count("crystal_hz")) {
        return; // the board's own crystal
    }
    auto crystal_between = [&](const char* pin1, const char* pin2) {
        return crystal_frequency(schematic, library, connectivity, c.id, pin1, pin2);
    };
    // The ATmega32 (PDIP-40) has XTAL1/XTAL2 pins of their own and Timer2's
    // crystal on TOSC1/TOSC2 (PC6, PC7); the PDIP-28 chips share PB6/PB7.
    const bool pdip40 = board && board->pin("XTAL1");
    if (const auto hz = crystal_between(pdip40 ? "XTAL1" : "PB6", pdip40 ? "XTAL2" : "PB7")) {
        options.parameters["crystal_hz"] = *hz;
    }
    if (pdip40) {
        if (const auto hz = crystal_between("PC6", "PC7")) {
            options.parameters["tosc_hz"] = *hz;
        }
    }
}

} // namespace

bool build_mcu_requests(const model::Schematic& schematic, const library::ComponentLibrary& library,
    const McuEnvironment& environment, std::vector<McuRequest>& requests, std::string& error,
    std::vector<std::string>* warnings)
{
    requests.clear();
    for (const auto& c : schematic.components()) {
        const auto* d = library.find(c.type);
        if (!d || !d->mcu) {
            continue;
        }
        const auto found = c.parameters.find(d->mcu->firmware_parameter);
        const std::string firmware = found == c.parameters.end() ? std::string() : found->second;
        // With debugging, a board may start without firmware: the debugger's `load`
        // writes it, as with an ST-LINK.
        const bool loaded_by_debugger = firmware.empty() && environment.gdb_port >= 0;
        const bool bootloader_only = firmware.empty() && d->mcu->parameters.count("bootloader"); // an UNO waiting for an upload
        // A new ESP32-C3 board starts with its flash erased, like a blank
        // module: its ROM waits for an upload (Arduino IDE, esptool), which
        // the board then keeps as its firmware.
        const bool erased_flash = firmware.empty() && d->mcu->chip == "esp32c3" && !loaded_by_debugger;
        if (erased_flash && warnings) {
            warnings->push_back(c.designator
                + " has no firmware: its flash is erased and its ROM reports \"invalid header\" until a firmware "
                  "is uploaded through its USB connector (Arduino IDE, esptool) or chosen in its properties.");
        }
        if (firmware.empty() && !loaded_by_debugger && !bootloader_only && !erased_flash) {
            error = c.designator + " has no firmware: choose "
                + (d->mcu->chip == "esp32c3"                                 ? "a flash image (.bin)"
                   : library::avr_chip(d->mcu->chip) ? "a .hex or .elf file"
                                                     : "an ELF file")
                + " in its properties.";
            return false;
        }
        std::filesystem::path path(std::u8string(firmware.begin(), firmware.end())); // UTF-8 text
        if (!loaded_by_debugger && path.is_relative()) {
            path = environment.project_dir / path;
        }
        std::error_code ec;
        if (!loaded_by_debugger && !bootloader_only && !erased_flash && !std::filesystem::is_regular_file(path, ec)) {
            const auto text = path.u8string();
            error = c.designator + ": the firmware file " + std::string(text.begin(), text.end()) + " does not exist.";
            return false;
        }
        McuRequest request;
        request.component = c.id;
        for (const auto& uart : d->mcu->uarts) {
            request.options.uarts.push_back(uart.name);
            request.uart_pins[uart.name] = {uart.tx_pin, uart.rx_pin};
            if (!uart.link_parameter.empty()) {
                const auto link = c.parameters.find(uart.link_parameter);
                if (link != c.parameters.end() && !link->second.empty()) {
                    request.options.uart_links[uart.name] = {link->second, uart.reset_circuit};
                }
            }
        }
        request.options.firmware = loaded_by_debugger || bootloader_only || erased_flash ? std::filesystem::path() : path;
        request.options.pin_model = {d->mcu->pin_model.supply, d->mcu->pin_model.output_resistance,
            d->mcu->pin_model.pull_resistance, d->mcu->pin_model.input_high, d->mcu->pin_model.input_low};
        request.ground_pin = d->mcu->ground_pin;
        const auto quantum = static_cast<std::uint64_t>(std::llround(schematic.settings().mcu_quantum * 1e6));
        request.options.chunk_us = std::max<std::uint64_t>(quantum, 1);
        // Measured (SN-173, EQ-3): windows of 1 ms, 100 us and 20 us run at 2.48x,
        // 2.40x and 2.32x real time; 100 us keeps inputs late by less than 0.1 ms.
        request.options.chunk_us = std::min<std::uint64_t>(request.options.chunk_us, native_window_us);
        request.options.chip = d->mcu->chip;
        for (const auto& p : d->parameters) {
            if (p.live) { // the ESP32-C3's chip temperature (SN-247)
                const auto it = c.parameters.find(p.name);
                request.options.parameters[p.name] = it == c.parameters.end() ? p.default_value : it->second;
            }
        }
        if (library::avr_chip(d->mcu->chip)) {
            avr_options(schematic, library, c, environment.project_dir, request.options);
        }
        if (d->mcu->chip == "stm32f407") {
            stm32f407_options(schematic, library, c, request.options);
        }
        for (const auto& pin : d->pins) {
            if (mcu::chip_gpio(d->mcu->chip, pin.name)) {
                request.options.pins.push_back(pin.name);
            }
        }
        if (library::avr_chip(d->mcu->chip)) {
            // A bare chip reads its supply from the circuit (SN-259): power,
            // brown-out and the ADC's references.
            for (const char* supply : {"VCC", "AVCC", "AREF"}) {
                if (d->pin(supply)) { // a board (the UNO) feeds its chip itself
                    request.options.pins.push_back(supply);
                }
            }
        }
        if (environment.gdb_port >= 0) {
            request.options.gdb_port = environment.gdb_port + static_cast<int>(requests.size());
        }
        requests.push_back(std::move(request));
    }
    attach_devices(schematic, library, requests, warnings, environment.project_dir);
    return true;
}

double SimulationSession::external_value(const ExternalRef& ref, double time)
{
    // Engine thread only. One drive table per board and trial step; the firmware
    // must have reached the circuit's time before its outputs are known. The
    // drive is averaged over the step from the last accepted point (SN-176): an
    // edge inside the step contributes its exact share instead of acting at the
    // step's end, which made a 1 kHz PWM average 20-30 % instead of 25 %.
    // Every source of a step asks for the same two times (about 400 calls per
    // time point with a board): they are converted once.
    const double from = segment_t0_ + last_time_;
    if (time != drive_time_ || from != drive_from_) {
        drive_time_ = time;
        drive_from_ = from;
        drive_time_ns_ = static_cast<std::uint64_t>(std::llround(std::max(0.0, time) * 1e9));
        drive_from_ns_ = static_cast<std::uint64_t>(std::llround(from * 1e9));
        // Without exact edges the average covers at least one maximum step (SN-278):
        // a step ngspice shortened (after a breakpoint, in a stiff stretch) would
        // otherwise see a fast PWM as real switching, whose edges keep the steps
        // short; a board driving a three-phase bridge and a motor fell to 0.05x
        // real time that way. A full-length step is averaged as before.
        if (!settings_.exact_edges) {
            const auto window_ns = static_cast<std::uint64_t>(std::llround(settings_.max_step * 1e9));
            drive_from_ns_ = std::min(drive_from_ns_, drive_time_ns_ > window_ns ? drive_time_ns_ - window_ns : 0);
        }
    }
    const std::uint64_t time_ns = drive_time_ns_;
    const std::uint64_t from_ns = drive_from_ns_;
    auto& cache = *ref.cache;
    if (cache.time_ns != time_ns || cache.from_ns != from_ns || cache.drives.empty()) {
        auto& runner = *cache.runner;
        // Never wait for a firmware that may not run. When the firmware reaches this
        // limit it collects held events and reports the complete time.
        if (!stop_requested_) { // after Stop the firmware stays where it is
            runner.set_limit_ns(time_ns + request_.mcu_lead_us * 1000);
        }
        const bool reached = runner.wait_time_ns(time_ns, stop_requested_);
        cache.drives = runner.average_drives(from_ns, time_ns);
        // Only after a stop (or a failed firmware): the levels are stale.
        mcu_stale_ = mcu_stale_ || !reached;
        cache.time_ns = time_ns;
        cache.from_ns = from_ns;
    }
    if (ref.pin >= cache.drives.size()) {
        return 0.0;
    }
    return ref.conductance ? cache.drives[ref.pin].conductance : cache.drives[ref.pin].current;
}

void SimulationSession::pass_serial_bytes()
{
    for (auto& link : serial_links_) {
        std::string bytes;
        const std::uint64_t total = mcus_.at(link.from)->uart_received(link.from_uart, link.sent, bytes);
        if (!bytes.empty()) {
            mcus_.at(link.to)->uart_send(link.to_uart, bytes); // arrive one frame apart, as on the wire
        }
        link.sent = total;
    }
}

void SimulationSession::feed_edges(NgspiceSession& engine, double point_time)
{
    if (edge_feeds_.empty() || !engine.supports_breakpoints() || stop_requested_) {
        return;
    }
    const double global = segment_t0_ + point_time;
    const auto now_ns = static_cast<std::uint64_t>(std::llround(global * 1e9));
    std::uint64_t known_ns = std::numeric_limits<std::uint64_t>::max();
    for (auto& feed : edge_feeds_) {
        // The firmware runs to the window boundary below its limit; wait for it so the
        // edges up to there are known before ngspice chooses its next step.
        const std::uint64_t limit = now_ns + request_.mcu_lead_us * 1000;
        const std::uint64_t horizon = limit / feed.window_ns * feed.window_ns;
        if (horizon <= feed.done_ns) {
            known_ns = std::min(known_ns, feed.done_ns);
            continue;
        }
        feed.runner->set_limit_ns(limit);
        if (!feed.runner->wait_time_ns(horizon, stop_requested_)) {
            return;
        }
        for (const std::uint64_t edge : feed.runner->drive_changes(feed.pins, feed.done_ns, horizon)) {
            // A time point 0.7 ns before the edge still reads the old level (drives
            // are looked up at whole ns); every later point reads the new one.
            const double t = static_cast<double>(edge) * 1e-9 - 0.7e-9 - segment_t0_;
            if (t > point_time && engine.set_breakpoint(t)) {
                edge_breakpoints_.push_back(t);
            }
        }
        feed.done_ns = horizon;
        known_ns = std::min(known_ns, horizon);
    }
    // Several boards add their edges one after the other; the step handler takes
    // them in time order (unsorted, a past edge of the second board behind a future
    // one of the first made a negative step: no convergence with two boards).
    std::sort(edge_breakpoints_.begin(), edge_breakpoints_.end());
    // Steps stop where the firmware's edges are known; a capped step, unlike a
    // breakpoint, does not make ngspice restart with small steps.
    const double limit = static_cast<double>(known_ns) * 1e-9 - segment_t0_;
    step_limit_ = limit > point_time ? limit : std::numeric_limits<double>::infinity();
}

bool SimulationSession::start_mcus()
{
    if (mcus_.empty()) {
        return true;
    }
    {
        std::lock_guard lock(mutex_);
        status_.starting_mcu = true;
    }
    for (auto& [id, runner] : mcus_) {
        runner->start();
    }
    for (auto& [id, runner] : mcus_) {
        if (!runner->wait_ready(stop_requested_) && !stop_requested_) {
            fail("The microcontroller could not start. " + runner->status().message, nullptr);
            return false;
        }
    }
    std::lock_guard lock(mutex_);
    status_.starting_mcu = false;
    return !stop_requested_;
}

void SimulationSession::stop_mcus()
{
    for (auto& [id, runner] : mcus_) {
        runner->stop();
    }
    std::lock_guard lock(mutex_);
    status_.starting_mcu = false;
}

std::optional<std::string> SimulationSession::mcu_failure() const
{
    for (const auto& [id, runner] : mcus_) {
        const auto status = runner->status();
        if (status.state == mcu::McuState::Failed) {
            return status.message;
        }
    }
    return std::nullopt;
}

std::optional<mcu::McuStatus> SimulationSession::mcu_status(model::Id component) const
{
    const auto it = mcus_.find(component);
    return it == mcus_.end() ? std::nullopt : std::optional<mcu::McuStatus>(it->second->status());
}

std::vector<std::pair<model::Id, std::string>> SimulationSession::take_mcu_diagnostics()
{
    std::vector<std::pair<model::Id, std::string>> result;
    result.swap(wifi_notes_);
    for (auto& [id, runner] : mcus_) {
        for (auto& text : runner->take_diagnostics()) {
            result.emplace_back(id, std::move(text));
        }
    }
    return result;
}

std::map<std::string, mcu::PinState> SimulationSession::mcu_pins(model::Id component) const
{
    const auto it = mcus_.find(component);
    return it == mcus_.end() ? std::map<std::string, mcu::PinState>{} : it->second->pins();
}

void SimulationSession::mcu_uart_send(model::Id component, const std::string& uart, const std::string& bytes)
{
    if (const auto it = mcus_.find(component); it != mcus_.end() && active()) {
        it->second->uart_send(uart, bytes);
    }
}

std::uint64_t SimulationSession::mcu_uart_received(model::Id component, const std::string& uart, std::uint64_t from,
    std::string& bytes, std::vector<std::uint64_t>* times) const
{
    const auto it = mcus_.find(component);
    if (it == mcus_.end()) {
        bytes.clear();
        return 0;
    }
    return it->second->uart_received(uart, from, bytes, times);
}

void SimulationSession::set_device_parameter(model::Id component, const std::string& name, const std::string& value)
{
    for (const auto& m : request_.mcus) {
        if (m.component == component) { // a board's own parameter: component 0 in its runner
            if (const auto it = mcus_.find(m.component); it != mcus_.end() && active()) {
                it->second->set_device_parameter(0, name, value);
            }
            return;
        }
        for (const auto& d : m.options.devices) {
            if (d.component == component) {
                if (const auto it = mcus_.find(m.component); it != mcus_.end() && active()) {
                    it->second->set_device_parameter(component, name, value);
                }
                return;
            }
        }
    }
    // A part of the circuit (SN-232): the next segment's netlist has the value.
    if (!active()) {
        return;
    }
    std::lock_guard lock(mutex_);
    if (const auto* c = request_.schematic.component(component)) {
        model::Component changed = *c;
        changed.parameters[name] = value;
        request_.schematic.put(changed);
        resegment_requested_ = true;
    }
}

std::uint64_t SimulationSession::memory_key(model::Id group, model::Id component) const
{
    // A board's own flash once esptool or a bootloader wrote it (SN-253) is its
    // memory 0; its chip's EEPROM, mcu::board_eeprom (SN-261). A group of chips
    // without a board (SN-212) is named after its first chip, whose memory is
    // its own (SN-308: the teaching RAM, example 32's ROM in the Memory Viewer).
    const bool chips_only = std::any_of(request_.mcus.begin(), request_.mcus.end(),
        [&](const McuRequest& m) { return m.component == group && m.options.chips_only; });
    return group == component ? (chips_only ? component : 0)
        : eeprom_memory(group) == component   ? mcu::board_eeprom
        : registers_memory(group) == component ? mcu::board_registers
                                               : component;
}

std::optional<std::vector<std::uint8_t>> SimulationSession::device_memory(model::Id component) const
{
    std::vector<std::uint8_t> bytes;
    for (const auto& [id, runner] : mcus_) {
        if (runner->device_memory(memory_key(id, component), bytes)) {
            return bytes;
        }
    }
    return std::nullopt;
}

std::uint64_t SimulationSession::device_memory_serial(model::Id component) const
{
    for (const auto& [id, runner] : mcus_) {
        if (const std::uint64_t serial = runner->device_memory_serial(memory_key(id, component))) {
            return serial;
        }
    }
    return 0;
}

void SimulationSession::load_device_memory(model::Id component, const std::vector<std::uint8_t>& bytes)
{
    for (const auto& m : request_.mcus) {
        for (const auto& d : m.options.devices) {
            if (d.component == component) {
                if (const auto it = mcus_.find(m.component); it != mcus_.end() && active()) {
                    it->second->load_device_memory(component, bytes);
                }
            }
        }
    }
}

void SimulationSession::watch_registers(model::Id board, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ranges)
{
    if (const auto it = mcus_.find(board); it != mcus_.end() && active()) {
        it->second->watch_registers(ranges);
    }
}

void SimulationSession::write_register(model::Id board, std::uint32_t address, unsigned size, std::uint32_t value)
{
    if (const auto it = mcus_.find(board); it != mcus_.end() && active()) {
        it->second->write_register(address, size, value);
    }
}

std::map<model::Id, std::string> SimulationSession::device_texts() const
{
    std::map<model::Id, std::string> texts;
    for (const auto& [id, runner] : mcus_) {
        for (auto& [component, text] : runner->device_texts()) {
            texts[component] = std::move(text);
        }
    }
    return texts;
}

mcu::PinLog SimulationSession::mcu_pin_log(model::Id component, const std::string& pin, std::uint64_t from_ns) const
{
    const auto it = mcus_.find(component);
    if (it == mcus_.end()) {
        return {};
    }
    const auto& names = it->second->pin_names();
    const auto index = std::find(names.begin(), names.end(), pin);
    if (index == names.end()) {
        return {};
    }
    return it->second->pin_log(static_cast<std::size_t>(index - names.begin()), from_ns);
}

void SimulationSession::mcu_reset(model::Id component)
{
    if (const auto it = mcus_.find(component); it != mcus_.end() && active()) {
        it->second->request_reset();
    }
}

void SimulationSession::pace_and_pause(double global, double& last_speed)
{
    if (const double at = pause_at_; at >= 0.0 && global >= at) {
        pause_at_ = -1.0;
        pause_requested_ = true;
    }
    // Pause inside the callback: the engine thread simply waits.
    if (pause_requested_ && !stop_requested_) {
        set_state(RunState::Paused);
        const auto paused_at = Clock::now();
        std::unique_lock lock(mutex_);
        pause_changed_.wait(lock, [this] { return !pause_requested_ || stop_requested_; });
        status_.state = RunState::Running;
        lock.unlock();
        wall_origin_ += Clock::now() - paused_at;
        history_.clear();
    }
    // A debugger halted and resumed a firmware: the wall time it stood still
    // is not to be caught up.
    if (request_.debugging) {
        int resumes = 0;
        for (const auto& [id, runner] : mcus_) {
            resumes += runner->status().debug_resumes;
        }
        if (resumes != debug_resumes_) {
            debug_resumes_ = resumes;
            wall_origin_ = Clock::now();
            sim_origin_ = global;
            history_.clear();
        }
    }
    // Pace against wall clock x speed (re-anchored when the speed changes).
    const double speed = speed_;
    if (speed != last_speed) {
        wall_origin_ = Clock::now();
        sim_origin_ = global;
        last_speed = speed;
        // The history's wall times count from the old origin: kept, they froze
        // the factor for as long as the run had lasted (1.00x shown at Maximum).
        history_.clear();
    }
    if (speed > 0.0 && !stop_requested_) {
        const auto target = wall_origin_
            + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>((global - sim_origin_) / speed));
        if (target > Clock::now() + std::chrono::milliseconds(1)) {
            std::this_thread::sleep_until(target);
        }
    }
    // Achieved factor over the last ~2 s.
    const double wall = seconds_since(wall_origin_);
    if (history_.empty() || wall - history_.back().first >= 0.05) {
        history_.emplace_back(wall, global);
        while (history_.size() > 2 && history_.back().first - history_.front().first > 2.0) {
            history_.erase(history_.begin());
        }
        if (history_.size() >= 2) {
            const double dw = history_.back().first - history_.front().first;
            std::lock_guard lock(mutex_);
            status_.achieved_factor = dw > 0 ? (history_.back().second - history_.front().second) / dw : 0.0;
        }
    }
}

void SimulationSession::run_interactive()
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
    auto& host = EngineHost::instance();
    std::lock_guard engine_lock(host.lock());
    std::string error;
    NgspiceSession* engine = host.acquire(error);
    if (!engine) {
        stop_mcus(); // their threads, debugger ports and serial links
        fail("The analog engine is not available: " + error, nullptr);
        return;
    }
    wall_origin_ = Clock::now();
    sim_origin_ = 0.0;
    history_.clear();
    double last_speed = speed_;

    engine->set_step_handler([this](double time, double& delta) {
        if (edge_feeds_.empty()) {
            return;
        }
        // After a breakpoint ngspice restarts with a tenth of the step and doubles
        // it per step: about 11 extra time points per edge. After an edge breakpoint
        // the step goes back to the maximum step; ngspice's error control still
        // shortens a step that is too long (ADR 0093).
        while (!edge_breakpoints_.empty() && edge_breakpoints_.front() < time - 1e-9) {
            edge_breakpoints_.pop_front();
        }
        if (!edge_breakpoints_.empty() && edge_breakpoints_.front() <= time + 1e-9) {
            while (!edge_breakpoints_.empty() && edge_breakpoints_.front() <= time + 1e-9) {
                edge_breakpoints_.pop_front(); // edges of several boards at the same instant
            }
            last_edge_point_ = segment_t0_ + time;
            delta = std::max(delta, settings_.max_step);
            if (!edge_breakpoints_.empty()) {
                delta = std::min(delta, edge_breakpoints_.front() - time);
            }
        }
        if (time + delta > step_limit_ && step_limit_ > time) {
            delta = step_limit_ - time;
        }
    });
    engine->set_source_handler([this](const char* source, double time) {
        // ngspice asks for every external source at every Newton iteration (about
        // 400 calls per time point with a board): each name is resolved once per
        // loaded circuit, by its pointer (SN-278).
        ResolvedSource* resolved = source_next_ < source_order_.size() ? source_order_[source_next_] : nullptr;
        if (!resolved || resolved->name != source) {
            auto [entry, added] = source_cache_.try_emplace(source);
            resolved = &entry->second;
            if (added) {
                const std::string key = lower(source);
                if (const auto e = external_refs_.find(key); e != external_refs_.end()) {
                    resolved->external = &e->second;
                } else {
                    resolved->control = key;
                }
                resolved->name = source;
                resolved->order = source_order_.size();
                source_order_.push_back(resolved);
            }
        }
        source_next_ = resolved->order + 1 == source_order_.size() ? 0 : resolved->order + 1;
        if (const auto* external = resolved->external) {
            return external_value(*external, segment_t0_ + time);
        }
        const std::string& key = resolved->control;
        std::lock_guard lock(mutex_);
        const auto it = controls_.find(key);
        if (it == controls_.end()) {
            return 0.0;
        }
        if (const auto s = slews_.find(key); s != slews_.end()) {
            return slewed(s->second, it->second, segment_t0_ + time);
        }
        if (const auto b = bounces_.find(key); b != bounces_.end()) {
            const double since = segment_t0_ + time - b->second.start;
            if (since >= 0 && since < 3.5e-3) {
                return bounce_value(since, it->second, b->second.previous);
            }
        }
        return it->second;
    });
    engine->set_data_handler([this, engine, &last_speed](const AcceptedPoint& point) {
        // Points computed after the firmware stopped would show stale pin levels.
        if (mcu_stale_) {
            return;
        }
        const bool new_index = !index_valid_;
        if (new_index) {
            const auto names = engine->vector_names();
            index_.assign(names.size(), -1);
            for (std::size_t i = 0; i < names.size(); ++i) {
                auto key = lower(names[i]);
                auto it = std::find(save_vectors_.begin(), save_vectors_.end(), key);
                if (it == save_vectors_.end() && key.size() > 3 && key.rfind("v(", 0) == 0 && key.back() == ')') {
                    // A net named like a number ("3V3") was saved as v(3v3) and comes back so.
                    key = key.substr(2, key.size() - 3);
                    it = std::find(save_vectors_.begin(), save_vectors_.end(), key);
                }
                if (it != save_vectors_.end()) {
                    index_[i] = static_cast<int>(it - save_vectors_.begin());
                }
            }
            index_valid_ = true;
        }
        last_time_ = point.time;
        const double global = segment_t0_ + point.time;
        {
            std::lock_guard lock(mutex_);
            if (new_index) {
                // The entries of the maps stay where they are for the whole run.
                slots_.assign(index_.size(), {});
                for (std::size_t i = 0; i < index_.size(); ++i) {
                    if (index_[i] < 0) {
                        continue;
                    }
                    const auto& name = save_vectors_[static_cast<std::size_t>(index_[i])];
                    slots_[i].latest = &latest_[name];
                    if (const auto ring = rings_.find(name); ring != rings_.end()) {
                        slots_[i].ring = ring->second.get();
                    }
                }
                for (auto& w : input_watches_) {
                    const auto v = latest_.find(w.node);
                    const auto g = w.ground == "0" ? latest_.end() : latest_.find(w.ground);
                    w.node_value = v == latest_.end() ? nullptr : &v->second;
                    w.ground_value = g == latest_.end() ? nullptr : &g->second;
                    w.points = &analog_points_[w.runner];
                }
            }
            for (std::size_t i = 0; i < slots_.size() && i < point.values.size(); ++i) {
                const VectorSlot& slot = slots_[i];
                if (!slot.latest) {
                    continue;
                }
                *slot.latest = point.values[i];
                if (slot.ring) {
                    slot.ring->push(global, point.values[i]);
                }
            }
            status_.sim_time = global;
            // Input pins: Schmitt trigger on the pin voltage; changes go to the firmware
            // before its next quantum (sampled exchange, labeled approximate).
            const auto global_us = static_cast<std::uint64_t>(std::llround(global * 1e6));
            for (auto& [runner, volts] : analog_points_) {
                std::fill(volts.begin(), volts.end(), std::nan(""));
            }
            for (auto& w : input_watches_) {
                if (!w.node_value) {
                    continue;
                }
                const double volts = *w.node_value - (w.ground_value ? *w.ground_value : 0.0);
                auto& pins = *w.points;
                if (w.pin < pins.size()) {
                    pins[w.pin] = volts;
                }
                const bool level = mcu::schmitt(w.level, volts, w.model);
                if (level != w.level || !w.sent) {
                    // The change happened where the voltage crossed the threshold
                    // between the last point and this one (serial receivers decode
                    // edge times, SN-192).
                    const std::uint64_t point_ns = global_us * 1000;
                    std::uint64_t at = point_ns;
                    const double threshold = level ? w.model.input_high : w.model.input_low;
                    if (w.sent && std::abs(w.time - last_edge_point_) < 1e-12) {
                        // The step began at a firmware edge (exact edges) and the step
                        // after one is long (ADR 0093): the change started at the edge.
                        at = static_cast<std::uint64_t>(std::llround(w.time * 1e9)) + 1;
                    } else if (w.sent && std::isfinite(w.volts) && global > w.time && volts != w.volts) {
                        const double f = std::clamp((threshold - w.volts) / (volts - w.volts), 0.0, 1.0);
                        at = static_cast<std::uint64_t>(std::llround((w.time + f * (global - w.time)) * 1e9));
                    }
                    w.level = level;
                    w.sent = true;
                    w.runner->set_input(w.pin, level, point_ns, at);
                }
                w.volts = volts;
                w.time = global;
            }
        }
        // Pin voltages for the ADC, sent before the limit lets the firmware run on.
        const auto global_ns = static_cast<std::uint64_t>(std::llround(global * 1e9));
        for (const auto& [runner, volts] : analog_points_) {
            runner->set_analog(global_ns, volts);
        }
        // Lockstep window: the firmware stays within mcu_lead_us of the circuit in
        // both directions (the circuit waits for a slower firmware).
        const auto analog_us = static_cast<std::uint64_t>(global * 1e6);
        for (auto& [id, runner] : mcus_) {
            runner->set_limit_ns((analog_us + request_.mcu_lead_us) * 1000);
            if (analog_us > request_.mcu_lead_us) {
                runner->wait_time_ns((analog_us - request_.mcu_lead_us) * 1000, stop_requested_);
            }
        }
        feed_edges(*engine, point.time);
        pass_serial_bytes();
        pace_and_pause(global, last_speed);
    });

    const double segment = std::max(settings_.segment, settings_.max_step * 10);
    double t0 = 0.0;
    while (!stop_requested_) {
        const auto deck = segment_deck(t0, segment, true);
        if (!run_segment(*engine, deck, t0, segment, true)) {
            break;
        }
        t0 += segment_ran_;
        {
            std::lock_guard lock(mutex_);
            status_.segments += 1;
        }
        if (const auto failure = mcu_failure()) {
            fail(*failure, nullptr);
            break;
        }
    }
    engine->set_data_handler(nullptr);
    engine->set_source_handler(nullptr);
    engine->set_step_handler(nullptr);
    stop_mcus();
    std::lock_guard lock(mutex_);
    if (status_.state != RunState::Failed) {
        status_.state = RunState::Stopped;
    }
}

void SimulationSession::run_transient()
{
    auto& host = EngineHost::instance();
    std::lock_guard engine_lock(host.lock());
    std::string error;
    NgspiceSession* engine = host.acquire(error);
    if (!engine) {
        fail("The analog engine is not available: " + error, nullptr);
        return;
    }
    const double stop_time = settings_.transient_stop;
    engine->set_source_handler(nullptr);
    engine->set_data_handler([this, engine, stop_time](const AcceptedPoint& point) {
        if (!index_valid_) {
            const auto names = engine->vector_names();
            index_.assign(names.size(), -1);
            for (std::size_t i = 0; i < names.size(); ++i) {
                const auto it = std::find(save_vectors_.begin(), save_vectors_.end(), lower(names[i]));
                if (it != save_vectors_.end()) {
                    index_[i] = static_cast<int>(it - save_vectors_.begin());
                }
            }
            index_valid_ = true;
        }
        last_time_ = point.time;
        std::lock_guard lock(mutex_);
        const bool keep = transient_.time.size() < request_.transient_limit;
        if (keep) {
            transient_.time.push_back(point.time);
        } else {
            transient_.truncated = true;
        }
        for (std::size_t i = 0; i < index_.size() && i < point.values.size(); ++i) {
            if (index_[i] < 0) {
                continue;
            }
            const auto& name = save_vectors_[static_cast<std::size_t>(index_[i])];
            latest_[name] = point.values[i];
            if (const auto ring = rings_.find(name); ring != rings_.end()) {
                ring->second->push(point.time, point.values[i]);
                if (keep) {
                    transient_.vectors[name].push_back(point.values[i]);
                }
            }
        }
        status_.sim_time = point.time;
        status_.progress = stop_time > 0 ? std::min(1.0, point.time / stop_time) : 0.0;
    });
    const bool complete = run_segment(*engine, segment_deck(0.0, stop_time, false), 0.0, stop_time);
    engine->set_data_handler(nullptr);
    std::lock_guard lock(mutex_);
    if (status_.state != RunState::Failed) {
        status_.state = complete ? RunState::Finished : RunState::Stopped;
    }
}

} // namespace simnodus::sim
