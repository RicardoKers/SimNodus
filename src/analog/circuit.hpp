// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// The analog engine's circuit (E-13, SN-312): a deck compiled into modified
// nodal analysis
//
//     E x' + A(m, p) x = b(t, m, p)
//
// with x the node voltages and branch currents, m the modes of the
// piecewise-linear elements (switches, diode segments, the non-smooth parts
// of behavioral sources) and p the parameters (node voltages fixed by DC
// and external sources). E is constant. A changes only with m and with the
// parameters that enter a coefficient (a pin driver's conductance, a
// potentiometer's position); b carries the sources.
//
// Element scope of slice 1 (docs/experiments/E-13-plan.md): R, C, L, K, V
// and I (DC, PULSE, SIN, PWL, external), E/G/F/H with constant gain, S with
// an SW model, D as a piecewise-linear fit (approximate, labeled), and B
// sources that are affine or piecewise affine in the unknowns. E-14 phase 2
// (SN-322) adds Q (Gummel-Poon) and M (LEVEL 1) as piecewise-linear meshes
// (transistor.hpp; approximate, labeled) and subcircuits, flattened by the
// deck reader. Anything else is listed in `unsupported` with the element and
// the reason.
#pragma once

#include "analog/deck.hpp"
#include "analog/expression.hpp"
#include "analog/transistor.hpp"

#include <Eigen/Core>

#include <array>
#include <complex>
#include <map>
#include <string>
#include <vector>

namespace simnodus::analog {

struct CircuitOptions {
    bool tanh_ramp = false;      // the optional saturated ramp for tanh of an unknown
    // E-14 SN-326: tanh of an unknown as linear segments within this error,
    // and a part of a behavioral source that reads one unknown and no
    // parameter as a table within this fraction of its value (0: refused).
    double tanh_error = 1e-3;
    double table_error = 1e-3;
    double default_rise = -1.0;  // PULSE rise/fall when 0: ngspice uses the .tran step; < 0 takes the deck's
    // Sampled sources (E-14 phase 3): evaluated at every event and input
    // change and at least every `hold_step` (s); one that steps, also where
    // its straight lines predict the step.
    double hold_step = 20e-6;
};

// A piecewise-linear diode characteristic i(v) of the terminal voltage
// (series resistance included). Segment k: i = g[k] v + i0[k] for v in
// [lo[k], hi[k]].
struct DiodeFit {
    std::vector<double> g;
    std::vector<double> i0;
    std::vector<double> lo;
    std::vector<double> hi;
    std::vector<double> knot_v; // the knots, with their currents
    std::vector<double> knot_i;
    int segment_at(double v) const;
};

struct DiodeModelParams {
    double is = 1e-14;
    double n = 1.0;
    double rs = 0.0;
    double bv = 0.0;   // 0: no breakdown
    double ibv = 1e-3;
    double area = 1.0;
    double gmin = 1e-12; // ngspice's GMIN across the junction (part of its diode model)
};

// The fit of slice 1: knots on the exponential model at 10 uA, 1 mA, 10 mA,
// 100 mA and 1 A (scaled by the area), the origin, and -BV at -IBV when BV
// is given, with a breakdown slope to -10 mA. GMIN is added to every
// segment, as ngspice adds it to the junction; it also keeps a diode behind
// an open switch from leaving its node nearly floating. Exact at the knots
// (knot_i is the junction current plus GMIN v).
DiodeFit fit_diode(const DiodeModelParams& m);
// The model's exact terminal voltage for a forward current (Newton on RS).
double diode_voltage(const DiodeModelParams& m, double current);
DiodeModelParams diode_params(const DeckModel& model, double area);

struct Unsupported {
    std::string element;
    std::string reason;
};

struct Guard {
    std::vector<std::pair<int, double>> terms; // over x
    double c = 0.0;
    int slot = 0;  // global mode slot
    int next = 0;  // its state on crossing
};

// One independent source with a time function (PULSE, SIN, PWL), or a sampled
// behavioral source (held >= 0), whose pieces the engine computes.
struct TimeSource {
    int element = 0;
    std::vector<std::pair<int, double>> column; // where its value enters b
    Waveform wave;
    int held = -1; // index into Circuit::held
};

// A sampled behavioral source (E-14 phase 3, way 1, "slow states as
// inputs"): a source of a part's mechanics that the deck names in a
// "* sampled" line. The engine evaluates its exact expression at fixed
// instants and holds it as a straight line between them (its value and its
// slope there), so within an interval it is a known source and the circuit
// stays linear. Error of the order of the square of the interval.
struct HeldSource {
    int element = 0;
    int source = 0;            // its TimeSource
    bool voltage = false;      // V= (a branch) or I=
    int a = -1, b = -1;        // its nodes
    bool steps = false;        // discontinuous (floor, comparisons): held flat, no slope
    std::vector<int> unknowns; // the unknowns its expression reads
    Program program;           // its expression, compiled
};

// The part of a time function between two breakpoints, relative to t0:
// value(t) = p0 + p1 (t - t0) + Im(a exp(s (t - t0))).
struct SourcePiece {
    double p0 = 0.0;
    double p1 = 0.0;
    std::complex<double> a{0.0, 0.0};
    std::complex<double> s{0.0, 0.0};
    bool has_sine = false;
    double next = 0.0; // the next breakpoint (infinity if none)
};

class Circuit {
public:
    static Circuit compile(const Deck& deck, const CircuitOptions& options = {});

