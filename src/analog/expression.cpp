// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/expression.hpp"

#include "analog/deck.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>

namespace simnodus::analog {

void Lin::add(const Lin& other, double s)
{
    c += s * other.c;
    if (other.terms.empty() || s == 0.0) {
        return;
    }
    std::vector<std::pair<int, double>> merged;
    merged.reserve(terms.size() + other.terms.size());
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < terms.size() || j < other.terms.size()) {
        if (j == other.terms.size() || (i < terms.size() && terms[i].first < other.terms[j].first)) {
            merged.push_back(terms[i++]);
        } else if (i == terms.size() || other.terms[j].first < terms[i].first) {
            merged.emplace_back(other.terms[j].first, s * other.terms[j].second);
            ++j;
        } else {
            const double v = terms[i].second + s * other.terms[j].second;
            if (v != 0.0) {
                merged.emplace_back(terms[i].first, v);
            }
            ++i;
            ++j;
        }
    }
    terms = std::move(merged);
}

void Lin::scale(double s)
{
    c *= s;
    if (s == 0.0) {
        terms.clear();
        return;
    }
    for (auto& t : terms) {
        t.second *= s;
    }
}

namespace {

using Op = ExprNode::Op;

class Parser {
public:
    Parser(std::string_view text, Expression& e) : s_(text), e_(e) {}

    void run()
    {
        e_.root = ternary();
        skip();
        if (e_.error.empty() && pos_ < s_.size()) {
            fail("unexpected '" + std::string(1, s_[pos_]) + "'");
        }
    }

private:
    std::string_view s_;
    std::size_t pos_ = 0;
    Expression& e_;

