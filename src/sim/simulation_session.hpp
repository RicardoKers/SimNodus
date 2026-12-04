// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Simulation session (SN-117, SN-118, SN-121). The GUI talks only to this
// class; it never calls ngspice. A run works on a copy of the schematic, so
// editing the document cannot affect it (INT-05).
//
// Interactive mode (ADR 0080): consecutive transient segments (default 1 s
// of simulated time) restarted with every capacitor voltage and inductor
// current as initial condition, paced against wall clock x speed inside the
// data callback, with controls read through external sources. Memory stays
// bounded: each segment's engine data is discarded, acquisition goes to
// fixed-size ring buffers.
//
// Transient mode: one deterministic .tran; all points of the requested
// vectors are kept for the analyzer.
#pragma once

#include "sample_ring.hpp"

#include "devices/logic.hpp"
#include "library/component_library.hpp"
#include "mcu/mcu_runner.hpp"
#include "mcu/native_mcu_runner.hpp"
#include "model/schematic.hpp"
#include "netlist/netlist.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace simnodus::analog {
class Circuit;
}

namespace simnodus::sim {

class NgspiceSession;

// Which analog engine runs a circuit (experiment E-13, SN-313). The window's
// Simulate > Event-Driven Analog Engine asks for Events (SN-319). The default
// reads the environment: SIMNODUS_ANALOG_ENGINE=events selects SimNodus's own
// event engine (experimental) for the circuits it supports; anything else,
// or no variable, is ngspice, as before.
enum class AnalogEngine { FromEnvironment, Ngspice, Events };
AnalogEngine analog_engine_from_environment();

// Whether an interactive run takes exact edges (ADR 0093): the project's
// setting, and always when the event engine is asked for (DE13 (B), ADR 0111),
// whichever engine then runs the circuit. FromEnvironment reads the variable.
bool uses_exact_edges(const model::SimulationSettings& settings, AnalogEngine engine);

enum class RunState { Idle, Running, Paused, Finished, Stopped, Failed };

// A microcontroller of the circuit (SN-131): its firmware runs in SimNodus's own
// emulator, started before the analog run and kept within `mcu_lead_us` of its time.
struct McuRequest {
    std::map<std::string, std::pair<std::string, std::string>> uart_pins; // UART -> TX pin, RX pin
    model::Id component = model::no_id;
    mcu::McuRunOptions options;
    std::string ground_pin = "G1"; // reference of the pin voltages
};

struct RunRequest {
    model::Schematic schematic;
    const library::ComponentLibrary* library = nullptr;
    // Vectors to acquire, in ngspice naming: node names ("out"), source
    // currents ("v_am1#branch"). Matching is case-insensitive.
    std::vector<std::string> vectors;
    // Pins whose current is acquired; their vectors are added automatically
    // and listed in netlist().pin_current.
    std::vector<netlist::PinRef> current_probes;
    std::size_t ring_capacity = 200000; // samples per vector (AN-09)
    std::size_t transient_limit = 2000000; // points kept in transient mode
    std::vector<McuRequest> mcus;
    // Firmware lead over the circuit, set from the settings' mcu_quantum by start().
    std::uint64_t mcu_lead_us = 1000;
    bool debugging = false; // set by start(): a board has a GDB server
    AnalogEngine analog_engine = AnalogEngine::FromEnvironment;
};

struct RunStatus {
    RunState state = RunState::Idle;
    model::SimulationMode mode = model::SimulationMode::Interactive;
    double sim_time = 0.0;       // seconds of simulated time
    double achieved_factor = 0.0; // simulated seconds per wall second, recent
    double speed = 1.0;          // requested; 0 = maximum
    int segments = 0;
    double progress = 0.0;       // transient: 0..1
    bool starting_mcu = false;   // waiting for the microcontroller engine
    bool debugger_waiting = false; // a board waits for its GDB client (SN-180)
    bool debugger_halted = false;  // a board's firmware is halted by its debugger
    int gdb_port = -1;             // first board's GDB port, -1 without debugging
    std::string message;         // failure reason in plain language
    std::vector<std::string> engine_output; // ngspice error lines of a failure
    bool events_engine = false;  // the run uses SimNodus's event engine (E-13)
};

struct TransientResult {
    std::vector<double> time;
    std::map<std::string, std::vector<double>> vectors;
    bool truncated = false;
};

// What the GUI may ask of a simulation (SN-151): implemented in process by
// SimulationSession and across a process boundary by RemoteSession.
class Session {
public:
    virtual ~Session() = default;

