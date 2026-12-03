// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 phase 3 (SN-314): the trajectory Newton of scanspice.py in C++. See
// trajectory.hpp for the equations. The device models are the prototype's:
// the exponential diode with a linear extension above 40 n Vt, level-1
// MOSFETs, the smoothed Chua diode and time-controlled switches.
#include "trajectory.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace simnodus::trajectory {

namespace {

using Clock = std::chrono::steady_clock;

double seconds(Clock::time_point from, Clock::time_point to)
{
    return std::chrono::duration<double>(to - from).count();
}

bool is_ground(const std::string& name)
{
    return name == "0" || name == "gnd" || name == "GND";
}

// SPICE3 / ngspice junction limiting, as the prototype's pnjlim.
void pnjlim(double vnew, double vold, double vt, double vcrit, double& out, bool& limited)
{
    const bool big = vnew > vcrit && std::abs(vnew - vold) > 2.0 * vt;
    if (big) {
        if (vold > 0) {
            const double arg = 1.0 + (vnew - vold) / vt;
            out = arg > 0 ? vold + vt * std::log(std::max(arg, 1e-300)) : vcrit;
        } else {
            out = vt * std::log(std::max(vnew / vt, 1e-300));
        }
        limited = true;
        return;
    }
    const double argn = vold > 0 ? -vold - 1.0 : 2.0 * vold - 1.0;
    if (vnew < 0 && vnew < argn) {
        out = argn;
        limited = true;
        return;
    }
    out = vnew;
    limited = false;
}

void diode_ig(double v, double is, double nvt, double gmin, double& i, double& g)
{
    const double vmax = 40.0 * nvt;
    const double e = std::exp(std::min(v, vmax) / nvt);
    i = is * (e - 1.0) + gmin * v;
    g = is * e / nvt + gmin;
    if (v > vmax) {
        i += is * e / nvt * (v - vmax);
    }
}

// Shichman-Hodges (level 1), vds >= 0.
void level1(double vgs, double vds, double beta, double vt, double lambda, double gmin, double& id, double& gm,
    double& gds)
{
    const double vov = vgs - vt;
    const double f = 1.0 + lambda * vds;
    id = 0.0;
    gm = 0.0;
    gds = 0.0;
    if (vov > 0) {
        if (vds >= vov) {
            id = 0.5 * beta * vov * vov * f;
            gm = beta * vov * f;
            gds = 0.5 * beta * vov * vov * lambda;
        } else {
            id = beta * (vov * vds - 0.5 * vds * vds) * f;
            gm = beta * vds * f;
            gds = beta * (vov - vds) * f + beta * (vov * vds - 0.5 * vds * vds) * lambda;
        }
    }
    id += gmin * vds;
    gds += gmin;
}

// Drain-to-source current and its derivatives with respect to vd, vg, vs.
void mos_eval(double vd, double vg, double vs, const Compiled::Mos& m, double gmin, double& id, double& dd, double& dg,
    double& ds)
{
    const double p = m.polarity;
    const double vd_ = p * vd;
    const double vg_ = p * vg;
    const double vs_ = p * vs;
    const double vds = vd_ - vs_;
    const bool reverse = vds < 0;
    double i = 0;
    double gm = 0;
    double gds = 0;
    level1(reverse ? vg_ - vd_ : vg_ - vs_, std::abs(vds), m.beta, m.vt, m.lambda, gmin, i, gm, gds);
    id = p * (reverse ? -i : i);
    dd = reverse ? gm + gds : gds;
    dg = reverse ? -gm : gm;
    ds = reverse ? -gds : -gm - gds;
}

void chua_ig(double v, const Compiled::Chua& c, double& i, double& g)
{
    const double sp = std::sqrt((v + c.e) * (v + c.e) + c.eps * c.eps);
    const double sm = std::sqrt((v - c.e) * (v - c.e) + c.eps * c.eps);
    i = c.gb * v + 0.5 * (c.ga - c.gb) * (sp - sm);
    g = c.gb + 0.5 * (c.ga - c.gb) * ((v + c.e) / sp - (v - c.e) / sm);
}

double at(const double* x, int i)
{
    return i >= 0 ? x[i] : 0.0;
}

// y = P^T x.
void project(const Compiled& c, const double* x, double* y)
{
    for (int k = 0; k < c.r; ++k) {
        y[k] = at(x, c.pa[static_cast<std::size_t>(k)]) - at(x, c.pb[static_cast<std::size_t>(k)]);
    }
}

// M += coef P S P^T.
template <typename T>
void add_psp(const Compiled& c, const double* S, double coef, T* M)
{
    const int n = c.n;
    for (int k = 0; k < c.r; ++k) {
        const int a = c.pa[static_cast<std::size_t>(k)];
        const int b = c.pb[static_cast<std::size_t>(k)];
        const double v = coef * S[k];
        if (a >= 0) {
            M[a * n + a] += static_cast<T>(v);
        }
        if (b >= 0) {
            M[b * n + b] += static_cast<T>(v);
        }
        if (a >= 0 && b >= 0) {
            M[a * n + b] -= static_cast<T>(v);
            M[b * n + a] -= static_cast<T>(v);
        }
    }
}

// Dense LU with partial pivoting, in place (small n).
template <typename T>
void lu_factor(T* a, int n, int* piv)
{
    for (int k = 0; k < n; ++k) {
        int p = k;
        T best = std::abs(a[k * n + k]);
        for (int i = k + 1; i < n; ++i) {
            const T v = std::abs(a[i * n + k]);
            if (v > best) {
                best = v;
                p = i;
            }
        }
        piv[k] = p;
        if (p != k) {
            for (int j = 0; j < n; ++j) {
                std::swap(a[k * n + j], a[p * n + j]);
            }
        }
        const T pivot = a[k * n + k];
        for (int i = k + 1; i < n; ++i) {
            const T f = a[i * n + k] / pivot;
            a[i * n + k] = f;
            if (f != T(0)) {
                for (int j = k + 1; j < n; ++j) {
                    a[i * n + j] -= f * a[k * n + j];
                }
            }
        }
    }
}

template <typename T>
void lu_solve(const T* lu, int n, const int* piv, T* b)
{
    for (int k = 0; k < n; ++k) {
        if (piv[k] != k) {
            std::swap(b[k], b[piv[k]]);
        }
    }
    for (int i = 0; i < n; ++i) {
        T s = b[i];
        for (int j = 0; j < i; ++j) {
            s -= lu[i * n + j] * b[j];
        }
        b[i] = s;
    }
    for (int i = n - 1; i >= 0; --i) {
        T s = b[i];
        for (int j = i + 1; j < n; ++j) {
            s -= lu[i * n + j] * b[j];
        }
        b[i] = s / lu[i * n + i];
    }
}

const double* instance_A(const Compiled& c, const Instances& in, std::size_t b)
{
    const auto nn = static_cast<std::size_t>(c.n) * static_cast<std::size_t>(c.n);
    return in.A.empty() ? c.A.data() : in.A.data() + b * nn;
}

const double* instance_S(const Compiled& c, const Instances& in, std::size_t b)
{
    return in.S.empty() ? c.S.data() : in.S.data() + b * static_cast<std::size_t>(c.r);
}

void check_instances(const Compiled& c, const Instances& in)
{
    const auto n = static_cast<std::size_t>(c.n);
    if (in.count == 0 || in.x0.size() != in.count * n) {
        throw std::invalid_argument("instances: x0 must hold count x n values");
    }
    if (!in.S.empty() && in.S.size() != in.count * static_cast<std::size_t>(c.r)) {
        throw std::invalid_argument("instances: S must hold count x r values");
    }
    if (!in.A.empty() && in.A.size() != in.count * n * n) {
        throw std::invalid_argument("instances: A must hold count x n x n values");
    }
}

// Newton over the trajectory; T is the type of the linear algebra (the
// Jacobian, the LU, D^-1 [P | R] and the scan), the state is FP64.
template <typename T>
class Newton {
public:
    Newton(const Compiled& c, const Grid& grid, const Instances& in, const Options& o)
        : c_(c), grid_(grid), in_(in), o_(o), n_(c.n), r_(c.r), bdf2_(grid.method == Method::bdf2),
          m_(bdf2_ ? 2 * c.r : c.r), N_(grid.steps()), B_(in.count), samples_(sample(c, grid.t))
    {
        check_instances(c, in);
        const unsigned workers = o.scan == Scan::parallel && o.pool != nullptr ? o.pool->size() : 1;
        std::size_t per_instance = 1;
        if (workers > 1) {
            const std::size_t target = 4 * static_cast<std::size_t>(workers);
            per_instance = std::clamp<std::size_t>((target + B_ - 1) / B_, 1, std::max<std::size_t>(1, N_ / 64));
        }
        const std::size_t length = (N_ + per_instance - 1) / per_instance;
        for (std::size_t b = 0; b < B_; ++b) {
            for (std::size_t i0 = 0; i0 < N_; i0 += length) {
                blocks_.push_back({b, i0, std::min(N_, i0 + length), i0 == 0});
            }
        }
        chunk_ = std::clamp<std::size_t>(262144 / static_cast<std::size_t>(n_ * n_), 8, 2048);
        const auto nb = blocks_.size();
        const auto m = static_cast<std::size_t>(m_);
        const auto n = static_cast<std::size_t>(n_);
        const auto r = static_cast<std::size_t>(r_);
        X_.resize(B_ * (N_ + 1) * n);
        YP_.resize(B_ * N_ * n * r);
        YR_.resize(B_ * N_ * n);
        M_.resize(B_ * N_ * m * m);
        cv_.resize(B_ * N_ * m);
        Wp_.resize(B_ * N_ * m);
        qd_end_.resize(nb * r);
        qd_prod_.resize(nb);
        qd_in_.resize(nb * r);
        agg_M_.resize(nb * m * m);
        agg_c_.resize(nb * m);
        w_in_.resize(nb * m);
        ratio_.resize(nb);
        bad_.resize(nb);
        scratch_.resize(workers);
        for (auto& s : scratch_) {
            s.J.resize(chunk_ * n * n);
            s.R.resize(chunk_ * n);
            s.F.resize(n);
            s.D.resize(n * n);
            s.piv.resize(n);
            s.col.resize(n);
            s.y.resize(r);
            s.y1.resize(r);
            s.y2.resize(r);
            s.q.resize(r);
            s.tmpM.resize(m * m);
            s.tmpc.resize(m);
            s.v.resize(r);
        }
    }