    void fail(const std::string& why)
    {
        if (e_.error.empty()) {
            e_.error = why + " at " + std::to_string(pos_);
        }
        pos_ = s_.size();
    }
    void skip()
    {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) {
            ++pos_;
        }
    }
    bool eat(std::string_view token)
    {
        skip();
        if (s_.substr(pos_, token.size()) == token) {
            pos_ += token.size();
            return true;
        }
        return false;
    }
    int make(Op op, std::vector<int> kids = {})
    {
        ExprNode n;
        n.op = op;
        n.kids = std::move(kids);
        e_.nodes.push_back(std::move(n));
        return static_cast<int>(e_.nodes.size()) - 1;
    }
    int ternary()
    {
        const int c = lor();
        if (eat("?")) {
            const int a = ternary();
            if (!eat(":")) {
                fail("missing ':'");
                return c;
            }
            const int b = ternary();
            return make(Op::ternary, {c, a, b});
        }
        return c;
    }
    int lor()
    {
        int a = land();
        while (eat("||")) {
            a = make(Op::lor, {a, land()});
        }
        return a;
    }
    int land()
    {
        int a = compare();
        while (eat("&&")) {
            a = make(Op::land, {a, compare()});
        }
        return a;
    }
    int compare()
    {
        const int a = sum();
        skip();
        static const std::pair<std::string_view, Op> ops[] = {
            {"==", Op::eq}, {"!=", Op::ne}, {"<=", Op::le}, {">=", Op::ge}, {"<", Op::lt}, {">", Op::gt}};
        for (const auto& [token, op] : ops) {
            if (eat(token)) {
                return make(op, {a, sum()});
            }
        }
        return a;
    }
    int sum()
    {
        int a = product();
        for (;;) {
            if (eat("+")) {
                a = make(Op::add, {a, product()});
            } else if (eat("-")) {
                a = make(Op::sub, {a, product()});
            } else {
                return a;
            }
        }
    }
    int product()
    {
        int a = unary();
        for (;;) {
            skip();
            if (s_.substr(pos_, 2) == "**") {
                return a; // handled in power()
            }
            if (eat("*")) {
                a = make(Op::mul, {a, unary()});
            } else if (eat("/")) {
                a = make(Op::div, {a, unary()});
            } else {
                return a;
            }
        }
    }
    int unary()
    {
        if (eat("-")) {
            return make(Op::neg, {unary()});
        }
        if (eat("+")) {
            return unary();
        }
        if (eat("!")) {
            return make(Op::lnot, {unary()});
        }
        return power();
    }
    int power()
    {
        const int a = primary();
        if (eat("**") || eat("^")) {
            return make(Op::pow, {a, unary()});
        }
        return a;
    }
    std::string reference_name()
    {
        skip();
        const auto start = pos_;
        while (pos_ < s_.size() && s_[pos_] != ',' && s_[pos_] != ')' && !std::isspace(static_cast<unsigned char>(s_[pos_]))) {
            ++pos_;
        }
        return lower(s_.substr(start, pos_ - start));
    }
    int primary()
    {
        skip();
        if (pos_ >= s_.size()) {
            fail("unexpected end");
            return make(Op::number);
        }
        const char c = s_[pos_];
        if (c == '(') {
            ++pos_;
            const int a = ternary();
            if (!eat(")")) {
                fail("missing ')'");
            }
            return a;
        }
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
            const auto start = pos_;
            while (pos_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '.')) {
                ++pos_;
            }
            if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
                std::size_t p = pos_ + 1;
                if (p < s_.size() && (s_[p] == '+' || s_[p] == '-')) {
                    ++p;
                }
                if (p < s_.size() && std::isdigit(static_cast<unsigned char>(s_[p]))) {
                    pos_ = p;
                    while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_]))) {
                        ++pos_;
                    }
                }
            }
            while (pos_ < s_.size() && std::isalpha(static_cast<unsigned char>(s_[pos_]))) {
                ++pos_;
            }
            const auto v = parse_number(s_.substr(start, pos_ - start));
            if (!v) {
                fail("bad number");
                return make(Op::number);
            }
            const int n = make(Op::number);
            e_.nodes[n].value = *v;
            return n;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            const auto start = pos_;
            while (pos_ < s_.size() && (std::isalnum(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '_')) {
                ++pos_;
            }
            const auto word = lower(s_.substr(start, pos_ - start));
            skip();
            const bool call = pos_ < s_.size() && s_[pos_] == '(';
            if (call && (word == "v" || word == "i")) {
                ++pos_;
                const int n = make(word == "v" ? Op::voltage : Op::current);
                const auto a = reference_name();
                std::string b;
                if (eat(",")) {
                    b = reference_name();
                }
                if (!eat(")")) {
                    fail("missing ')'");
                }
                if (word == "v") {
                    e_.nodes[n].node_a = a == "gnd" ? "0" : a;
                    e_.nodes[n].node_b = b.empty() ? "0" : (b == "gnd" ? "0" : b);
                } else {
                    e_.nodes[n].name = a;
                }
                return n;
            }
            if (call) {
                ++pos_;
                std::vector<int> args;
                if (!eat(")")) {
                    do {
                        args.push_back(ternary());
                    } while (eat(","));
                    if (!eat(")")) {
                        fail("missing ')'");
                    }
                }
                const int n = make(Op::call, args);
                e_.nodes[n].name = word;
                return n;
            }
            if (word == "pi") {
                const int n = make(Op::number);
                e_.nodes[n].value = 3.14159265358979323846;
                return n;
            }
            if (word == "time") {
                return make(Op::time);
            }
            fail("unknown name '" + word + "'");
            return make(Op::number);
        }
        fail("unexpected '" + std::string(1, c) + "'");
        return make(Op::number);
    }
};

using Kind = Expression::Kind;

Kind join(Kind a, Kind b)
{
    return std::max(a, b);
}

