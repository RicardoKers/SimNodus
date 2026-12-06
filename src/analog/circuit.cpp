// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/circuit.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <tuple>

namespace simnodus::analog {

namespace {

constexpr double kVt = 1.380649e-23 * 300.15 / 1.602176634e-19; // 27 degrees C, as ngspice
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.14159265358979323846;

void add(Eigen::MatrixXd& m, int i, int j, double v)
{
    if (i >= 0 && j >= 0) {
        m(i, j) += v;
    }
}

void add(Eigen::VectorXd& b, int i, double v)
{
    if (i >= 0) {
        b(i) += v;
    }
}

std::string describe(char type)
{
    switch (type) {
    case 'Q': return "bipolar transistor (Q)";
    case 'M': return "MOSFET (M)";
    case 'J': return "JFET (J)";
    case 'X': return "subcircuit (X)";
    case 'A': return "XSPICE code model (A)";
    case 'W': return "current-controlled switch (W)";
    case 'T': return "transmission line (T)";
    default: return std::string("element type ") + type;
    }
}

} // namespace

// --- diode fit -------------------------------------------------------------

DiodeModelParams diode_params(const DeckModel& model, double area)
{
    DiodeModelParams m;
    m.is = model.get("is", 1e-14);
    m.n = model.get("n", 1.0);
    m.rs = model.get("rs", 0.0);
    m.bv = model.get("bv", 0.0);
    m.ibv = model.get("ibv", 1e-3);
    m.area = area > 0.0 ? area : 1.0;
    return m;
}

double diode_voltage(const DiodeModelParams& m, double current)
{
    const double is = m.is * m.area;
    const double rs = m.rs / m.area;
    const double nvt = m.n * kVt;
    if (current > -is) {
        return nvt * std::log1p(current / is) + rs * current;
    }
    if (m.bv > 0.0) {
        const double ibv = m.ibv * m.area;
        return -m.bv - nvt * std::log(std::max(-current, ibv) / ibv) + rs * current;
    }
    return -kInf;
}

DiodeFit fit_diode(const DiodeModelParams& m)
{
    std::vector<std::pair<double, double>> knots; // (v, i)
    const double a = m.area;
    if (m.bv > 0.0) {
        const double ib = std::max(m.ibv * a, 1e-12);
        const double i_hard = std::max(10.0 * ib, 1e-2 * a);
        knots.emplace_back(diode_voltage(m, -i_hard), -i_hard);
        knots.emplace_back(-m.bv, -ib);
        knots.emplace_back(-0.5 * m.bv, -m.is * a);
    } else {
        knots.emplace_back(-1.0, -m.is * a);
    }
    knots.emplace_back(0.0, 0.0);
    for (double i : {1e-5, 1e-3, 1e-2, 1e-1, 1.0}) {
        knots.emplace_back(diode_voltage(m, i * a), i * a);
    }
    std::sort(knots.begin(), knots.end());
    DiodeFit f;
    for (const auto& [v, i] : knots) {
        f.knot_v.push_back(v);
        f.knot_i.push_back(i + m.gmin * v);
    }
    const std::size_t segments = knots.size() - 1;
    for (std::size_t k = 0; k < segments; ++k) {
        const auto [v0, i0] = knots[k];
        const auto [v1, i1] = knots[k + 1];
        const double g = (i1 - i0) / (v1 - v0);
        f.g.push_back(g + m.gmin);
        f.i0.push_back(i0 - g * v0);
        f.lo.push_back(k == 0 ? -kInf : v0);
        f.hi.push_back(k + 1 == segments ? kInf : v1);
    }
    return f;
}

int DiodeFit::segment_at(double v) const
{
    for (std::size_t k = 0; k < g.size(); ++k) {
        if (v <= hi[k]) {
            return static_cast<int>(k);
        }
    }
    return static_cast<int>(g.size()) - 1;
}

// --- compile ---------------------------------------------------------------

Circuit Circuit::compile(const Deck& deck, const CircuitOptions& options)
{
    Circuit c;
    c.deck_ = deck;
    c.options_ = options;
    for (const auto& e : deck.errors) {
        c.errors.push_back(e);
    }
    const auto& els = c.deck_.elements;

    // Nodes in order of appearance.
    auto node_of = [&](const std::string& name) {
        if (name == "0") {
            return -1;
        }
        auto it = c.node_map_.find(name);
        if (it != c.node_map_.end()) {
            return it->second;
        }
        const int id = static_cast<int>(c.node_map_.size());
        c.node_map_.emplace(name, id);
        c.names.push_back(name);
        return id;
    };
    c.items_.resize(els.size());
    const double gmin = c.deck_.options.count("gmin") != 0 ? c.deck_.options.at("gmin") : 1e-12;

    // Transistors (E-14 phase 2): one mesh per model and size, shared; one
    // note per mesh for the run's list of approximations.
    struct MeshNote {
        std::string first;
        int count = 0;
        std::string text;
    };
    std::map<std::string, int> mesh_index;
    std::vector<MeshNote> mesh_notes;
    auto share = [&](const std::string& key, const std::string& element, auto build, auto describe_mesh) {
        auto found = mesh_index.find(key);
        if (found == mesh_index.end()) {
            found = mesh_index.emplace(key, static_cast<int>(c.meshes_.size())).first;
            c.meshes_.push_back(build());
            mesh_notes.push_back({element, 0, describe_mesh(c.meshes_.back())});
        }
        ++mesh_notes[static_cast<std::size_t>(found->second)].count;
        return found->second;
    };
    auto number = [](double v) {
        char text[32];
        std::snprintf(text, sizeof text, "%.10g", v);
        return std::string(text);
    };
    auto add_junction = [&](std::size_t i, int anode, int cathode, double saturation, double n, int local) {
        DiodeModelParams d;
        d.is = saturation;
        d.n = n;
        d.gmin = gmin;
        c.fits_.push_back(fit_diode(d));
        const int slot = static_cast<int>(c.slots.size());
        c.slots.push_back({static_cast<int>(i), static_cast<int>(c.fits_.back().g.size()), local});
        c.junctions_.push_back({anode, cathode, static_cast<int>(c.fits_.size()) - 1, slot});
    };
    auto bipolar = [&](std::size_t i) {
        const auto& e = els[i];
        auto& it = c.items_[i];
        const auto m = c.deck_.models.find(e.model);
        if (m == c.deck_.models.end() || (m->second.type != "NPN" && m->second.type != "PNP")) {
            c.unsupported.push_back({e.name, "bipolar transistor without an NPN or PNP model"});
            return;
        }
        const auto mult = e.params.find("m");
        const auto p = bjt_params(m->second, e.area * (mult == e.params.end() ? 1.0 : mult->second), gmin);
        const int nc = node_of(e.nodes[0]);
        const int nb = node_of(e.nodes[1]);
        const int ne = node_of(e.nodes[2]);
        const int ns = e.nodes.size() > 3 ? node_of(e.nodes[3]) : -1;
        const auto inner = lower(e.name) + "#";
        const int ci = p.rc > 0.0 ? node_of(inner + "collector") : nc;
        const int bi = p.rb > 0.0 ? node_of(inner + "base") : nb;
        const int ei = p.re > 0.0 ? node_of(inner + "emitter") : ne;
        for (const auto& [a, b, r] : {std::tuple{nc, ci, p.rc}, std::tuple{nb, bi, p.rb}, std::tuple{ne, ei, p.re}}) {
            if (r > 0.0) {
                c.resistors_.push_back({a, b, r / p.area});
            }
        }
        // The capacitances at the terminals, outside the series resistances
        // (ngspice has them inside): the internal nodes stay algebraic, so a
        // series resistance of an ohm on a few picofarads does not become a
        // picosecond mode whose rate crosses the engine's fast rate from one
        // triangle to the next (quasi-static on one side, dynamic on the
        // other: chattering). The difference is a time constant of
        // picoseconds.
        for (const auto& [a, b, cap] : {std::tuple{nb, ne, p.cje}, std::tuple{nb, nc, p.cjc}, std::tuple{ns, nc, p.cjs}}) {
            if (cap > 0.0 && a != b) {
                c.capacitors_.push_back({a, b, cap * p.area});
            }
        }
        it.mesh = share("Q " + e.model + " " + number(p.area), e.name, [&] { return bjt_mesh(p); },
            [&](const Mesh& mesh) {
                std::string note = "bipolar model " + e.model + " as a piecewise-linear table ("
                                 + std::to_string(mesh.triangle_count()) + " triangles, exact at the grid points)";
                if (p.cje > 0.0 || p.cjc > 0.0 || p.cjs > 0.0) {
                    note += ", capacitances at zero bias, at the terminals";
                }
                if (!p.left_out.empty()) {
                    note += ", left out:";
                    for (const auto& k : p.left_out) {
                        note += " " + k;
                    }
                }
                return note;
            });
        it.ctl = p.type > 0 ? std::array<int, 4>{bi, ei, bi, ci} : std::array<int, 4>{ei, bi, ci, bi};
        it.term = {ci, bi, ei};
        it.a = ci;
        it.b = bi;
        it.c = ei;
        it.first_slot = static_cast<int>(c.slots.size());
        c.slots.push_back({static_cast<int>(i), c.meshes_[static_cast<std::size_t>(it.mesh)].triangle_count(), 0});
    };
    auto mosfet = [&](std::size_t i) {
        const auto& e = els[i];
        auto& it = c.items_[i];
        const auto m = c.deck_.models.find(e.model);
        if (m == c.deck_.models.end() || (m->second.type != "NMOS" && m->second.type != "PMOS")) {
            c.unsupported.push_back({e.name, "MOSFET without an NMOS or PMOS model"});
            return;
        }
        const auto p = mos_params(m->second, e.params, gmin);
        if (!p.unsupported.empty()) {
            c.unsupported.push_back({e.name, p.unsupported});
            return;
        }
        const int nd = node_of(e.nodes[0]);
        const int ng = node_of(e.nodes[1]);
        const int ns = node_of(e.nodes[2]);
        const int nb = node_of(e.nodes[3]);
        if (p.gamma != 0.0 && nb != ns) {
            c.unsupported.push_back({e.name, "MOSFET body effect (GAMMA) with the bulk apart from the source"});
            return;
        }
        const auto inner = lower(e.name) + "#";
        const int di = p.rd > 0.0 ? node_of(inner + "drain") : nd;
        const int si = p.rs > 0.0 ? node_of(inner + "source") : ns;
        for (const auto& [a, b, r] : {std::tuple{nd, di, p.rd}, std::tuple{ns, si, p.rs}}) {
            if (r > 0.0) {
                c.resistors_.push_back({a, b, r});
            }
        }
        // At the terminals, as for the bipolar transistor.
        for (const auto& [a, b, cap] : {std::tuple{ng, ns, p.cgs}, std::tuple{ng, nd, p.cgd}, std::tuple{ng, nb, p.cgb},
                                        std::tuple{nb, nd, p.cbd}, std::tuple{nb, ns, p.cbs}}) {
            if (cap > 0.0 && a != b) {
                c.capacitors_.push_back({a, b, cap});
            }
        }
        std::string key = "M " + e.model;
        for (const auto& [k, v] : e.params) {
            key += " " + k + "=" + number(v);
        }
        it.mesh = share(key, e.name, [&] { return mos_mesh(p); }, [&](const Mesh& mesh) {
            std::string note = "MOSFET model " + e.model + " as a piecewise-linear table ("
                             + std::to_string(mesh.triangle_count()) + " triangles, exact at the grid points)"
                             + ", bulk junctions as piecewise-linear fits";
            if (p.cbd > 0.0 || p.cbs > 0.0) {
                note += ", junction capacitances at zero bias, at the terminals";
            }
            for (const auto& k : p.left_out) {
                note += ", left out: " + k;
            }
            return note;
        });
        it.ctl = p.type > 0 ? std::array<int, 4>{ng, si, di, si} : std::array<int, 4>{si, ng, si, di};
        it.term = {di, si, -1};
        it.a = di;
        it.b = ng;
        it.c = si;
        it.d = nb;
        it.first_slot = static_cast<int>(c.slots.size());
        c.slots.push_back({static_cast<int>(i), c.meshes_[static_cast<std::size_t>(it.mesh)].triangle_count(), 0});
        // Bulk junctions (NMOS: from the bulk to the drain and the source).
        if (nb != di) {
            add_junction(i, p.type > 0 ? nb : di, p.type > 0 ? di : nb, p.drain_is, p.n, 1);
        }
        if (nb != si) {
            add_junction(i, p.type > 0 ? nb : si, p.type > 0 ? si : nb, p.source_is, p.n, 2);
        }
    };

    for (std::size_t i = 0; i < els.size(); ++i) {
        const auto& e = els[i];
        auto& it = c.items_[i];
        it.type = e.type;
        switch (e.type) {
        case 'Q':
            if (e.nodes.size() < 3) {
                c.unsupported.push_back({e.name, "bipolar transistor without its three nodes"});
            } else {
                bipolar(i);
            }
            break;
        case 'M':
            if (e.nodes.size() < 4) {
                c.unsupported.push_back({e.name, "MOSFET without its four nodes"});
            } else {
                mosfet(i);
            }
            break;
        case 'R': case 'C': case 'L': case 'V': case 'I': case 'F': case 'H': case 'D': case 'B': case 'W':
            it.a = node_of(e.nodes[0]);
            it.b = node_of(e.nodes[1]);
            break;
        case 'E': case 'G': case 'S':
            it.a = node_of(e.nodes[0]);
            it.b = node_of(e.nodes[1]);
            if (e.nodes.size() >= 4) {
                it.c = node_of(e.nodes[2]);
                it.d = node_of(e.nodes[3]);
            }
            break;
        case 'K':
            break;
        default:
            c.unsupported.push_back({e.name, describe(e.type)});
            break;
        }
    }
    c.node_count = static_cast<int>(c.names.size());
    for (int k = 0; k < c.node_count; ++k) {
        c.unknown_index_.emplace(c.names[static_cast<std::size_t>(k)], k);
    }

    // Branch unknowns.
    for (std::size_t i = 0; i < els.size(); ++i) {
        const auto& e = els[i];
        auto& it = c.items_[i];
        const bool branch = e.type == 'V' || e.type == 'L' || e.type == 'H' || (e.type == 'B' && e.voltage)
                         || (e.type == 'E' && e.expression.empty());
        if (branch) {
            it.branch = static_cast<int>(c.names.size());
            c.names.push_back(lower(e.name) + "#branch");
            c.unknown_index_.emplace(c.names.back(), it.branch);
        }
    }
    auto branch_of = [&](const std::string& name) {
        for (std::size_t i = 0; i < els.size(); ++i) {
            if (lower(els[i].name) == name) {
                return c.items_[i].branch;
            }
        }
        return -1;
    };

    // Inputs.
    for (std::size_t i = 0; i < els.size(); ++i) {
        const auto& e = els[i];
        if ((e.type == 'V') && e.external) {
            c.inputs.push_back({lower(e.name), static_cast<int>(i), c.items_[i].branch,
                                e.wave.kind == Waveform::Kind::dc && !e.wave.p.empty() ? e.wave.p[0] : 0.0});
        } else if (e.type == 'I' && e.external) {
            c.unsupported.push_back({e.name, "external current source"});
        }
    }

    // Behavioral expressions: parsed now, bound after the parameters.
    c.exprs_.reserve(els.size());
    for (std::size_t i = 0; i < els.size(); ++i) {
        if (els[i].type == 'B') {
            c.items_[i].expr = static_cast<int>(c.exprs_.size());
            c.exprs_.push_back(parse_expression(els[i].expression));
        }
    }
    auto bind = [&](Expression& x, std::string* missing) {
        x.ref_a.assign(x.nodes.size(), Ref{});
        x.ref_b.assign(x.nodes.size(), Ref{});
        auto ref_node = [&](const std::string& name) {
            Ref r;
            if (name == "0") {
                return r;
            }
            auto it = c.node_map_.find(name);
            if (it == c.node_map_.end()) {
                if (missing) {
                    *missing = name;
                }
                return r;
            }
            const int node = it->second;
            const int p = node < static_cast<int>(c.param_of_node_.size()) ? c.param_of_node_[static_cast<std::size_t>(node)] : -1;
            if (p >= 0) {
                r.kind = Ref::Kind::parameter;
                r.index = p;
            } else {
                r.kind = Ref::Kind::unknown;
                r.index = node;
            }
            return r;
        };
        for (std::size_t k = 0; k < x.nodes.size(); ++k) {
            const auto& n = x.nodes[k];
            if (n.op == ExprNode::Op::voltage) {
                x.ref_a[k] = ref_node(n.node_a);
                x.ref_b[k] = ref_node(n.node_b);
            } else if (n.op == ExprNode::Op::current) {
                const int br = branch_of(n.name);
                if (br < 0) {
                    if (missing) {
                        *missing = "I(" + n.name + ")";
                    }
                } else {
                    x.ref_a[k] = Ref{Ref::Kind::unknown, br};
                }
            }
        }
    };

    // Parameters: nodes fixed by DC/external V sources and by B voltage
    // sources of parameters, chained from ground.
    c.param_of_node_.assign(static_cast<std::size_t>(c.node_count), -1);
    auto fixed = [&](int node) { return node < 0 || c.param_of_node_[static_cast<std::size_t>(node)] >= 0; };
    auto base_of = [&](int node) { return node < 0 ? -1 : c.param_of_node_[static_cast<std::size_t>(node)]; };

    // Nodes the parameters alone may decide (E-14 phase 3): every element
    // whose current enters the node is a resistor, a DC current source or a
    // behavioral current source; anything else (a capacitor, a source with a
    // branch, a switch, a junction, a transistor) leaves it to the solution.
    std::vector<std::vector<int>> touching(static_cast<std::size_t>(c.node_count));
    std::vector<char> solvable(static_cast<std::size_t>(c.node_count), 1);
    // Internal nodes whose fast settling is left out (SN-326): their
    // capacitors to ground do not keep them from being solved.
    std::vector<char> settled(static_cast<std::size_t>(c.node_count), 0);
    for (const auto& name : c.deck_.settled) {
        const auto found = c.node_map_.find(name);
        if (found == c.node_map_.end()) {
            c.errors.push_back("settled node " + name + " is not a node of the deck");
        } else {
            settled[static_cast<std::size_t>(found->second)] = 1;
        }
    }
    auto block = [&](int node) {
        if (node >= 0) {
            solvable[static_cast<std::size_t>(node)] = 0;
        }
    };
    for (std::size_t i = 0; i < els.size(); ++i) {
        const auto& e = els[i];
        const auto& it = c.items_[i];
        switch (e.type) {
        case 'R':
        case 'I':
        case 'B':
            if (e.type == 'B' && e.voltage) {
                block(it.a);
                block(it.b);
            } else if (it.a != it.b) {
                for (const int node : {it.a, it.b}) {
                    if (node >= 0) {
                        touching[static_cast<std::size_t>(node)].push_back(static_cast<int>(i));
                    }
                }
            }
            break;
        case 'Q':
        case 'M':
            for (const auto& name : e.nodes) {
                const auto found = c.node_map_.find(name);
                if (found != c.node_map_.end()) {
                    block(found->second);
                }
            }
            for (const int node : it.term) {
                block(node);
            }
            for (const int node : it.ctl) {
                block(node);
            }
            break;
        case 'C':
            if ((it.a >= 0 && it.b < 0 && settled[static_cast<std::size_t>(it.a)])
                || (it.b >= 0 && it.a < 0 && settled[static_cast<std::size_t>(it.b)])) {
                break; // a settled node's capacitor to ground
            }
            block(it.a);
            block(it.b);
            break;
        default: // E, G, S: the control nodes carry no current
            block(it.a);
            block(it.b);
            break;
        }
    }
    for (const auto& r : c.resistors_) {
        block(r.a);
        block(r.b);
    }
    for (const auto& k : c.capacitors_) {
        block(k.a);
        block(k.b);
    }
    for (const auto& j : c.junctions_) {
        block(j.a);
        block(j.b);
    }
    // The node's current balance as terms of its voltage and parameters, or
    // false when an element reads anything else.
    auto make_solve = [&](int node, Solve& s) {
        s.node = node;
        double conductance = 0.0;
        for (const int i : touching[static_cast<std::size_t>(node)]) {
            const auto& e = els[static_cast<std::size_t>(i)];
            const auto& it = c.items_[static_cast<std::size_t>(i)];
            const int other = it.a == node ? it.b : it.a;
            const double into = it.b == node ? 1.0 : -1.0; // the source's current enters its second node
            SolveTerm term;
            if (e.type == 'R') {
                if (e.value == 0.0 || !fixed(other)) {
                    return false;
                }
                term.kind = SolveTerm::Kind::conductance;
                term.value = 1.0 / e.value;
                term.other = base_of(other);
                conductance += std::fabs(term.value);
                if (term.other >= 0) {
                    s.depends.push_back(term.other);
                }
            } else if (e.type == 'I') {
                if (e.external || e.wave.kind != Waveform::Kind::dc) {
                    return false;
                }
                term.kind = SolveTerm::Kind::current;
                term.value = into * (e.wave.p.empty() ? 0.0 : e.wave.p[0]);
            } else {
                Expression x = c.exprs_[static_cast<std::size_t>(it.expr)];
                if (!evaluable(x) || reads_time(x)) {
                    return false;
                }
                std::string missing;
                bind(x, &missing);
                if (!missing.empty()) {
                    return false;
                }
                for (std::size_t k = 0; k < x.nodes.size(); ++k) {
                    const auto op = x.nodes[k].op;
                    if (op == ExprNode::Op::current) {
                        return false;
                    }
                    if (op != ExprNode::Op::voltage) {
                        continue;
                    }
                    for (const Ref& r : {x.ref_a[k], x.ref_b[k]}) {
                        if (r.kind == Ref::Kind::unknown && r.index != node) {
                            return false;
                        }
                        if (r.kind == Ref::Kind::parameter) {
                            s.depends.push_back(r.index);
                        }
                    }
                }
                auto program = compile_program(x);
                if (!program.ok) {
                    return false;
                }
                term.kind = SolveTerm::Kind::expression;
                term.sign = into;
                term.expr = static_cast<int>(c.solve_programs_.size());
                c.solve_programs_.push_back(std::move(program));
            }
            s.terms.push_back(term);
        }
        std::sort(s.depends.begin(), s.depends.end());
        s.depends.erase(std::unique(s.depends.begin(), s.depends.end()), s.depends.end());
        // Newton needs a conductance to fall back on; a settled node's root
        // is found by following its current's sign instead.
        return conductance > 0.0 || settled[static_cast<std::size_t>(node)];
    };
    for (bool changed = true; changed;) {
        changed = false;
        // A node that only the parameters decide becomes one, once nothing
        // else does (its B voltage sources may then become parameters too).
        for (int node = 0; node < c.node_count; ++node) {
            if (fixed(node) || !solvable[static_cast<std::size_t>(node)]
                || touching[static_cast<std::size_t>(node)].empty()) {
                continue;
            }
            Solve s;
            const std::size_t programs = c.solve_programs_.size();
            if (!make_solve(node, s)) {
                c.solve_programs_.resize(programs);
                continue;
            }
            if (settled[static_cast<std::size_t>(node)]) {
                // It starts where the deck starts it: .ic, or its capacitor's IC.
                s.settled = true;
                for (const auto& [name, v] : c.deck_.node_ic) {
                    if (c.node_index(name) == node) {
                        s.start = v;
                    }
                }
                for (std::size_t i = 0; i < els.size(); ++i) {
                    const auto& it = c.items_[i];
                    if (els[i].type == 'C' && els[i].ic && (it.a == node || it.b == node)) {
                        s.start = it.a == node ? *els[i].ic : -*els[i].ic;
                    }
                }
            }
            Param p;
            p.node = node;
            p.element = touching[static_cast<std::size_t>(node)].front();
            p.from = Param::From::solved;
            p.solve = static_cast<int>(c.solves_.size());
            c.solves_.push_back(std::move(s));
            c.param_of_node_[static_cast<std::size_t>(node)] = static_cast<int>(c.params_.size());
            c.params_.push_back(p);
            changed = true;
        }
        for (std::size_t i = 0; i < els.size(); ++i) {
            const auto& e = els[i];
            const auto& it = c.items_[i];
            Param p;
            p.element = static_cast<int>(i);
            if (e.type == 'V' && (e.external || e.wave.kind == Waveform::Kind::dc)) {
                if (e.external) {
                    p.from = Param::From::input;
                    for (std::size_t k = 0; k < c.inputs.size(); ++k) {
                        if (c.inputs[k].element == static_cast<int>(i)) {
                            p.input = static_cast<int>(k);
                        }
                    }
                } else {
                    p.from = Param::From::dc;
                    p.dc = e.wave.p.empty() ? 0.0 : e.wave.p[0];
                }
            } else if (e.type == 'B' && e.voltage) {
                auto& x = c.exprs_[static_cast<std::size_t>(it.expr)];
                if (!x.error.empty()) {
                    continue;
                }
                bind(x, nullptr);
                classify(x, {options.tanh_ramp, options.tanh_error, options.table_error});
                if (x.kind[static_cast<std::size_t>(x.root)] != Expression::Kind::constant) {
                    continue;
                }
                p.from = Param::From::expression;
                p.expr = it.expr;
            } else {
                continue;
            }
            // V(a) - V(b) = value.
            if (fixed(it.a) && !fixed(it.b)) {
                p.node = it.b;
                p.base = base_of(it.a);
                p.sign = -1.0;
            } else if (fixed(it.b) && !fixed(it.a)) {
                p.node = it.a;
                p.base = base_of(it.b);
                p.sign = 1.0;
            } else {
                continue;
            }
            c.param_of_node_[static_cast<std::size_t>(p.node)] = static_cast<int>(c.params_.size());
            c.params_.push_back(p);
            changed = true;
        }
    }

    // The settled nodes that were solved, with their note.
    {
        std::string names;
        for (std::size_t k = 0; k < c.params_.size(); ++k) {
            const auto& p = c.params_[k];
            if (p.from != Param::From::solved || !c.solves_[static_cast<std::size_t>(p.solve)].settled) {
                continue;
            }
            c.settled_.emplace_back(p.node, static_cast<int>(k));
            c.history_params_.push_back(static_cast<int>(k));
            names += (names.empty() ? "" : ", ") + c.names[static_cast<std::size_t>(p.node)];
        }
        if (!names.empty()) {
            c.approximations.push_back(names + ": a part's fast internal state, solved at each input change from"
                                               " where it was (its settling left out)");
        }
    }

    // Behavioral sources: bind and classify with the final parameters.
    std::vector<char> sampled(els.size(), 0);
    for (const auto& name : c.deck_.sampled) {
        bool found = false;
        for (std::size_t i = 0; i < els.size(); ++i) {
            if (els[i].type == 'B' && lower(els[i].name) == name) {
                sampled[i] = 1;
                found = true;
            }
        }
        if (!found) {
            c.errors.push_back("sampled source " + name + " is not a behavioral source of the deck");
        }
    }
    std::vector<std::string> held_names;
    std::vector<std::pair<std::string, std::string>> noted; // (note, source)
    for (std::size_t i = 0; i < els.size(); ++i) {
        auto& it = c.items_[i];
        if (it.type != 'B') {
            continue;
        }
        auto& x = c.exprs_[static_cast<std::size_t>(it.expr)];
        std::string missing;
        bind(x, &missing);
        if (!missing.empty()) {
            c.unsupported.push_back({els[i].name, "refers to an unknown node or source: " + missing});
            continue;
        }
        classify(x, {options.tanh_ramp, options.tanh_error, options.table_error});
        const auto kind = x.kind[static_cast<std::size_t>(x.root)];
        const bool exact = kind == Expression::Kind::constant
                        || (kind == Expression::Kind::affine && x.slots == 0);
        if (sampled[i] && !exact) {
            // A sampled source (E-14 phase 3): a time source whose pieces
            // the engine computes from the state, outside the matrix.
            if (!evaluable(x)) {
                c.unsupported.push_back({els[i].name, "sampled source with a function the engine does not know"});
                continue;
            }
            if (reads_time(x)) {
                c.unsupported.push_back({els[i].name, "sampled source that reads the time"});
                continue;
            }
            HeldSource h;
            h.program = compile_program(x);
            if (!h.program.ok) {
                c.unsupported.push_back({els[i].name, "sampled source with a function the engine does not know"});
                continue;
            }
            h.element = static_cast<int>(i);
            h.voltage = els[i].voltage;
            h.a = it.a;
            h.b = it.b;
            h.steps = discontinuous(x);
            for (std::size_t k = 0; k < x.nodes.size(); ++k) {
                for (const Ref& r : {x.ref_a[k], x.ref_b[k]}) {
                    if (r.kind == Ref::Kind::unknown) {
                        h.unknowns.push_back(r.index);
                    }
                }
            }
            std::sort(h.unknowns.begin(), h.unknowns.end());
            h.unknowns.erase(std::unique(h.unknowns.begin(), h.unknowns.end()), h.unknowns.end());
            x.slots = 0;
            it.held = static_cast<int>(c.held.size());
            c.held.push_back(std::move(h));
            held_names.push_back(els[i].name);
            continue;
        }
        if (x.kind[static_cast<std::size_t>(x.root)] == Expression::Kind::unsupported) {
            for (const auto& why : x.problems) {
                c.unsupported.push_back({els[i].name, why});
            }
            continue;
        }
        if (x.uses_tanh_ramp) {
            c.approximations.push_back(els[i].name + ": tanh of an unknown as a saturated ramp (optional)");
        }
        for (const auto& note : x.notes) {
            noted.emplace_back(note, els[i].name);
        }
        it.first_slot = static_cast<int>(c.slots.size());
        for (int s = 0; s < x.slots; ++s) {
            c.slots.push_back({static_cast<int>(i), x.slot_states[static_cast<std::size_t>(s)], s});
        }
    }
    // The functions as segments and the tables (SN-326), one note per kind
    // with the sources that have it.
    {
        std::vector<std::string> order;
        std::map<std::string, std::vector<std::string>> by_note;
        for (const auto& [note, name] : noted) {
            auto& names = by_note[note];
            if (names.empty()) {
                order.push_back(note);
            }
            names.push_back(name);
        }
        for (const auto& note : order) {
            const auto& names = by_note[note];
            std::string who;
            const std::size_t shown = std::min<std::size_t>(names.size(), 3);
            for (std::size_t k = 0; k < shown; ++k) {
                who += (k ? ", " : "") + names[k];
            }
            if (names.size() > shown) {
                who += " and " + std::to_string(names.size() - shown) + " more";
            }
            c.approximations.push_back(who + ": " + note);
        }
    }
    // Sampled sources in an order in which a voltage source comes before the
    // sources that read its nodes (a cycle keeps the deck's order).
    if (!c.held.empty()) {
        const std::size_t count = c.held.size();
        auto reads = [&](const HeldSource& reader, const HeldSource& source) {
            if (!source.voltage || &reader == &source) {
                return false;
            }
            return std::any_of(reader.unknowns.begin(), reader.unknowns.end(),
                               [&](int u) { return u >= 0 && (u == source.a || u == source.b); });
        };
        std::vector<char> placed(count, 0);
        std::vector<HeldSource> order;
        order.reserve(count);
        while (order.size() < count) {
            bool progress = false;
            for (std::size_t k = 0; k < count; ++k) {
                if (placed[k]) {
                    continue;
                }
                bool ready = true;
                for (std::size_t j = 0; j < count && ready; ++j) {
                    ready = placed[j] || j == k || !reads(c.held[k], c.held[j]);
                }
                if (ready) {
                    placed[k] = 1;
                    order.push_back(c.held[k]);
                    progress = true;
                }
            }
            if (!progress) {
                for (std::size_t k = 0; k < count; ++k) {
                    if (!placed[k]) {
                        placed[k] = 1;
                        order.push_back(c.held[k]);
                        break;
                    }
                }
            }
        }
        c.held = std::move(order);
        for (std::size_t k = 0; k < count; ++k) {
            c.items_[static_cast<std::size_t>(c.held[k].element)].held = static_cast<int>(k);
        }
        std::string note;
        const std::size_t shown = std::min<std::size_t>(held_names.size(), 4);
        for (std::size_t k = 0; k < shown; ++k) {
            note += (k ? ", " : "") + held_names[k];
        }
        if (held_names.size() > shown) {
            note += " and " + std::to_string(held_names.size() - shown) + " more";
        }
        char step[64];
        std::snprintf(step, sizeof step, "%g", options.hold_step * 1e6);
        c.approximations.push_back(note + ": sampled at every event and at least every " + step
                                   + " \xC2\xB5s, a straight line (value and slope) in between");
    }

    // Other elements.
    for (std::size_t i = 0; i < els.size(); ++i) {
        const auto& e = els[i];
        auto& it = c.items_[i];
        switch (e.type) {
        case 'R':
            if (e.value == 0.0) {
                c.unsupported.push_back({e.name, "zero resistance"});
            }
            it.value = e.value;
            break;
        case 'C':
        case 'L':
            if (e.value < 0.0) {
                c.unsupported.push_back({e.name, "negative value"});
            }
            it.value = e.value;
            break;
        case 'E':
        case 'G':
            if (!e.expression.empty() || e.nodes.size() < 4) {
                c.unsupported.push_back({e.name, "controlled source that is not a constant gain"});
            }
            it.value = e.value;
            break;
        case 'F':
        case 'H':
            if (!e.expression.empty()) {
                c.unsupported.push_back({e.name, "controlled source that is not a constant gain"});
                break;
            }
            it.control_branch = branch_of(e.control);
            if (it.control_branch < 0) {
                c.unsupported.push_back({e.name, "controlling source " + e.control + " not found"});
            }
            it.value = e.value;
            break;
        case 'S':
        case 'W': {
            // W: as S, controlled by the current through a voltage source
            // (a relay's coil) instead of a voltage: IT and IH in place of VT
            // and VH.
            const bool current = e.type == 'W';
            const auto m = c.deck_.models.find(e.model);
            if (m == c.deck_.models.end() || m->second.type != (current ? "CSW" : "SW")) {
                c.unsupported.push_back({e.name, current ? "switch without a CSW model" : "switch without an SW model"});
                break;
            }
            if (current) {
                it.control_branch = branch_of(e.control);
                if (it.control_branch < 0) {
                    c.unsupported.push_back({e.name, "controlling source " + e.control + " not found"});
                    break;
                }
            }
            it.vt = m->second.get(current ? "it" : "vt", 0.0);
            it.vh = m->second.get(current ? "ih" : "vh", 0.0);
            it.ron = m->second.get("ron", 1.0);
            it.roff = m->second.get("roff", 1e12);
            it.value = e.initially_on ? 1.0 : 0.0;
            it.first_slot = static_cast<int>(c.slots.size());
            c.slots.push_back({static_cast<int>(i), 2, 0});
            break;
        }
        case 'D': {
            const auto m = c.deck_.models.find(e.model);
            if (m == c.deck_.models.end() || m->second.type != "D") {
                c.unsupported.push_back({e.name, "diode without a D model"});
                break;
            }
            auto params = diode_params(m->second, e.area);
            params.gmin = gmin;
            it.fit = static_cast<int>(c.fits_.size());
            c.fits_.push_back(fit_diode(params));
            it.first_slot = static_cast<int>(c.slots.size());
            c.slots.push_back({static_cast<int>(i), static_cast<int>(c.fits_.back().g.size()), 0});
            c.junctions_.push_back({it.a, it.b, it.fit, it.first_slot});
            std::string note = e.name + ": diode model " + e.model + " as " + std::to_string(c.fits_.back().g.size())
                             + " linear segments";
            if (m->second.has("cjo") || m->second.has("tt")) {
                note += " (CJO and TT left out)";
            }
            c.approximations.push_back(note);
            break;
        }
        case 'V':
        case 'I':
            if (!e.external && e.wave.kind != Waveform::Kind::dc) {
                TimeSource ts;
                ts.element = static_cast<int>(i);
                ts.wave = e.wave;
                if (e.type == 'V') {
                    ts.column = {{it.branch, 1.0}};
                } else {
                    if (it.a >= 0) {
                        ts.column.emplace_back(it.a, -1.0);
                    }
                    if (it.b >= 0) {
                        ts.column.emplace_back(it.b, 1.0);
                    }
                }
                c.time_sources.push_back(ts);
            }
            break;
        default:
            break;
        }
    }

    // The sampled sources' columns in b.
    for (std::size_t k = 0; k < c.held.size(); ++k) {
        auto& h = c.held[k];
        const auto& it = c.items_[static_cast<std::size_t>(h.element)];
        TimeSource ts;
        ts.element = h.element;
        ts.held = static_cast<int>(k);
        if (h.voltage) {
            ts.column = {{it.branch, 1.0}};
        } else {
            if (it.a >= 0) {
                ts.column.emplace_back(it.a, -1.0);
            }
            if (it.b >= 0) {
                ts.column.emplace_back(it.b, 1.0);
            }
        }
        h.source = static_cast<int>(c.time_sources.size());
        c.time_sources.push_back(std::move(ts));
    }

    // Static matrices.
    const int n = c.size();
    c.E_ = Eigen::MatrixXd::Zero(n, n);
    c.A_static_ = Eigen::MatrixXd::Zero(n, n);
    auto& E = c.E_;
    auto& A = c.A_static_;
    for (std::size_t i = 0; i < els.size(); ++i) {
        const auto& e = els[i];
        const auto& it = c.items_[i];
        switch (e.type) {
        case 'R': {
            if (it.value == 0.0) {
                break;
            }
            const double g = 1.0 / it.value;
            add(A, it.a, it.a, g);
            add(A, it.b, it.b, g);
            add(A, it.a, it.b, -g);
            add(A, it.b, it.a, -g);
            break;
        }
        case 'C':
            add(E, it.a, it.a, it.value);
            add(E, it.b, it.b, it.value);
            add(E, it.a, it.b, -it.value);
            add(E, it.b, it.a, -it.value);
            break;
        case 'L':
            add(A, it.a, it.branch, 1.0);
            add(A, it.b, it.branch, -1.0);
            add(A, it.branch, it.a, 1.0);
            add(A, it.branch, it.b, -1.0);
            add(E, it.branch, it.branch, -it.value);
            break;
        case 'V':
        case 'H':
        case 'E':
            if (it.branch < 0) {
                break;
            }
            add(A, it.a, it.branch, 1.0);
            add(A, it.b, it.branch, -1.0);
            add(A, it.branch, it.a, 1.0);
            add(A, it.branch, it.b, -1.0);
            if (e.type == 'E') {
                add(A, it.branch, it.c, -it.value);
                add(A, it.branch, it.d, it.value);
            } else if (e.type == 'H') {
                add(A, it.branch, it.control_branch, -it.value);
            }
            break;
        case 'G':
            add(A, it.a, it.c, it.value);
            add(A, it.a, it.d, -it.value);
            add(A, it.b, it.c, -it.value);
            add(A, it.b, it.d, it.value);
            break;
        case 'F':
            add(A, it.a, it.control_branch, it.value);
            add(A, it.b, it.control_branch, -it.value);
            break;
        case 'B':
            if (it.branch >= 0) {
                add(A, it.a, it.branch, 1.0);
                add(A, it.b, it.branch, -1.0);
                add(A, it.branch, it.a, 1.0);
                add(A, it.branch, it.b, -1.0);
            }
            break;
        default:
            break;
        }
    }
    for (const auto& r : c.resistors_) {
        const double g = 1.0 / r.value;
        add(A, r.a, r.a, g);
        add(A, r.b, r.b, g);
        add(A, r.a, r.b, -g);
        add(A, r.b, r.a, -g);
    }
    for (const auto& k : c.capacitors_) {
        add(E, k.a, k.a, k.value);
        add(E, k.b, k.b, k.value);
        add(E, k.a, k.b, -k.value);
        add(E, k.b, k.a, -k.value);
    }
    // Mutual inductances, once every self inductance is in E.
    for (const auto& e : els) {
        if (e.type != 'K') {
            continue;
        }
        const int l1 = branch_of(e.nodes.size() > 0 ? e.nodes[0] : "");
        const int l2 = branch_of(e.nodes.size() > 1 ? e.nodes[1] : "");
        if (l1 < 0 || l2 < 0 || l1 == l2 || std::fabs(e.value) >= 1.0 || E(l1, l1) >= 0.0 || E(l2, l2) >= 0.0) {
            c.unsupported.push_back({e.name, "coupling needs two inductors and |k| < 1"});
            continue;
        }
        const double m = e.value * std::sqrt(E(l1, l1) * E(l2, l2));
        E(l1, l2) -= m;
        E(l2, l1) -= m;
    }
    for (const auto& note : mesh_notes) {
        c.approximations.push_back(note.first
                                   + (note.count > 1 ? " and " + std::to_string(note.count - 1) + " more" : std::string())
                                   + ": " + note.text);
    }
    // A settled node's row says V = its value (b, from the parameters); its
    // capacitor to ground leaves E.
    for (const auto& [node, p] : c.settled_) {
        E.row(node).setZero();
        E.col(node).setZero();
        A.row(node).setZero();
        A(node, node) = 1.0;
    }
    return c;
}

bool Circuit::settled_node(int node) const
{
    return std::any_of(settled_.begin(), settled_.end(), [&](const auto& s) { return s.first == node; });
}

void Circuit::reset_solves(const std::vector<double>* node_voltages) const
{
    solve_seen_.assign(solves_.size(), {});
    solve_root_.assign(solves_.size(), std::numeric_limits<double>::quiet_NaN());
    solve_x_ = Eigen::VectorXd::Zero(std::max(node_count, 1));
    solve_dx_ = Eigen::VectorXd::Zero(std::max(node_count, 1));
    for (std::size_t k = 0; k < solves_.size(); ++k) {
        const auto& s = solves_[k];
        if (!s.settled) {
            continue;
        }
        // Not yet solved for any parameters (even with none to read).
        solve_seen_[k].assign(s.depends.size() + 1, 0.0);
        double v = s.start;
        if (node_voltages && s.node < static_cast<int>(node_voltages->size())) {
            v = (*node_voltages)[static_cast<std::size_t>(s.node)];
        }
        solve_root_[k] = v;
    }
}

std::vector<std::pair<int, int>> Circuit::capacitor_edges() const
{
    std::vector<std::pair<int, int>> out;
    for (const auto& it : items_) {
        if (it.type == 'C' && it.value > 0.0 && !settled_node(it.a) && !settled_node(it.b)) {
            out.emplace_back(it.a, it.b);
        }
    }
    for (const auto& k : capacitors_) {
        out.emplace_back(k.a, k.b);
    }
    return out;
}

int Circuit::find_unknown(std::string_view name) const
{
    const auto it = unknown_index_.find(lower(name));
    return it == unknown_index_.end() ? -1 : it->second;
}

int Circuit::node_index(std::string_view node) const
{
    const auto it = node_map_.find(lower(node));
    return it == node_map_.end() ? -1 : it->second;
}

int Circuit::find_input(std::string_view name) const
{
    const auto key = lower(name);
    for (std::size_t k = 0; k < inputs.size(); ++k) {
        if (inputs[k].name == key) {
            return static_cast<int>(k);
        }
    }
    return -1;
}

int Circuit::fit_of(int element) const
{
    return items_[static_cast<std::size_t>(element)].fit;
}

const Expression* Circuit::expression_of(int element) const
{
    const int e = items_[static_cast<std::size_t>(element)].expr;
    return e < 0 ? nullptr : &exprs_[static_cast<std::size_t>(e)];
}

void Circuit::evaluate_parameters(const std::vector<double>& input_values, std::vector<double>& out) const
{
    out.assign(params_.size(), 0.0);
    for (std::size_t k = 0; k < params_.size(); ++k) {
        const auto& p = params_[k];
        double v = 0.0;
        switch (p.from) {
        case Param::From::dc:
            v = p.dc;
            break;
        case Param::From::input:
            v = input_values[static_cast<std::size_t>(p.input)];
            break;
        case Param::From::expression: {
            Lin l;
            analog::linearize(exprs_[static_cast<std::size_t>(p.expr)], out, nullptr, l, nullptr, nullptr);
            v = l.c;
            break;
        }
        case Param::From::solved:
            v = solve_node(p.solve, out);
            break;
        }
        const double base = p.base < 0 ? 0.0 : out[static_cast<std::size_t>(p.base)];
        out[k] = base + p.sign * v;
    }
}

double Circuit::solve_node(int k, const std::vector<double>& params) const
{
    const auto& s = solves_[static_cast<std::size_t>(k)];
    if (solve_seen_.size() != solves_.size()) {
        solve_seen_.assign(solves_.size(), {});
        solve_root_.assign(solves_.size(), std::numeric_limits<double>::quiet_NaN());
        solve_x_ = Eigen::VectorXd::Zero(std::max(node_count, 1));
        solve_dx_ = Eigen::VectorXd::Zero(std::max(node_count, 1));
    }
    // The parameters it reads as before: the same root.
    auto& seen = solve_seen_[static_cast<std::size_t>(k)];
    bool same = seen.size() == s.depends.size();
    for (std::size_t j = 0; j < s.depends.size() && same; ++j) {
        same = seen[j] == params[static_cast<std::size_t>(s.depends[j])];
    }
    double& root = solve_root_[static_cast<std::size_t>(k)];
    if (same && !std::isnan(root)) {
        return root;
    }
    seen.resize(s.depends.size());
    for (std::size_t j = 0; j < s.depends.size(); ++j) {
        seen[j] = params[static_cast<std::size_t>(s.depends[j])];
    }
    // The current into the node at the voltage v.
    double conductance = 0.0;
    double driven = 0.0; // the resistors' and DC sources' current at v = 0
    for (const auto& t : s.terms) {
        if (t.kind == SolveTerm::Kind::conductance) {
            conductance += t.value;
            driven += t.value * (t.other < 0 ? 0.0 : params[static_cast<std::size_t>(t.other)]);
        } else if (t.kind == SolveTerm::Kind::current) {
            driven += t.value;
        }
    }
    // The current into the node at v and its derivative.
    auto f = [&](double v, double& slope) {
        double sum = driven - conductance * v;
        slope = -conductance;
        solve_x_(s.node) = v;
        solve_dx_(s.node) = 1.0;
        for (const auto& t : s.terms) {
            if (t.kind == SolveTerm::Kind::expression) {
                double d = 0.0;
                sum += t.sign * run_program(solve_programs_[static_cast<std::size_t>(t.expr)], params, solve_x_.data(),
                                            solve_dx_.data(), &d);
                slope += t.sign * d;
            }
        }
        return sum;
    };
    double slope = 0.0;
    if (s.settled) {
        // The state the node's own dynamics reach from where it was (SN-326):
        // C v' is the current into it, so v moves the way that current's
        // sign says until the first root; steps of 1e-3 of its scale find
        // it, bisection makes it exact. A latch keeps its state until the
        // inputs take the root it sits on away.
        double v = std::isfinite(root) ? root : s.start;
        double fv = f(v, slope);
        if (fv != 0.0 && std::isfinite(fv)) {
            const bool up = fv > 0.0;
            const double h = (up ? 1e-3 : -1e-3) * std::max(1.0, std::fabs(v));
            double a = v;
            for (int step = 0; step < 100000; ++step) {
                const double b = a + h;
                const double fb = f(b, slope);
                if (!std::isfinite(fb)) {
                    break;
                }
                if (fb != 0.0 && (fb > 0.0) == up) {
                    a = b;
                    continue;
                }
                double lo = a; // the current's sign at lo is the start's
                double hi = b;
                if (fb == 0.0) {
                    lo = b;
                }
                for (int j = 0; j < 200 && std::fabs(hi - lo) > 4e-16 * (1.0 + std::fabs(lo)); ++j) {
                    const double mid = 0.5 * (lo + hi);
                    const double fm = f(mid, slope);
                    if (fm == 0.0) {
                        lo = hi = mid;
                        break;
                    }
                    ((fm > 0.0) == up ? lo : hi) = mid;
                }
                a = 0.5 * (lo + hi);
                break;
            }
            v = a;
        }
        root = std::isfinite(v) ? v : s.start;
        return root;
    }
    // Newton, kept inside the bracket once there is one (bisection when a
    // step leaves it). Every element is passive in the usual case (the
    // current falls as v rises), but nothing here needs it.
    double v = std::isfinite(root) ? root : 0.0;
    double fv = f(v, slope);
    double pos = std::numeric_limits<double>::quiet_NaN(); // a voltage with f > 0
    double neg = std::numeric_limits<double>::quiet_NaN(); // one with f < 0
    for (int iteration = 0; iteration < 100 && fv != 0.0 && std::isfinite(fv); ++iteration) {
        (fv > 0.0 ? pos : neg) = v;
        double next = slope != 0.0 && std::isfinite(slope) ? v - fv / slope : v + fv / conductance;
        const bool bracket = std::isfinite(pos) && std::isfinite(neg);
        if (bracket) {
            const double lo = std::min(pos, neg);
            const double hi = std::max(pos, neg);
            if (!(next > lo && next < hi)) {
                next = 0.5 * (lo + hi);
            }
            if (hi - lo <= 4e-16 * (1.0 + std::fabs(v))) {
                break;
            }
        }
        const double step = next - v;
        v = next;
        fv = f(v, slope);
        if (std::fabs(step) <= 1e-15 * (1.0 + std::fabs(v))) {
            break;
        }
    }
    root = std::isfinite(v) ? v : 0.0;
    return root;
}

double Circuit::held_value(int k, const std::vector<double>& params, Eigen::VectorXd& x, Eigen::VectorXd& dx,
                           double& slope) const
{
    const auto& h = held[static_cast<std::size_t>(k)];
    const double v = run_program(h.program, params, x.data(), dx.data(), &slope);
    if (h.voltage) {
        // The source's own node at its exact value, for the sources after it.
        if (h.a >= 0) {
            x(h.a) = (h.b >= 0 ? x(h.b) : 0.0) + v;
            dx(h.a) = (h.b >= 0 ? dx(h.b) : 0.0) + slope;
        } else if (h.b >= 0) {
            x(h.b) = -v;
            dx(h.b) = -slope;
        }
    }
    return v;
}

std::vector<int> Circuit::initial_modes() const
{
    std::vector<int> modes(slots.size(), 0);
    for (const auto& it : items_) {
        if (it.first_slot < 0) {
            continue;
        }
        if (it.type == 'B' && it.expr >= 0) {
            // A function as segments starts in the one holding 0 (SN-326).
            const auto& x = exprs_[static_cast<std::size_t>(it.expr)];
            for (int s = 0; s < x.slots && s < static_cast<int>(x.slot_start.size()); ++s) {
                modes[static_cast<std::size_t>(it.first_slot + s)] = x.slot_start[static_cast<std::size_t>(s)];
            }
        } else if (it.type == 'S' || it.type == 'W') {
            modes[static_cast<std::size_t>(it.first_slot)] = it.value > 0.5 ? 1 : 0;
        } else if (it.mesh >= 0) {
            modes[static_cast<std::size_t>(it.first_slot)] = meshes_[static_cast<std::size_t>(it.mesh)].locate(0.0, 0.0);
        }
    }
    for (const auto& j : junctions_) {
        modes[static_cast<std::size_t>(j.slot)] = fits_[static_cast<std::size_t>(j.fit)].segment_at(0.0);
    }
    return modes;
}

bool Circuit::linearize(const std::vector<int>& modes, const std::vector<double>& params, Linear& out) const
{
    out.b_lin.assign(items_.size(), Lin{});
    out.guards.clear();
    out.key.assign(modes.begin(), modes.end());
    out.error.clear();
    out.settled.clear();
    for (const auto& [node, p] : settled_) {
        out.settled.push_back(params[static_cast<std::size_t>(p)]);
    }
    auto node_lin = [&](int node) {
        Lin l;
        if (node < 0) {
            return l;
        }
        const int p = param_of_node_[static_cast<std::size_t>(node)];
        if (p >= 0) {
            l.c = params[static_cast<std::size_t>(p)];
        } else {
            l.terms.emplace_back(node, 1.0);
        }
        return l;
    };
    auto push = [&](Lin g, int slot, int next) {
        Guard gd;
        gd.terms = std::move(g.terms);
        gd.c = g.c;
        gd.slot = slot;
        gd.next = next;
        out.guards.push_back(std::move(gd));
    };
    std::vector<SlotGuard> local;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        if (it.type == 'B' && it.expr >= 0) {
            if (it.held >= 0) {
                continue; // a time source of the engine
            }
            const auto& x = exprs_[static_cast<std::size_t>(it.expr)];
            if (x.kind.empty() || x.kind[static_cast<std::size_t>(x.root)] == Expression::Kind::unsupported) {
                continue;
            }
            local.clear();
            const int* m = x.slots > 0 ? &modes[static_cast<std::size_t>(it.first_slot)] : nullptr;
            std::string why;
            if (!analog::linearize(x, params, m, out.b_lin[i], &local, &why)) {
                out.error = deck_.elements[i].name + ": " + why;
                return false;
            }
            for (auto& g : local) {
                push(std::move(g.g), it.first_slot + g.slot, g.next);
            }
            for (const auto& [index, coefficient] : out.b_lin[i].terms) {
                out.key.push_back(static_cast<double>(index));
                out.key.push_back(coefficient);
            }
        } else if (it.mesh >= 0 && it.first_slot >= 0) {
            const auto& mesh = meshes_[static_cast<std::size_t>(it.mesh)];
            const auto& tri = mesh.triangles[static_cast<std::size_t>(modes[static_cast<std::size_t>(it.first_slot)])];
            Lin u = node_lin(it.ctl[0]);
            u.add(node_lin(it.ctl[1]), -1.0);
            Lin w = node_lin(it.ctl[2]);
            w.add(node_lin(it.ctl[3]), -1.0);
            for (int k = 0; k < tri.edge_count; ++k) {
                const auto& edge = tri.edges[static_cast<std::size_t>(k)];
                Lin g = u;
                g.scale(edge.a);
                g.add(w, edge.b);
                g.c += edge.c;
                push(std::move(g), it.first_slot, edge.next);
            }
        } else if ((it.type == 'S' || it.type == 'W') && it.first_slot >= 0) {
            Lin v;
            if (it.type == 'W') {
                v.terms.emplace_back(it.control_branch, 1.0); // the controlling current
            } else {
                v = node_lin(it.c);
                v.add(node_lin(it.d), -1.0);
            }
            if (modes[static_cast<std::size_t>(it.first_slot)] == 1) {
                v.c -= it.vt - it.vh; // stays on while vc >= VT - VH
                push(std::move(v), it.first_slot, 0);
            } else {
                v.scale(-1.0);
                v.c += it.vt + it.vh; // stays off while vc <= VT + VH
                push(std::move(v), it.first_slot, 1);
            }
        }
    }
    for (const auto& j : junctions_) {
        const auto& f = fits_[static_cast<std::size_t>(j.fit)];
        const int k = modes[static_cast<std::size_t>(j.slot)];
        Lin v = node_lin(j.a);
        v.add(node_lin(j.b), -1.0);
        if (k > 0) {
            Lin g = v;
            g.c -= f.lo[static_cast<std::size_t>(k)];
            push(std::move(g), j.slot, k - 1);
        }
        if (k + 1 < static_cast<int>(f.g.size())) {
            Lin g = v;
            g.scale(-1.0);
            g.c += f.hi[static_cast<std::size_t>(k)];
            push(std::move(g), j.slot, k + 1);
        }
    }
    return true;
}

