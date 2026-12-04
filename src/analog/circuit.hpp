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
    double default_rise = -1.0;  // PULSE rise/fall when 0: ngspice uses the .tran step; < 0 takes the deck's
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

// One independent source with a time function (PULSE, SIN, PWL).
struct TimeSource {
    int element = 0;
    std::vector<std::pair<int, double>> column; // where its value enters b
    Waveform wave;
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
        std::string error;
    };
    bool linearize(const std::vector<int>& modes, const std::vector<double>& params, Linear& out) const;
    Eigen::MatrixXd matrix(const std::vector<int>& modes, const Linear& lin) const;
    // b without the time sources (DC, inputs, diode offsets, B constants).
    void rhs_static(const std::vector<int>& modes, const Linear& lin, const std::vector<double>& input_values,
                    Eigen::VectorXd& b) const;

    std::vector<TimeSource> time_sources;
    SourcePiece piece(const TimeSource& source, double t) const;

    // Initial charges and fluxes E x0: capacitor voltages and inductor
    // currents from IC=, node voltages from .ic, everything else zero (UIC).
    // `node_voltages` (optional, by node unknown) overrides .ic, as a
    // continued run does.
    Eigen::VectorXd initial_charge(const std::vector<double>* node_voltages = nullptr) const;

    // Every capacitor (a, b), -1 for ground: C elements and the transistors'
    // capacitances.
    std::vector<std::pair<int, int>> capacitor_edges() const;

    const Deck& deck() const { return deck_; }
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
        enum class From { dc, input, expression } from = From::dc;
        double dc = 0.0;
        int input = -1;
        int expr = -1;
    };
    std::vector<Param> params_;
    std::vector<int> param_of_node_; // node -> parameter or -1
    std::map<std::string, int, std::less<>> unknown_index_;
    std::map<std::string, int, std::less<>> node_map_;
};

} // namespace simnodus::analog