double apply_function(const std::string& f, const std::vector<double>& a, bool& ok)
{
    ok = true;
    auto arg = [&](std::size_t i) { return i < a.size() ? a[i] : 0.0; };
    if (f == "abs") return std::fabs(arg(0));
    if (f == "sqrt") return std::sqrt(arg(0));
    if (f == "exp") return std::exp(arg(0));
    if (f == "ln" || f == "log") return std::log(arg(0));
    if (f == "log10") return std::log10(arg(0));
    if (f == "sin") return std::sin(arg(0));
    if (f == "cos") return std::cos(arg(0));
    if (f == "tan") return std::tan(arg(0));
    if (f == "asin") return std::asin(arg(0));
    if (f == "acos") return std::acos(arg(0));
    if (f == "atan") return std::atan(arg(0));
    if (f == "sinh") return std::sinh(arg(0));
    if (f == "cosh") return std::cosh(arg(0));
    if (f == "tanh") return std::tanh(arg(0));
    if (f == "floor") return std::floor(arg(0));
    if (f == "ceil") return std::ceil(arg(0));
    if (f == "min") return std::min(arg(0), arg(1));
    if (f == "max") return std::max(arg(0), arg(1));
    if (f == "pow" || f == "pwr") return std::pow(arg(0), arg(1));
    if (f == "u") return arg(0) > 0.0 ? 1.0 : 0.0;
    if (f == "uramp") return arg(0) > 0.0 ? arg(0) : 0.0;
    if (f == "sgn" || f == "sign") return arg(0) > 0.0 ? 1.0 : (arg(0) < 0.0 ? -1.0 : 0.0);
    if (f == "limit") return std::max(arg(1), std::min(arg(2), arg(0)));
    if (f == "pwl" && a.size() >= 3 && a.size() % 2 == 1) {
        const double x = a[0];
        const std::size_t n = (a.size() - 1) / 2;
        if (x <= a[1]) return a[2];
        for (std::size_t k = 1; k < n; ++k) {
            const double x0 = a[1 + 2 * (k - 1)];
            const double y0 = a[2 + 2 * (k - 1)];
            const double x1 = a[1 + 2 * k];
            const double y1 = a[2 + 2 * k];
            if (x <= x1) {
                return x1 == x0 ? y1 : y0 + (y1 - y0) * (x - x0) / (x1 - x0);
            }
        }
        return a[a.size() - 1];
    }
    ok = false;
    return 0.0;
}

// Functions that are piecewise affine in their argument, with the number of
// mode slots they need.
int pwl_slots(const std::string& f, bool tanh_ramp)
{
    if (f == "abs" || f == "max" || f == "min" || f == "u" || f == "uramp") return 1;
    if (f == "limit") return 2;
    if (f == "tanh" && tanh_ramp) return 2;
    return 0;
}

} // namespace

Expression parse_expression(std::string_view text)
{
    Expression e;
    Parser p(text, e);
    p.run();
    return e;
}

std::vector<std::string> referenced_nodes(const Expression& e)
{
    std::vector<std::string> out;
    for (const auto& n : e.nodes) {
        if (n.op == Op::voltage) {
            out.push_back(n.node_a);
            out.push_back(n.node_b);
        }
    }
    return out;
}

std::vector<std::string> referenced_currents(const Expression& e)
{
    std::vector<std::string> out;
    for (const auto& n : e.nodes) {
        if (n.op == Op::current) {
            out.push_back(n.name);
        }
    }
    return out;
}