    Result run(const std::vector<double>* X_init)
    {
        const auto t0 = Clock::now();
        const auto n = static_cast<std::size_t>(n_);
        for (std::size_t b = 0; b < B_; ++b) {
            const double* x0 = in_.x0.data() + b * n;
            std::copy(x0, x0 + n, &X_[b * (N_ + 1) * n]);
            for (std::size_t p = 1; p <= N_; ++p) {
                double* x = &X_[(b * (N_ + 1) + p) * n];
                if (X_init != nullptr) {
                    const double* g = X_init->data() + (b * N_ + (p - 1)) * n;
                    std::copy(g, g + n, x);
                } else {
                    std::copy(x0, x0 + n, x);
                }
            }
        }
        Result result;
        result.points = N_ + 1;
        result.n = n_;
        for (int it = 1; it <= o_.max_it; ++it) {
            result.iterations = it;
            if (!bdf2_ && per_instance_blocks() > 1) {
                for_blocks([&](std::size_t k, unsigned w) { qd_aggregate(k, w); });
                qd_carry();
            }
            for_blocks([&](std::size_t k, unsigned w) { linearize(k, w); });
            if (std::any_of(bad_.begin(), bad_.end(), [](char b) { return b != 0; })) {
                result.diverged = true;
                break;
            }
            if (per_instance_blocks() > 1) {
                const auto ts = Clock::now();
                scan_carry();
                scratch_[0].timings.scan += seconds(ts, Clock::now());
            }
            for_blocks([&](std::size_t k, unsigned w) { correct(k, w); });
            double ratio = 0.0;
            for (const double v : ratio_) {
                ratio = std::isnan(v) || std::isnan(ratio) ? std::numeric_limits<double>::quiet_NaN() : std::max(ratio, v);
            }
            result.ratios.push_back(ratio);
            if (!std::isfinite(ratio)) {
                result.diverged = true;
                break;
            }
            if (ratio <= 1.0) {
                result.converged = true;
                break;
            }
        }
        for (const auto& s : scratch_) {
            result.timings.evaluation += s.timings.evaluation;
            result.timings.lu += s.timings.lu;
            result.timings.scan += s.timings.scan;
            result.timings.back_substitution += s.timings.back_substitution;
        }
        result.timings.wall = seconds(t0, Clock::now());
        result.X = std::move(X_);
        return result;
    }

private:
    struct Block {
        std::size_t b;
        std::size_t i0;
        std::size_t i1;
        bool first;
    };
    struct Scratch {
        std::vector<double> J, R, F;
        std::vector<T> D;
        std::vector<int> piv;
        std::vector<T> col;
        std::vector<double> y, y1, y2, q;
        std::vector<T> tmpM, tmpc, v;
        Timings timings;
    };

    std::size_t per_instance_blocks() const { return blocks_.size() / B_; }

    template <typename F>
    void for_blocks(F&& f)
    {
        if (o_.scan == Scan::parallel && o_.pool != nullptr && blocks_.size() > 1) {
            o_.pool->run(blocks_.size(), [&](std::size_t k, unsigned w) { f(k, w); });
        } else {
            for (std::size_t k = 0; k < blocks_.size(); ++k) {
                f(k, 0);
            }
        }
    }

    const double* x_at(std::size_t b, std::size_t p) const { return &X_[(b * (N_ + 1) + p) * static_cast<std::size_t>(n_)]; }

    // Trapezoidal qd over a block from zero: its end value and the product
    // of the -beta's (qd_n = -beta_n qd_{n-1} + alpha_n S dy_n).
    void qd_aggregate(std::size_t k, unsigned w)
    {
        const auto ts = Clock::now();
        auto& s = scratch_[w];
        const Block& blk = blocks_[k];
        const double* S = instance_S(c_, in_, blk.b);
        std::fill(s.q.begin(), s.q.end(), 0.0);
        double prod = 1.0;
        project(c_, x_at(blk.b, blk.i0), s.y1.data());
        for (std::size_t i = blk.i0; i < blk.i1; ++i) {
            project(c_, x_at(blk.b, i + 1), s.y.data());
            const double a = grid_.alpha[i];
            const double be = grid_.beta[i];
            for (int j = 0; j < r_; ++j) {
                s.q[j] = a * S[j] * (s.y[j] - s.y1[j]) - be * s.q[j];
            }
            prod *= -be;
            std::swap(s.y, s.y1);
        }
        std::copy(s.q.begin(), s.q.end(), &qd_end_[k * static_cast<std::size_t>(r_)]);
        qd_prod_[k] = prod;
        s.timings.evaluation += seconds(ts, Clock::now());
    }