    // Checks and starts a run. Returns false if the netlist has errors (see
    // diagnostics()) or the engine is unavailable.
    virtual bool start(RunRequest request, std::string& error) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    // Pauses an interactive run once its simulated time reaches `time`, at the
    // first accepted point at or after it (within one time step); a negative
    // time cancels (SN-215: automation stops at the times it asks for).
    virtual void pause_at(double time) = 0;
    // Ends the run and waits for it (bounded by the engine halt).
    virtual void stop() = 0;
    virtual bool active() const = 0; // running or paused

    virtual void set_speed(double speed) = 0;
    // Interactive controls; `slot` picks one of a part's several controls (SN-272).
    virtual void set_control(model::Id component, double value, int slot = 0) = 0;
    virtual std::optional<double> control(model::Id component, int slot = 0) const = 0;

    virtual RunStatus status() const = 0;
    virtual const std::vector<netlist::Diagnostic>& diagnostics() const = 0;
    // Netlist of the current run (node names, controls); valid after start().
    virtual const netlist::Netlist& netlist() const = 0;

    virtual std::vector<Sample> samples(const std::string& vector) const = 0;
    // Only the samples at or after `from` (cheap for a scrolling display).
    virtual std::vector<Sample> samples_since(const std::string& vector, double from, double bucket = 0.0) const = 0;
    // For a plot (AN-09): as samples_since, but older than the full-resolution
    // samples it reaches into the envelope of the dropped ones (lowest and
    // highest per 250 us, back to 25 s; see SampleRing::keep_envelope), which
    // the vector's ring starts keeping at its first plot.
    virtual std::vector<Sample> plot_samples_since(const std::string& vector, double from, double bucket) const = 0;
    // Level changes of a vector since `from` (logic lanes of probes), without copying its samples.
    virtual std::vector<std::pair<double, bool>> transitions_since(const std::string& vector, double from,
        double threshold, bool& initial) const = 0;
    virtual std::optional<double> latest(const std::string& vector) const = 0;
    virtual std::map<std::string, double> latest_all() const = 0;
    virtual TransientResult transient_result() const = 0;

    // Microcontrollers of the current or last run.
    virtual std::optional<mcu::McuStatus> mcu_status(model::Id component) const = 0;
    // Messages of the boards' engines since the last call (faults, unsimulated features).
    virtual std::vector<std::pair<model::Id, std::string>> take_mcu_diagnostics() = 0;
    virtual std::map<std::string, mcu::PinState> mcu_pins(model::Id component) const = 0;
    virtual void mcu_reset(model::Id component) = 0;
    // Level changes of a board pin for the logic lanes (empty for unknown pins).
    virtual mcu::PinLog mcu_pin_log(model::Id component, const std::string& pin, std::uint64_t from_ns) const = 0;
    // Serial terminal of a board's UART (see McuBackend::uart_send / uart_received; times in ns).
    virtual void mcu_uart_send(model::Id component, const std::string& uart, const std::string& bytes) = 0;
    virtual std::uint64_t mcu_uart_received(model::Id component, const std::string& uart, std::uint64_t from,
        std::string& bytes, std::vector<std::uint64_t>* times = nullptr) const = 0;
    // What the display chips of every board show (component -> UTF-8 text, SN-206).
    virtual std::map<model::Id, std::string> device_texts() const = 0;
    // A live parameter of a chip changed while running (an LM75's temperature,
    // SN-207). For a part simulated by ngspice (a resistor's value, SN-232) the
    // caller has checked with netlist::same_topology that the circuit keeps its
    // elements and nodes: an interactive run continues with the new value in a
    // new segment that starts from the present state.
    virtual void set_device_parameter(model::Id component, const std::string& name, const std::string& value) = 0;
    // Memory chips (SN-208): the contents of the current or last run, and new
    // contents for a running chip.
    // A board's own flash is its component's memory; its chip's EEPROM (an
    // AVR's, SN-261) is eeprom_memory(board).
    virtual std::optional<std::vector<std::uint8_t>> device_memory(model::Id component) const = 0;
    virtual void load_device_memory(model::Id component, const std::vector<std::uint8_t>& bytes) = 0;
    static constexpr model::Id eeprom_memory(model::Id board) { return board | eeprom_flag; }
    static constexpr model::Id eeprom_flag = model::Id{1} << 62;
    // The register view (SN-290): ranges (address, bytes) of a board's chip to
    // look at while it runs; their bytes are the memory registers_memory(board),
    // in the form of mcu::board_registers.
    virtual void watch_registers(model::Id board, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ranges) = 0;
    // A register written from the register view (SN-291): see McuBackend::write_register.
    virtual void write_register(model::Id board, std::uint32_t address, unsigned size, std::uint32_t value) = 0;
    static constexpr model::Id registers_memory(model::Id board) { return board | registers_flag; }
    static constexpr model::Id registers_flag = model::Id{1} << 61;
};

class SimulationSession : public Session {
public:
    SimulationSession();
    ~SimulationSession() override;
    SimulationSession(const SimulationSession&) = delete;
    SimulationSession& operator=(const SimulationSession&) = delete;