void classify(Expression& e, const ClassifyOptions& options)
{
    e.kind.assign(e.nodes.size(), Kind::constant);
    e.slot.assign(e.nodes.size(), -1);
    e.slots = 0;
    e.problems.clear();
    e.uses_tanh_ramp = false;
    auto problem = [&](const std::string& why) {
        if (std::find(e.problems.begin(), e.problems.end(), why) == e.problems.end()) {
            e.problems.push_back(why);
        }
    };
    // Children always precede their parent in `nodes` (the parser builds
    // bottom-up), so one forward pass suffices.
    for (std::size_t i = 0; i < e.nodes.size(); ++i) {
        const auto& n = e.nodes[i];
        auto k = [&](std::size_t j) { return e.kind[static_cast<std::size_t>(n.kids[j])]; };
        Kind out = Kind::constant;
        switch (n.op) {
        case Op::number:
            break;
        case Op::voltage:
            out = (e.ref_a[i].kind == Ref::Kind::unknown || e.ref_b[i].kind == Ref::Kind::unknown) ? Kind::affine
                                                                                                    : Kind::constant;
            break;
        case Op::current:
            out = Kind::affine;
            break;
        case Op::time:
            out = Kind::unsupported;
            problem("time-dependent expression");
            break;
        case Op::add:
        case Op::sub:
            out = join(k(0), k(1));
            break;
        case Op::neg:
            out = k(0);
            break;
        case Op::mul:
            if (k(0) == Kind::affine && k(1) == Kind::affine) {
                out = Kind::unsupported;
                problem("product of two unknowns");
            } else {
                out = join(k(0), k(1));
            }
            break;
        case Op::div:
            if (k(1) == Kind::affine || k(1) == Kind::piecewise_constant) {
                out = Kind::unsupported;
                problem("division by an unknown");
            } else {
                out = join(k(0), k(1));
            }
            break;
        case Op::pow:
            if (k(0) == Kind::affine || k(1) == Kind::affine) {
                out = Kind::unsupported;
                problem("power of an unknown");
            } else {
                out = join(k(0), k(1));
            }
            break;
        case Op::lt:
        case Op::gt:
        case Op::le:
        case Op::ge:
            if (k(0) == Kind::affine || k(1) == Kind::affine) {
                out = Kind::piecewise_constant;
                e.slot[i] = e.slots++;
            } else {
                out = join(k(0), k(1));
            }
            break;
        case Op::eq:
        case Op::ne:
            if (k(0) == Kind::affine || k(1) == Kind::affine) {
                out = Kind::unsupported;
                problem("equality test of an unknown");
            } else {
                out = join(k(0), k(1));
            }
            break;
        case Op::land:
        case Op::lor:
            out = join(k(0), k(1));
            if (out == Kind::affine) {
                out = Kind::unsupported;
                problem("logic operation on an unknown");
            }
            break;
        case Op::lnot:
            out = k(0);
            if (out == Kind::affine) {
                out = Kind::unsupported;
                problem("logic operation on an unknown");
            }
            break;
        case Op::ternary:
            if (k(0) == Kind::affine) {
                out = Kind::unsupported;
                problem("condition that is not a comparison");
            } else {
                out = join(k(0), join(k(1), k(2)));
            }
            break;
        case Op::call: {
            Kind arg = Kind::constant;
            for (std::size_t j = 0; j < n.kids.size(); ++j) {
                arg = join(arg, k(j));
            }
            if (arg == Kind::unsupported) {
                out = Kind::unsupported;
            } else if (arg != Kind::affine) {
                out = arg; // a function of parameters and mode constants: a number per mode
            } else if (n.name == "ddt") {
                out = Kind::unsupported;
                problem("time derivative (ddt)");
            } else if (const int s = pwl_slots(n.name, options.tanh_ramp); s > 0) {
                const bool arity_ok = (n.name == "max" || n.name == "min") ? n.kids.size() == 2
                                    : n.name == "limit"                   ? n.kids.size() == 3
                                                                          : n.kids.size() == 1;
                if (!arity_ok) {
                    out = Kind::unsupported;
                    problem("wrong number of arguments to " + n.name);
                } else {
                    out = n.name == "u" ? Kind::piecewise_constant : Kind::affine;
                    e.slot[i] = e.slots;
                    e.slots += s;
                    if (n.name == "tanh") {
                        e.uses_tanh_ramp = true;
                    }
                }
            } else if (n.name == "tanh") {
                out = Kind::unsupported;
                problem("tanh of an unknown (the optional ramp is off)");
            } else {
                out = Kind::unsupported;
                problem("nonlinear function of an unknown: " + n.name);
            }
            break;
        }
        }
        e.kind[i] = out;
    }
    if (e.root < 0 || !e.error.empty()) {
        problem("cannot parse: " + e.error);
    }
}

namespace {

struct Evaluator {
    const Expression& e;
    const std::vector<double>& p;
    const int* modes;
    std::vector<SlotGuard>* guards;
    std::string* why;
    bool ok = true;

    Lin ref(const Ref& r)
    {
        Lin l;
        if (r.kind == Ref::Kind::parameter) {
            l.c = p[static_cast<std::size_t>(r.index)];
        } else if (r.kind == Ref::Kind::unknown) {
            l.terms.emplace_back(r.index, 1.0);
        }
        return l;
    }
    void guard(Lin g, int slot, int next)
    {
        if (guards) {
            guards->push_back({std::move(g), slot, next});
        }
    }
    int mode(int slot) const { return modes ? modes[slot] : 0; }
    void bad(const std::string& w)
    {
        if (ok && why) {
            *why = w;
        }
        ok = false;
    }
    static Lin number(double v)
    {
        Lin l;
        l.c = v;
        return l;
    }
    // max(a, b) of affine forms with slot s: state 0 picks a.
    Lin pick_max(const Lin& a, const Lin& b, int s)
    {
        Lin d = a;
        d.add(b, -1.0); // a - b
        if (d.constant()) {
            return d.c >= 0.0 ? a : b;
        }
        if (mode(s) == 0) {
            guard(d, s, 1);
            return a;
        }
        d.scale(-1.0);
        guard(d, s, 0);
        return b;
    }
    Lin pick_min(const Lin& a, const Lin& b, int s)
    {
        Lin d = b;
        d.add(a, -1.0); // b - a
        if (d.constant()) {
            return d.c >= 0.0 ? a : b;
        }
        if (mode(s) == 0) {
            guard(d, s, 1);
            return a;
        }
        d.scale(-1.0);
        guard(d, s, 0);
        return b;
    }
    // a > b (or >=) with slot s: state 0 is "true".
    Lin pick_greater(const Lin& a, const Lin& b, int s)
    {
        Lin d = a;
        d.add(b, -1.0);
        if (d.constant()) {
            return number(d.c > 0.0 ? 1.0 : 0.0);
        }
        if (mode(s) == 0) {
            guard(d, s, 1);
            return number(1.0);
        }
        d.scale(-1.0);
        guard(d, s, 0);
        return number(0.0);
    }