    void qd_carry()
    {
        const auto ts = Clock::now();
        const auto r = static_cast<std::size_t>(r_);
        for (std::size_t k = 0; k < blocks_.size(); ++k) {
            double* in = &qd_in_[k * r];
            if (blocks_[k].first) {
                std::fill(in, in + r, 0.0);
            } else {
                const double* prev = &qd_in_[(k - 1) * r];
                for (std::size_t j = 0; j < r; ++j) {
                    in[j] = qd_prod_[k - 1] * prev[j] + qd_end_[(k - 1) * r + j];
                }
            }
        }
        scratch_[0].timings.evaluation += seconds(ts, Clock::now());
    }

    // Residual, Jacobian, LU, D^-1 [P | R], M and c for every point of a
    // block, and the block's composition when blocks are carried.
    void linearize(std::size_t k, unsigned w)
    {
        auto& s = scratch_[w];
        const Block& blk = blocks_[k];
        const std::size_t b = blk.b;
        const double* A = instance_A(c_, in_, b);
        const double* S = instance_S(c_, in_, b);
        const auto n = static_cast<std::size_t>(n_);
        const auto r = static_cast<std::size_t>(r_);
        const auto m = static_cast<std::size_t>(m_);
        const std::size_t nsrc = c_.sources.size();
        const std::size_t nsw = c_.switches.size();
        const bool carried = per_instance_blocks() > 1;
        bad_[k] = 0;
        if (!bdf2_) {
            if (carried) {
                std::copy(&qd_in_[k * r], &qd_in_[k * r] + r, s.q.begin());
            } else {
                std::fill(s.q.begin(), s.q.end(), 0.0);
            }
            project(c_, x_at(b, blk.i0), s.y1.data());
        }
        T* aggM = &agg_M_[k * m * m];
        T* aggc = &agg_c_[k * m];
        if (carried) {
            std::fill(aggM, aggM + m * m, T(0));
            for (std::size_t j = 0; j < m; ++j) {
                aggM[j * m + j] = T(1);
            }
            std::fill(aggc, aggc + m, T(0));
        }
        for (std::size_t cs = blk.i0; cs < blk.i1; cs += chunk_) {
            const std::size_t ce = std::min(blk.i1, cs + chunk_);
            // Evaluation: f, J and R_n = f + P qd_n.
            auto ts = Clock::now();
            for (std::size_t i = cs; i < ce; ++i) {
                const std::size_t p = i + 1;
                const double* x = x_at(b, p);
                double* J = &s.J[(i - cs) * n * n];
                double* R = &s.R[(i - cs) * n];
                evaluate(c_, A, x, samples_.u.data() + p * nsrc, samples_.g.data() + p * nsw, o_.gshunt, R, J);
                project(c_, x, s.y.data());
                if (bdf2_) {
                    project(c_, x_at(b, p - 1), s.y1.data());
                    project(c_, x_at(b, p >= 2 ? p - 2 : 0), s.y2.data());
                    for (std::size_t j = 0; j < r; ++j) {
                        s.q[j] = S[j] * (grid_.a0[i] * s.y[j] + grid_.a1[i] * s.y1[j] + grid_.a2[i] * s.y2[j]);
                    }
                } else {
                    for (std::size_t j = 0; j < r; ++j) {
                        s.q[j] = grid_.alpha[i] * S[j] * (s.y[j] - s.y1[j]) - grid_.beta[i] * s.q[j];
                    }
                    std::swap(s.y, s.y1);
                }
                for (std::size_t j = 0; j < r; ++j) {
                    const int pa = c_.pa[j];
                    const int pb = c_.pb[j];
                    if (pa >= 0) {
                        R[pa] += s.q[j];
                    }
                    if (pb >= 0) {
                        R[pb] -= s.q[j];
                    }
                }
                for (std::size_t j = 0; j < n; ++j) {
                    if (!std::isfinite(R[j])) {
                        bad_[k] = 1;
                    }
                }
            }
            auto te = Clock::now();
            s.timings.evaluation += seconds(ts, te);
            // LU: D_n = J_n + coef P S P^T, then D^-1 P and D^-1 R.
            ts = te;
            for (std::size_t i = cs; i < ce; ++i) {
                const double* J = &s.J[(i - cs) * n * n];
                const double* R = &s.R[(i - cs) * n];
                for (std::size_t j = 0; j < n * n; ++j) {
                    s.D[j] = static_cast<T>(J[j]);
                }
                add_psp(c_, S, bdf2_ ? grid_.a0[i] : grid_.alpha[i], s.D.data());
                lu_factor(s.D.data(), n_, s.piv.data());
                T* YP = &YP_[(b * N_ + i) * n * r];
                T* YR = &YR_[(b * N_ + i) * n];
                for (std::size_t q = 0; q < r; ++q) {
                    std::fill(s.col.begin(), s.col.end(), T(0));
                    if (c_.pa[q] >= 0) {
                        s.col[static_cast<std::size_t>(c_.pa[q])] += T(1);
                    }
                    if (c_.pb[q] >= 0) {
                        s.col[static_cast<std::size_t>(c_.pb[q])] -= T(1);
                    }
                    lu_solve(s.D.data(), n_, s.piv.data(), s.col.data());
                    for (std::size_t j = 0; j < n; ++j) {
                        YP[j * r + q] = s.col[j];
                    }
                }
                for (std::size_t j = 0; j < n; ++j) {
                    YR[j] = static_cast<T>(R[j]);
                }
                lu_solve(s.D.data(), n_, s.piv.data(), YR);
            }
            te = Clock::now();
            s.timings.lu += seconds(ts, te);
            // Scan: M_n, c_n and the block's composition.
            ts = te;
            for (std::size_t i = cs; i < ce; ++i) {
                build_affine(b, i, S);
                if (carried) {
                    const T* M = &M_[(b * N_ + i) * m * m];
                    const T* cvec = &cv_[(b * N_ + i) * m];
                    // agg = M o agg
                    for (std::size_t a = 0; a < m; ++a) {
                        for (std::size_t j = 0; j < m; ++j) {
                            T sum = 0;
                            for (std::size_t q = 0; q < m; ++q) {
                                sum += M[a * m + q] * aggM[q * m + j];
                            }
                            s.tmpM[a * m + j] = sum;
                        }
                        T sum = cvec[a];
                        for (std::size_t q = 0; q < m; ++q) {
                            sum += M[a * m + q] * aggc[q];
                        }
                        s.tmpc[a] = sum;
                    }
                    std::copy(s.tmpM.begin(), s.tmpM.end(), aggM);
                    std::copy(s.tmpc.begin(), s.tmpc.end(), aggc);
                }
            }
            s.timings.scan += seconds(ts, Clock::now());
        }
    }