Eigen::MatrixXd Circuit::matrix(const std::vector<int>& modes, const Linear& lin) const
{
    Eigen::MatrixXd A = A_static_;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        double g = 0.0;
        if ((it.type == 'S' || it.type == 'W') && it.first_slot >= 0) {
            g = modes[static_cast<std::size_t>(it.first_slot)] == 1 ? 1.0 / it.ron : 1.0 / it.roff;
        } else if (it.mesh >= 0 && it.first_slot >= 0) {
            const auto& mesh = meshes_[static_cast<std::size_t>(it.mesh)];
            const int t = modes[static_cast<std::size_t>(it.first_slot)];
            for (int k = 0; k < mesh.currents; ++k) {
                const double* p = mesh.plane(t, k);
                const int n = it.term[static_cast<std::size_t>(k)];
                add(A, n, it.ctl[0], p[0]);
                add(A, n, it.ctl[1], -p[0]);
                add(A, n, it.ctl[2], p[1]);
                add(A, n, it.ctl[3], -p[1]);
            }
            continue;
        } else if (it.type == 'B' && it.expr >= 0 && it.held < 0) {
            for (const auto& [j, a] : lin.b_lin[i].terms) {
                if (it.branch >= 0) {
                    add(A, it.branch, j, -a);
                } else {
                    add(A, it.a, j, a);
                    add(A, it.b, j, -a);
                }
            }
            continue;
        } else {
            continue;
        }
        add(A, it.a, it.a, g);
        add(A, it.b, it.b, g);
        add(A, it.a, it.b, -g);
        add(A, it.b, it.a, -g);
    }
    for (const auto& j : junctions_) {
        const double g = fits_[static_cast<std::size_t>(j.fit)].g[static_cast<std::size_t>(modes[static_cast<std::size_t>(j.slot)])];
        add(A, j.a, j.a, g);
        add(A, j.b, j.b, g);
        add(A, j.a, j.b, -g);
        add(A, j.b, j.a, -g);
    }
    for (const auto& [node, p] : settled_) {
        A.row(node).setZero();
        A(node, node) = 1.0;
    }
    return A;
}

