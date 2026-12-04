// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/transistor.hpp"

#include <algorithm>
#include <cmath>

namespace simnodus::analog {

namespace {

constexpr double kVt = 1.380649e-23 * 300.15 / 1.602176634e-19; // 27 degrees C, as ngspice
constexpr double kE = 2.718281828459045;
constexpr double kFar = 1e3; // the far knots, this far outside the tabulated range (V)

// Sorted, each knot at least `gap` above the previous one.
std::vector<double> ascending(std::vector<double> k, double gap)
{
    std::sort(k.begin(), k.end());
    std::vector<double> out;
    for (const double v : k) {
        if (std::isfinite(v) && (out.empty() || v - out.back() >= gap)) {
            out.push_back(v);
        }
    }
    return out;
}

double parameter(const std::map<std::string, double>& values, const char* key, double fallback)
{
    const auto it = values.find(key);
    return it == values.end() ? fallback : it->second;
}

// ngspice's junction current: the exponential, and below -3 n Vt a smooth
// approach to -Is.
double junction(double saturation, double v, double nvt)
{
    if (v >= -3.0 * nvt) {
        return saturation * (std::exp(v / nvt) - 1.0);
    }
    double arg = 3.0 * nvt / (v * kE);
    arg = arg * arg * arg;
    return -saturation * (1.0 + arg);
}

} // namespace

// --- mesh ----------------------------------------------------------------------

int Mesh::locate(double u_value, double w_value) const
{
    auto cell = [](const std::vector<double>& k, double v) {
        const auto it = std::upper_bound(k.begin(), k.end(), v);
        const int i = static_cast<int>(it - k.begin()) - 1;
        return std::clamp(i, 0, static_cast<int>(k.size()) - 2);
    };
    const int i = cell(u, u_value);
    const int j = cell(w, w_value);
    const auto ui = static_cast<std::size_t>(i);
    const auto wj = static_cast<std::size_t>(j);
    const double s = (u_value - u[ui]) / (u[ui + 1] - u[ui]);
    const double r = (w_value - w[wj]) / (w[wj + 1] - w[wj]);
    const int cw = static_cast<int>(w.size()) - 1;
    return 2 * (i * cw + j) + (s >= r ? 0 : 1);
}

double Mesh::value(int triangle, int current, double u_value, double w_value) const
{
    const double* p = plane(triangle, current);
    return p[0] * u_value + p[1] * w_value + p[2];
}

Mesh make_mesh(const std::vector<double>& u_in, const std::vector<double>& w_in, int currents,
               const std::vector<double>& values)
{
    Mesh m;
    m.currents = currents;
    m.u.push_back(u_in.front() - kFar);
    m.u.insert(m.u.end(), u_in.begin(), u_in.end());
    m.u.push_back(u_in.back() + kFar);
    m.w.push_back(w_in.front() - kFar);
    m.w.insert(m.w.end(), w_in.begin(), w_in.end());
    m.w.push_back(w_in.back() + kFar);
    const std::size_t nu = m.u.size();
    const std::size_t nw = m.w.size();
    const auto nc = static_cast<std::size_t>(currents);
    std::vector<double> f(nu * nw * nc, 0.0);
    auto at = [&](std::size_t i, std::size_t j, std::size_t k) -> double& { return f[(i * nw + j) * nc + k]; };
    for (std::size_t i = 0; i < u_in.size(); ++i) {
        for (std::size_t j = 0; j < w_in.size(); ++j) {
            for (std::size_t k = 0; k < nc; ++k) {
                at(i + 1, j + 1, k) = values[(i * w_in.size() + j) * nc + k];
            }
        }
    }
    const auto& u = m.u;
    const auto& w = m.w;
    // The far knots: the table continued with one slope per current and
    // side, the mean of the outer segments' slopes. A slope of its own per
    // row would make the far cells' triangles (slivers a thousand volts
    // long) differ in their other gradient by a thousand volts times the
    // rows' difference in slope: huge and of either sign, so a transistor
    // driven past its table would have no consistent mode, or two. With one
    // slope both triangles of a far cell have the gradients of the table's
    // edge.
    for (std::size_t k = 0; k < nc; ++k) {
        double lo = 0.0;
        double hi = 0.0;
        for (std::size_t j = 1; j + 1 < nw; ++j) {
            lo += (at(2, j, k) - at(1, j, k)) / (u[2] - u[1]);
            hi += (at(nu - 2, j, k) - at(nu - 3, j, k)) / (u[nu - 2] - u[nu - 3]);
        }
        lo /= static_cast<double>(nw - 2);
        hi /= static_cast<double>(nw - 2);
        for (std::size_t j = 1; j + 1 < nw; ++j) {
            at(0, j, k) = at(1, j, k) - lo * (u[1] - u[0]);
            at(nu - 1, j, k) = at(nu - 2, j, k) + hi * (u[nu - 1] - u[nu - 2]);
        }
    }
    for (std::size_t k = 0; k < nc; ++k) {
        double lo = 0.0;
        double hi = 0.0;
        for (std::size_t i = 1; i + 1 < nu; ++i) {
            lo += (at(i, 2, k) - at(i, 1, k)) / (w[2] - w[1]);
            hi += (at(i, nw - 2, k) - at(i, nw - 3, k)) / (w[nw - 2] - w[nw - 3]);
        }
        lo /= static_cast<double>(nu - 2);
        hi /= static_cast<double>(nu - 2);
        for (std::size_t i = 0; i < nu; ++i) {
            at(i, 0, k) = at(i, 1, k) - lo * (w[1] - w[0]);
            at(i, nw - 1, k) = at(i, nw - 2, k) + hi * (w[nw - 1] - w[nw - 2]);
        }
    }

    const int cu = static_cast<int>(nu) - 1;
    const int cw = static_cast<int>(nw) - 1;
    auto index = [&](int i, int j, int upper) { return 2 * (i * cw + j) + upper; };
    m.triangles.resize(static_cast<std::size_t>(2 * cu * cw));
    m.coef.resize(m.triangles.size() * nc * 3);
    auto edge = [](Mesh::Triangle& t, double a, double b, double c, int next) {
        const double n = std::hypot(a, b);
        t.edges[static_cast<std::size_t>(t.edge_count++)] = {a / n, b / n, c / n, next};
    };
    for (int i = 0; i < cu; ++i) {
        for (int j = 0; j < cw; ++j) {
            const auto ii = static_cast<std::size_t>(i);
            const auto jj = static_cast<std::size_t>(j);
            const double du = u[ii + 1] - u[ii];
            const double dw = w[jj + 1] - w[jj];
            const int lower = index(i, j, 0);
            const int upper = index(i, j, 1);
            for (std::size_t k = 0; k < nc; ++k) {
                // Lower: (i, j), (i+1, j), (i+1, j+1).
                {
                    const double gu = (at(ii + 1, jj, k) - at(ii, jj, k)) / du;
                    const double gw = (at(ii + 1, jj + 1, k) - at(ii + 1, jj, k)) / dw;
                    double* p = &m.coef[(static_cast<std::size_t>(lower) * nc + k) * 3];
                    p[0] = gu;
                    p[1] = gw;
                    p[2] = at(ii, jj, k) - gu * u[ii] - gw * w[jj];
                }
                // Upper: (i, j), (i+1, j+1), (i, j+1).
                {
                    const double gw = (at(ii, jj + 1, k) - at(ii, jj, k)) / dw;
                    const double gu = (at(ii + 1, jj + 1, k) - at(ii, jj + 1, k)) / du;
                    double* p = &m.coef[(static_cast<std::size_t>(upper) * nc + k) * 3];
                    p[0] = gu;
                    p[1] = gw;
                    p[2] = at(ii, jj, k) - gu * u[ii] - gw * w[jj];
                }
            }
            auto& lt = m.triangles[static_cast<std::size_t>(lower)];
            if (j > 0) {
                edge(lt, 0.0, 1.0, -w[jj], index(i, j - 1, 1)); // w >= w_j
            }
            if (i + 1 < cu) {
                edge(lt, -1.0, 0.0, u[ii + 1], index(i + 1, j, 1)); // u <= u_i+1
            }
            edge(lt, 1.0 / du, -1.0 / dw, -u[ii] / du + w[jj] / dw, upper); // below the diagonal
            auto& ut = m.triangles[static_cast<std::size_t>(upper)];
            if (i > 0) {
                edge(ut, 1.0, 0.0, -u[ii], index(i - 1, j, 0)); // u >= u_i
            }
            if (j + 1 < cw) {
                edge(ut, 0.0, -1.0, w[jj + 1], index(i, j + 1, 0)); // w <= w_j+1
            }
            edge(ut, -1.0 / du, 1.0 / dw, u[ii] / du - w[jj] / dw, lower); // above the diagonal
        }
    }
    return m;
}

// --- bipolar transistor --------------------------------------------------------

BjtParams bjt_params(const DeckModel& model, double area, double gmin)
{
    BjtParams p;
    const auto& m = model;
    p.type = m.type == "PNP" ? -1 : 1;
    p.is = m.get("is", 1e-16);
    p.bf = m.get("bf", 100.0);
    p.nf = m.get("nf", 1.0);
    p.vaf = m.get("vaf", m.get("va", 0.0));
    p.ikf = m.get("ikf", m.get("ik", 0.0));
    p.ise = m.has("ise") ? m.get("ise", 0.0) : m.get("c2", 0.0) * p.is;
    p.ne = m.get("ne", 1.5);
    p.br = m.get("br", 1.0);
    p.nr = m.get("nr", 1.0);
    p.var = m.get("var", m.get("vb", 0.0));
    p.ikr = m.get("ikr", 0.0);
    p.isc = m.has("isc") ? m.get("isc", 0.0) : m.get("c4", 0.0) * p.is;
    p.nc = m.get("nc", 2.0);
    p.nkf = m.get("nkf", 0.5);
    p.rb = m.get("rb", 0.0);
    p.re = m.get("re", 0.0);
    p.rc = m.get("rc", 0.0);
    p.cje = m.get("cje", 0.0);
    p.cjc = m.get("cjc", 0.0);
    p.cjs = m.get("cjs", m.get("ccs", 0.0));
    p.area = area > 0.0 ? area : 1.0;
    p.gmin = gmin;
    for (const auto& [key, name] : {std::pair{"tf", "TF"}, std::pair{"tr", "TR"}, std::pair{"ptf", "PTF"}}) {
        if (m.get(key, 0.0) != 0.0) {
            p.left_out.emplace_back(name);
        }
    }
    if (m.get("irb", 0.0) > 0.0) {
        p.left_out.push_back("IRB");
    }
    if (m.has("rbm") && m.get("rbm", 0.0) != p.rb) {
        p.left_out.push_back("RBM");
    }
    if (m.has("tnom") && m.get("tnom", 27.0) != 27.0) {
        p.left_out.push_back("TNOM");
    }
    return p;
}

void bjt_currents(const BjtParams& p, double vbe, double vbc, double& ic, double& ib)
{
    const double csat = p.is * p.area;
    const double c2 = p.ise * p.area;
    const double c4 = p.isc * p.area;
    const double oik = p.ikf > 0.0 ? 1.0 / (p.ikf * p.area) : 0.0;
    const double oikr = p.ikr > 0.0 ? 1.0 / (p.ikr * p.area) : 0.0;
    const double cbe = junction(csat, vbe, p.nf * kVt);
    const double cben = (c2 == 0.0 ? 0.0 : junction(c2, vbe, p.ne * kVt)) + p.gmin * vbe;
    const double cbc = junction(csat, vbc, p.nr * kVt);
    const double cbcn = (c4 == 0.0 ? 0.0 : junction(c4, vbc, p.nc * kVt)) + p.gmin * vbc;
    const double inv_f = p.vaf > 0.0 ? 1.0 / p.vaf : 0.0;
    const double inv_r = p.var > 0.0 ? 1.0 / p.var : 0.0;
    const double q1 = 1.0 / (1.0 - inv_f * vbc - inv_r * vbe);
    double qb = q1;
    if (oik != 0.0 || oikr != 0.0) {
        const double q2 = oik * cbe + oikr * cbc;
        const double arg = std::max(0.0, 1.0 + 4.0 * q2);
        double root = 1.0;
        if (arg != 0.0) {
            root = p.nkf == 0.5 ? std::sqrt(arg) : std::pow(arg, p.nkf);
        }
        qb = q1 * (1.0 + root) / 2.0;
    }
    ic = (cbe - cbc) / qb - cbc / p.br - cbcn;
    ib = cbe / p.bf + cben + cbc / p.br + cbcn;
}

Mesh bjt_mesh(const BjtParams& p)
{
    const double csat = p.is * p.area;
    const double top = p.area * std::clamp(p.ikf > 0.0 ? 30.0 * p.ikf : 3.0, 3.0, 100.0);
    // vbe: the reverse junction is nearly flat; forward, a knot at every
    // doubling of the transport current from 1 nA (per unit area).
    std::vector<double> u{-5.0, 0.0};
    for (double i = 1e-9 * p.area; i <= top; i *= 2.0) {
        u.push_back(p.nf * kVt * std::log1p(i / csat));
    }
    // vbc: forward (saturation), a knot every factor of four; reverse, the
    // collector current is linear in vbc (Early effect), and the grid only
    // bounds the interpolation of its product with the vbe exponential.
    std::vector<double> w{0.0};
    for (double i = 1e-9 * p.area; i <= top; i *= 4.0) {
        w.push_back(p.nr * kVt * std::log1p(i / csat));
    }
    if (p.vaf > 0.0) {
        const double step = std::clamp(p.vaf / 10.0, 0.5, 5.0);
        w.push_back(-0.5);
        for (double v = -step; v >= -50.0 - 1e-9; v -= step) {
            w.push_back(v);
        }
    } else {
        for (const double v : {-1.0, -10.0, -50.0}) {
            w.push_back(v);
        }
    }
    u = ascending(u, 1e-4);
    w = ascending(w, 1e-4);
    std::vector<double> values(u.size() * w.size() * 3);
    for (std::size_t i = 0; i < u.size(); ++i) {
        for (std::size_t j = 0; j < w.size(); ++j) {
            double ic = 0.0;
            double ib = 0.0;
            bjt_currents(p, u[i], w[j], ic, ib);
            double* v = &values[(i * w.size() + j) * 3];
            v[0] = p.type * ic;
            v[1] = p.type * ib;
            v[2] = -p.type * (ic + ib);
        }
    }
    return make_mesh(u, w, 3, values);
}

// --- MOSFET --------------------------------------------------------------------

MosParams mos_params(const DeckModel& model, const std::map<std::string, double>& instance, double gmin)
{
    MosParams p;
    const auto& m = model;
    p.type = m.type == "PMOS" ? -1 : 1;
    const auto level = std::lround(m.get("level", 1.0));
    if (level != 1) {
        p.unsupported = "MOSFET LEVEL " + std::to_string(level) + " (the engine models LEVEL 1)";
    }
    const double mult = parameter(instance, "m", 1.0);
    const double width = parameter(instance, "w", 100e-6);
    const double length = parameter(instance, "l", 100e-6);
    const double leff = length - 2.0 * m.get("ld", 0.0);
    double kp = m.get("kp", 2e-5);
    if (!m.has("kp") && m.get("tox", 0.0) > 0.0) {
        kp = m.get("uo", m.get("u0", 600.0)) * 1e-4 * 3.9 * 8.854214871e-12 / m.get("tox", 1e-7);
    }
    p.beta = leff > 0.0 ? kp * width / leff * mult : 0.0;
    if (leff <= 0.0) {
        p.unsupported = "MOSFET with no effective channel length";
    }
    p.vto = m.get("vto", m.get("vt0", 0.0));
    if (!m.has("vto") && !m.has("vt0") && m.has("nsub")) {
        p.unsupported = "MOSFET threshold computed from NSUB";
    }
    p.lambda = m.get("lambda", 0.0);
    p.gamma = m.get("gamma", 0.0);
    const double rsh = m.get("rsh", 0.0);
    p.rd = m.has("rd") ? m.get("rd", 0.0) : rsh * parameter(instance, "nrd", 0.0);
    p.rs = m.has("rs") ? m.get("rs", 0.0) : rsh * parameter(instance, "nrs", 0.0);
    p.rd /= mult;
    p.rs /= mult;
    p.cgs = m.get("cgso", 0.0) * width * mult;
    p.cgd = m.get("cgdo", 0.0) * width * mult;
    p.cgb = m.get("cgbo", 0.0) * leff * mult;
    const double ad = parameter(instance, "ad", 0.0);
    const double as = parameter(instance, "as", 0.0);
    const double pd = parameter(instance, "pd", 0.0);
    const double ps = parameter(instance, "ps", 0.0);
    p.cbd = (m.has("cbd") ? m.get("cbd", 0.0) : m.get("cj", 0.0) * ad + m.get("cjsw", 0.0) * pd) * mult;
    p.cbs = (m.has("cbs") ? m.get("cbs", 0.0) : m.get("cj", 0.0) * as + m.get("cjsw", 0.0) * ps) * mult;
    const double js = m.get("js", 0.0);
    if (js > 0.0 && ad > 0.0 && as > 0.0) {
        p.drain_is = js * ad * mult;
        p.source_is = js * as * mult;
    } else {
        p.drain_is = p.source_is = m.get("is", 1e-14) * mult;
    }
    p.n = m.get("n", 1.0);
    p.gmin = gmin;
    if (m.get("tox", 0.0) > 0.0) {
        p.left_out.push_back("TOX (gate capacitance)");
    }
    if (m.has("tnom") && m.get("tnom", 27.0) != 27.0) {
        p.left_out.push_back("TNOM");
    }
    return p;
}

double mos_current(const MosParams& p, double vgs, double vds)
{
    const double vt = p.type * p.vto;
    auto forward = [&](double vgst, double v) {
        if (vgst <= 0.0) {
            return 0.0;
        }
        const double betap = p.beta * (1.0 + p.lambda * v);
        return vgst <= v ? betap * vgst * vgst * 0.5 : betap * v * (vgst - 0.5 * v);
    };
    if (vds >= 0.0) {
        return forward(vgs - vt, vds);
    }
    return -forward(vgs - vds - vt, -vds); // source and drain exchanged
}

Mesh mos_mesh(const MosParams& p)
{
    const double vt = p.type * p.vto;
    // Gate: geometric steps of overdrive near the threshold (the square law's
    // relative error between two knots is ((r - 1) / (r + 1))^2 of the
    // current for a ratio r, below 2 % here), then 0.25 V to 3 V of
    // overdrive, then 0.5 V; the usual gate drives are knots too, where the
    // on-resistance is exact.
    std::vector<double> u{vt - 5.0, vt - 2.0, vt - 1.0, vt - 0.5, vt};
    for (const double ov : {0.02, 0.03, 0.04, 0.05, 0.065, 0.085, 0.11, 0.14, 0.18, 0.23, 0.3, 0.4, 0.5, 0.65, 0.8}) {
        u.push_back(vt + ov);
    }
    for (double ov = 1.0; vt + ov <= 20.0 + 1e-9; ov += ov < 3.0 - 1e-9 ? 0.25 : 0.5) {
        u.push_back(vt + ov);
    }
    for (const double v : {25.0, 30.0, 40.0, 50.0, 100.0}) {
        if (v > u.back()) {
            u.push_back(v);
        }
    }
    for (const double drive : {1.8, 2.5, 3.3, 5.0, 10.0, 12.0, 15.0}) {
        if (drive <= vt + 0.01) {
            continue;
        }
        std::erase_if(u, [&](double v) { return v > vt + 1e-9 && std::fabs(v - drive) < 0.02; });
        u.push_back(drive);
    }
    // Drain: fine near zero (the on-resistance), every 0.25 to 0.5 V over
    // the knee of the usual overdrives, coarser above (the channel-length
    // modulation is linear in Vds); the same in reverse.
    std::vector<double> w{0.0};
    for (const double v : {0.01, 0.02, 0.05, 0.1, 0.2, 0.35, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 3.5, 4.0,
                           5.0, 6.0, 7.0, 8.0, 10.0, 12.0, 15.0, 20.0, 30.0, 50.0, 100.0}) {
        w.push_back(v);
        w.push_back(-v);
    }
    u = ascending(u, 1e-6);
    w = ascending(w, 1e-6);
    std::vector<double> values(u.size() * w.size() * 2);
    for (std::size_t i = 0; i < u.size(); ++i) {
        for (std::size_t j = 0; j < w.size(); ++j) {
            const double id = p.type * mos_current(p, u[i], w[j]);
            double* v = &values[(i * w.size() + j) * 2];
            v[0] = id;
            v[1] = -id;
        }
    }
    return make_mesh(u, w, 2, values);
}

} // namespace simnodus::analog