    // M_n and c_n of point i from D^-1 P and D^-1 R.
    void build_affine(std::size_t b, std::size_t i, const double* S)
    {
        const auto n = static_cast<std::size_t>(n_);
        const auto r = static_cast<std::size_t>(r_);
        const auto m = static_cast<std::size_t>(m_);
        const T* YP = &YP_[(b * N_ + i) * n * r];
        const T* YR = &YR_[(b * N_ + i) * n];
        T* M = &M_[(b * N_ + i) * m * m];
        T* cvec = &cv_[(b * N_ + i) * m];
        auto zp = [&](std::size_t row, std::size_t q) {
            const int pa = c_.pa[row];
            const int pb = c_.pb[row];
            return (pa >= 0 ? YP[static_cast<std::size_t>(pa) * r + q] : T(0))
                - (pb >= 0 ? YP[static_cast<std::size_t>(pb) * r + q] : T(0));
        };
        auto z = [&](std::size_t row) {
            const int pa = c_.pa[row];
            const int pb = c_.pb[row];
            return (pa >= 0 ? YR[pa] : T(0)) - (pb >= 0 ? YR[pb] : T(0));
        };
        if (!bdf2_) {
            const bool last = i + 1 == N_;
            const double a_next = last ? 0.0 : grid_.alpha[i + 1];
            const double b_next = last ? 0.0 : grid_.beta[i + 1];
            const auto coef = static_cast<T>(a_next + b_next * grid_.alpha[i]);
            for (std::size_t a = 0; a < r; ++a) {
                const auto sa = static_cast<T>(S[a]);
                for (std::size_t q = 0; q < r; ++q) {
                    M[a * m + q] = coef * (sa * zp(a, q)) - (a == q ? static_cast<T>(b_next) : T(0));
                }
                cvec[a] = -coef * (sa * z(a));
            }
        } else {
            const auto a1 = static_cast<T>(grid_.a1[i]);
            const auto a2 = static_cast<T>(grid_.a2[i]);
            std::fill(M, M + m * m, T(0));
            for (std::size_t a = 0; a < r; ++a) {
                for (std::size_t q = 0; q < r; ++q) {
                    const T zs = zp(a, q) * static_cast<T>(S[q]);
                    M[a * m + q] = -a1 * zs;
                    M[a * m + r + q] = -a2 * zs;
                }
                M[(r + a) * m + a] = T(1);
                cvec[a] = -z(a);
                cvec[r + a] = T(0);
            }
        }
    }

    void scan_carry()
    {
        const auto m = static_cast<std::size_t>(m_);
        for (std::size_t k = 0; k < blocks_.size(); ++k) {
            T* in = &w_in_[k * m];
            if (blocks_[k].first) {
                std::fill(in, in + m, T(0));
                continue;
            }
            const T* prev = &w_in_[(k - 1) * m];
            const T* A = &agg_M_[(k - 1) * m * m];
            const T* cvec = &agg_c_[(k - 1) * m];
            for (std::size_t a = 0; a < m; ++a) {
                T sum = cvec[a];
                for (std::size_t q = 0; q < m; ++q) {
                    sum += A[a * m + q] * prev[q];
                }
                in[a] = sum;
            }
        }
    }

    // Replays the scan from the block's true start, then dx_n, the update
    // and the convergence ratio.
    void correct(std::size_t k, unsigned w)
    {
        auto& s = scratch_[w];
        const Block& blk = blocks_[k];
        const std::size_t b = blk.b;
        const double* S = instance_S(c_, in_, b);
        const auto n = static_cast<std::size_t>(n_);
        const auto r = static_cast<std::size_t>(r_);
        const auto m = static_cast<std::size_t>(m_);
        auto ts = Clock::now();
        T* wv = s.tmpc.data();
        if (per_instance_blocks() > 1) {
            std::copy(&w_in_[k * m], &w_in_[k * m] + m, wv);
        } else {
            std::fill(wv, wv + m, T(0));
        }
        for (std::size_t i = blk.i0; i < blk.i1; ++i) {
            T* wp = &Wp_[(b * N_ + i) * m];
            std::copy(wv, wv + m, wp);
            const T* M = &M_[(b * N_ + i) * m * m];
            const T* cvec = &cv_[(b * N_ + i) * m];
            for (std::size_t a = 0; a < m; ++a) {
                T sum = cvec[a];
                for (std::size_t q = 0; q < m; ++q) {
                    sum += M[a * m + q] * wp[q];
                }
                wv[a] = sum;
            }
        }
        auto te = Clock::now();
        s.timings.scan += seconds(ts, te);
        ts = te;
        double ratio = 0.0;
        for (std::size_t i = blk.i0; i < blk.i1; ++i) {
            const T* wp = &Wp_[(b * N_ + i) * m];
            if (bdf2_) {
                const auto a1 = static_cast<T>(grid_.a1[i]);
                const auto a2 = static_cast<T>(grid_.a2[i]);
                for (std::size_t j = 0; j < r; ++j) {
                    s.v[j] = -(a1 * wp[j] + a2 * wp[r + j]) * static_cast<T>(S[j]);
                }
            } else {
                std::copy(wp, wp + r, s.v.begin());
            }
            const T* YP = &YP_[(b * N_ + i) * n * r];
            const T* YR = &YR_[(b * N_ + i) * n];
            double* x = &X_[(b * (N_ + 1) + i + 1) * n];
            for (std::size_t j = 0; j < n; ++j) {
                T sum = -YR[j];
                for (std::size_t q = 0; q < r; ++q) {
                    sum += YP[j * r + q] * s.v[q];
                }
                const auto d = static_cast<double>(sum);
                const double xo = x[j];
                const double xn = xo + d;
                x[j] = xn;
                const double atol = c_.is_current[j] ? o_.tol.abstol : o_.tol.vntol;
                const double e = std::abs(d) / (o_.tol.reltol * std::max(std::abs(xo), std::abs(xn)) + atol);
                ratio = std::isnan(e) || std::isnan(ratio) ? std::numeric_limits<double>::quiet_NaN() : std::max(ratio, e);
            }
        }
        ratio_[k] = ratio;
        s.timings.back_substitution += seconds(ts, Clock::now());
    }

    const Compiled& c_;
    const Grid& grid_;
    const Instances& in_;
    const Options& o_;
    int n_;
    int r_;
    bool bdf2_;
    int m_;
    std::size_t N_;
    std::size_t B_;
    Samples samples_;
    std::vector<Block> blocks_;
    std::size_t chunk_ = 0;
    std::vector<double> X_;
    std::vector<T> YP_, YR_, M_, cv_, Wp_;
    std::vector<double> qd_end_, qd_prod_, qd_in_;
    std::vector<T> agg_M_, agg_c_, w_in_;
    std::vector<double> ratio_;
    std::vector<char> bad_;
    std::vector<Scratch> scratch_;
};

} // namespace

// ---------------------------------------------------------------------------
// Netlist and compilation

Netlist::Netlist(std::string netlist_name) : name(std::move(netlist_name)) {}

int Netlist::node(const std::string& node_name)
{
    if (is_ground(node_name)) {
        return -1;
    }
    const auto it = index_.find(node_name);
    if (it != index_.end()) {
        return it->second;
    }
    const int k = static_cast<int>(node_names.size());
    index_[node_name] = k;
    node_names.push_back(node_name);
    return k;
}