    bool supported() const { return unsupported.empty() && errors.empty(); }

    // Unknowns: node voltages first, then branch currents.
    int size() const { return static_cast<int>(names.size()); }
    std::vector<std::string> names;  // ngspice vector names: "node", "v1#branch"
    int node_count = 0;
    int find_unknown(std::string_view name) const; // by vector name, -1 if none
    int node_index(std::string_view node) const;    // -1 for ground and unknown names

    std::vector<Unsupported> unsupported;
    std::vector<std::string> errors;
    std::vector<std::string> approximations; // what is approximate, for the run's note

    // Inputs: external V sources (pin drivers, controls), by element name.
    struct Input {
        std::string name; // lowercase element name
        int element = 0;
        int branch = 0;   // its branch unknown
        double initial = 0.0;
    };
    std::vector<Input> inputs;
    int find_input(std::string_view name) const;

    // Parameters: node voltages fixed by DC and external sources, in an order
    // in which each depends only on earlier ones.
    int parameter_count() const { return static_cast<int>(params_.size()); }
    void evaluate_parameters(const std::vector<double>& input_values, std::vector<double>& out) const;
    // Settled nodes (E-14 SN-326): a part's internal state behind a small
    // capacitor ("* settled" in the deck), solved at each input change as the
    // state its own dynamics reach from where it was, so that a latch keeps
    // its hysteresis; the settling itself is left out. Their parameters
    // depend on the history as well as on the inputs (by index).
    const std::vector<int>& history_parameters() const { return history_params_; }
    // Forgets the solved roots and starts the settled nodes from these node
    // voltages (by node unknown; null: the deck's initial conditions).
    void reset_solves(const std::vector<double>* node_voltages) const;

    // Mode slots and their number of states.
    struct Slot {
        int element = 0;
        int states = 2;
        int local = 0; // the slot inside a behavioral source
    };
    std::vector<Slot> slots;
    std::vector<int> initial_modes() const;

    const Eigen::MatrixXd& E() const { return E_; }

    // The coefficients of A that depend on modes and parameters, for the
    // topology key, and the guards of the modes; refreshes `b_lin`.
    struct Linear {
        std::vector<Lin> b_lin;      // one per behavioral source (empty Lin for others)
        std::vector<Guard> guards;   // mode guards
        std::vector<double> key;     // modes + every coefficient that enters A
        std::vector<double> settled; // the settled nodes' values (their rows of b)
        std::string error;
    };
    bool linearize(const std::vector<int>& modes, const std::vector<double>& params, Linear& out) const;
    Eigen::MatrixXd matrix(const std::vector<int>& modes, const Linear& lin) const;
    // b without the time sources (DC, inputs, diode offsets, B constants).
    void rhs_static(const std::vector<int>& modes, const Linear& lin, const std::vector<double>& input_values,
                    Eigen::VectorXd& b) const;
    // The rows of b that rhs_static or a time source can make nonzero, for
    // any modes and inputs (sorted): the only columns of b a topology needs.
    std::vector<int> b_support() const;

    std::vector<TimeSource> time_sources;
    SourcePiece piece(const TimeSource& source, double t) const;

    // Sampled sources, in an order in which a voltage source comes before the
    // sources that read its node. held_value() evaluates one at the state x
    // (node voltages and branch currents) with its derivative along dx (the
    // state's), the sampled voltage sources before it in this order taken at
    // their exact value and slope instead of their node's: x and dx are
    // updated in place for the source's own node.
    std::vector<HeldSource> held;
    double held_value(int k, const std::vector<double>& params, Eigen::VectorXd& x, Eigen::VectorXd& dx,
                      double& slope) const;

    // Initial charges and fluxes E x0: capacitor voltages and inductor
    // currents from IC=, node voltages from .ic, everything else zero (UIC).
    // `node_voltages` (optional, by node unknown) overrides .ic, as a
    // continued run does.
    Eigen::VectorXd initial_charge(const std::vector<double>* node_voltages = nullptr) const;