    bool start(RunRequest request, std::string& error) override;
    void pause() override;
    void resume() override;
    void pause_at(double time) override;
    void stop() override;
    bool active() const override;

    void set_speed(double speed) override;
    void set_control(model::Id component, double value, int slot = 0) override;
    std::optional<double> control(model::Id component, int slot = 0) const override;

    RunStatus status() const override;
    const std::vector<netlist::Diagnostic>& diagnostics() const override { return diagnostics_; }
    const netlist::Netlist& netlist() const override { return netlist_; }

    std::vector<Sample> samples(const std::string& vector) const override;
    std::vector<Sample> samples_since(const std::string& vector, double from, double bucket = 0.0) const override;
    std::vector<Sample> plot_samples_since(const std::string& vector, double from, double bucket) const override;
    std::vector<std::pair<double, bool>> transitions_since(const std::string& vector, double from, double threshold,
        bool& initial) const override;
    std::optional<double> latest(const std::string& vector) const override;
    std::map<std::string, double> latest_all() const override;
    TransientResult transient_result() const override;
    // New samples of a vector since `count` pushes (see SampleRing::take_new);
    // the engine process forwards them (SN-151).
    std::vector<Sample> take_new_samples(const std::string& vector, std::size_t& count) const;
    // Lower-case names of the acquired vectors of the current run.
    std::vector<std::string> acquired_vectors() const;
    // Board components and their requests of the current run.
    const std::vector<McuRequest>& mcu_requests() const { return request_.mcus; }

    std::optional<mcu::McuStatus> mcu_status(model::Id component) const override;
    std::vector<std::pair<model::Id, std::string>> take_mcu_diagnostics() override;
    std::map<std::string, mcu::PinState> mcu_pins(model::Id component) const override;
    void mcu_reset(model::Id component) override;
    mcu::PinLog mcu_pin_log(model::Id component, const std::string& pin, std::uint64_t from_ns) const override;
    void mcu_uart_send(model::Id component, const std::string& uart, const std::string& bytes) override;
    std::uint64_t mcu_uart_received(model::Id component, const std::string& uart, std::uint64_t from,
        std::string& bytes, std::vector<std::uint64_t>* times = nullptr) const override;
    std::map<model::Id, std::string> device_texts() const override;
    void set_device_parameter(model::Id component, const std::string& name, const std::string& value) override;
    std::optional<std::vector<std::uint8_t>> device_memory(model::Id component) const override;
    // Changes whenever device_memory() would give other bytes; 0 without the memory (SN-285).
    std::uint64_t device_memory_serial(model::Id component) const;
    void load_device_memory(model::Id component, const std::vector<std::uint8_t>& bytes) override;
    void watch_registers(model::Id board, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ranges) override;
    void write_register(model::Id board, std::uint32_t address, unsigned size, std::uint32_t value) override;

