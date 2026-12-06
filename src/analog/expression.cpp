// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/expression.hpp"

#include "analog/deck.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <mutex>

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

// Functions that are piecewise affine in their argument with two-state mode
// slots, with the number of slots they need.
int pwl_slots(const std::string& f, bool tanh_ramp)
{
    if (f == "abs" || f == "max" || f == "min" || f == "u" || f == "uramp") return 1;
    if (f == "limit") return 2;
    if (f == "tanh" && tanh_ramp) return 2;
    return 0;
}

bool jumps(const ExprNode& n)
{
    switch (n.op) {
    case Op::lt: case Op::gt: case Op::le: case Op::ge: case Op::eq: case Op::ne:
    case Op::land: case Op::lor: case Op::lnot: case Op::ternary:
        return true;
    case Op::call:
        return n.name == "floor" || n.name == "ceil" || n.name == "u" || n.name == "sgn" || n.name == "sign";
    default:
        return false;
    }
}

bool known_function(const std::string& name, std::size_t count)
{
    bool known = false;
    const std::vector<double> args(std::max<std::size_t>(count, 3) | 1, 0.0);
    apply_function(name, args, known);
    return known;
}

// The exact value of node `root` with every reference given (the ramp in
// place of tanh where the classification chose it, when `ramp` is set).
double eval_node(const Expression& e, int root, const std::vector<double>& parameters, const double* x, bool ramp)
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
            if (ramp && n.name == "tanh" && idx < e.slot.size() && e.slot[idx] >= 0) {
                return std::max(-1.0, std::min(1.0, args[0]));
            }
            bool known = false;
            const double v = apply_function(n.name, args, known);
            return known ? v : std::numeric_limits<double>::quiet_NaN();
        }
        }
        return 0.0;
    };
    return ev(root);
}

// What a node's subtree reads (SN-326): one direction of the unknowns (a
// voltage or current node, `leaf`), several, parameters, or something a
// table cannot hold (the time, ddt, a jump, an unknown function).
struct Reads {
    int leaf = -1;
    bool several = false;
    bool parameter = false;
    bool other = false;
};

bool same_ref(const Ref& p, const Ref& q)
{
    return p.kind == q.kind && (p.kind == Ref::Kind::ground || p.index == q.index);
}

// Whether two voltage or current nodes read the same unknowns (V(a,b) and
// V(b,a) do, with opposite signs).
bool same_direction(const Expression& e, int a, int b)
{
    const auto ia = static_cast<std::size_t>(a);
    const auto ib = static_cast<std::size_t>(b);
    if (e.nodes[ia].op != e.nodes[ib].op) {
        return false;
    }
    if (same_ref(e.ref_a[ia], e.ref_a[ib]) && same_ref(e.ref_b[ia], e.ref_b[ib])) {
        return true;
    }
    return e.nodes[ia].op == Op::voltage && same_ref(e.ref_a[ia], e.ref_b[ib]) && same_ref(e.ref_b[ia], e.ref_a[ib]);
}

std::vector<Reads> what_it_reads(const Expression& e)
{
    std::vector<Reads> out(e.nodes.size());
    for (std::size_t i = 0; i < e.nodes.size(); ++i) {
        const auto& n = e.nodes[i];
        Reads r;
        if (n.op == Op::voltage || n.op == Op::current) {
            for (const Ref& ref : {e.ref_a[i], e.ref_b[i]}) {
                r.parameter = r.parameter || ref.kind == Ref::Kind::parameter;
                if (ref.kind == Ref::Kind::unknown) {
                    r.leaf = static_cast<int>(i);
                }
            }
        }
        r.other = n.op == Op::time || jumps(n)
               || (n.op == Op::call && (n.name == "ddt" || !known_function(n.name, n.kids.size())));
        for (const int j : n.kids) {
            const auto& kid = out[static_cast<std::size_t>(j)];
            r.other = r.other || kid.other;
            r.parameter = r.parameter || kid.parameter;
            r.several = r.several || kid.several;
            if (kid.leaf >= 0) {
                if (r.leaf < 0) {
                    r.leaf = kid.leaf;
                } else if (!same_direction(e, r.leaf, kid.leaf)) {
                    r.several = true;
                }
            }
        }
        out[i] = r;
    }
    return out;
}

void subtree(const Expression& e, int node, std::vector<int>& out)
{
    out.push_back(node);
    for (const int j : e.nodes[static_cast<std::size_t>(node)].kids) {
        subtree(e, j, out);
    }
}

// A table spans -1000..1000 (volts or amperes) of its argument and is
// extended by its end segments' lines beyond.
constexpr double kTableRange = 1e3;
constexpr std::size_t kTableMaxPieces = 200;

