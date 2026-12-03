// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Behavioral-source expressions of the analog engine (E-13, SN-312): a
// parser for ngspice's B-source syntax, a static classification (constant,
// piecewise constant, piecewise affine or not supported, with the reason)
// and the evaluation of one mode into an affine form of the unknowns.
//
// "Parameters" are node voltages fixed by independent DC or external
// sources: they may appear anywhere, for example as the conductance of a pin
// driver, because they change only between runs or at an input event. The
// non-smooth operations of unknowns (max, min, abs, comparisons, u, uramp,
// limit, and optionally tanh as a saturated ramp) get mode slots with two
// states each; a mode selects one affine piece and gives the guards (affine
// functions >= 0) that keep it valid.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace simnodus::analog {

// An affine form c + sum(a_i x_i) of the unknowns x (MNA indices).
struct Lin {
    double c = 0.0;
    std::vector<std::pair<int, double>> terms; // sorted by index, no zero coefficients

    bool constant() const { return terms.empty(); }
    void add(const Lin& other, double scale);
    void scale(double s);
};

struct ExprNode {
    enum class Op {
        number, voltage, current, time,
        add, sub, mul, div, neg, pow, call,
        lt, gt, le, ge, eq, ne, land, lor, lnot, ternary
    };
    Op op = Op::number;
    double value = 0.0;
    std::string name;     // function name (lowercase), or the source of I()
    std::string node_a;   // V(a) or V(a,b)
    std::string node_b;
    std::vector<int> kids;
};

// A reference bound to the circuit: ground, a parameter or an unknown.
struct Ref {
    enum class Kind { ground, parameter, unknown };
    Kind kind = Kind::ground;
    int index = 0;
};

struct Expression {
    std::vector<ExprNode> nodes;
    int root = -1;
    std::string error; // parse error, empty when parsed

    // Bound by bind(): one Ref per voltage/current reference (by node index).
    std::vector<Ref> ref_a;
    std::vector<Ref> ref_b;

    // Static classification, set by classify().
    enum class Kind { constant, piecewise_constant, affine, unsupported };
    std::vector<Kind> kind;
    std::vector<int> slot;   // first mode slot of a node, -1 if none
    int slots = 0;           // number of mode slots
    std::vector<std::string> problems; // why it is not supported (one per obstacle)
    bool uses_tanh_ramp = false;
};

Expression parse_expression(std::string_view text);

// Every node name and V-source name the expression refers to.
std::vector<std::string> referenced_nodes(const Expression& e);
std::vector<std::string> referenced_currents(const Expression& e);

struct ClassifyOptions {
    bool tanh_ramp = false; // replace tanh of an unknown by max(-1, min(1, x))
};

// Classifies after the references are bound (ref_a/ref_b sized like nodes).
void classify(Expression& e, const ClassifyOptions& options);

struct SlotGuard {
    Lin g;          // >= 0 while the slot's state is valid
    int slot = 0;   // local slot index
    int next = 0;   // the state on crossing
};

// Evaluates the expression for the slot states `modes` (size e.slots) and
// the parameter values. Appends the guards of the visited slots. Returns
// false (and sets `why`) when a value is not finite or a mode is invalid.
bool linearize(const Expression& e, const std::vector<double>& parameters, const int* modes, Lin& out,
               std::vector<SlotGuard>* guards, std::string* why);

// Numeric value with every reference given (parameters and unknowns x): the
// exact expression, for tests and for the equivalent-netlist checks.
double evaluate(const Expression& e, const std::vector<double>& parameters, const std::vector<double>& x,
                const ClassifyOptions& options);

} // namespace simnodus::analog