void Circuit::rhs_static(const std::vector<int>& modes, const Linear& lin, const std::vector<double>& input_values,
                         Eigen::VectorXd& b) const
{
    b = Eigen::VectorXd::Zero(size());
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        const auto& e = deck_.elements[i];
        switch (it.type) {
        case 'V':
            if (!e.external && e.wave.kind == Waveform::Kind::dc) {
                add(b, it.branch, e.wave.p.empty() ? 0.0 : e.wave.p[0]);
            }
            break;
        case 'I':
            if (e.wave.kind == Waveform::Kind::dc) {
                const double v = e.wave.p.empty() ? 0.0 : e.wave.p[0];
                add(b, it.a, -v);
                add(b, it.b, v);
            }
            break;
        case 'Q':
        case 'M':
            if (it.mesh >= 0 && it.first_slot >= 0) {
                const auto& mesh = meshes_[static_cast<std::size_t>(it.mesh)];
                const int t = modes[static_cast<std::size_t>(it.first_slot)];
                for (int k = 0; k < mesh.currents; ++k) {
                    add(b, it.term[static_cast<std::size_t>(k)], -mesh.plane(t, k)[2]);
                }
            }
            break;
        case 'B':
            if (it.held >= 0) {
                break;
            }
            if (it.branch >= 0) {
                add(b, it.branch, lin.b_lin[i].c);
            } else {
                add(b, it.a, -lin.b_lin[i].c);
                add(b, it.b, lin.b_lin[i].c);
            }
            break;
        default:
            break;
        }
    }
    for (const auto& j : junctions_) {
        const double i0 = fits_[static_cast<std::size_t>(j.fit)].i0[static_cast<std::size_t>(modes[static_cast<std::size_t>(j.slot)])];
        add(b, j.a, -i0);
        add(b, j.b, i0);
    }
    for (std::size_t k = 0; k < inputs.size(); ++k) {
        add(b, inputs[k].branch, input_values[k]);
    }
    for (std::size_t k = 0; k < settled_.size() && k < lin.settled.size(); ++k) {
        b(settled_[k].first) = lin.settled[k];
    }
}