// Node `node` as segments of its one argument `leaf` (SN-326), within
// `error` of its largest value on each segment (and never finer than 1e-6
// of its largest value on the range): knots at the kinks of its max, min,
// abs, uramp, limit and pwl, then halving where a chord is too far.
bool build_table(const Expression& e, int node, int leaf, double error, Segments& out, std::string& why)
{
    const auto li = static_cast<std::size_t>(leaf);
    int size = 0;
    for (std::size_t k = 0; k < e.nodes.size(); ++k) {
        for (const Ref& r : {e.ref_a[k], e.ref_b[k]}) {
            if (r.kind == Ref::Kind::unknown) {
                size = std::max(size, r.index + 1);
            }
        }
    }
    std::vector<double> x(static_cast<std::size_t>(std::max(size, 1)), 0.0);
    const Ref ra = e.ref_a[li];
    const Ref rb = e.ref_b[li];
    const std::vector<double> none;
    // Node i with the argument at s.
    auto at = [&](int i, double s) {
        if (ra.kind == Ref::Kind::unknown) {
            x[static_cast<std::size_t>(ra.index)] = s;
            if (e.nodes[li].op == Op::voltage && rb.kind == Ref::Kind::unknown) {
                x[static_cast<std::size_t>(rb.index)] = 0.0;
            }
        } else {
            x[static_cast<std::size_t>(rb.index)] = -s; // V(0, b)
        }
        return eval_node(e, i, none, x.data(), false);
    };
    auto f = [&](double s) { return at(node, s); };

    // The kinks: where the arguments of a max (min, ...) cross, found on a
    // grid dense near 0 and refined by bisection.
    std::vector<int> nodes;
    subtree(e, node, nodes);
    std::vector<std::pair<int, int>> switches; // a kink where node first - node second = 0 (-1: 0)
    for (const int j : nodes) {
        const auto& n = e.nodes[static_cast<std::size_t>(j)];
        if (n.op != Op::call || n.kids.empty()) {
            continue;
        }
        if ((n.name == "max" || n.name == "min") && n.kids.size() == 2) {
            switches.emplace_back(n.kids[0], n.kids[1]);
        } else if (n.name == "abs" || n.name == "uramp") {
            switches.emplace_back(n.kids[0], -1);
        } else if (n.name == "limit" && n.kids.size() == 3) {
            switches.emplace_back(n.kids[0], n.kids[1]);
            switches.emplace_back(n.kids[0], n.kids[2]);
        } else if (n.name == "pwl") {
            for (std::size_t k = 1; k < n.kids.size(); k += 2) {
                switches.emplace_back(n.kids[0], n.kids[k]);
            }
        }
    }
    std::vector<double> grid{0.0};
    for (int k = -240; k <= 120; ++k) {
        const double v = std::pow(10.0, k / 40.0);
        grid.push_back(v);
        grid.push_back(-v);
    }
    std::sort(grid.begin(), grid.end());
    std::vector<double> knots{-kTableRange, 0.0, kTableRange};
    for (const auto& [p, q] : switches) {
        auto d = [&](double s) { return at(p, s) - (q < 0 ? 0.0 : at(q, s)); };
        double ps = grid.front();
        double pv = d(ps);
        for (std::size_t g = 1; g < grid.size(); ++g) {
            const double s = grid[g];
            const double v = d(s);
            if (v == 0.0) {
                knots.push_back(s);
            } else if (pv != 0.0 && std::isfinite(v) && std::isfinite(pv) && (v > 0.0) != (pv > 0.0)) {
                double lo = ps;
                double hi = s;
                for (int k = 0; k < 200 && hi - lo > 4e-16 * (std::fabs(lo) + std::fabs(hi)); ++k) {
                    const double mid = 0.5 * (lo + hi);
                    const double dm = d(mid);
                    if (dm == 0.0) {
                        lo = hi = mid;
                        break;
                    }
                    ((dm > 0.0) == (pv > 0.0) ? lo : hi) = mid;
                }
                knots.push_back(0.5 * (lo + hi));
            }
            ps = s;
            pv = v;
        }
    }
    std::sort(knots.begin(), knots.end());
    knots.erase(std::unique(knots.begin(), knots.end()), knots.end());
    double largest = 0.0;
    for (const double s : grid) {
        const double v = f(s);
        if (!std::isfinite(v)) {
            why = "a function of an unknown that is not finite within \xC2\xB1" "1000";
            return false;
        }
        largest = std::max(largest, std::fabs(v));
    }
    const double floor = 1e-6 * largest;
    out = Segments{};
    out.extrapolate = true;
    out.x.push_back(knots.front());
    out.y.push_back(f(knots.front()));
    bool finite = true;
    std::function<bool(double, double, double, double, int)> refine = [&](double a, double fa, double b, double fb,
                                                                          int depth) {
        constexpr int kSamples = 16;
        double m = std::max(std::fabs(fa), std::fabs(fb));
        double worst = 0.0;
        for (int k = 1; k < kSamples; ++k) {
            const double u = a + (b - a) * k / kSamples;
            const double v = f(u);
            if (!std::isfinite(v)) {
                finite = false;
                return false;
            }
            m = std::max(m, std::fabs(v));
            worst = std::max(worst, std::fabs(fa + (fb - fa) * (u - a) / (b - a) - v));
        }
        if (worst <= error * std::max(m, floor) || b - a <= 1e-9 * (1.0 + std::fabs(a)) || depth > 60) {
            out.x.push_back(b);
            out.y.push_back(fb);
            return out.x.size() <= kTableMaxPieces + 1;
        }
        const double mid = 0.5 * (a + b);
        const double fm = f(mid);
        if (!std::isfinite(fm)) {
            finite = false;
            return false;
        }
        return refine(a, fa, mid, fm, depth + 1) && refine(mid, fm, b, fb, depth + 1);
    };
    for (std::size_t k = 1; k < knots.size(); ++k) {
        if (!refine(out.x.back(), out.y.back(), knots[k], f(knots[k]), 0)) {
            why = finite ? "a function of an unknown that would need more than " + std::to_string(kTableMaxPieces)
                               + " linear segments"
                         : "a function of an unknown that is not finite within \xC2\xB1" "1000";
            return false;
        }
    }
    return true;
}

