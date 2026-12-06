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
//
// E-14 (SN-326, way 2 in one dimension): tanh and pwl of an unknown are
// linear segments between knots in their argument, one slot with a state per
// segment, as a diode's fit is (tanh within a stated error, pwl exactly); a
// part of an expression that reads one unknown and no parameter (a product
// of two functions of the same voltage) becomes a table of segments in that
// unknown.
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

// A function of one argument as linear segments (SN-326): the knots x
// (increasing) with the values y. State 0 is u <= x[0], state k (0 < k <
// x.size()) the segment from x[k-1] to x[k], the last state u >= x.back();
// outside the knots the end values (flat) or the end segments' lines
// (extrapolate).
struct Segments {
    std::vector<double> x;
    std::vector<double> y;
    bool extrapolate = false;
    int states() const { return static_cast<int>(x.size()) + 1; }
    int state_of(double u) const;
    double value(double u) const;
};

// tanh as segments within `error` of it everywhere: knots chosen so that each
// chord is within the error, odd, exact at the knots but the last two, which
// are at -1 and 1 at +-atanh(1 - error), flat beyond.
Segments tanh_segments(double error);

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
    std::vector<int> slot_states; // each slot's number of states
    std::vector<int> slot_start;  // each slot's state at the start (the segment holding 0)
    std::vector<std::string> problems; // why it is not supported (one per obstacle)
    bool uses_tanh_ramp = false;
    // SN-326: the segments of tanh and of the tables, by node (-1: none; a
    // pwl's come from its arguments), and a table's argument: the voltage or
    // current node it reads (-1 if the node is not a table).
    std::vector<Segments> segments;
    std::vector<int> segment_of;
    std::vector<int> table_leaf;
    std::vector<std::string> notes; // what is approximate, for the run's note
};

Expression parse_expression(std::string_view text);

// Every node name and V-source name the expression refers to.
std::vector<std::string> referenced_nodes(const Expression& e);
std::vector<std::string> referenced_currents(const Expression& e);

struct ClassifyOptions {
    bool tanh_ramp = false; // replace tanh of an unknown by max(-1, min(1, x))
    // SN-326: tanh of an unknown as segments within this error (0: refused);
    // a part that reads one unknown and no parameter as a table within this
    // fraction of its largest value on each segment (0: refused).
    double tanh_error = 1e-3;
    double table_error = 1e-3;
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
// The same with the unknowns at x[0 ...].
double evaluate(const Expression& e, const std::vector<double>& parameters, const double* x,
                const ClassifyOptions& options);

// Whether the expression jumps (comparisons, logic, floor, ceil, u, sgn):
// a sampled source of it is held flat between its instants.
bool discontinuous(const Expression& e);
// Whether it reads the time.
bool reads_time(const Expression& e);
// Whether every function it calls is one evaluate() knows.
bool evaluable(const Expression& e);

// A bound expression compiled for repeated evaluation (E-14 phase 3, the
// sampled sources and the solved parameter nodes): postfix steps that give
// the value and the derivative along a direction of the unknowns at once
// (dual numbers). Parameters have no derivative; the time reads as 0 (the
// callers refuse it); jumps (comparisons, floor, u, sgn) have derivative 0.
struct Program {
    enum class Op : unsigned char {
        constant, parameter, unknown,
        add, sub, mul, div, pow, neg,
        lt, gt, le, ge, eq, ne, land, lor, lnot, select, call
    };
    struct Step {
        Op op = Op::constant;
        int fn = 0;      // call: the function
        int count = 0;   // call: its arguments
        int index = 0;   // parameter or unknown
        double value = 0.0;
    };
    std::vector<Step> steps;
    int depth = 0;   // largest stack
    bool ok = false; // parsed, bound, every function known
};
Program compile_program(const Expression& e);
// The value; with `derivative`, also the derivative along dx (null: none).
double run_program(const Program& p, const std::vector<double>& parameters, const double* x, const double* dx,
                   double* derivative);

} // namespace simnodus::analog