    // Input levels the event engine sent to the boards (E-13, SN-313), the
    // latest 1024: for tests and the experiment's bench (gate G13b.3).
    struct SentInput {
        model::Id board = model::no_id;
        std::string pin;
        bool level = false;
        std::uint64_t time_ns = 0;    // shown to the firmware from here
        std::uint64_t changed_ns = 0; // the threshold crossing
    };
    std::vector<SentInput> sent_inputs() const;

private:
    std::deque<SentInput> sent_inputs_;
    // The key of `component`'s memory in the runner of the group `group` (see device_memory).
    std::uint64_t memory_key(model::Id group, model::Id component) const;
    bool start_mcus();
    void stop_mcus();
    std::optional<std::string> mcu_failure() const;
    void run_interactive();
    void run_transient();
    // Runs one segment; with can_cut, a new parameter value ends it early
    // (segment_ran_ tells how far it got).
    bool run_segment(NgspiceSession& engine, const std::vector<std::string>& deck, double t0, double length,
        bool can_cut = false);
    std::vector<std::string> segment_deck(double t0, double length, bool interactive);
    void fail(const std::string& message, NgspiceSession* engine);
    void set_state(RunState state);
    // After an accepted point at `global` seconds: pause_at, pause, the
    // debugger's re-anchoring, pacing against the clock and the achieved
    // factor (shared by both engines).
    void pace_and_pause(double global, double& last_speed);

    // SimNodus's event engine (E-13, SN-313; events_session.cpp). start()
    // compiles the circuit when the engine is selected; a circuit it cannot
    // run falls back to ngspice with an Info diagnostic.
    void choose_events_engine(bool interactive);
    std::unique_ptr<analog::Circuit> compile_events_circuit(bool interactive, std::vector<std::string>& reasons);
    void run_events_interactive();
    void run_events_transient();
    std::unique_ptr<analog::Circuit> events_circuit_;

    // Logic elements (E-14, SN-321; events_session.cpp): on the event engine,
    // an interactive run takes the parts' event models when the engine can
    // run the whole circuit with them (use_event_models); their logic then
    // runs in the engine's loop, in step with the circuit.
    bool use_event_models(bool interactive) const;
    // Builds logic_ and logic_inputs_ from the schematic and netlist_; false with `error`.
    bool prepare_logic(std::string& error);
    bool event_models_ = false;
    struct LogicElement {
        model::Id component = model::no_id;
        std::string designator;
        std::unique_ptr<devices::LogicDevice> device;
        std::vector<std::string> pins;
        std::vector<bool> output;               // per pin: driven by the logic (bidirectional pins are read too)
        std::vector<std::string> state_source;  // per output pin: "v_ext_u1_y_s", empty when not in the netlist
        std::vector<std::string> enable_source; // per output pin: "..._e" or empty
    };
    struct LogicInput {
        std::size_t element = 0;
        std::size_t pin = 0;
        std::string node;       // the pin's net (lower case)
        std::string ground;     // the part's ground net, "0" for the circuit's ground
        std::string reference;  // the net the fractions apply to; empty: reference_volts
        double reference_volts = 0.0;
        double fall = 0.5;      // fractions of the reference (volts when reference_volts is 1)
        double rise = 0.5;
        double fall_offset = 0.0; // volts added to the fractions' thresholds
        double rise_offset = 0.0;
        bool level = false;
        int steps = 0;          // > 0: read as a code, floor(steps x voltage / (rise x reference))
        std::uint32_t code = 0;
    };
    std::vector<LogicElement> logic_;
    std::vector<LogicInput> logic_inputs_;
    std::set<std::string> logic_sources_; // their state and enable sources (lower case)
    std::vector<std::string> logic_labels_; // for the run's note

    RunRequest request_;
    model::SimulationSettings settings_;
    netlist::Netlist netlist_;
    std::vector<netlist::Diagnostic> diagnostics_;
    std::vector<std::string> save_vectors_;       // lower case
    std::map<std::string, double> carry_;         // element name -> IC value
    // Node voltages of the carried capacitors: the next segment's starting
    // point (.ic), so bistable parts (a 555's flip-flop) start in their state.
    std::map<std::string, double> carry_nodes_;