std::string percent(double fraction)
{
    char text[32];
    std::snprintf(text, sizeof text, "%g", fraction * 100.0);
    return text;
}

std::string leaf_text(const Expression& e, int leaf)
{
    const auto& n = e.nodes[static_cast<std::size_t>(leaf)];
    if (n.op == Op::current) {
        return "I(" + n.name + ")";
    }
    return n.node_b.empty() || n.node_b == "0" ? "V(" + n.node_a + ")" : "V(" + n.node_a + "," + n.node_b + ")";
}

using Tables = std::map<int, std::pair<Segments, int>>; // node -> (segments, its argument)

// One classification with the tables chosen so far; nodes `inside` a table
// are left to it.
void classify_pass(Expression& e, const ClassifyOptions& options, const Tables& tables, const std::vector<char>& inside)
{
    const std::size_t count = e.nodes.size();
    e.kind.assign(count, Kind::constant);
    e.slot.assign(count, -1);
    e.slots = 0;
    e.slot_states.clear();
    e.slot_start.clear();
    e.problems.clear();
    e.uses_tanh_ramp = false;
    e.segments.clear();
    e.segment_of.assign(count, -1);
    e.table_leaf.assign(count, -1);
    auto problem = [&](const std::string& why) {
        if (std::find(e.problems.begin(), e.problems.end(), why) == e.problems.end()) {
            e.problems.push_back(why);
        }
    };
    // `states` states for one slot, or `slots` two-state slots.
    auto new_slot = [&](std::size_t i, int states, int start) {
        e.slot[i] = e.slots++;
        e.slot_states.push_back(states);
        e.slot_start.push_back(start);
    };
    auto two_state_slots = [&](std::size_t i, int slots) {
        e.slot[i] = e.slots;
        for (int s = 0; s < slots; ++s) {
            ++e.slots;
            e.slot_states.push_back(2);
            e.slot_start.push_back(0);
        }
    };
    // Children always precede their parent in `nodes` (the parser builds
    // bottom-up), so one forward pass suffices.
    for (std::size_t i = 0; i < count; ++i) {
        const auto& n = e.nodes[i];
        if (inside[i]) {
            continue;
        }
        if (const auto t = tables.find(static_cast<int>(i)); t != tables.end()) {
            e.kind[i] = Kind::affine;
            e.segment_of[i] = static_cast<int>(e.segments.size());
            e.table_leaf[i] = t->second.second;
            e.segments.push_back(t->second.first);
            new_slot(i, t->second.first.states(), t->second.first.state_of(0.0));
            continue;
        }
        // A kid that is not supported leaves its parent unsupported, but the
        // parent's own obstacle is named too: it reads as an unknown here.
        bool kid_unsupported = false;
        for (const int j : n.kids) {
            kid_unsupported = kid_unsupported || e.kind[static_cast<std::size_t>(j)] == Kind::unsupported;
        }
        auto k = [&](std::size_t j) {
            const Kind kind = e.kind[static_cast<std::size_t>(n.kids[j])];
            return kind == Kind::unsupported ? Kind::affine : kind;
        };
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
                two_state_slots(i, 1);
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
            if (arg != Kind::affine) {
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
                    two_state_slots(i, s);
                    if (n.name == "tanh") {
                        e.uses_tanh_ramp = true;
                    }
                }
            } else if (n.name == "tanh" && options.tanh_error > 0.0) {
                if (n.kids.size() != 1) {
                    out = Kind::unsupported;
                    problem("wrong number of arguments to tanh");
                } else {
                    Segments g = tanh_segments(options.tanh_error);
                    out = Kind::affine;
                    e.segment_of[i] = static_cast<int>(e.segments.size());
                    new_slot(i, g.states(), g.state_of(0.0));
                    e.segments.push_back(std::move(g));
                }
            } else if (n.name == "pwl") {
                bool knots_ok = n.kids.size() >= 3 && n.kids.size() % 2 == 1;
                if (!knots_ok) {
                    out = Kind::unsupported;
                    problem("wrong number of arguments to pwl");
                    break;
                }
                for (std::size_t j = 1; j < n.kids.size(); ++j) {
                    knots_ok = knots_ok && k(j) == Kind::constant;
                }
                if (!knots_ok) {
                    out = Kind::unsupported;
                    problem("pwl with points that depend on an unknown");
                    break;
                }
                // Its segments come from its arguments (parameters may move
                // them); it starts in the one holding 0 when they are numbers.
                Segments g;
                bool numbers = true;
                for (std::size_t j = 1; j < n.kids.size(); j += 2) {
                    const auto& knot = e.nodes[static_cast<std::size_t>(n.kids[j])];
                    numbers = numbers && knot.op == Op::number;
                    g.x.push_back(knot.value);
                }
                out = Kind::affine;
                new_slot(i, static_cast<int>(n.kids.size() - 1) / 2 + 1, numbers ? g.state_of(0.0) : 0);
            } else if (n.name == "tanh") {
                out = Kind::unsupported;
                problem("tanh of an unknown (its segments are off)");
            } else {
                out = Kind::unsupported;
                problem("nonlinear function of an unknown: " + n.name);
            }
            break;
        }
        }
        e.kind[i] = kid_unsupported ? Kind::unsupported : out;
    }
}

} // namespace