    Lin eval(int i)
    {
        const auto& n = e.nodes[static_cast<std::size_t>(i)];
        const auto idx = static_cast<std::size_t>(i);
        auto kid = [&](std::size_t j) { return eval(n.kids[j]); };
        switch (n.op) {
        case Op::number:
            return number(n.value);
        case Op::voltage: {
            Lin a = ref(e.ref_a[idx]);
            a.add(ref(e.ref_b[idx]), -1.0);
            return a;
        }
        case Op::current:
            return ref(e.ref_a[idx]);
        case Op::time:
            bad("time");
            return {};
        case Op::add: {
            Lin a = kid(0);
            a.add(kid(1), 1.0);
            return a;
        }
        case Op::sub: {
            Lin a = kid(0);
            a.add(kid(1), -1.0);
            return a;
        }
        case Op::neg: {
            Lin a = kid(0);
            a.scale(-1.0);
            return a;
        }
        case Op::mul: {
            Lin a = kid(0);
            Lin b = kid(1);
            if (a.constant()) {
                b.scale(a.c);
                return b;
            }
            if (b.constant()) {
                a.scale(b.c);
                return a;
            }
            bad("product of two unknowns");
            return {};
        }
        case Op::div: {
            Lin a = kid(0);
            const Lin b = kid(1);
            if (!b.constant() || b.c == 0.0) {
                bad("division by zero or by an unknown");
                return {};
            }
            a.scale(1.0 / b.c);
            return a;
        }
        case Op::pow: {
            const Lin a = kid(0);
            const Lin b = kid(1);
            if (!a.constant() || !b.constant()) {
                bad("power of an unknown");
                return {};
            }
            return number(std::pow(a.c, b.c));
        }
        case Op::lt:
        case Op::le:
        case Op::gt:
        case Op::ge: {
            const Lin a = kid(0);
            const Lin b = kid(1);
            const bool greater = n.op == Op::gt || n.op == Op::ge;
            if (e.slot[idx] < 0) {
                const double d = a.c - b.c;
                const bool v = n.op == Op::gt ? d > 0 : n.op == Op::ge ? d >= 0 : n.op == Op::lt ? d < 0 : d <= 0;
                return number(v ? 1.0 : 0.0);
            }
            return greater ? pick_greater(a, b, e.slot[idx]) : pick_greater(b, a, e.slot[idx]);
        }
        case Op::eq:
        case Op::ne: {
            const Lin a = kid(0);
            const Lin b = kid(1);
            const bool same = a.c == b.c;
            return number((n.op == Op::eq) == same ? 1.0 : 0.0);
        }
        case Op::land:
            return number(kid(0).c != 0.0 && kid(1).c != 0.0 ? 1.0 : 0.0);
        case Op::lor:
            return number(kid(0).c != 0.0 || kid(1).c != 0.0 ? 1.0 : 0.0);
        case Op::lnot:
            return number(kid(0).c == 0.0 ? 1.0 : 0.0);
        case Op::ternary: {
            const Lin c = kid(0);
            if (!c.constant()) {
                bad("condition that is not a comparison");
                return {};
            }
            return c.c != 0.0 ? kid(1) : kid(2);
        }
        case Op::call: {
            if (e.slot[idx] >= 0) {
                const int s = e.slot[idx];
                if (n.name == "max") {
                    return pick_max(kid(0), kid(1), s);
                }
                if (n.name == "min") {
                    return pick_min(kid(0), kid(1), s);
                }
                if (n.name == "abs") {
                    const Lin a = kid(0);
                    Lin m = a;
                    m.scale(-1.0);
                    return pick_max(a, m, s);
                }
                if (n.name == "uramp") {
                    return pick_max(kid(0), number(0.0), s);
                }
                if (n.name == "u") {
                    return pick_greater(kid(0), number(0.0), s);
                }
                if (n.name == "limit") {
                    const Lin x = kid(0);
                    const Lin lo = kid(1);
                    const Lin hi = kid(2);
                    return pick_max(lo, pick_min(hi, x, s + 1), s);
                }
                if (n.name == "tanh") {
                    return pick_max(number(-1.0), pick_min(number(1.0), kid(0), s + 1), s);
                }
            }
            std::vector<double> args;
            for (std::size_t j = 0; j < n.kids.size(); ++j) {
                const Lin a = kid(j);
                if (!a.constant()) {
                    bad("nonlinear function of an unknown: " + n.name);
                    return {};
                }
                args.push_back(a.c);
            }
            bool known = false;
            const double v = apply_function(n.name, args, known);
            if (!known) {
                bad("unknown function " + n.name);
                return {};
            }
            return number(v);
        }
        }
        return {};
    }
};

} // namespace