void Netlist::R(const std::string& n, const std::string& a, const std::string& b, double value)
{
    const int ia = node(a);
    const int ib = node(b);
    resistors.push_back({n, ia, ib, value});
}

void Netlist::C(const std::string& n, const std::string& a, const std::string& b, double value)
{
    const int ia = node(a);
    const int ib = node(b);
    capacitors.push_back({n, ia, ib, value});
}

void Netlist::L(const std::string& n, const std::string& a, const std::string& b, double value)
{
    const int ia = node(a);
    const int ib = node(b);
    inductors.push_back({n, ia, ib, value});
}

void Netlist::V(const std::string& n, const std::string& p, const std::string& m, Wave wave)
{
    const int ip = node(p);
    const int im = node(m);
    sources.push_back({n, ip, im, std::move(wave)});
}

void Netlist::D(const std::string& n, const std::string& a, const std::string& k, double is, double emission)
{
    const int ia = node(a);
    const int ik = node(k);
    diodes.push_back({n, ia, ik, is, emission});
}

void Netlist::SW(const std::string& n, const std::string& a, const std::string& b, Wave ctrl, double ron, double roff)
{
    const int ia = node(a);
    const int ib = node(b);
    switches.push_back({n, ia, ib, std::move(ctrl), ron, roff});
}

void Netlist::NMOS(const std::string& n, const std::string& d, const std::string& g, const std::string& s, double beta,
    double vt, double lambda)
{
    const int id = node(d);
    const int ig = node(g);
    const int is = node(s);
    mosfets.push_back({n, id, ig, is, 1.0, beta, vt, lambda});
}

void Netlist::PMOS(const std::string& n, const std::string& d, const std::string& g, const std::string& s, double beta,
    double vt, double lambda)
{
    const int id = node(d);
    const int ig = node(g);
    const int is = node(s);
    mosfets.push_back({n, id, ig, is, -1.0, beta, std::abs(vt), lambda});
}

void Netlist::CHUA(const std::string& n, const std::string& a, const std::string& b, double ga, double gb, double e,
    double eps)
{
    const int ia = node(a);
    const int ib = node(b);
    chuas.push_back({n, ia, ib, ga, gb, e, eps});
}

double thermal_voltage()
{
    return 1.380649e-23 * 300.15 / 1.602176634e-19;
}

Compiled::Compiled(const Netlist& net, double gmin_value) : gmin(gmin_value)
{
    nn = static_cast<int>(net.node_names.size());
    const int nb = static_cast<int>(net.sources.size() + net.inductors.size());
    n = nn + nb;
    names = net.node_names;
    for (const auto& v : net.sources) {
        names.push_back("I(" + v.name + ")");
    }
    for (const auto& l : net.inductors) {
        names.push_back("I(" + l.name + ")");
    }
    is_current.assign(static_cast<std::size_t>(n), char{0});
    std::fill(is_current.begin() + nn, is_current.end(), char{1});
    A.assign(static_cast<std::size_t>(n) * static_cast<std::size_t>(n), 0.0);
    auto a_at = [&](int i, int j) -> double& {
        return A[static_cast<std::size_t>(i) * static_cast<std::size_t>(n) + static_cast<std::size_t>(j)];
    };
    for (const auto& res : net.resistors) {
        const double g = 1.0 / res.value;
        const int idx[2] = {res.a, res.b};
        const double sg[2] = {1.0, -1.0};
        for (int i = 0; i < 2; ++i) {
            for (int j = 0; j < 2; ++j) {
                if (idx[i] >= 0 && idx[j] >= 0) {
                    a_at(idx[i], idx[j]) += sg[i] * sg[j] * g;
                }
            }
        }
    }
    int k = nn;
    auto branch = [&](int p, int m) {
        if (p >= 0) {
            a_at(p, k) += 1.0;
            a_at(k, p) += 1.0;
        }
        if (m >= 0) {
            a_at(m, k) -= 1.0;
            a_at(k, m) -= 1.0;
        }
    };
    for (const auto& v : net.sources) {
        branch(v.p, v.m);
        sources.push_back({k, v.wave});
        ++k;
    }
    for (const auto& l : net.inductors) {
        branch(l.a, l.b);
        pa.push_back(k);
        pb.push_back(-1);
        S.push_back(-l.value);
        dyn_names.push_back("L:" + l.name);
        ++k;
    }
    for (const auto& cap : net.capacitors) {
        pa.push_back(cap.a);
        pb.push_back(cap.b);
        S.push_back(cap.value);
        dyn_names.push_back("C:" + cap.name);
    }
    r = static_cast<int>(S.size());
    for (const auto& s : net.switches) {
        switches.push_back({s.a, s.b, s.ctrl, s.ron, s.roff});
    }
    const double vt = thermal_voltage();
    for (const auto& d : net.diodes) {
        const double nvt = d.n * vt;
        diodes.push_back({d.a, d.k, d.is, nvt, nvt * std::log(nvt / (std::sqrt(2.0) * std::max(d.is, 1e-300)))});
    }
    for (const auto& m : net.mosfets) {
        mosfets.push_back({m.d, m.g, m.s, m.polarity, m.beta, m.vt, m.lambda});
    }
    for (const auto& ch : net.chuas) {
        chuas.push_back({ch.a, ch.b, ch.ga, ch.gb, ch.e, ch.eps});
    }
}

int Compiled::index(const std::string& name) const
{
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (names[i] == name) {
            return static_cast<int>(i);
        }
    }
    throw std::invalid_argument("no unknown named " + name);
}

int Compiled::dyn_index(const std::string& name) const
{
    for (std::size_t i = 0; i < dyn_names.size(); ++i) {
        if (dyn_names[i] == name) {
            return static_cast<int>(i);
        }
    }
    throw std::invalid_argument("no dynamic element named " + name);
}

Samples sample(const Compiled& c, const std::vector<double>& t)
{
    Samples s;
    s.points = t.size();
    const std::size_t ns = c.sources.size();
    const std::size_t nsw = c.switches.size();
    s.u.resize(s.points * ns);
    s.g.resize(s.points * nsw);
    for (std::size_t i = 0; i < s.points; ++i) {
        for (std::size_t k = 0; k < ns; ++k) {
            s.u[i * ns + k] = c.sources[k].wave(t[i]);
        }
        for (std::size_t j = 0; j < nsw; ++j) {
            const auto& sw = c.switches[j];
            const double v = sw.ctrl(t[i]);
            s.g[i * nsw + j] = v / sw.ron + (1.0 - v) / sw.roff;
        }
    }
    return s;
}