    std::thread worker_;
    std::atomic<bool> stop_requested_{false};
    std::atomic<bool> pause_requested_{false};
    std::atomic<bool> resegment_requested_{false}; // a circuit value changed (SN-232)
    std::atomic<double> pause_at_{-1.0};
    std::atomic<double> speed_{1.0};

    mutable std::mutex mutex_;
    std::condition_variable pause_changed_;
    RunStatus status_;
    std::map<std::string, double> latest_;
    std::map<std::string, std::unique_ptr<SampleRing>> rings_;
    TransientResult transient_;
    std::map<std::string, double> controls_; // source name (lower case) -> value
    std::map<std::pair<model::Id, int>, std::string> control_source_; // (component, slot) -> source
    // Contact bounce of controls with bounce enabled: after a change at
    // `start` (seconds) the contact returns to `previous` in short intervals.
    struct Bounce {
        double start = 0.0;
        double previous = 0.0;
    };
    std::set<std::string> bouncing_sources_; // lower case
    std::map<std::string, Bounce> bounces_;
    // The contact's value `since_change` seconds after a change, and the time
    // after the change at which it changes next (infinity once it rests).
    static double bounce_value(double since_change, double value, double previous);
    static double bounce_next(double since_change);
    // Controls with a rate (an encoder's knob): the value moves from `from`
    // at `start` (seconds) towards controls_'s target at `rate` per second.
    struct Slew {
        double from = 0.0;
        double start = 0.0;
        double rate = 0.0;
    };
    std::map<std::string, double> control_rates_; // source -> rate
    std::map<std::string, int> control_detents_;  // source -> detents
    std::map<std::string, Slew> slews_;
    static double slewed(const Slew& slew, double target, double time);
    // Created by start() before the worker exists and kept until the next start;
    // the runners themselves are thread-safe.
    std::map<model::Id, std::unique_ptr<mcu::McuBackend>> mcus_;
    std::shared_ptr<emu::WifiAir> wifi_;                      // the boards' Wi-Fi network (SN-269)
    // Its messages, with the first board, and the analog engine's note (E-13,
    // with no_id): given out by take_mcu_diagnostics, which the engine process
    // forwards to the editor.
    std::vector<std::pair<model::Id, std::string>> wifi_notes_;
    // Pin driver sources (SN-132): source name (lower case) -> board pin.
    struct McuCache {
        std::uint64_t time_ns = ~std::uint64_t{0};
        std::uint64_t from_ns = 0; // the step's start (last accepted point)
        std::vector<mcu::PinDrive> drives;
        mcu::McuBackend* runner = nullptr;
    };
    struct ExternalRef {
        model::Id component = model::no_id;
        std::size_t pin = 0;
        bool conductance = false; // false: current
        McuCache* cache = nullptr; // the board's entry of mcu_caches_
    };
    std::map<std::string, ExternalRef> external_refs_;
    // The source handler's names resolved once per loaded circuit (engine thread).
    // ngspice asks for the sources in the same order at every iteration, so the
    // next one is usually the one after the last (source_next_); the map is
    // for the first round and for an order that changed.
    struct ResolvedSource {
        const ExternalRef* external = nullptr;
        std::string control; // lower case, when not a pin driver
        const char* name = nullptr; // the pointer ngspice passes
        std::size_t order = 0;      // position in source_order_
    };
    std::unordered_map<const char*, ResolvedSource> source_cache_;
    std::vector<ResolvedSource*> source_order_;
    std::size_t source_next_ = 0;
    std::map<model::Id, McuCache> mcu_caches_; // engine thread only
    // The times of the last drive query in ns (the same for every source of a step).
    double drive_time_ = -1.0, drive_from_ = -1.0;
    std::uint64_t drive_time_ns_ = 0, drive_from_ns_ = 0;
    int debug_resumes_ = 0; // engine thread: debugger resumes seen (re-anchors the pacing)
    // Exact edges (ADR 0093, settings.exact_edges): for a board whose engine
    // reports its edges ahead, ngspice gets a breakpoint just before every drive
    // change of a wired pin, and its steps are capped at the firmware's time.
    struct EdgeFeed {
        mcu::McuBackend* runner = nullptr;
        std::vector<std::size_t> pins; // wired pins (driver sources)
        std::uint64_t window_ns = 0;   // coupling window of the runner
        std::uint64_t done_ns = 0;     // edges up to here are breakpoints already
    };
    std::vector<EdgeFeed> edge_feeds_;    // engine thread only after start()
    double step_limit_ = 0.0;             // segment time ngspice may not step past
    std::deque<double> edge_breakpoints_; // segment times of the edge breakpoints ahead
    void feed_edges(NgspiceSession& engine, double point_time);
    bool mcu_stale_ = false; // engine thread only: a firmware wait ended unreached
    double external_value(const ExternalRef& ref, double time);
    struct InputWatch {
        mcu::McuBackend* runner = nullptr;
        std::size_t pin = 0;
        std::string node;   // pin net (lower case)
        std::string ground; // board ground net, "0" for ground
        mcu::PinModel model;
        bool level = false;
        bool sent = false;
        double volts = 0.0; // at the last accepted point
        double time = 0.0;
        // Where the data handler reads and writes, resolved with the vector index.
        const double* node_value = nullptr;   // latest_'s entry of `node`, if saved
        const double* ground_value = nullptr; // ... of `ground`; null: 0 V
        std::vector<double>* points = nullptr; // analog_points_'s entry of `runner`
    };
    std::vector<InputWatch> input_watches_; // updated in the engine thread under mutex_
    std::map<mcu::McuBackend*, std::vector<double>> analog_points_; // engine thread: pin voltages per board
    // Serial links (SN-175): a board's UART TX pin on the same net as another
    // board's RX pin passes its bytes on at the byte level (frames of 8.7 us at
    // 115200 baud are far shorter than the 100 us coupling window).
    struct SerialLink {
        model::Id from = model::no_id;
        std::string from_uart;
        model::Id to = model::no_id;
        std::string to_uart;
        std::uint64_t sent = 0; // bytes of `from` passed on so far
    };
    std::vector<SerialLink> serial_links_; // engine thread only after start()
    double last_edge_point_ = -1.0; // engine thread: global time of the last firmware-edge breakpoint
    void pass_serial_bytes();

