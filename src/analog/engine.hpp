// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// The event engine of experiment E-13 (SN-312): exact solutions between
// events for piecewise-linear circuits.
//
// Between two events the topology is fixed and the circuit is linear, so the
// state follows its exact flow: in modal coordinates q (eta = Re(X q)),
//
//   q_i(tau) = e^{l tau} q_i + c0_i tau phi1(l tau) + c1_i tau^2 phi2(l tau)
//            + sum_k d_ik tau e^{l tau} phi1((s_k - l) tau)
//
// where c0 + c1 tau is the modal forcing of the piecewise-linear sources and
// d_ik e^{s_k tau} that of the sine sources (the exosystem, solved in closed
// form per mode). phi1 and phi2 keep zero eigenvalues exact. Modes faster
// than TopologyOptions::fast_rate follow their quasi-static value (singular
// perturbation). When the eigenvectors are ill-conditioned the flow uses the
// matrix exponential of the augmented system instead.
//
// Events are the guards of the modes (affine in x, >= 0 while valid) and
// the caller's watches. Each guard is searched left to right with a
// quadratic lower bound from the exact value and slope and a bound on the
// second derivative over the interval (from the modal form), so stretches
// without a possible root are skipped; a bracketed root is refined by
// safeguarded Newton to below a femtosecond. At an event the mode is made
// consistent by flipping violated guards (simultaneous events included)
// with cycle detection and a deterministic tie break, never an endless
// loop; an accumulation of events at one instant stops the run (Zeno).
#pragma once

#include "analog/circuit.hpp"
#include "analog/topology.hpp"

#include <Eigen/Core>

#include <complex>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <string>
#include <string_view>
#include <initializer_list>
#include <limits>
#include <span>
#include <unordered_map>
#include <vector>

namespace simnodus::analog {

struct EngineOptions {
    CircuitOptions circuit;
    TopologyOptions topology;
    double output_step = 0.0;          // fixed output grid (s); 0: no grid samples
    bool event_samples = true;         // a sample on both sides of every mode event
    // With event_samples: one more sample when the fast modes have settled
    // after an event or an input change (Topology::settle), so that a step
    // through a fast mode is not drawn as a ramp to the next sample.
    bool settle_samples = false;
    std::size_t cache_capacity = 256;  // topologies kept (LRU), each with its trials
    std::size_t trial_capacity = 4096; // modes + inputs remembered (cleared when full)
    int max_events_per_instant = 1000; // Zeno diagnostic
    int max_consistency_steps = 200;
};

struct EngineStats {
    long long events = 0;          // mode events
    long long watch_events = 0;
    long long steps = 0;           // flow intervals
    long long topologies = 0;      // built
    long long cache_hits = 0;
    long long trial_hits = 0;      // mode + input combinations found again
    long long input_changes = 0;
    long long tie_breaks = 0;      // mode cycles resolved by the tie break
    long long fallback_steps = 0;  // intervals solved with expm
    long long jumps = 0;           // charge-conserving projections that moved the state
    std::size_t cache_bytes = 0;
};

class EventEngine {
public:
    EventEngine(Circuit circuit, const EngineOptions& options = {});

    bool ok() const { return error_.empty(); }
    const std::string& error() const { return error_; }
    const Circuit& circuit() const { return c_; }
    const EngineOptions& options() const { return o_; }
    const EngineStats& stats() const { return stats_; }

    // Starts at t = 0 from the deck's initial conditions (or the given node
    // voltages, by node unknown) with consistent modes. Returns false on error.
    bool start(const std::vector<double>* node_voltages = nullptr);
    double time() const { return t_; }

    // Inputs (external sources), effective at the present time. Changes at
    // the same instant go together, so the mode is made consistent once.
    bool set_input(int index, double value);
    bool set_inputs(std::span<const std::pair<int, double>> changes);
    bool set_inputs(std::initializer_list<std::pair<int, double>> changes)
    {
        return set_inputs(std::span<const std::pair<int, double>>(changes.begin(), changes.size()));
    }
    double input(int index) const { return inputs_[static_cast<std::size_t>(index)]; }

    // Watches: g = sum(terms) + c on x. They fire when g crosses zero in the
    // given direction (+1 rising, -1 falling, 0 both) and stop advance(),
    // also when the state jumps across zero at a mode event or a source step
    // (an algebraic node behind a switch). A fired watch is disabled until
    // set_watch enables it again. Jumps caused by set_input are the caller's
    // to check: it knows when it changes an input.
    int add_watch(std::vector<std::pair<int, double>> terms, double c, int direction);
    void set_watch(int id, double c, int direction, bool enabled);
    // The same with new terms (a threshold that is another fraction of a reference).
    void set_watch(int id, std::vector<std::pair<int, double>> terms, double c, int direction, bool enabled);

    struct Stop {
        enum class Kind { reached, watch, error };
        Kind kind = Kind::reached;
        int watch = -1;
    };
    // Advances to t_end, or to the first watch crossing before it.
    Stop advance(double t_end);