void evaluate(const Compiled& c, const double* A, const double* x, const double* u, const double* g, double gshunt,
    double* F, double* J, const double* vd_old, double* vd_new, bool* limited)
{
    const int n = c.n;
    for (int i = 0; i < n; ++i) {
        double s = 0.0;
        const double* row = A + static_cast<std::ptrdiff_t>(i) * n;
        for (int j = 0; j < n; ++j) {
            s += row[j] * x[j];
        }
        F[i] = s;
    }
    if (J != nullptr) {
        std::copy(A, A + static_cast<std::ptrdiff_t>(n) * n, J);
    }
    for (std::size_t k = 0; k < c.sources.size(); ++k) {
        F[c.sources[k].row] -= u[k];
    }
    auto stamp = [&](int a, int b, double i, double gg) {
        if (a >= 0) {
            F[a] += i;
        }
        if (b >= 0) {
            F[b] -= i;
        }
        if (J != nullptr) {
            if (a >= 0) {
                J[a * n + a] += gg;
            }
            if (b >= 0) {
                J[b * n + b] += gg;
            }
            if (a >= 0 && b >= 0) {
                J[a * n + b] -= gg;
                J[b * n + a] -= gg;
            }
        }
    };
    for (std::size_t j = 0; j < c.switches.size(); ++j) {
        const auto& sw = c.switches[j];
        stamp(sw.a, sw.b, g[j] * (at(x, sw.a) - at(x, sw.b)), g[j]);
    }
    bool any = false;
    for (std::size_t j = 0; j < c.diodes.size(); ++j) {
        const auto& d = c.diodes[j];
        const double vraw = at(x, d.a) - at(x, d.k);
        double vev = vraw;
        if (vd_old != nullptr) {
            bool lim = false;
            pnjlim(vraw, vd_old[j], d.nvt, d.vcrit, vev, lim);
            any = any || lim;
            vd_new[j] = vev;
        }
        double i = 0;
        double gg = 0;
        diode_ig(vev, d.is, d.nvt, c.gmin + gshunt, i, gg);
        stamp(d.a, d.k, i + gg * (vraw - vev), gg);
    }
    for (const auto& m : c.mosfets) {
        double id = 0;
        double dd = 0;
        double dg = 0;
        double ds = 0;
        mos_eval(at(x, m.d), at(x, m.g), at(x, m.s), m, c.gmin + gshunt, id, dd, dg, ds);
        if (m.d >= 0) {
            F[m.d] += id;
        }
        if (m.s >= 0) {
            F[m.s] -= id;
        }
        if (J != nullptr) {
            const int cols[3] = {m.d, m.g, m.s};
            const double der[3] = {dd, dg, ds};
            for (int q = 0; q < 3; ++q) {
                if (cols[q] < 0) {
                    continue;
                }
                if (m.d >= 0) {
                    J[m.d * n + cols[q]] += der[q];
                }
                if (m.s >= 0) {
                    J[m.s * n + cols[q]] -= der[q];
                }
            }
        }
    }
    for (const auto& ch : c.chuas) {
        double i = 0;
        double gg = 0;
        chua_ig(at(x, ch.a) - at(x, ch.b), ch, i, gg);
        stamp(ch.a, ch.b, i, gg);
    }
    if (limited != nullptr) {
        *limited = any;
    }
}

void residual(const Compiled& c, const Grid& grid, const Instances& in, const Samples& samples,
    const std::vector<double>& X, double gshunt, std::vector<double>& R, ThreadPool* pool)
{
    const std::size_t N = grid.steps();
    const std::size_t B = in.count;
    const auto n = static_cast<std::size_t>(c.n);
    const auto r = static_cast<std::size_t>(c.r);
    const bool bdf2 = grid.method == Method::bdf2;
    const std::size_t nsrc = c.sources.size();
    const std::size_t nsw = c.switches.size();
    R.resize(B * N * n);
    const unsigned workers = pool != nullptr ? pool->size() : 1;
    std::size_t per = 1;
    if (workers > 1) {
        per = std::clamp<std::size_t>((4 * workers + B - 1) / B, 1, std::max<std::size_t>(1, N / 256));
    }
    const std::size_t length = (N + per - 1) / per;
    const std::size_t blocks = B * per;
    std::vector<double> prod(blocks, 1.0), end(blocks * r, 0.0), qin(blocks * r, 0.0);
    auto x_at = [&](std::size_t b, std::size_t p) { return &X[(b * (N + 1) + p) * n]; };
    auto run = [&](const std::function<void(std::size_t, unsigned)>& f) {
        if (pool != nullptr && blocks > 1) {
            pool->run(blocks, f);
        } else {
            for (std::size_t k = 0; k < blocks; ++k) {
                f(k, 0);
            }
        }
    };
    if (!bdf2 && per > 1) {
        run([&](std::size_t k, unsigned) {
            const std::size_t b = k / per;
            const std::size_t i0 = (k % per) * length;
            const std::size_t i1 = std::min(N, i0 + length);
            const double* S = instance_S(c, in, b);
            std::vector<double> y(r), y1(r), q(r, 0.0);
            project(c, x_at(b, i0), y1.data());
            for (std::size_t i = i0; i < i1; ++i) {
                project(c, x_at(b, i + 1), y.data());
                for (std::size_t j = 0; j < r; ++j) {
                    q[j] = grid.alpha[i] * S[j] * (y[j] - y1[j]) - grid.beta[i] * q[j];
                }
                prod[k] *= -grid.beta[i];
                std::swap(y, y1);
            }
            std::copy(q.begin(), q.end(), &end[k * r]);
        });
        for (std::size_t k = 0; k < blocks; ++k) {
            if (k % per != 0) {
                for (std::size_t j = 0; j < r; ++j) {
                    qin[k * r + j] = prod[k - 1] * qin[(k - 1) * r + j] + end[(k - 1) * r + j];
                }
            }
        }
    }
    run([&](std::size_t k, unsigned) {
        const std::size_t b = k / per;
        const std::size_t i0 = (k % per) * length;
        const std::size_t i1 = std::min(N, i0 + length);
        const double* A = instance_A(c, in, b);
        const double* S = instance_S(c, in, b);
        std::vector<double> y(r), y1(r), y2(r), q(qin.begin() + static_cast<std::ptrdiff_t>(k * r),
                                                  qin.begin() + static_cast<std::ptrdiff_t>((k + 1) * r));
        if (!bdf2) {
            project(c, x_at(b, i0), y1.data());
        }
        for (std::size_t i = i0; i < i1; ++i) {
            const std::size_t p = i + 1;
            double* Ri = &R[(b * N + i) * n];
            evaluate(c, A, x_at(b, p), samples.u.data() + p * nsrc, samples.g.data() + p * nsw, gshunt, Ri, nullptr);
            project(c, x_at(b, p), y.data());
            if (bdf2) {
                project(c, x_at(b, p - 1), y1.data());
                project(c, x_at(b, p >= 2 ? p - 2 : 0), y2.data());
                for (std::size_t j = 0; j < r; ++j) {
                    q[j] = S[j] * (grid.a0[i] * y[j] + grid.a1[i] * y1[j] + grid.a2[i] * y2[j]);
                }
            } else {
                for (std::size_t j = 0; j < r; ++j) {
                    q[j] = grid.alpha[i] * S[j] * (y[j] - y1[j]) - grid.beta[i] * q[j];
                }
                std::swap(y, y1);
            }
            for (std::size_t j = 0; j < r; ++j) {
                if (c.pa[j] >= 0) {
                    Ri[c.pa[j]] += q[j];
                }
                if (c.pb[j] >= 0) {
                    Ri[c.pb[j]] -= q[j];
                }
            }
        }
    });
}

// ---------------------------------------------------------------------------
// Grids

std::vector<double> uniform_times(double t_end, double h)
{
    const auto steps = static_cast<std::size_t>(std::llround(t_end / h));
    std::vector<double> t(steps + 1);
    for (std::size_t k = 0; k <= steps; ++k) {
        t[k] = h * static_cast<double>(k);
    }
    return t;
}