std::vector<int> Circuit::b_support() const
{
    // Every row rhs_static writes, whatever the value, and the time sources'.
    std::vector<int> rows;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& it = items_[i];
        const auto& e = deck_.elements[i];
        switch (it.type) {
        case 'V':
            if (!e.external && e.wave.kind == Waveform::Kind::dc) {
                rows.push_back(it.branch);
            }
            break;
        case 'I':
            if (e.wave.kind == Waveform::Kind::dc) {
                rows.insert(rows.end(), {it.a, it.b});
            }
            break;
        case 'Q':
        case 'M':
            if (it.mesh >= 0 && it.first_slot >= 0) {
                const auto& mesh = meshes_[static_cast<std::size_t>(it.mesh)];
                for (int k = 0; k < mesh.currents; ++k) {
                    rows.push_back(it.term[static_cast<std::size_t>(k)]);
                }
            }
            break;
        case 'B':
            if (it.held >= 0) {
                break;
            }
            if (it.branch >= 0) {
                rows.push_back(it.branch);
            } else {
                rows.insert(rows.end(), {it.a, it.b});
            }
            break;
        default:
            break;
        }
    }
    for (const auto& j : junctions_) {
        rows.insert(rows.end(), {j.a, j.b});
    }
    for (const auto& input : inputs) {
        rows.push_back(input.branch);
    }
    for (const auto& [node, p] : settled_) {
        rows.push_back(node);
    }
    for (const auto& source : time_sources) {
        for (const auto& [row, weight] : source.column) {
            rows.push_back(row);
        }
    }
    std::erase_if(rows, [](int row) { return row < 0; });
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    return rows;
}