bool linearize(const Expression& e, const std::vector<double>& parameters, const int* modes, Lin& out,
               std::vector<SlotGuard>* guards, std::string* why)
{
    Evaluator ev{e, parameters, modes, guards, why};
    out = ev.eval(e.root);
    if (ev.ok && !std::isfinite(out.c)) {
        ev.bad("value is not finite");
    }
    for (const auto& t : out.terms) {
        if (!std::isfinite(t.second)) {
            ev.bad("coefficient is not finite");
        }
    }
    return ev.ok;
}

double evaluate(const Expression& e, const std::vector<double>& parameters, const std::vector<double>& x,
                const ClassifyOptions& options)
{
    std::function<double(int)> ev = [&](int i) -> double {
        const auto& n = e.nodes[static_cast<std::size_t>(i)];
        const auto idx = static_cast<std::size_t>(i);
        auto ref = [&](const Ref& r) {
            if (r.kind == Ref::Kind::parameter) return parameters[static_cast<std::size_t>(r.index)];
            if (r.kind == Ref::Kind::unknown) return x[static_cast<std::size_t>(r.index)];
            return 0.0;
        };
        auto k = [&](std::size_t j) { return ev(n.kids[j]); };
        switch (n.op) {
        case Op::number: return n.value;
        case Op::voltage: return ref(e.ref_a[idx]) - ref(e.ref_b[idx]);
        case Op::current: return ref(e.ref_a[idx]);
        case Op::time: return 0.0;
        case Op::add: return k(0) + k(1);
        case Op::sub: return k(0) - k(1);
        case Op::neg: return -k(0);
        case Op::mul: return k(0) * k(1);
        case Op::div: return k(0) / k(1);
        case Op::pow: return std::pow(k(0), k(1));
        case Op::lt: return k(0) < k(1) ? 1.0 : 0.0;
        case Op::gt: return k(0) > k(1) ? 1.0 : 0.0;
        case Op::le: return k(0) <= k(1) ? 1.0 : 0.0;
        case Op::ge: return k(0) >= k(1) ? 1.0 : 0.0;
        case Op::eq: return k(0) == k(1) ? 1.0 : 0.0;
        case Op::ne: return k(0) != k(1) ? 1.0 : 0.0;
        case Op::land: return (k(0) != 0.0 && k(1) != 0.0) ? 1.0 : 0.0;
        case Op::lor: return (k(0) != 0.0 || k(1) != 0.0) ? 1.0 : 0.0;
        case Op::lnot: return k(0) == 0.0 ? 1.0 : 0.0;
        case Op::ternary: return k(0) != 0.0 ? k(1) : k(2);
        case Op::call: {
            std::vector<double> args;
            for (std::size_t j = 0; j < n.kids.size(); ++j) {
                args.push_back(k(j));
            }
            if (n.name == "tanh" && options.tanh_ramp && e.slot[idx] >= 0) {
                return std::max(-1.0, std::min(1.0, args[0]));
            }
            bool known = false;
            const double v = apply_function(n.name, args, known);
            return known ? v : std::numeric_limits<double>::quiet_NaN();
        }
        }
        return 0.0;
    };
    return ev(e.root);
}

} // namespace simnodus::analog