Grid make_grid(const std::vector<double>& t, Method method, const std::vector<std::size_t>& be_at, bool be_first)
{
    if (method == Method::bdf2) {
        return make_grid_bdf2(t, be_at, be_first);
    }
    Grid g;
    g.method = method;
    g.t = t;
    const std::size_t N = g.steps();
    g.alpha.resize(N);
    g.beta.resize(N);
    for (std::size_t k = 0; k < N; ++k) {
        const double h = t[k + 1] - t[k];
        if (method == Method::backward_euler) {
            g.alpha[k] = 1.0 / h;
            g.beta[k] = 0.0;
        } else {
            g.alpha[k] = 2.0 / h;
            g.beta[k] = 1.0;
        }
    }
    if (method == Method::trapezoidal) {
        auto euler = [&](std::size_t k) {
            g.alpha[k] = 1.0 / (t[k + 1] - t[k]);
            g.beta[k] = 0.0;
        };
        if (be_first && N > 0) {
            euler(0);
        }
        for (const std::size_t k : be_at) {
            if (k < N) {
                euler(k);
            }
        }
    }
    return g;
}

Grid make_grid_bdf2(const std::vector<double>& t, const std::vector<std::size_t>& be_at, bool be_first)
{
    Grid g;
    g.method = Method::bdf2;
    g.t = t;
    const std::size_t N = g.steps();
    g.a0.resize(N);
    g.a1.resize(N);
    g.a2.resize(N);
    std::vector<char> be(N, 0);
    if (be_first && N > 0) {
        be[0] = 1;
    }
    for (const std::size_t k : be_at) {
        if (k < N) {
            be[k] = 1;
        }
    }
    for (std::size_t k = 0; k < N; ++k) {
        const double hs = t[k + 1] - t[k];
        if (be[k] != 0) {
            g.a0[k] = 1.0 / hs;
            g.a1[k] = -1.0 / hs;
            g.a2[k] = 0.0;
            continue;
        }
        const double hp = k == 0 ? hs : t[k] - t[k - 1];
        g.a0[k] = (2 * hs + hp) / (hs * (hs + hp));
        g.a1[k] = -(hs + hp) / (hs * hp);
        g.a2[k] = hs / (hp * (hs + hp));
    }
    return g;
}

Grid subgrid(const Grid& grid, std::size_t i0, std::size_t i1)
{
    Grid g;
    g.method = grid.method;
    g.t.assign(grid.t.begin() + static_cast<std::ptrdiff_t>(i0), grid.t.begin() + static_cast<std::ptrdiff_t>(i1 + 1));
    auto slice = [&](const std::vector<double>& v) {
        return v.empty() ? v
                         : std::vector<double>(v.begin() + static_cast<std::ptrdiff_t>(i0),
                               v.begin() + static_cast<std::ptrdiff_t>(i1));
    };
    g.alpha = slice(grid.alpha);
    g.beta = slice(grid.beta);
    g.a0 = slice(grid.a0);
    g.a1 = slice(grid.a1);
    g.a2 = slice(grid.a2);
    if (i1 > i0) {
        const double h = g.t[1] - g.t[0];
        if (g.method == Method::trapezoidal) {
            g.alpha[0] = 1.0 / h;
            g.beta[0] = 0.0;
        } else if (g.method == Method::bdf2) {
            g.a0[0] = 1.0 / h;
            g.a1[0] = -1.0 / h;
            g.a2[0] = 0.0;
        }
    }
    return g;
}

std::vector<std::size_t> edge_steps(const Wave& ctrl, const std::vector<double>& t)
{
    std::vector<std::size_t> out;
    if (t.empty()) {
        return out;
    }
    double prev = ctrl(t[0]);
    for (std::size_t k = 0; k + 1 < t.size(); ++k) {
        const double next = ctrl(t[k + 1]);
        if (next != prev) {
            out.push_back(k);
        }
        prev = next;
    }
    return out;
}

Instances single(const Compiled& c, std::vector<double> x0)
{
    if (x0.empty()) {
        x0.assign(static_cast<std::size_t>(c.n), 0.0);
    }
    Instances in;
    in.count = 1;
    in.x0 = std::move(x0);
    return in;
}

// ---------------------------------------------------------------------------
// Solvers

Result solve_trajectory(const Compiled& c, const Grid& grid, const Instances& instances, const Options& options,
    const std::vector<double>* X_init)
{
    if (options.mixed) {
        Newton<float> newton(c, grid, instances, options);
        return newton.run(X_init);
    }
    Newton<double> newton(c, grid, instances, options);
    return newton.run(X_init);
}

Result solve_homotopy(const Compiled& c, const Grid& grid, const Instances& instances, const Options& options,
    const std::vector<double>& stages, Tol stage_tol, const std::vector<double>* X_init)
{
    const auto n = static_cast<std::size_t>(c.n);
    const std::size_t N = grid.steps();
    std::vector<double> guess;
    const std::vector<double>* init = X_init;
    Result result;
    int total = 0;
    std::vector<int> per_stage;
    Timings timings;
    for (std::size_t k = 0; k < stages.size(); ++k) {
        Options o = options;
        o.gshunt = stages[k];
        o.tol = k + 1 == stages.size() ? options.tol : stage_tol;
        result = solve_trajectory(c, grid, instances, o, init);
        total += result.iterations;
        per_stage.push_back(result.iterations);
        timings.evaluation += result.timings.evaluation;
        timings.lu += result.timings.lu;
        timings.scan += result.timings.scan;
        timings.back_substitution += result.timings.back_substitution;
        timings.wall += result.timings.wall;
        if (result.diverged) {
            break;
        }
        guess.resize(instances.count * N * n);
        for (std::size_t b = 0; b < instances.count; ++b) {
            std::copy(&result.X[(b * (N + 1) + 1) * n], &result.X[(b * (N + 1) + 1) * n] + N * n, &guess[b * N * n]);
        }
        init = &guess;
    }
    result.iterations = total;
    result.per_stage = std::move(per_stage);
    result.timings = timings;
    return result;
}