SourcePiece Circuit::piece(const TimeSource& source, double t) const
{
    SourcePiece out;
    out.next = kInf;
    const auto& p = source.wave.p;
    auto at = [&](std::size_t i, double fallback) { return i < p.size() ? p[i] : fallback; };
    const double eps = 1e-15 + 1e-13 * std::fabs(t);
    switch (source.wave.kind) {
    case Waveform::Kind::dc:
        out.p0 = at(0, 0.0);
        break;
    case Waveform::Kind::pulse: {
        const double step = options_.default_rise >= 0.0 ? options_.default_rise : deck_.tran_step;
        const double stop = deck_.tran_stop > 0.0 ? deck_.tran_stop : kInf;
        const double v1 = at(0, 0.0);
        const double v2 = at(1, 0.0);
        const double td = at(2, 0.0);
        double tr = at(3, 0.0);
        double tf = at(4, 0.0);
        if (tr <= 0.0) {
            tr = step;
        }
        if (tf <= 0.0) {
            tf = step;
        }
        const double pw = at(5, stop);
        double per = at(6, stop);
        if (per <= 0.0) {
            per = kInf;
        }
        if (t < td - eps) {
            out.p0 = v1;
            out.next = td;
            break;
        }
        double k = std::isfinite(per) ? std::floor((t - td + eps) / per) : 0.0;
        if (k < 0.0) {
            k = 0.0;
        }
        const double start = td + k * per;
        const double u = t - start;
        const double e_rise = tr;
        const double e_high = tr + pw;
        const double e_fall = tr + pw + tf;
        if (u < e_rise - eps) {
            out.p1 = tr > 0.0 ? (v2 - v1) / tr : 0.0;
            out.p0 = tr > 0.0 ? v1 + out.p1 * u : v2;
            out.next = start + e_rise;
        } else if (u < e_high - eps) {
            out.p0 = v2;
            out.next = start + e_high;
        } else if (u < e_fall - eps) {
            out.p1 = tf > 0.0 ? (v1 - v2) / tf : 0.0;
            out.p0 = tf > 0.0 ? v2 + out.p1 * (u - e_high) : v1;
            out.next = start + e_fall;
        } else {
            out.p0 = v1;
            out.next = start + per;
        }
        break;
    }
    case Waveform::Kind::sin: {
        const double vo = at(0, 0.0);
        const double va = at(1, 0.0);
        const double f = at(2, 0.0);
        const double td = at(3, 0.0);
        const double theta = at(4, 0.0);
        const double phase = at(5, 0.0) * kPi / 180.0;
        if (t < td - eps) {
            out.p0 = vo + va * std::sin(phase);
            out.next = td;
            break;
        }
        out.p0 = vo;
        out.has_sine = true;
        out.s = {-theta, 2.0 * kPi * f};
        // va exp(-theta tau) sin(w tau + phase) = Im(va e^{i phase} e^{s tau}), tau = t - td
        out.a = std::polar(va, phase) * std::exp(out.s * (t - td));
        break;
    }
    case Waveform::Kind::pwl: {
        const std::size_t count = p.size() / 2;
        if (count == 0) {
            break;
        }
        if (t < p[0] - eps) {
            out.p0 = p[1];
            out.next = p[0];
            break;
        }
        for (std::size_t k = 0; k + 1 < count; ++k) {
            const double t0 = p[2 * k];
            const double t1 = p[2 * k + 2];
            if (t < t1 - eps) {
                const double v0 = p[2 * k + 1];
                const double v1 = p[2 * k + 3];
                out.p1 = t1 > t0 ? (v1 - v0) / (t1 - t0) : 0.0;
                out.p0 = v0 + out.p1 * (t - t0);
                out.next = t1;
                return out;
            }
        }
        out.p0 = p[2 * count - 1];
        break;
    }
    }
    return out;
}