    // Pacing and speed measurement (engine thread only).
    std::chrono::steady_clock::time_point wall_origin_;
    double sim_origin_ = 0.0;
    std::vector<std::pair<double, double>> history_; // (wall, sim)
    std::vector<int> index_;                          // per callback vector: index in save_vectors_ or -1
    bool index_valid_ = false;
    // Interactive runs: per callback vector, where its value goes (the maps'
    // entries, found once per loaded circuit instead of at every time point).
    struct VectorSlot {
        double* latest = nullptr; // latest_'s entry; null: not saved
        SampleRing* ring = nullptr;
    };
    std::vector<VectorSlot> slots_;
    double segment_t0_ = 0.0;
    double segment_ran_ = 0.0; // simulated length of the last segment
    double last_time_ = 0.0;
};

const char* to_string(RunState state);

// Microcontroller requests for the boards of a schematic: the firmware path is
// resolved against `project_dir` when relative. Returns false with a message
// for the first board without a usable firmware or engine.
// Coupling window of the own emulator (SN-173): the quantum setting is capped to it.
inline constexpr std::uint64_t native_window_us = 100;

struct McuEnvironment {
    std::filesystem::path project_dir;
    // Debugging (SN-180): boards get GDB servers on ports
    // gdb_port, gdb_port + 1, ... in schematic order; -1 for none.
    int gdb_port = -1;
};
// Digital devices (SN-203) join the board whose pins share their nets; the
// problems found on the way (a device without a board or supply, an open input)
// go to `warnings`.
bool build_mcu_requests(const model::Schematic& schematic, const library::ComponentLibrary& library,
    const McuEnvironment& environment, std::vector<McuRequest>& requests, std::string& error,
    std::vector<std::string>* warnings = nullptr);

} // namespace simnodus::sim