int Segments::state_of(double u) const
{
    return static_cast<int>(std::lower_bound(x.begin(), x.end(), u) - x.begin());
}

double Segments::value(double u) const
{
    const int count = static_cast<int>(x.size());
    if (count == 0) {
        return 0.0;
    }
    int k = state_of(u);
    if (k == 0 || k == count) {
        if (!extrapolate || count < 2) {
            return k == 0 ? y.front() : y.back();
        }
        k = k == 0 ? 1 : count - 1;
    }
    const auto i = static_cast<std::size_t>(k);
    const double dx = x[i] - x[i - 1];
    if (dx <= 0.0) {
        return y[i];
    }
    return y[i - 1] + (y[i] - y[i - 1]) * (u - x[i - 1]) / dx;
}

Segments tanh_segments(double error)
{
    static std::mutex lock;
    static std::map<double, Segments> made;
    const std::lock_guard<std::mutex> guard(lock);
    if (const auto found = made.find(error); found != made.end()) {
        return found->second;
    }
    const double eps = std::clamp(error, 1e-9, 0.5);
    const double end = std::atanh(1.0 - eps);
    // The chord's largest distance below tanh on [a, b], 0 <= a < b (tanh is
    // concave there; the distance is largest where its slope is the chord's).
    auto gap = [](double a, double b) {
        const double fa = std::tanh(a);
        const double fb = std::tanh(b);
        const double m = (fb - fa) / (b - a);
        if (!(m > 0.0) || m >= 1.0) {
            return 0.0;
        }
        const double u = std::atanh(std::sqrt(1.0 - m));
        if (u <= a || u >= b) {
            return 0.0;
        }
        return std::tanh(u) - (fa + m * (u - a));
    };
    std::vector<double> half{0.0};
    while (half.back() < end) {
        const double a = half.back();
        if (gap(a, end) <= eps) {
            half.push_back(end);
            break;
        }
        double lo = 0.0;
        double hi = end - a;
        for (int k = 0; k < 100; ++k) {
            const double mid = 0.5 * (lo + hi);
            (gap(a, a + mid) <= eps ? lo : hi) = mid;
        }
        half.push_back(a + lo);
    }
    Segments s;
    for (auto it = half.rbegin(); it != half.rend(); ++it) {
        if (*it > 0.0) {
            s.x.push_back(-*it);
        }
    }
    s.x.insert(s.x.end(), half.begin(), half.end());
    for (const double v : s.x) {
        s.y.push_back(std::tanh(v));
    }
    // Saturated at exactly -1 and 1 beyond the end knots (an output at rest
    // is 0, not the error): the last chords rise by up to the error at most,
    // so they stay within it of tanh, and so does the flat part.
    s.y.front() = -1.0;
    s.y.back() = 1.0;
    made.emplace(error, s);
    return s;
}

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
    const std::size_t count = e.nodes.size();
    // A part that has an obstacle of its own and reads one unknown and no
    // parameter becomes a table of that unknown (SN-326), and the
    // classification runs again: its parent may then be supported, or be a
    // larger such part (whose table replaces the smaller).
    Tables tables;
    std::vector<std::string> refused;
    std::vector<char> inside(count, 0);
    for (int round = 0;; ++round) {
        std::fill(inside.begin(), inside.end(), 0);
        for (const auto& t : tables) {
            std::vector<int> below;
            subtree(e, t.first, below);
            for (std::size_t k = 1; k < below.size(); ++k) {
                inside[static_cast<std::size_t>(below[k])] = 1;
            }
        }
        classify_pass(e, options, tables, inside);
        if (e.root < 0 || !e.error.empty() || options.table_error <= 0.0 || round >= 8
            || e.kind[static_cast<std::size_t>(e.root)] != Kind::unsupported) {
            break;
        }
        const auto reads = what_it_reads(e);
        bool added = false;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& n = e.nodes[i];
            if (inside[i] || tables.count(static_cast<int>(i)) || e.kind[i] != Kind::unsupported) {
                continue;
            }
            const bool origin = std::none_of(n.kids.begin(), n.kids.end(), [&](int j) {
                return e.kind[static_cast<std::size_t>(j)] == Kind::unsupported;
            });
            const bool shape = n.op == Op::mul || n.op == Op::div || n.op == Op::pow || n.op == Op::call;
            const auto& r = reads[i];
            if (!origin || !shape || r.leaf < 0 || r.several || r.parameter || r.other) {
                continue;
            }
            Segments s;
            std::string why;
            if (build_table(e, static_cast<int>(i), r.leaf, options.table_error, s, why)) {
                tables.emplace(static_cast<int>(i), std::make_pair(std::move(s), r.leaf));
                added = true;
            } else {
                refused.push_back(why);
            }
        }
        if (!added) {
            break;
        }
    }
    const bool supported = e.root >= 0 && e.error.empty() && e.kind[static_cast<std::size_t>(e.root)] != Kind::unsupported;
    if (!supported) {
        for (const auto& why : refused) {
            if (std::find(e.problems.begin(), e.problems.end(), why) == e.problems.end()) {
                e.problems.push_back(why);
            }
        }
    }
    // What is approximate.
    e.notes.clear();
    if (supported) {
        int tanh_pieces = 0;
        for (std::size_t i = 0; i < count; ++i) {
            const int s = e.segment_of[i];
            if (s < 0 || e.slot[i] < 0) {
                continue;
            }
            const auto& g = e.segments[static_cast<std::size_t>(s)];
            if (e.table_leaf[i] < 0) {
                tanh_pieces = g.states();
                continue;
            }
            const auto& n = e.nodes[i];
            const std::string what = n.op == Op::mul ? "a product"
                                   : n.op == Op::div ? "a quotient"
                                   : n.op == Op::pow ? "a power"
                                                     : n.name;
            e.notes.push_back(what + " of " + leaf_text(e, e.table_leaf[i]) + " as " + std::to_string(g.states())
                              + " linear pieces (within " + percent(options.table_error) + " %)");
        }
        if (tanh_pieces > 0) {
            e.notes.insert(e.notes.begin(), "tanh of an unknown as " + std::to_string(tanh_pieces)
                                                + " linear pieces (within " + percent(options.tanh_error) + " %)");
        }
    }
    if (e.root < 0 || !e.error.empty()) {
        const std::string why = "cannot parse: " + e.error;
        if (std::find(e.problems.begin(), e.problems.end(), why) == e.problems.end()) {
            e.problems.push_back(why);
        }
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

    // A function as segments of the affine argument u, slot s in state k
    // (SN-326): the segment's line, with guards for the knots on either side.
    Lin pick_segment(const Lin& u, const Segments& g, int s)
    {
        const int count = static_cast<int>(g.x.size());
        if (count == 0) {
            bad("a function without points");
            return {};
        }
        if (u.constant()) {
            return number(g.value(u.c));
        }
        const int state = mode(s);
        if (state < 0 || state > count) {
            bad("invalid mode");
            return {};
        }
        if (state > 0) {
            Lin low = u;
            low.c -= g.x[static_cast<std::size_t>(state - 1)];
            guard(std::move(low), s, state - 1);
        }
        if (state < count) {
            Lin high = u;
            high.scale(-1.0);
            high.c += g.x[static_cast<std::size_t>(state)];
            guard(std::move(high), s, state + 1);
        }
        int k = state; // the segment from x[k - 1] to x[k]
        if (state == 0 || state == count) {
            if (!g.extrapolate || count < 2) {
                return number(state == 0 ? g.y.front() : g.y.back());
            }
            k = state == 0 ? 1 : count - 1;
        }
        const auto i = static_cast<std::size_t>(k);
        const double dx = g.x[i] - g.x[i - 1];
        if (dx <= 0.0) {
            return number(g.y[i]);
        }
        const double m = (g.y[i] - g.y[i - 1]) / dx;
        Lin l = u;
        l.scale(m);
        l.c += g.y[i - 1] - m * g.x[i - 1];
        return l;
    }

    Lin eval(int i)
    {
        const auto& n = e.nodes[static_cast<std::size_t>(i)];
        const auto idx = static_cast<std::size_t>(i);
        auto kid = [&](std::size_t j) { return eval(n.kids[j]); };
        if (idx < e.table_leaf.size() && e.table_leaf[idx] >= 0 && e.slot[idx] >= 0) {
            // A table of one unknown (SN-326).
            return pick_segment(eval(e.table_leaf[idx]), e.segments[static_cast<std::size_t>(e.segment_of[idx])],
                                e.slot[idx]);
        }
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
                if (idx < e.segment_of.size() && e.segment_of[idx] >= 0) {
                    return pick_segment(kid(0), e.segments[static_cast<std::size_t>(e.segment_of[idx])], s);
                }
                if (n.name == "pwl") {
                    // Its own points, exact (SN-326).
                    Segments g;
                    for (std::size_t j = 1; j + 1 < n.kids.size(); j += 2) {
                        const Lin px = kid(j);
                        const Lin py = kid(j + 1);
                        if (!px.constant() || !py.constant()) {
                            bad("pwl with points that depend on an unknown");
                            return {};
                        }
                        if (!g.x.empty() && px.c < g.x.back()) {
                            bad("pwl with points out of order");
                            return {};
                        }
                        g.x.push_back(px.c);
                        g.y.push_back(py.c);
                    }
                    return pick_segment(kid(0), g, s);
                }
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
    return evaluate(e, parameters, x.data(), options);
}

bool discontinuous(const Expression& e)
{
    for (const auto& n : e.nodes) {
        switch (n.op) {
        case Op::lt: case Op::gt: case Op::le: case Op::ge: case Op::eq: case Op::ne:
        case Op::land: case Op::lor: case Op::lnot: case Op::ternary:
            return true;
        case Op::call:
            if (n.name == "floor" || n.name == "ceil" || n.name == "u" || n.name == "sgn" || n.name == "sign") {
                return true;
            }
            break;
        default:
            break;
        }
    }
    return false;
}

bool reads_time(const Expression& e)
{
    return std::any_of(e.nodes.begin(), e.nodes.end(), [](const ExprNode& n) { return n.op == Op::time; });
}

bool evaluable(const Expression& e)
{
    if (!e.error.empty() || e.root < 0) {
        return false;
    }
    for (const auto& n : e.nodes) {
        if (n.op == Op::call) {
            bool known = false;
            const std::vector<double> args(std::max<std::size_t>(n.kids.size(), 3) | 1, 0.0);
            apply_function(n.name, args, known);
            if (!known) {
                return false;
            }
        }
    }
    return true;
}

namespace {

enum Fn {
    f_abs, f_sqrt, f_exp, f_ln, f_log10, f_sin, f_cos, f_tan, f_asin, f_acos, f_atan, f_sinh, f_cosh, f_tanh,
    f_floor, f_ceil, f_min, f_max, f_pow, f_u, f_uramp, f_sgn, f_limit, f_pwl
};

int function_id(const std::string& f, std::size_t count)
{
    static const std::pair<const char*, int> names[] = {
        {"abs", f_abs}, {"sqrt", f_sqrt}, {"exp", f_exp}, {"ln", f_ln}, {"log", f_ln}, {"log10", f_log10},
        {"sin", f_sin}, {"cos", f_cos}, {"tan", f_tan}, {"asin", f_asin}, {"acos", f_acos}, {"atan", f_atan},
        {"sinh", f_sinh}, {"cosh", f_cosh}, {"tanh", f_tanh}, {"floor", f_floor}, {"ceil", f_ceil},
        {"min", f_min}, {"max", f_max}, {"pow", f_pow}, {"pwr", f_pow}, {"u", f_u}, {"uramp", f_uramp},
        {"sgn", f_sgn}, {"sign", f_sgn}, {"limit", f_limit}};
    for (const auto& [name, id] : names) {
        if (f == name) {
            return id;
        }
    }
    if (f == "pwl" && count >= 3 && count % 2 == 1) {
        return f_pwl;
    }
    return -1;
}

// One function on dual numbers (v[i], d[i]), i < count; the result in v[0], d[0].
void apply_dual(int fn, double* v, double* d, int count)
{
    auto arg = [&](int i) { return i < count ? v[i] : 0.0; };
    auto der = [&](int i) { return i < count ? d[i] : 0.0; };
    const double a = arg(0);
    const double da = der(0);
    double r = 0.0;
    double dr = 0.0;
    switch (fn) {
    case f_abs: r = std::fabs(a); dr = a > 0.0 ? da : (a < 0.0 ? -da : 0.0); break;
    case f_sqrt: r = std::sqrt(a); dr = r > 0.0 ? da / (2.0 * r) : 0.0; break;
    case f_exp: r = std::exp(a); dr = r * da; break;
    case f_ln: r = std::log(a); dr = da / a; break;
    case f_log10: r = std::log10(a); dr = da / (a * 2.302585092994046); break;
    case f_sin: r = std::sin(a); dr = std::cos(a) * da; break;
    case f_cos: r = std::cos(a); dr = -std::sin(a) * da; break;
    case f_tan: { r = std::tan(a); const double c = std::cos(a); dr = da / (c * c); break; }
    case f_asin: { r = std::asin(a); const double q = 1.0 - a * a; dr = q > 0.0 ? da / std::sqrt(q) : 0.0; break; }
    case f_acos: { r = std::acos(a); const double q = 1.0 - a * a; dr = q > 0.0 ? -da / std::sqrt(q) : 0.0; break; }
    case f_atan: r = std::atan(a); dr = da / (1.0 + a * a); break;
    case f_sinh: r = std::sinh(a); dr = std::cosh(a) * da; break;
    case f_cosh: r = std::cosh(a); dr = std::sinh(a) * da; break;
    case f_tanh: r = std::tanh(a); dr = (1.0 - r * r) * da; break;
    case f_floor: r = std::floor(a); break;
    case f_ceil: r = std::ceil(a); break;
    case f_min: { const double b = arg(1); r = std::min(a, b); dr = b < a ? der(1) : da; break; }
    case f_max: { const double b = arg(1); r = std::max(a, b); dr = a < b ? der(1) : da; break; }
    case f_pow: {
        const double b = arg(1);
        r = std::pow(a, b);
        dr = (b != 0.0 ? b * std::pow(a, b - 1.0) * da : 0.0) + (a > 0.0 && der(1) != 0.0 ? r * std::log(a) * der(1) : 0.0);
        break;
    }
    case f_u: r = a > 0.0 ? 1.0 : 0.0; break;
    case f_uramp: r = a > 0.0 ? a : 0.0; dr = a > 0.0 ? da : 0.0; break;
    case f_sgn: r = a > 0.0 ? 1.0 : (a < 0.0 ? -1.0 : 0.0); break;
    case f_limit: {
        // max(lo, min(hi, x)), as apply_function
        const double lo = arg(1);
        const double hi = arg(2);
        const double inner = std::min(hi, a);
        const double dinner = a < hi ? da : der(2);
        r = std::max(lo, inner);
        dr = lo < inner ? dinner : der(1);
        break;
    }
    case f_pwl: {
        const int n = (count - 1) / 2;
        if (a <= v[1]) {
            r = v[2];
            break;
        }
        r = v[count - 1];
        for (int k = 1; k < n; ++k) {
            const double x0 = v[1 + 2 * (k - 1)];
            const double y0 = v[2 + 2 * (k - 1)];
            const double x1 = v[1 + 2 * k];
            const double y1 = v[2 + 2 * k];
            if (a <= x1) {
                if (x1 == x0) {
                    r = y1;
                } else {
                    const double s = (y1 - y0) / (x1 - x0);
                    r = y0 + s * (a - x0);
                    dr = s * da;
                }
                break;
            }
        }
        break;
    }
    default:
        r = std::numeric_limits<double>::quiet_NaN();
        break;
    }
    v[0] = r;
    d[0] = dr;
}

} // namespace

Program compile_program(const Expression& e)
{
    using P = Program::Op;
    Program p;
    if (!e.error.empty() || e.root < 0 || e.ref_a.size() != e.nodes.size()) {
        return p;
    }
    p.ok = true;
    int depth = 0;
    auto push = [&](Program::Step s, int pops, int pushes) {
        depth += pushes - pops;
        p.depth = std::max(p.depth, depth);
        p.steps.push_back(s);
    };
    auto ref = [&](const Ref& r) {
        Program::Step s;
        if (r.kind == Ref::Kind::parameter) {
            s.op = P::parameter;
            s.index = r.index;
        } else if (r.kind == Ref::Kind::unknown) {
            s.op = P::unknown;
            s.index = r.index;
        }
        push(s, 0, 1);
    };
    std::function<void(int)> emit = [&](int i) {
        const auto& n = e.nodes[static_cast<std::size_t>(i)];
        const auto idx = static_cast<std::size_t>(i);
        for (const int k : n.kids) {
            emit(k);
        }
        Program::Step s;
        switch (n.op) {
        case Op::number: s.value = n.value; push(s, 0, 1); return;
        case Op::time: push(s, 0, 1); return;
        case Op::voltage:
            ref(e.ref_a[idx]);
            ref(e.ref_b[idx]);
            s.op = P::sub;
            push(s, 2, 1);
            return;
        case Op::current: ref(e.ref_a[idx]); return;
        case Op::add: s.op = P::add; break;
        case Op::sub: s.op = P::sub; break;
        case Op::mul: s.op = P::mul; break;
        case Op::div: s.op = P::div; break;
        case Op::pow: s.op = P::pow; break;
        case Op::neg: s.op = P::neg; push(s, 1, 1); return;
        case Op::lnot: s.op = P::lnot; push(s, 1, 1); return;
        case Op::lt: s.op = P::lt; break;
        case Op::gt: s.op = P::gt; break;
        case Op::le: s.op = P::le; break;
        case Op::ge: s.op = P::ge; break;
        case Op::eq: s.op = P::eq; break;
        case Op::ne: s.op = P::ne; break;
        case Op::land: s.op = P::land; break;
        case Op::lor: s.op = P::lor; break;
        case Op::ternary: s.op = P::select; push(s, 3, 1); return;
        case Op::call: {
            s.op = P::call;
            s.count = static_cast<int>(n.kids.size());
            s.fn = function_id(n.name, n.kids.size());
            if (s.fn < 0 || s.count == 0) {
                p.ok = false;
            }
            push(s, s.count, 1);
            return;
        }
        }
        push(s, 2, 1); // binary
    };
    emit(e.root);
    return p;
}

double run_program(const Program& p, const std::vector<double>& parameters, const double* x, const double* dx,
                   double* derivative)
{
    using P = Program::Op;
    constexpr int kStack = 64;
    double vs[kStack];
    double ds[kStack];
    std::vector<double> heap;
    double* v = vs;
    double* d = ds;
    if (p.depth > kStack) {
        heap.assign(2 * static_cast<std::size_t>(p.depth), 0.0);
        v = heap.data();
        d = heap.data() + p.depth;
    }
    int top = -1;
    for (const auto& s : p.steps) {
        switch (s.op) {
        case P::constant: ++top; v[top] = s.value; d[top] = 0.0; break;
        case P::parameter: ++top; v[top] = parameters[static_cast<std::size_t>(s.index)]; d[top] = 0.0; break;
        case P::unknown:
            ++top;
            v[top] = x[s.index];
            d[top] = dx ? dx[s.index] : 0.0;
            break;
        case P::neg: v[top] = -v[top]; d[top] = -d[top]; break;
        case P::lnot: v[top] = v[top] == 0.0 ? 1.0 : 0.0; d[top] = 0.0; break;
        case P::select: {
            top -= 2;
            const bool c = v[top] != 0.0;
            v[top] = c ? v[top + 1] : v[top + 2];
            d[top] = c ? d[top + 1] : d[top + 2];
            break;
        }
        case P::call:
            top -= s.count - 1;
            apply_dual(s.fn, v + top, d + top, s.count);
            break;
        default: {
            --top;
            const double a = v[top];
            const double b = v[top + 1];
            const double da = d[top];
            const double db = d[top + 1];
            double r = 0.0;
            double dr = 0.0;
            switch (s.op) {
            case P::add: r = a + b; dr = da + db; break;
            case P::sub: r = a - b; dr = da - db; break;
            case P::mul: r = a * b; dr = da * b + a * db; break;
            case P::div: r = a / b; dr = (da * b - a * db) / (b * b); break;
            case P::pow:
                r = std::pow(a, b);
                dr = (b != 0.0 ? b * std::pow(a, b - 1.0) * da : 0.0) + (a > 0.0 && db != 0.0 ? r * std::log(a) * db : 0.0);
                break;
            case P::lt: r = a < b ? 1.0 : 0.0; break;
            case P::gt: r = a > b ? 1.0 : 0.0; break;
            case P::le: r = a <= b ? 1.0 : 0.0; break;
            case P::ge: r = a >= b ? 1.0 : 0.0; break;
            case P::eq: r = a == b ? 1.0 : 0.0; break;
            case P::ne: r = a != b ? 1.0 : 0.0; break;
            case P::land: r = (a != 0.0 && b != 0.0) ? 1.0 : 0.0; break;
            case P::lor: r = (a != 0.0 || b != 0.0) ? 1.0 : 0.0; break;
            default: break;
            }
            v[top] = r;
            d[top] = dr;
            break;
        }
        }
    }
    if (derivative) {
        *derivative = top >= 0 ? d[top] : 0.0;
    }
    return top >= 0 ? v[top] : 0.0;
}

double evaluate(const Expression& e, const std::vector<double>& parameters, const double* x,
                const ClassifyOptions& options)
{
    return eval_node(e, e.root, parameters, x, options.tanh_ramp);
}

} // namespace simnodus::analog