Result solve_stepping(const Compiled& c, const Grid& grid, const Instances& instances, Tol tol, bool limit, int max_it,
    ThreadPool* pool, double gshunt)
{
    check_instances(c, instances);
    const auto t0 = Clock::now();
    const Samples samples = sample(c, grid.t);
    const std::size_t N = grid.steps();
    const auto n = static_cast<std::size_t>(c.n);
    const auto r = static_cast<std::size_t>(c.r);
    const std::size_t B = instances.count;
    const bool bdf2 = grid.method == Method::bdf2;
    const std::size_t nsrc = c.sources.size();
    const std::size_t nsw = c.switches.size();
    const std::size_t nd = c.diodes.size();
    Result result;
    result.points = N + 1;
    result.n = c.n;
    result.X.resize(B * (N + 1) * n);
    std::vector<long long> iterations(B, 0);
    std::vector<char> failed(B, 0);
    auto one = [&](std::size_t b, unsigned) {
        const double* A = instance_A(c, instances, b);
        const double* S = instance_S(c, instances, b);
        std::vector<double> x(instances.x0.begin() + static_cast<std::ptrdiff_t>(b * n),
            instances.x0.begin() + static_cast<std::ptrdiff_t>((b + 1) * n));
        std::vector<double> F(n), J(n * n), dx(n), y(r), y1(r), y2(r), qd(r), qd_prev(r, 0.0), vd(nd), vd_new(nd);
        std::vector<int> piv(n);
        double* X = &result.X[b * (N + 1) * n];
        std::copy(x.begin(), x.end(), X);
        project(c, x.data(), y1.data());
        y2 = y1;
        for (std::size_t j = 0; j < nd; ++j) {
            vd[j] = at(x.data(), c.diodes[j].a) - at(x.data(), c.diodes[j].k);
        }
        long long total = 0;
        for (std::size_t k = 1; k <= N; ++k) {
            const std::size_t i = k - 1;
            const double coef = bdf2 ? grid.a0[i] : grid.alpha[i];
            bool conv = false;
            int it = 0;
            for (it = 1; it <= max_it; ++it) {
                bool lim = false;
                evaluate(c, A, x.data(), samples.u.data() + k * nsrc, samples.g.data() + k * nsw, gshunt, F.data(),
                    J.data(), limit ? vd.data() : nullptr, limit ? vd_new.data() : nullptr, &lim);
                project(c, x.data(), y.data());
                for (std::size_t j = 0; j < r; ++j) {
                    qd[j] = bdf2 ? S[j] * (grid.a0[i] * y[j] + grid.a1[i] * y1[j] + grid.a2[i] * y2[j])
                                 : grid.alpha[i] * S[j] * (y[j] - y1[j]) - grid.beta[i] * qd_prev[j];
                    if (c.pa[j] >= 0) {
                        F[static_cast<std::size_t>(c.pa[j])] += qd[j];
                    }
                    if (c.pb[j] >= 0) {
                        F[static_cast<std::size_t>(c.pb[j])] -= qd[j];
                    }
                }
                add_psp(c, S, coef, J.data());
                lu_factor(J.data(), c.n, piv.data());
                for (std::size_t j = 0; j < n; ++j) {
                    dx[j] = -F[j];
                }
                lu_solve(J.data(), c.n, piv.data(), dx.data());
                if (limit) {
                    vd.swap(vd_new);
                }
                conv = !lim;
                for (std::size_t j = 0; j < n; ++j) {
                    const double xn = x[j] + dx[j];
                    const double atol = c.is_current[j] ? tol.abstol : tol.vntol;
                    if (!(std::abs(dx[j]) <= tol.reltol * std::max(std::abs(x[j]), std::abs(xn)) + atol)) {
                        conv = false;
                    }
                    x[j] = xn;
                }
                if (conv) {
                    break;
                }
            }
            total += std::min(it, max_it);
            if (!conv) {
                failed[b] = 1;
            }
            project(c, x.data(), y.data());
            if (bdf2) {
                y2 = y1;
                y1 = y;
            } else {
                for (std::size_t j = 0; j < r; ++j) {
                    qd_prev[j] = grid.alpha[i] * S[j] * (y[j] - y1[j]) - grid.beta[i] * qd_prev[j];
                }
                y1 = y;
            }
            std::copy(x.begin(), x.end(), X + k * n);
        }
        iterations[b] = total;
    };
    if (pool != nullptr && B > 1) {
        pool->run(B, one);
    } else {
        for (std::size_t b = 0; b < B; ++b) {
            one(b, 0);
        }
    }
    long long total = 0;
    for (const auto v : iterations) {
        total += v;
    }
    result.iterations = static_cast<int>(std::min<long long>(total, std::numeric_limits<int>::max()));
    result.converged = std::none_of(failed.begin(), failed.end(), [](char f) { return f != 0; });
    result.timings.wall = seconds(t0, Clock::now());
    return result;
}

WindowedResult solve_windowed(const Compiled& c, const Grid& grid, const Instances& instances, std::size_t K,
    const Options& options, std::size_t period_steps, bool homotopy)
{
    check_instances(c, instances);
    const std::size_t N = grid.steps();
    const auto n = static_cast<std::size_t>(c.n);
    const std::size_t B = instances.count;
    WindowedResult w;
    Result& out = w.result;
    out.points = N + 1;
    out.n = c.n;
    out.X.assign(B * (N + 1) * n, 0.0);
    out.converged = true;
    for (std::size_t b = 0; b < B; ++b) {
        std::copy(&instances.x0[b * n], &instances.x0[b * n] + n, &out.X[b * (N + 1) * n]);
    }
    const auto t0 = Clock::now();
    std::size_t i0 = 0;
    while (i0 < N) {
        const std::size_t i1 = std::min(N, i0 + K);
        const std::size_t len = i1 - i0;
        const Grid sg = subgrid(grid, i0, i1);
        Instances wi = instances;
        for (std::size_t b = 0; b < B; ++b) {
            std::copy(&out.X[(b * (N + 1) + i0) * n], &out.X[(b * (N + 1) + i0) * n] + n, &wi.x0[b * n]);
        }
        std::vector<double> guess;
        const bool periodic = period_steps > 0 && i0 >= period_steps;
        if (periodic) {
            guess.resize(B * len * n);
            for (std::size_t b = 0; b < B; ++b) {
                for (std::size_t j = 0; j < len; ++j) {
                    const std::size_t from = i0 - period_steps + 1 + (j % period_steps);
                    std::copy(&out.X[(b * (N + 1) + from) * n], &out.X[(b * (N + 1) + from) * n] + n,
                        &guess[(b * len + j) * n]);
                }
            }
        }
        const Result res = !periodic && homotopy ? solve_homotopy(c, sg, wi, options)
                                                 : solve_trajectory(c, sg, wi, options, periodic ? &guess : nullptr);
        for (std::size_t b = 0; b < B; ++b) {
            std::copy(&res.X[(b * (len + 1) + 1) * n], &res.X[(b * (len + 1) + 1) * n] + len * n,
                &out.X[(b * (N + 1) + i0 + 1) * n]);
        }
        w.per_window.push_back(res.iterations);
        out.iterations += res.iterations;
        out.timings.evaluation += res.timings.evaluation;
        out.timings.lu += res.timings.lu;
        out.timings.scan += res.timings.scan;
        out.timings.back_substitution += res.timings.back_substitution;
        if (!res.converged) {
            ++w.failed_windows;
            out.converged = false;
        }
        if (res.diverged) {
            out.diverged = true;
            break;
        }
        i0 = i1;
    }
    out.timings.wall = seconds(t0, Clock::now());
    return w;
}

double max_difference(const Compiled& c, const Result& a, const Result& b, bool currents)
{
    double worst = 0.0;
    const auto n = static_cast<std::size_t>(c.n);
    for (std::size_t i = 0; i < std::min(a.X.size(), b.X.size()); ++i) {
        if ((c.is_current[i % n] != 0) == currents) {
            worst = std::max(worst, std::abs(a.X[i] - b.X[i]));
        }
    }
    return worst;
}

double tolerance_ratio(const Compiled& c, const Result& a, const Result& b, Tol tol)
{
    double worst = 0.0;
    const auto n = static_cast<std::size_t>(c.n);
    for (std::size_t i = 0; i < std::min(a.X.size(), b.X.size()); ++i) {
        const double atol = c.is_current[i % n] != 0 ? tol.abstol : tol.vntol;
        const double scale = tol.reltol * std::max(std::abs(a.X[i]), std::abs(b.X[i])) + atol;
        worst = std::max(worst, std::abs(a.X[i] - b.X[i]) / scale);
    }
    return worst;
}

} // namespace simnodus::trajectory