    // Every capacitor (a, b), -1 for ground: C elements and the transistors'
    // capacitances.
    std::vector<std::pair<int, int>> capacitor_edges() const;

    const Deck& deck() const { return deck_; }
    const CircuitOptions& options() const { return options_; }
    const std::vector<DiodeFit>& diode_fits() const { return fits_; }
    const std::vector<Mesh>& meshes() const { return meshes_; }
    int fit_of(int element) const; // index in diode_fits(), -1 if not a diode
    const Expression* expression_of(int element) const;

    // Element bookkeeping.
    struct Item {
        char type = 0;
        int a = -1, b = -1;      // node unknowns (-1 ground)
        int c = -1, d = -1;      // control nodes (E, G, S)
        int branch = -1;         // own branch unknown (V, L, E, H, B voltage)
        int control_branch = -1; // F, H, W
        int first_slot = -1;
        int fit = -1;            // D
        int expr = -1;           // B
        double value = 0.0;
        double vt = 0.0, vh = 0.0, ron = 1.0, roff = 1e12; // S, W (IT, IH)
        // Q, M: the mesh (meshes()), its control voltages u = V(ctl[0]) -
        // V(ctl[1]) and w = V(ctl[2]) - V(ctl[3]), and the nodes its currents
        // enter (Q: collector, base, emitter; M: drain, source), internal
        // nodes behind the series resistances.
        int mesh = -1;
        std::array<int, 4> ctl{-1, -1, -1, -1};
        std::array<int, 3> term{-1, -1, -1};
        int held = -1; // B: index into `held` when sampled
    };
    const std::vector<Item>& items() const { return items_; }

private:
    Deck deck_;
    CircuitOptions options_;
    std::vector<Item> items_;
    std::vector<DiodeFit> fits_;
    std::vector<Mesh> meshes_;
    // A piecewise-linear junction from a to b: a D element, or a MOSFET's
    // bulk junction.
    struct Junction {
        int a = -1;
        int b = -1;
        int fit = 0;
        int slot = 0;
    };
    std::vector<Junction> junctions_;
    // The transistors' series resistances and capacitances.
    struct Passive {
        int a = -1;
        int b = -1;
        double value = 0.0;
    };
    std::vector<Passive> resistors_;
    std::vector<Passive> capacitors_;
    std::vector<Expression> exprs_;
    Eigen::MatrixXd E_;
    Eigen::MatrixXd A_static_;

    struct Param {
        int node = 0;           // node unknown
        int base = -1;          // parameter it is relative to (-1: ground)
        int element = 0;        // the source fixing it
        double sign = 1.0;
        enum class From { dc, input, expression, solved } from = From::dc;
        double dc = 0.0;
        int input = -1;
        int expr = -1;
        int solve = -1;         // solved: index into solves_
    };
    std::vector<Param> params_;
    // A node whose every current path leads to ground or to parameter nodes
    // through resistors, DC current sources and behavioral current sources of
    // its own voltage and parameters (a board pin's driver and the loads of
    // the inputs it drives): the parameters alone decide its voltage, the root
    // of its current balance (E-14 phase 3).
    struct SolveTerm {
        enum class Kind { conductance, current, expression } kind = Kind::conductance;
        double value = 0.0; // conductance, or DC current into the node
        int other = -1;     // conductance: the parameter at its other end (-1: ground)
        int expr = -1;      // expression: a current into the node times `sign`
        double sign = 1.0;
    };
    struct Solve {
        int node = 0;
        std::vector<SolveTerm> terms;
        std::vector<int> depends; // parameters it reads
        // A settled node (SN-326): the root its dynamics reach from the
        // previous one (or from `start`), not Newton's.
        bool settled = false;
        double start = 0.0;
    };
    std::vector<Solve> solves_;
    std::vector<Program> solve_programs_; // bound with the solved node as an unknown
    // The last solution of each solve with the parameters it was found for.
    mutable std::vector<std::vector<double>> solve_seen_;
    mutable std::vector<double> solve_root_;
    mutable Eigen::VectorXd solve_x_, solve_dx_;
    double solve_node(int k, const std::vector<double>& params) const;
    std::vector<std::pair<int, int>> settled_; // (node, parameter) of each settled node
    std::vector<int> history_params_;
    bool settled_node(int node) const;
    std::vector<int> param_of_node_; // node -> parameter or -1
    std::map<std::string, int, std::less<>> unknown_index_;
    std::map<std::string, int, std::less<>> node_map_;
};

} // namespace simnodus::analog