    // The state at the present time.
    void state(Eigen::VectorXd& x) const;
    // Only these entries of it (the others keep what they held), the same
    // values as the whole state's; x is resized (zeros) if it has another size.
    void state(Eigen::VectorXd& x, std::span<const int> unknowns) const;
    double value(int unknown) const;
    // Derivative of an unknown at the present time.
    double slope(int unknown) const;
    const std::vector<int>& modes() const;

    // Samples: on the output grid and on both sides of every event. With
    // unknowns, only those entries of x are current (a cheaper read).
    using Sink = std::function<void(double t, const Eigen::VectorXd& x, bool event)>;
    void set_sink(Sink sink, std::vector<int> unknowns = {})
    {
        sink_ = std::move(sink);
        sink_unknowns_ = std::move(unknowns);
    }

    // Changes the circuit while running (a value change): recompiles and
    // continues from the present node voltages and inductor currents.
    bool replace_circuit(Circuit circuit);

    std::size_t cached_topologies() const { return cache_.size(); }

private:
    struct GuardState {
        std::vector<std::pair<int, double>> terms;
        double c = 0.0;
        int slot = -1;   // mode guard: slot and next state
        int next = 0;
        int watch = -1;  // watch id for watches
        int direction = -1; // -1: fires when g goes below 0
        bool constant = false; // no terms: the value is c (a switch driven by an input)
        Eigen::VectorXcd gamma;
        Eigen::VectorXd gamma_weight; // modal: weight_i |gamma_i|, for the bounds
        Eigen::VectorXd gamma_real; // fallback: sum h_j Px(j, :)
    };
    struct Watch {
        std::vector<std::pair<int, double>> terms;
        double c = 0.0;
        int direction = 0;
        bool enabled = true;
    };
    struct Sine {
        int source = 0;            // index into pieces_ / c_.time_sources
        std::complex<double> a;    // amplitude at the origin
        std::complex<double> s;
        Eigen::VectorXcd ms, mds;  // XGb col, XGd col
        Eigen::VectorXd ps, pds;   // Pb col, Pd col
        Eigen::VectorXd fs, fds;   // fallback: Gb col, Gd col
    };
    // A mode with everything that depends only on it and the inputs.
    struct Trial {
        std::vector<int> modes;
        Circuit::Linear lin;
        std::shared_ptr<const Topology> topo;
        Eigen::VectorXd bstat;
        // Derived once: the forcing of bstat and the mode guards with their
        // modal weights.
        Eigen::VectorXd xb_stat;  // Pb bstat
        Eigen::VectorXcd c_stat;  // XGb bstat (modal)
        Eigen::VectorXd f_stat;   // Gb bstat (fallback)
        std::vector<GuardState> guards;
        // The guards that depend on the state (the others are constants of
        // the trial), and whether every constant one holds.
        std::vector<int> active;
        bool constants_hold = true;
        // Input vectors seen from this trial and the trial they led to
        // (after the guards the inputs decide), most recent last.
        mutable std::vector<std::pair<std::vector<double>, std::weak_ptr<const Trial>>> after_inputs;
    };
    using TrialPtr = std::shared_ptr<const Trial>;

    Circuit c_;
    EngineOptions o_;
    Structure st_;
    std::string error_;
    EngineStats stats_;
    Sink sink_;
    std::vector<int> sink_unknowns_;

    std::vector<double> inputs_;
    std::vector<double> params_;
    TrialPtr cur_;
    std::shared_ptr<const Topology> topo_;

    // Topology cache (LRU).
    struct Entry {
        std::shared_ptr<const Topology> topo;
        std::list<std::string>::iterator lru;
        std::vector<std::string> trials; // memo keys of the trials on this topology
    };
    std::unordered_map<std::string, Entry> cache_;
    std::list<std::string> lru_;
    std::string topo_key_;
    // Trials by modes and inputs.
    std::unordered_map<std::string, TrialPtr> memo_;
    std::string memo_key_;
    std::vector<double> input_key_; // the inputs and the settled nodes' values

    // State at the origin t_.
    double t_ = 0.0;
    Eigen::VectorXcd q_;      // modal
    Eigen::VectorXd eta_;     // fallback (non-modal topology)
    Eigen::VectorXcd c0_, c1_;
    Eigen::VectorXd f0_, f1_; // fallback forcing
    Eigen::VectorXd b0_, b1_, xb0_, xb1_;
    bool slopes_ = false; // b has a nonzero slope (a ramp of a time source)
    std::vector<SourcePiece> pieces_;
    std::vector<Sine> sines_;
    double next_break_ = 0.0;
    double next_sample_ = 0.0;
    double next_settle_ = std::numeric_limits<double>::infinity(); // the settle sample (settle_samples)
    long long sample_index_ = 0;
    std::vector<GuardState> watch_guards_; // the enabled watches, for the loaded topology
    std::vector<Watch> watches_;
    int events_here_ = 0;
    double events_here_t_ = -1.0;
    // No guard or watch fires before this time while the trajectory, the
    // forcing and the watches stay as they are (refresh_forcing and
    // refresh_watches reset it): output samples in a quiet stretch need no
    // search.
    double clear_until_ = -1.0;