Eigen::VectorXd Circuit::initial_charge(const std::vector<double>* node_voltages) const
{
    const int n = size();
    Eigen::VectorXd x = Eigen::VectorXd::Zero(n);
    if (node_voltages) {
        for (int k = 0; k < node_count && k < static_cast<int>(node_voltages->size()); ++k) {
            x(k) = (*node_voltages)[static_cast<std::size_t>(k)];
        }
    } else {
        for (const auto& [node, v] : deck_.node_ic) {
            const int k = node_index(node);
            if (k >= 0) {
                x(k) = v;
            }
        }
    }
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& e = deck_.elements[i];
        if (e.type == 'L' && e.ic) {
            x(items_[i].branch) = *e.ic;
        }
    }
    Eigen::VectorXd q = Eigen::VectorXd::Zero(n);
    // Inductor rows from E (mutual coupling included).
    for (int j = node_count; j < n; ++j) {
        q(j) = E_.row(j).dot(x);
    }
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& e = deck_.elements[i];
        const auto& it = items_[i];
        if (e.type != 'C' || it.value <= 0.0 || settled_node(it.a) || settled_node(it.b)) {
            continue;
        }
        double v = (it.a >= 0 ? x(it.a) : 0.0) - (it.b >= 0 ? x(it.b) : 0.0);
        if (e.ic && !node_voltages) {
            v = *e.ic;
        }
        if (it.a >= 0) {
            q(it.a) += it.value * v;
        }
        if (it.b >= 0) {
            q(it.b) -= it.value * v;
        }
    }
    for (const auto& k : capacitors_) {
        const double v = (k.a >= 0 ? x(k.a) : 0.0) - (k.b >= 0 ? x(k.b) : 0.0);
        if (k.a >= 0) {
            q(k.a) += k.value * v;
        }
        if (k.b >= 0) {
            q(k.b) -= k.value * v;
        }
    }
    return q;
}

} // namespace simnodus::analog
