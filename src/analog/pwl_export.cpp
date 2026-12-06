// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/pwl_export.hpp"

#include <cmath>
#include <cstdio>
#include <functional>

namespace simnodus::analog {

namespace {

std::string num(double v)
{
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%.17g", v);
    return buffer;
}

std::string wave_text(const Waveform& w)
{
    std::string out;
    switch (w.kind) {
    case Waveform::Kind::dc:
        return "DC " + num(w.p.empty() ? 0.0 : w.p[0]);
    case Waveform::Kind::pulse:
        out = "PULSE(";
        break;
    case Waveform::Kind::sin:
        out = "SIN(";
        break;
    case Waveform::Kind::pwl:
        out = "PWL(";
        break;
    }
    for (std::size_t i = 0; i < w.p.size(); ++i) {
        out += (i ? " " : "") + num(w.p[i]);
    }
    return out + ")";
}

} // namespace

std::string expression_text(const Expression& e, bool tanh_ramp)
{
    using Op = ExprNode::Op;
    // A function as segments of u (SN-326): pwl() holds the ends flat, so a
    // table's lines beyond its ends are added.
    auto segments_text = [](const std::string& u, const Segments& g) {
        std::string s = "pwl(" + u;
        for (std::size_t k = 0; k < g.x.size(); ++k) {
            s += "," + num(g.x[k]) + "," + num(g.y[k]);
        }
        s += ")";
        const std::size_t n = g.x.size();
        if (g.extrapolate && n >= 2) {
            const double low = (g.y[1] - g.y[0]) / (g.x[1] - g.x[0]);
            const double high = (g.y[n - 1] - g.y[n - 2]) / (g.x[n - 1] - g.x[n - 2]);
            s = "(" + s + "+(" + num(low) + ")*min(" + u + "-(" + num(g.x[0]) + "),0)+(" + num(high) + ")*max(" + u
              + "-(" + num(g.x[n - 1]) + "),0))";
        }
        return s;
    };
    std::function<std::string(int)> t = [&](int i) -> std::string {
        const auto& n = e.nodes[static_cast<std::size_t>(i)];
        const auto idx = static_cast<std::size_t>(i);
        auto k = [&](std::size_t j) { return t(n.kids[j]); };
        const bool segments = idx < e.segment_of.size() && e.segment_of[idx] >= 0 && e.slot[idx] >= 0;
        if (segments && e.table_leaf[idx] >= 0) {
            return segments_text(t(e.table_leaf[idx]), e.segments[static_cast<std::size_t>(e.segment_of[idx])]);
        }
        if (segments && n.op == Op::call && !n.kids.empty()) {
            return segments_text(k(0), e.segments[static_cast<std::size_t>(e.segment_of[idx])]);
        }
        switch (n.op) {
        case Op::number: return num(n.value);
        case Op::voltage: return n.node_b == "0" ? "V(" + n.node_a + ")" : "V(" + n.node_a + "," + n.node_b + ")";
        case Op::current: return "I(" + n.name + ")";
        case Op::time: return "time";
        case Op::add: return "(" + k(0) + "+" + k(1) + ")";
        case Op::sub: return "(" + k(0) + "-" + k(1) + ")";
        case Op::mul: return "(" + k(0) + "*" + k(1) + ")";
        case Op::div: return "(" + k(0) + "/" + k(1) + ")";
        case Op::neg: return "(-" + k(0) + ")";
        case Op::pow: return "pow(" + k(0) + "," + k(1) + ")";
        case Op::lt: return "(" + k(0) + "<" + k(1) + ")";
        case Op::gt: return "(" + k(0) + ">" + k(1) + ")";
        case Op::le: return "(" + k(0) + "<=" + k(1) + ")";
        case Op::ge: return "(" + k(0) + ">=" + k(1) + ")";
        case Op::eq: return "(" + k(0) + "==" + k(1) + ")";
        case Op::ne: return "(" + k(0) + "!=" + k(1) + ")";
        case Op::land: return "(" + k(0) + "&&" + k(1) + ")";
        case Op::lor: return "(" + k(0) + "||" + k(1) + ")";
        case Op::lnot: return "(!" + k(0) + ")";
        case Op::ternary: return "(" + k(0) + "?" + k(1) + ":" + k(2) + ")";
        case Op::call: {
            if (n.name == "tanh" && tanh_ramp && e.slot.size() > static_cast<std::size_t>(i) && e.slot[static_cast<std::size_t>(i)] >= 0) {
                return "max(-1,min(1," + k(0) + "))";
            }
            std::string s = n.name + "(";
            for (std::size_t j = 0; j < n.kids.size(); ++j) {
                s += (j ? "," : "") + k(j);
            }
            return s + ")";
        }
        }
        return "0";
    };
    return t(e.root);
}

std::vector<std::string> export_pwl_deck(const Circuit& circuit, const ExportOptions& o)
{
    std::vector<std::string> out;
    out.push_back("* SimNodus analog engine (E-13): equivalent piecewise-linear netlist");
    const auto& deck = circuit.deck();
    const auto& items = circuit.items();
    std::vector<std::string> models;
    for (std::size_t i = 0; i < deck.elements.size(); ++i) {
        const auto& e = deck.elements[i];
        const auto& it = items[i];
        const std::string a = e.nodes.size() > 0 ? e.nodes[0] : "0";
        const std::string b = e.nodes.size() > 1 ? e.nodes[1] : "0";
        std::string line;
        switch (e.type) {
        case 'R':
            line = e.name + " " + a + " " + b + " " + num(e.value);
            break;
        case 'C':
        case 'L':
            line = e.name + " " + a + " " + b + " " + num(e.value) + (e.ic ? " IC=" + num(*e.ic) : "");
            break;
        case 'K':
            line = e.name + " " + e.nodes[0] + " " + e.nodes[1] + " " + num(e.value);
            break;
        case 'V':
        case 'I':
            if (e.external) {
                const auto w = o.input_waves.find(lower(e.name));
                const int k = circuit.find_input(e.name);
                if (w != o.input_waves.end()) {
                    line = e.name + " " + a + " " + b + " PWL(";
                    bool first = true;
                    for (const auto& [t, v] : w->second) {
                        line += (first ? "" : " ") + num(t) + " " + num(v);
                        first = false;
                    }
                    line += ")";
                } else {
                    line = e.name + " " + a + " " + b + " DC " + num(k >= 0 ? circuit.inputs[static_cast<std::size_t>(k)].initial : 0.0);
                }
            } else {
                line = e.name + " " + a + " " + b + " " + wave_text(e.wave);
            }
            break;
        case 'E':
        case 'G':
            line = e.name + " " + a + " " + b + " " + e.nodes[2] + " " + e.nodes[3] + " " + num(e.value);
            break;
        case 'F':
        case 'H':
            line = e.name + " " + a + " " + b + " " + e.control + " " + num(e.value);
            break;
        case 'S': {
            line = e.name + " " + a + " " + b + " " + e.nodes[2] + " " + e.nodes[3] + " " + e.model + (e.initially_on ? " ON" : "");
            const auto m = deck.models.find(e.model);
            if (m != deck.models.end()) {
                std::string model = ".model " + e.model + " SW(";
                bool first = true;
                for (const auto& [key, value] : m->second.params) {
                    model += (first ? "" : " ") + key + "=" + num(value);
                    first = false;
                }
                models.push_back(model + ")");
            }
            break;
        }
        case 'D': {
            const auto& f = circuit.diode_fits()[static_cast<std::size_t>(it.fit)];
            const std::string v = "V(" + a + "," + b + ")";
            std::string expr = "(" + num(f.g[0]) + ")*" + v + "+(" + num(f.i0[0]) + ")";
            for (std::size_t k = 1; k < f.g.size(); ++k) {
                expr += "+(" + num(f.g[k] - f.g[k - 1]) + ")*max(" + v + "-(" + num(f.lo[k]) + "),0)";
            }
            line = "B" + e.name + " " + a + " " + b + " I=" + expr;
            break;
        }
        case 'B': {
            const auto* x = circuit.expression_of(static_cast<int>(i));
            const bool modeled = x && (x->uses_tanh_ramp || !x->segments.empty());
            line = e.name + " " + a + " " + b + (e.voltage ? " V=" : " I=")
                 + (modeled ? expression_text(*x, x->uses_tanh_ramp) : e.expression);
            break;
        }
        default:
            line = "* not exported: " + e.name;
            break;
        }
        out.push_back(line);
    }
    for (const auto& m : models) {
        out.push_back(m);
    }
    if (!deck.node_ic.empty()) {
        std::string ic = ".ic";
        for (const auto& [node, v] : deck.node_ic) {
            ic += " v(" + node + ")=" + num(v);
        }
        out.push_back(ic);
    }
    out.push_back(".options method=" + o.method + " reltol=" + num(o.reltol) + " vntol=" + num(o.vntol)
                  + " abstol=" + num(o.abstol));
    out.push_back(".tran " + num(o.step) + " " + num(o.stop) + " 0 " + num(o.max_step) + " uic");
    if (!o.control.empty()) {
        out.push_back(".control");
        for (const auto& l : o.control) {
            out.push_back(l);
        }
        out.push_back(".endc");
    }
    out.push_back(".end");
    return out;
}

} // namespace simnodus::analog