    // Scratch, so that the hot paths do not allocate.
    mutable Eigen::VectorXd sb_, sbd_, seta_;
    Eigen::VectorXd sviol_; // load() scratch
    Eigen::VectorXd sy_, y1_, xout_;
    Eigen::VectorXcd qtmp_;
    Eigen::VectorXcd qahead_;   // emit_ahead
    Eigen::VectorXd eta_ahead_; // emit_ahead (expm)
    std::vector<int> next_;
    std::vector<char> flipped_;
    struct Seen {
        std::vector<int> modes;
        double violation = 0.0;
    };
    std::vector<Seen> seen_;

    std::shared_ptr<const Topology> topology_for(const std::vector<int>& modes, const Circuit::Linear& lin);
    TrialPtr trial_for(const std::vector<int>& modes);
    void b_now(Eigen::VectorXd& b, Eigen::VectorXd& bd) const;
    void current_y1(Eigen::VectorXd& y1) const;
    void load(TrialPtr trial, const Eigen::VectorXd& y1);
    void load_b();
    void refresh_forcing();
    void refresh_fast();
    void make_guard(GuardState& g, const Topology& T) const;
    void refresh_watches();
    // The enabled watches' values now, and the first one a jump since then
    // crossed in its direction (-1 if none).
    void watch_values(std::vector<double>& out) const;
    int jumped_watch(const std::vector<double>& before) const;
    Stop fire_watch(int watch);
    std::vector<double> watch_before_;
    // The topology the watch guards were built for (held, so its address is
    // not reused).
    std::shared_ptr<const Topology> watch_topo_;
    mutable std::vector<double> bound_w_; // find_root scratch
    bool settle();
    void update_pieces(bool initial);
    // Sampled sources (E-14 phase 3): their pieces from the state now (value
    // and slope), then the forcing reloaded and the modes made consistent.
    void refresh_held();
    bool resample_held();
    // The settle sample after an event or an input change (settle_samples).
    void arm_settle();
    // A sample tau ahead on the present flow (nothing fires before it),
    // without moving there.
    void emit_ahead(double tau);
    void held_state();        // hx_, hd_ at what the sources read
    double x_at(int j) const; // x_now(x)(j) alone
    std::vector<int> held_unknowns_; // the unknowns they read
    Eigen::VectorXd hx_, hd_, hxt_;
    Eigen::VectorXcd ha1_; // the modes' derivatives
    void emit(bool event);

    // Flow evaluation.
    std::complex<double> mode_value(int i, double tau, std::complex<double>* d1, std::complex<double>* d2) const;
    void modal_at(double tau, Eigen::VectorXcd& q) const;
    void fallback_at(double tau, Eigen::VectorXd& eta, Eigen::VectorXd* eta1, Eigen::VectorXd* eta2) const;
    void xb_at(int j, double tau, double& v, double& v1, double& v2) const;
    void guard_at(const GuardState& g, double tau, double& v, double* v1, double* v2) const;
    double guard_bound(const GuardState& g, double ta, double tb) const;
    double find_root(const GuardState& g, double limit, double tol) const;
    double guard_tolerance(const GuardState& g) const;
    void move_origin(double tau);
    void x_now(Eigen::VectorXd& x) const;
};

// The circuit-engine interface of the session (phase 2), in the pattern of
// mcu::McuBackend: virtual time in integer nanoseconds plus a fraction for
// event instants that fall between nanoseconds.
class CircuitEngine {
public:
    virtual ~CircuitEngine() = default;
    virtual const std::vector<std::string>& vector_names() const = 0;
    virtual int input_index(std::string_view name) const = 0;
    virtual bool set_input(int index, double value) = 0;
    virtual std::int64_t now_ns() const = 0;
    virtual double now_fraction_ns() const = 0;
    // Advances to t_ns; stops early at a watch crossing (returns its id).
    virtual int advance_to(std::int64_t t_ns) = 0;
    virtual double read(int vector) const = 0;
    virtual const std::string& error() const = 0;
};

// The event engine behind CircuitEngine.
class EventCircuitEngine : public CircuitEngine {
public:
    explicit EventCircuitEngine(std::unique_ptr<EventEngine> engine) : e_(std::move(engine)) {}
    const std::vector<std::string>& vector_names() const override { return e_->circuit().names; }
    int input_index(std::string_view name) const override { return e_->circuit().find_input(name); }
    bool set_input(int index, double value) override { return e_->set_input(index, value); }
    std::int64_t now_ns() const override;
    double now_fraction_ns() const override;
    int advance_to(std::int64_t t_ns) override;
    double read(int vector) const override { return e_->value(vector); }
    const std::string& error() const override { return e_->error(); }
    EventEngine& engine() { return *e_; }

private:
    std::unique_ptr<EventEngine> e_;
};

// phi1(z) = (e^z - 1) / z and phi2(z) = (e^z - 1 - z) / z^2, exact at 0.
std::complex<double> phi1(std::complex<double> z);
std::complex<double> phi2(std::complex<double> z);

} // namespace simnodus::analog
