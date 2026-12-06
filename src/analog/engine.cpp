// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

namespace simnodus::analog {

namespace {

using cd = std::complex<double>;
constexpr double kInf = std::numeric_limits<double>::infinity();
const cd kTwoI{0.0, 2.0};

void append_bytes(std::string& s, const void* data, std::size_t size)
{
    if (size > 0) {
        s.append(static_cast<const char*>(data), size);
    }
}

// 1/(k+2)! for k = 0..15.
constexpr double kInvFact2[16] = {1.0 / 2.0, 1.0 / 6.0, 1.0 / 24.0, 1.0 / 120.0, 1.0 / 720.0, 1.0 / 5040.0,
                                  1.0 / 40320.0, 1.0 / 362880.0, 1.0 / 3628800.0, 1.0 / 39916800.0,
                                  1.0 / 479001600.0, 1.0 / 6227020800.0, 1.0 / 87178291200.0,
                                  1.0 / 1307674368000.0, 1.0 / 20922789888000.0, 1.0 / 355687428096000.0};

// e^z, phi1(z) = (e^z - 1) / z and phi2(z) = (e^z - 1 - z) / z^2. For
// |z| < 0.5, phi2 by Horner on its Taylor series with as many terms as the
// size of z needs (the first one left out is below 1e-20), then phi1 = 1 +
// z phi2 and e^z = 1 + z phi1, which add small terms to 1 and lose nothing.
void exp_phi_real(double x, double& e, double& p1, double& p2)
{
    const double r2 = x * x;
    if (r2 < 0.25) {
        const int n = r2 < 1e-8 ? 3 : r2 < 1e-4 ? 7 : r2 < 0.0225 ? 9 : r2 < 0.0625 ? 11 : 15;
        double even = kInvFact2[n - 1];
        double odd = kInvFact2[n];
        for (int k = n - 3; k >= 0; k -= 2) {
            even = even * r2 + kInvFact2[k];
            odd = odd * r2 + kInvFact2[k + 1];
        }
        p2 = even + x * odd;
        p1 = 1.0 + x * p2;
        e = 1.0 + x * p1;
        return;
    }
    // |x| >= 0.5: (p1 - 1) / x = (e - 1 - x) / x^2 loses no more than the
    // direct form, with one division instead of two.
    e = std::exp(x);
    const double inv = 1.0 / x;
    p1 = (e - 1.0) * inv;
    p2 = (p1 - 1.0) * inv;
}

void exp_phi(cd z, cd& e, cd& p1, cd& p2)
{
    if (z.imag() == 0.0) {
        // A real eigenvalue (the usual case): the same in real arithmetic,
        // several times cheaper than the complex exponential and divisions.
        double re = 0.0;
        double r1 = 0.0;
        double r2 = 0.0;
        exp_phi_real(z.real(), re, r1, r2);
        e = re;
        p1 = r1;
        p2 = r2;
        return;
    }
    const double r2 = std::norm(z);
    if (r2 < 0.25) {
        // Terms 0..n with n odd; the first term left out is below 3e-17 of
        // phi2 (|z|^(n+1) / (n+3)!). Even and odd halves in z^2 run as two
        // independent chains.
        const int n = r2 < 1e-8 ? 3 : r2 < 1e-4 ? 7 : r2 < 0.0225 ? 9 : r2 < 0.0625 ? 11 : 15;
        const cd w = z * z;
        cd even = kInvFact2[n - 1];
        cd odd = kInvFact2[n];
        for (int k = n - 3; k >= 0; k -= 2) {
            even = even * w + kInvFact2[k];
            odd = odd * w + kInvFact2[k + 1];
        }
        p2 = even + z * odd;
        p1 = 1.0 + z * p2;
        e = 1.0 + z * p1;
        return;
    }
    e = std::exp(z);
    p1 = (e - 1.0) / z;
    p2 = (e - 1.0 - z) / (z * z);
}

} // namespace

cd phi1(cd z)
{
    cd e;
    cd p1;
    cd p2;
    exp_phi(z, e, p1, p2);
    return p1;
}

cd phi2(cd z)
{
    cd e;
    cd p1;
    cd p2;
    exp_phi(z, e, p1, p2);
    return p2;
}

EventEngine::EventEngine(Circuit circuit, const EngineOptions& options) : c_(std::move(circuit)), o_(options)
{
    if (!c_.supported()) {
        error_ = "not supported:";
        for (const auto& e : c_.errors) {
            error_ += " " + e + ";";
        }
        for (const auto& u : c_.unsupported) {
            error_ += " " + u.element + ": " + u.reason + ";";
        }
        return;
    }
    const auto caps = c_.capacitor_edges();
    std::vector<int> inductors;
    for (const auto& it : c_.items()) {
        if (it.type == 'L' && it.value > 0.0) {
            inductors.push_back(it.branch);
        }
    }
    st_ = make_structure(c_.E(), c_.node_count, caps, inductors);
    st_.b_columns = c_.b_support();
    if (!st_.error.empty()) {
        error_ = st_.error;
    }
    for (const auto& in : c_.inputs) {
        inputs_.push_back(in.initial);
    }
    for (const auto& h : c_.held) {
        held_unknowns_.insert(held_unknowns_.end(), h.unknowns.begin(), h.unknowns.end());
        // A sampled voltage source sets its own node from its other one.
        if (h.voltage) {
            for (const int node : {h.a, h.b}) {
                if (node >= 0) {
                    held_unknowns_.push_back(node);
                }
            }
        }
    }
    std::sort(held_unknowns_.begin(), held_unknowns_.end());
    held_unknowns_.erase(std::unique(held_unknowns_.begin(), held_unknowns_.end()), held_unknowns_.end());
}

const std::vector<int>& EventEngine::modes() const
{
    static const std::vector<int> none;
    return cur_ ? cur_->modes : none;
}

// --- topologies and trials ------------------------------------------------------

std::shared_ptr<const Topology> EventEngine::topology_for(const std::vector<int>& modes, const Circuit::Linear& lin)
{
    topo_key_.clear();
    append_bytes(topo_key_, lin.key.data(), lin.key.size() * sizeof(double));
    auto it = cache_.find(topo_key_);
    if (it != cache_.end()) {
        ++stats_.cache_hits;
        lru_.splice(lru_.begin(), lru_, it->second.lru);
        return it->second.topo;
    }
    const auto A = c_.matrix(modes, lin);
    auto topo = std::make_shared<Topology>(build_topology(st_, A, o_.topology));
    ++stats_.topologies;
    if (!topo->ok) {
        std::string where;
        for (std::size_t s = 0; s < modes.size(); ++s) {
            const auto& slot = c_.slots[s];
            const auto& name = c_.deck().elements[static_cast<std::size_t>(slot.element)].name;
            if (c_.items()[static_cast<std::size_t>(slot.element)].type != 'B') {
                where += " " + name + "=" + std::to_string(modes[s]);
            }
        }
        error_ = "topology not supported (" + topo->error + ")" + (where.empty() ? "" : "; modes:" + where);
        return nullptr;
    }
    stats_.cache_bytes += topo->bytes();
    lru_.push_front(topo_key_);
    cache_.emplace(topo_key_, Entry{topo, lru_.begin(), {}});
    while (cache_.size() > std::max<std::size_t>(o_.cache_capacity, 2)) {
        auto victim = cache_.find(lru_.back());
        if (victim->second.topo == topo_) {
            // The topology in use stays: make it the most recent instead.
            lru_.splice(lru_.begin(), lru_, victim->second.lru);
            continue;
        }
        stats_.cache_bytes -= victim->second.topo->bytes();
        // Its trials go with it: a remembered trial holds its topology, so
        // otherwise every topology ever built would stay in memory until the
        // trials are cleared (thousands, tens of megabytes, with two
        // transistors switching independently).
        for (const auto& key : victim->second.trials) {
            memo_.erase(key);
        }
        cache_.erase(victim);
        lru_.pop_back();
    }
    return topo;
}

EventEngine::TrialPtr EventEngine::trial_for(const std::vector<int>& modes)
{
    // Everything here depends only on the modes and the inputs (the
    // parameters follow from the inputs): remembered, so a mode or input that
    // comes back costs one lookup.
    memo_key_.clear();
    append_bytes(memo_key_, modes.data(), modes.size() * sizeof(int));
    append_bytes(memo_key_, inputs_.data(), inputs_.size() * sizeof(double));
    // The settled nodes depend on the history too (SN-326).
    for (const int p : c_.history_parameters()) {
        append_bytes(memo_key_, &params_[static_cast<std::size_t>(p)], sizeof(double));
    }
    const auto found = memo_.find(memo_key_);
    if (found != memo_.end()) {
        ++stats_.trial_hits;
        return found->second;
    }
    auto t = std::make_shared<Trial>();
    t->modes = modes;
    if (!c_.linearize(modes, params_, t->lin)) {
        error_ = t->lin.error;
        return nullptr;
    }
    t->topo = topology_for(modes, t->lin);
    if (!t->topo) {
        return nullptr;
    }
    c_.rhs_static(modes, t->lin, inputs_, t->bstat);
    const auto& T = *t->topo;
    t->xb_stat = T.Pb * t->bstat;
    if (T.m > 0) {
        if (T.modal) {
            t->c_stat = T.XGb * t->bstat.cast<cd>();
        } else {
            t->f_stat = T.Gb * t->bstat;
        }
    }
    t->guards.resize(t->lin.guards.size());
    for (std::size_t k = 0; k < t->guards.size(); ++k) {
        const auto& gd = t->lin.guards[k];
        auto& g = t->guards[k];
        g.terms = gd.terms;
        g.c = gd.c;
        g.slot = gd.slot;
        g.next = gd.next;
        make_guard(g, T);
        if (!g.constant) {
            t->active.push_back(static_cast<int>(k));
        } else if (g.c < -guard_tolerance(g)) {
            t->constants_hold = false;
        }
    }
    if (memo_.size() >= std::max<std::size_t>(o_.trial_capacity, 4)) {
        memo_.clear();
        for (auto& [key, entry] : cache_) {
            entry.trials.clear();
        }
    }
    memo_.emplace(memo_key_, t);
    if (const auto it = cache_.find(topo_key_); it != cache_.end()) {
        it->second.trials.push_back(memo_key_);
    }
    return t;
}

// --- state ------------------------------------------------------------------------

void EventEngine::b_now(Eigen::VectorXd& b, Eigen::VectorXd& bd) const
{
    // b and b' at the origin, the sine sources included.
    b = b0_;
    bd = b1_;
    for (std::size_t k = 0; k < pieces_.size(); ++k) {
        if (!pieces_[k].has_sine) {
            continue;
        }
        const cd a = pieces_[k].a;
        for (const auto& [j, w] : c_.time_sources[k].column) {
            b(j) += w * a.imag();
            bd(j) += w * (a * pieces_[k].s).imag();
        }
    }
}

void EventEngine::current_y1(Eigen::VectorXd& y1) const
{
    const auto& T = *topo_;
    seta_.resize(T.m);
    if (T.m > 0) {
        if (T.modal) {
            for (int j = 0; j < T.m; ++j) {
                double s = 0.0;
                for (int i = 0; i < T.m; ++i) {
                    const int w = T.weight[static_cast<std::size_t>(i)];
                    if (w != 0) {
                        s += w * (T.X(j, i) * q_(i)).real();
                    }
                }
                seta_(j) = s;
            }
        } else {
            seta_ = eta_;
        }
    }
    y1.resize(T.r);
    for (int r = 0; r < T.r; ++r) {
        double s = 0.0;
        for (int i = 0; i < T.m; ++i) {
            s += T.Z(r, i) * seta_(i);
        }
        y1(r) = s;
    }
    if (T.k > 0 || T.eliminated > 0) {
        b_now(sb_, sbd_);
        y1.noalias() += T.Ycon * sb_;
        if (T.has_pd && T.Yd.size() > 0) {
            y1.noalias() += T.Yd * sbd_;
        }
    }
}

void EventEngine::load_b()
{
    // b and its slope at the origin without the sines: the trial's static
    // part plus the piecewise-linear time sources.
    b0_ = cur_->bstat;
    b1_.setZero(b0_.size());
    slopes_ = false;
    for (std::size_t k = 0; k < c_.time_sources.size(); ++k) {
        for (const auto& [j, w] : c_.time_sources[k].column) {
            b0_(j) += w * pieces_[k].p0;
            b1_(j) += w * pieces_[k].p1;
        }
        slopes_ = slopes_ || pieces_[k].p1 != 0.0;
    }
}

void EventEngine::refresh_forcing()
{
    clear_until_ = -1.0;
    const auto& T = *topo_;
    const auto& tr = *cur_;
    xb0_ = tr.xb_stat;
    xb1_.setZero(T.n);
    if (T.m > 0) {
        if (T.modal) {
            c0_ = tr.c_stat;
            c1_.setZero(T.m);
        } else {
            f0_ = tr.f_stat;
            f1_.setZero(T.m);
        }
    }
    for (std::size_t k = 0; k < c_.time_sources.size(); ++k) {
        const double p0 = pieces_[k].p0;
        const double p1 = pieces_[k].p1;
        for (const auto& [j, w] : c_.time_sources[k].column) {
            if (p0 != 0.0) {
                const double d = w * p0;
                xb0_ += d * T.Pb.col(j);
                if (T.m > 0) {
                    if (T.modal) {
                        c0_ += d * T.XGb.col(j);
                    } else {
                        f0_ += d * T.Gb.col(j);
                    }
                }
            }
            if (p1 != 0.0) {
                const double d = w * p1;
                xb1_ += d * T.Pb.col(j);
                if (T.has_pd) {
                    xb0_ += d * T.Pd.col(j);
                }
                if (T.m > 0) {
                    if (T.modal) {
                        c1_ += d * T.XGb.col(j);
                        if (T.has_pd) {
                            c0_ += d * T.XGd.col(j);
                        }
                    } else {
                        f1_ += d * T.Gb.col(j);
                        f0_ += d * T.Gd.col(j);
                    }
                }
            }
        }
    }
    for (auto& sn : sines_) {
        const auto& col = c_.time_sources[static_cast<std::size_t>(sn.source)].column;
        sn.ps.setZero(T.n);
        sn.pds.setZero(T.n);
        sn.ms.setZero(T.m);
        sn.mds.setZero(T.m);
        sn.fs.setZero(T.m);
        sn.fds.setZero(T.m);
        for (const auto& [j, w] : col) {
            sn.ps += w * T.Pb.col(j);
            if (T.has_pd) {
                sn.pds += w * T.Pd.col(j);
            }
            if (T.m > 0) {
                if (T.modal) {
                    sn.ms += w * T.XGb.col(j);
                    if (T.has_pd) {
                        sn.mds += w * T.XGd.col(j);
                    }
                } else {
                    sn.fs += w * T.Gb.col(j);
                    sn.fds += w * T.Gd.col(j);
                }
            }
        }
    }
}

void EventEngine::refresh_fast()
{
    const auto& T = *topo_;
    if (T.m == 0 || !T.modal) {
        return;
    }
    for (int i = 0; i < T.m; ++i) {
        if (!T.fast[static_cast<std::size_t>(i)]) {
            continue;
        }
        // Quasi-static value at tau = 0.
        const cd l = T.lambda(i);
        cd p = -c0_(i) / l - c1_(i) / (l * l);
        for (const auto& sn : sines_) {
            const cd dp = (sn.ms(i) + sn.s * sn.mds(i)) * sn.a / kTwoI;
            const cd dm = -(sn.ms(i) + std::conj(sn.s) * sn.mds(i)) * std::conj(sn.a) / kTwoI;
            p += dp / (sn.s - l) + dm / (std::conj(sn.s) - l);
        }
        q_(i) = p;
    }
}

void EventEngine::make_guard(GuardState& g, const Topology& T) const
{
    g.constant = g.terms.empty();
    if (T.m > 0) {
        if (T.modal) {
            g.gamma.setZero(T.m);
            for (const auto& [j, h] : g.terms) {
                g.gamma += h * T.Wx.row(j).transpose();
            }
            g.gamma_weight.resize(T.m);
            for (int i = 0; i < T.m; ++i) {
                g.gamma_weight(i) = T.weight[static_cast<std::size_t>(i)] * std::abs(g.gamma(i));
            }
        } else {
            g.gamma_real.setZero(T.m);
            for (const auto& [j, h] : g.terms) {
                g.gamma_real += h * T.Px.row(j).transpose();
            }
        }
    }
}

void EventEngine::refresh_watches()
{
    clear_until_ = -1.0;
    watch_topo_ = topo_;
    std::size_t count = 0;
    for (const auto& w : watches_) {
        count += w.enabled ? 1 : 0;
    }
    watch_guards_.resize(count);
    std::size_t k = 0;
    for (std::size_t w = 0; w < watches_.size(); ++w) {
        if (!watches_[w].enabled) {
            continue;
        }
        auto& g = watch_guards_[k++];
        g.terms = watches_[w].terms;
        g.c = watches_[w].c;
        g.slot = -1;
        g.next = 0;
        g.watch = static_cast<int>(w);
        g.direction = watches_[w].direction;
        make_guard(g, *topo_);
    }
}

void EventEngine::watch_values(std::vector<double>& out) const
{
    out.clear();
    for (const auto& g : watch_guards_) {
        double v = g.c;
        for (const auto& [j, a] : g.terms) {
            v += a * x_at(j);
        }
        out.push_back(v);
    }
}

int EventEngine::jumped_watch(const std::vector<double>& before) const
{
    // The enabled watches are the same before and after (a jump does not
    // enable or disable any), in the same order.
    if (before.empty() || watch_guards_.size() != before.size()) {
        return -1;
    }
    for (std::size_t k = 0; k < watch_guards_.size(); ++k) {
        const auto& g = watch_guards_[k];
        double v = g.c;
        for (const auto& [j, a] : g.terms) {
            v += a * x_at(j);
        }
        const double a = before[k];
        const bool crossed = g.direction > 0 ? (a <= 0.0 && v > 0.0)
                           : g.direction < 0 ? (a >= 0.0 && v < 0.0)
                                             : ((a < 0.0) != (v < 0.0));
        if (crossed) {
            return g.watch;
        }
    }
    return -1;
}

void EventEngine::load(TrialPtr trial, const Eigen::VectorXd& y1)
{
    cur_ = std::move(trial);
    topo_ = cur_->topo;
    const auto& T = *topo_;
    load_b();
    sy_ = y1;
    if (T.k > 0) {
        b_now(sb_, sbd_);
        sviol_.noalias() = T.N * sy_;
        sviol_.noalias() -= T.Wb * sb_;
        if (sviol_.size() > 0 && sviol_.cwiseAbs().maxCoeff() > 1e-15 * (1.0 + sy_.cwiseAbs().maxCoeff())) {
            ++stats_.jumps;
        }
        sy_.noalias() -= T.Jp * sviol_;
    }
    seta_.resize(T.m);
    for (int i = 0; i < T.m; ++i) {
        double s = 0.0;
        for (int r = 0; r < T.r; ++r) {
            s += T.Zt(i, r) * sy_(r);
        }
        seta_(i) = s;
    }
    refresh_forcing();
    if (T.m > 0) {
        if (T.modal) {
            q_.resize(T.m);
            for (int i = 0; i < T.m; ++i) {
                if (T.weight[static_cast<std::size_t>(i)] == 0) {
                    q_(i) = 0.0;
                    continue;
                }
                cd s = 0.0;
                for (int j = 0; j < T.m; ++j) {
                    s += T.Xinv(i, j) * seta_(j);
                }
                q_(i) = s;
            }
            refresh_fast();
        } else {
            eta_ = seta_;
        }
    } else {
        q_.resize(0);
        eta_.resize(0);
    }
    if (topo_ != watch_topo_) {
        refresh_watches(); // their guards depend only on the topology
    }
}

void EventEngine::update_pieces(bool initial)
{
    bool changed = initial;
    if (initial) {
        pieces_.clear();
        for (const auto& src : c_.time_sources) {
            SourcePiece p;
            p.next = kInf; // a sampled source: set once the state is known
            pieces_.push_back(src.held >= 0 ? p : c_.piece(src, t_));
        }
    } else {
        const double eps = 1e-15 + 1e-13 * std::fabs(t_);
        bool hold = false;
        for (std::size_t k = 0; k < pieces_.size(); ++k) {
            if (pieces_[k].next <= t_ + eps) {
                if (c_.time_sources[k].held >= 0) {
                    hold = true;
                    continue;
                }
                pieces_[k] = c_.piece(c_.time_sources[k], t_);
                changed = true;
            }
        }
        if (hold && topo_) {
            refresh_held();
            changed = true;
        }
    }
    next_break_ = kInf;
    sines_.clear();
    for (std::size_t k = 0; k < pieces_.size(); ++k) {
        next_break_ = std::min(next_break_, pieces_[k].next);
        if (pieces_[k].has_sine) {
            Sine sn;
            sn.source = static_cast<int>(k);
            sn.a = pieces_[k].a;
            sn.s = pieces_[k].s;
            sines_.push_back(sn);
        }
    }
    if (!changed || initial || !topo_) {
        return;
    }
    // The sources changed at a breakpoint: reload the forcing (a step jumps b).
    if (topo_->k == 0) {
        // No constraint to project the state onto: only the forcing changes
        // (as for an input on the same topology).
        load_b();
        refresh_forcing();
        refresh_fast();
    } else {
        current_y1(y1_);
        load(cur_, y1_);
    }
    settle();
}

void EventEngine::refresh_held()
{
    if (c_.held.empty() || !topo_) {
        return;
    }
    // The state and the slopes of what the sources read; each source's value
    // and its derivative along the trajectory, the sampled voltage sources
    // before it taken at their exact value and slope.
    held_state();
    const auto& held = c_.held;
    const double step = std::max(c_.options().hold_step, 1e-12);
    for (std::size_t k = 0; k < held.size(); ++k) {
        double d = 0.0;
        const double v = c_.held_value(static_cast<int>(k), params_, hx_, hd_, d);
        auto& p = pieces_[static_cast<std::size_t>(held[k].source)];
        p = SourcePiece{};
        p.p0 = v;
        p.p1 = held[k].steps ? 0.0 : d;
        if (!std::isfinite(p.p0)) {
            const auto& name = c_.deck().elements[static_cast<std::size_t>(held[k].element)].name;
            char when[64];
            std::snprintf(when, sizeof when, "%.12g", t_);
            error_ = name + ": the sampled source's value is not finite at t = " + when + " s";
            p.p0 = 0.0;
        }
        if (!std::isfinite(p.p1)) {
            p.p1 = 0.0;
        }
    }
    // A source that steps (a comparison, floor) changes where what it reads,
    // following the same straight lines, crosses its threshold: the next
    // sampling is there instead of up to a step late.
    double next = step;
    for (std::size_t k = 0; k < held.size(); ++k) {
        const auto& h = held[k];
        if (!h.steps) {
            continue;
        }
        const double v0 = pieces_[static_cast<std::size_t>(h.source)].p0;
        auto at = [&](double tau) {
            for (const int j : h.unknowns) {
                hxt_(j) = hx_(j) + tau * hd_(j);
            }
            return run_program(h.program, params_, hxt_.data(), nullptr, nullptr);
        };
        double hi = next;
        if (at(hi) == v0) {
            continue;
        }
        double lo = 0.0;
        while (hi - lo > 1e-6 * step) {
            const double mid = 0.5 * (lo + hi);
            (at(mid) == v0 ? lo : hi) = mid;
        }
        next = std::max(hi, 1e-4 * step);
    }
    for (const auto& h : held) {
        pieces_[static_cast<std::size_t>(h.source)].next = t_ + next;
    }
    next_break_ = kInf;
    for (const auto& p : pieces_) {
        next_break_ = std::min(next_break_, p.next);
    }
}

bool EventEngine::resample_held()
{
    if (c_.held.empty()) {
        return true;
    }
    refresh_held();
    if (!ok()) {
        return false;
    }
    if (topo_->k == 0) {
        // Only the forcing changes (as for an input on the same topology).
        load_b();
        refresh_forcing();
        refresh_fast();
    } else {
        current_y1(y1_);
        load(cur_, y1_);
    }
    return settle();
}

bool EventEngine::start(const std::vector<double>* node_voltages)
{
    if (!ok()) {
        return false;
    }
    t_ = 0.0;
    events_here_ = 0;
    events_here_t_ = -1.0;
    c_.reset_solves(node_voltages);
    c_.evaluate_parameters(inputs_, params_);
    update_pieces(true);
    const Eigen::VectorXd charge = c_.initial_charge(node_voltages);
    y1_ = st_.r > 0 ? Eigen::VectorXd(st_.E11inv * (st_.V1.transpose() * charge)) : Eigen::VectorXd();
    auto t = trial_for(c_.initial_modes());
    if (!t) {
        return false;
    }
    load(std::move(t), y1_);
    if (!settle() || !resample_held()) {
        return false;
    }
    sample_index_ = 0;
    next_sample_ = o_.output_step > 0.0 ? 0.0 : kInf;
    if (o_.output_step > 0.0) {
        emit(false);
        sample_index_ = 1;
        next_sample_ = o_.output_step;
    }
    return true;
}

bool EventEngine::settle()
{
    bool have_y1 = false;
    std::size_t seen = 0;
    for (int iteration = 0; iteration < o_.max_consistency_steps; ++iteration) {
        // Guards of the loaded mode at tau = 0.
        double worst = 0.0;
        bool violated = false;
        const auto& tr = *cur_;
        const std::size_t count = tr.constants_hold ? tr.active.size() : tr.guards.size();
        for (std::size_t n = 0; n < count; ++n) {
            const auto& g = tr.guards[tr.constants_hold ? static_cast<std::size_t>(tr.active[n]) : n];
            const double tol = guard_tolerance(g);
            double v = 0.0;
            double v1 = 0.0;
            double v2 = 0.0;
            guard_at(g, 0.0, v, &v1, &v2);
            const bool bad = v < -tol || (v <= tol && (v1 < 0.0 || (v1 == 0.0 && v2 < 0.0)));
            if (!bad) {
                continue;
            }
            if (!violated) {
                next_ = cur_->modes;
                flipped_.assign(next_.size(), 0);
                violated = true;
            }
            worst = std::max(worst, std::max(-v, 0.0) + (v1 < 0.0 ? 1e-300 : 0.0));
            if (!flipped_[static_cast<std::size_t>(g.slot)]) {
                next_[static_cast<std::size_t>(g.slot)] = g.next;
                flipped_[static_cast<std::size_t>(g.slot)] = 1;
            }
        }
        if (!violated) {
            return true;
        }
        if (!have_y1) {
            current_y1(y1_);
            have_y1 = true;
        }
        if (seen_.size() <= seen) {
            seen_.emplace_back();
        }
        seen_[seen].modes = cur_->modes;
        seen_[seen].violation = worst;
        ++seen;
        bool cycle = false;
        for (std::size_t s = 0; s < seen && !cycle; ++s) {
            cycle = seen_[s].modes == next_;
        }
        if (cycle) {
            // Deterministic tie break: the visited mode with the smallest violation.
            std::size_t best = 0;
            for (std::size_t s = 1; s < seen; ++s) {
                if (seen_[s].violation < seen_[best].violation) {
                    best = s;
                }
            }
            auto t = trial_for(seen_[best].modes);
            if (!t) {
                return false;
            }
            load(std::move(t), y1_);
            ++stats_.tie_breaks;
            return true;
        }
        auto t = trial_for(next_);
        if (!t) {
            return false;
        }
        load(std::move(t), y1_);
    }
    error_ = "no consistent mode found at t = " + std::to_string(t_) + " s";
    return false;
}

bool EventEngine::set_input(int index, double value)
{
    const std::pair<int, double> one{index, value};
    return set_inputs(std::span<const std::pair<int, double>>(&one, 1));
}

bool EventEngine::set_inputs(std::span<const std::pair<int, double>> changes)
{
    if (!ok() || !topo_) {
        return false;
    }
    bool any = false;
    for (const auto& [index, value] : changes) {
        if (index < 0 || index >= static_cast<int>(inputs_.size())) {
            return false;
        }
        any = any || inputs_[static_cast<std::size_t>(index)] != value;
    }
    if (!any) {
        return true;
    }
    ++stats_.input_changes;
    current_y1(y1_);
    for (const auto& [index, value] : changes) {
        inputs_[static_cast<std::size_t>(index)] = value;
    }
    c_.evaluate_parameters(inputs_, params_);
    // The same change seen before from this trial: its result directly (the
    // inputs and the settled nodes, which depend on the history too).
    input_key_ = inputs_;
    for (const int p : c_.history_parameters()) {
        input_key_.push_back(params_[static_cast<std::size_t>(p)]);
    }
    TrialPtr t;
    for (const auto& [values, to] : cur_->after_inputs) {
        if (values == input_key_) {
            t = to.lock();
            break;
        }
    }
    const bool remembered = t != nullptr;
    if (!t) {
        t = trial_for(cur_->modes);
    }
    if (!t) {
        return false;
    }
    // Guards that the inputs alone decide (a switch driven by an input) are
    // made consistent first, without touching the state.
    for (int iteration = 0; iteration < o_.max_consistency_steps && !remembered && !t->constants_hold; ++iteration) {
        bool flip = false;
        next_ = t->modes;
        for (const auto& g : t->guards) {
            if (g.constant && g.c < -guard_tolerance(g)) {
                next_[static_cast<std::size_t>(g.slot)] = g.next;
                flip = true;
            }
        }
        if (!flip) {
            break;
        }
        t = trial_for(next_);
        if (!t) {
            return false;
        }
    }
    if (!remembered) {
        auto& list = cur_->after_inputs;
        if (list.size() >= 8) {
            list.erase(list.begin());
        }
        list.emplace_back(input_key_, t);
    }
    if (t->topo == topo_ && topo_->k == 0) {
        // Same topology: only the forcing changes.
        cur_ = std::move(t);
        load_b();
        refresh_forcing();
        refresh_fast();
    } else {
        load(std::move(t), y1_);
    }
    if (!settle() || !resample_held()) {
        return false;
    }
    arm_settle();
    return true;
}

void EventEngine::arm_settle()
{
    next_settle_ = o_.event_samples && o_.settle_samples && sink_ && topo_->settle > 0.0 ? t_ + topo_->settle : kInf;
}

void EventEngine::emit_ahead(double tau)
{
    const auto& T = *topo_;
    if (xout_.size() != T.n) {
        xout_.setZero(T.n);
    }
    if (T.m > 0) {
        if (T.modal) {
            modal_at(tau, qahead_);
        } else {
            fallback_at(tau, eta_ahead_, nullptr, nullptr);
        }
    }
    auto value = [&](int j) {
        double x = xb0_(j) + (slopes_ ? xb1_(j) * tau : 0.0);
        if (T.m > 0) {
            if (T.modal) {
                double s = 0.0;
                for (int i = 0; i < T.m; ++i) {
                    const int w = T.weight[static_cast<std::size_t>(i)];
                    if (w != 0) {
                        s += w * (T.Wx(j, i) * qahead_(i)).real();
                    }
                }
                x += s;
            } else {
                x += T.Px.row(j).dot(eta_ahead_);
            }
        }
        for (const auto& sn : sines_) {
            x += ((sn.ps(j) + sn.s * sn.pds(j)) * (sn.a * std::exp(sn.s * tau))).imag();
        }
        return x;
    };
    if (sink_unknowns_.empty()) {
        for (int j = 0; j < T.n; ++j) {
            xout_(j) = value(j);
        }
    } else {
        for (const int j : sink_unknowns_) {
            xout_(j) = value(j);
        }
    }
    sink_(t_ + tau, xout_, false);
}

int EventEngine::add_watch(std::vector<std::pair<int, double>> terms, double c, int direction)
{
    watches_.push_back({std::move(terms), c, direction, true});
    if (topo_) {
        refresh_watches();
    }
    return static_cast<int>(watches_.size()) - 1;
}

void EventEngine::set_watch(int id, double c, int direction, bool enabled)
{
    auto& w = watches_[static_cast<std::size_t>(id)];
    w.c = c;
    w.direction = direction;
    w.enabled = enabled;
    if (topo_) {
        refresh_watches();
    }
}

void EventEngine::set_watch(int id, std::vector<std::pair<int, double>> terms, double c, int direction, bool enabled)
{
    watches_[static_cast<std::size_t>(id)].terms = std::move(terms);
    set_watch(id, c, direction, enabled);
}

// --- flow evaluation ---------------------------------------------------------

cd EventEngine::mode_value(int i, double tau, cd* d1, cd* d2) const
{
    const auto& T = *topo_;
    const cd l = T.lambda(i);
    const cd c0 = c0_(i);
    const cd c1 = c1_(i);
    cd v;
    cd a1;
    cd a2;
    if (T.fast[static_cast<std::size_t>(i)]) {
        v = -(c0 + c1 * tau) / l - c1 / (l * l);
        a1 = -c1 / l;
        a2 = 0.0;
        for (const auto& sn : sines_) {
            const cd base = sn.ms(i);
            const cd dp = (base + sn.s * sn.mds(i)) * sn.a / kTwoI;
            const cd dm = -(base + std::conj(sn.s) * sn.mds(i)) * std::conj(sn.a) / kTwoI;
            for (const auto& [d, s] : {std::pair<cd, cd>{dp, sn.s}, std::pair<cd, cd>{dm, std::conj(sn.s)}}) {
                const cd e = std::exp(s * tau) / (s - l);
                v += d * e;
                a1 += d * s * e;
                a2 += d * s * s * e;
            }
        }
    } else {
        if (tau == 0.0) {
            v = q_(i);
        } else {
            const cd z = l * tau;
            cd e;
            cd p1;
            cd p2;
            exp_phi(z, e, p1, p2);
            v = e * q_(i) + c0 * tau * p1 + c1 * tau * tau * p2;
            for (const auto& sn : sines_) {
                const cd base = sn.ms(i);
                const cd dp = (base + sn.s * sn.mds(i)) * sn.a / kTwoI;
                const cd dm = -(base + std::conj(sn.s) * sn.mds(i)) * std::conj(sn.a) / kTwoI;
                for (const auto& [d, s] : {std::pair<cd, cd>{dp, sn.s}, std::pair<cd, cd>{dm, std::conj(sn.s)}}) {
                    // tau e^{l tau} phi1((s - l) tau) = (e^{s tau} - e^{l tau}) / (s - l):
                    // the product form only where (s - l) tau is small (no
                    // cancellation there); otherwise e^{l tau} underflows
                    // while phi1 overflows for a fast mode (0 * inf).
                    const cd w = (s - l) * tau;
                    if (std::norm(w) < 0.25) {
                        v += d * tau * e * phi1(w);
                    } else {
                        v += d * (std::exp(s * tau) - e) / (s - l);
                    }
                }
            }
        }
        if (d1 || d2) {
            cd f = c0 + c1 * tau;
            cd fd = c1;
            for (const auto& sn : sines_) {
                const cd base = sn.ms(i);
                const cd dp = (base + sn.s * sn.mds(i)) * sn.a / kTwoI;
                const cd dm = -(base + std::conj(sn.s) * sn.mds(i)) * std::conj(sn.a) / kTwoI;
                for (const auto& [d, s] : {std::pair<cd, cd>{dp, sn.s}, std::pair<cd, cd>{dm, std::conj(sn.s)}}) {
                    const cd es = tau == 0.0 ? cd(1.0) : std::exp(s * tau);
                    f += d * es;
                    fd += d * s * es;
                }
            }
            a1 = l * v + f;
            a2 = l * a1 + fd;
        }
    }
    if (d1) {
        *d1 = a1;
    }
    if (d2) {
        *d2 = a2;
    }
    return v;
}

void EventEngine::modal_at(double tau, Eigen::VectorXcd& q) const
{
    const int m = topo_->m;
    q.resize(m);
    for (int i = 0; i < m; ++i) {
        q(i) = topo_->weight[static_cast<std::size_t>(i)] != 0 ? mode_value(i, tau, nullptr, nullptr) : cd(0.0);
    }
}

void EventEngine::fallback_at(double tau, Eigen::VectorXd& eta, Eigen::VectorXd* eta1, Eigen::VectorXd* eta2) const
{
    const auto& T = *topo_;
    const int m = T.m;
    const int K = static_cast<int>(sines_.size());
    const int size = m + 2 + 2 * K;
    Eigen::MatrixXd M = Eigen::MatrixXd::Zero(size, size);
    M.topLeftCorner(m, m) = T.F;
    M.block(0, m, m, 1) = f1_;
    M.block(0, m + 1, m, 1) = f0_;
    M(m, m + 1) = 1.0; // w1' = w0
    Eigen::VectorXd z0 = Eigen::VectorXd::Zero(size);
    z0.head(m) = eta_;
    z0(m + 1) = 1.0;
    for (int k = 0; k < K; ++k) {
        const auto& sn = sines_[static_cast<std::size_t>(k)];
        const int r = m + 2 + 2 * k;
        // fz = (fs + s fds) a; Im(fz (re + i im)) = Im(fz) re + Re(fz) im.
        for (int i = 0; i < m; ++i) {
            const cd fz = (sn.fs(i) + sn.s * sn.fds(i)) * sn.a;
            M(i, r) = fz.imag();
            M(i, r + 1) = fz.real();
        }
        M(r, r) = sn.s.real();
        M(r, r + 1) = -sn.s.imag();
        M(r + 1, r) = sn.s.imag();
        M(r + 1, r + 1) = sn.s.real();
        z0(r) = 1.0;
    }
    const Eigen::VectorXd z = expm(M * tau) * z0;
    eta = z.head(m);
    if (eta1 || eta2) {
        Eigen::VectorXd f = f0_ + f1_ * tau;
        Eigen::VectorXd fd = f1_;
        for (const auto& sn : sines_) {
            for (int i = 0; i < m; ++i) {
                const cd fz = (sn.fs(i) + sn.s * sn.fds(i)) * sn.a;
                const cd es = std::exp(sn.s * tau);
                f(i) += (fz * es).imag();
                fd(i) += (fz * sn.s * es).imag();
            }
        }
        const Eigen::VectorXd d1 = T.F * eta + f;
        if (eta1) {
            *eta1 = d1;
        }
        if (eta2) {
            *eta2 = T.F * d1 + fd;
        }
    }
}

void EventEngine::xb_at(int j, double tau, double& v, double& v1, double& v2) const
{
    v = xb0_(j) + xb1_(j) * tau;
    v1 = xb1_(j);
    v2 = 0.0;
    for (const auto& sn : sines_) {
        const cd w = (sn.ps(j) + sn.s * sn.pds(j)) * sn.a * std::exp(sn.s * tau);
        v += w.imag();
        v1 += (w * sn.s).imag();
        v2 += (w * sn.s * sn.s).imag();
    }
}

void EventEngine::guard_at(const GuardState& g, double tau, double& v, double* v1, double* v2) const
{
    const auto& T = *topo_;
    v = g.c;
    double d1 = 0.0;
    double d2 = 0.0;
    if (!g.constant) {
        const bool deriv = v1 || v2;
        if (T.m > 0) {
            if (T.modal) {
                for (int i = 0; i < T.m; ++i) {
                    const double f = T.weight[static_cast<std::size_t>(i)];
                    const cd w = g.gamma(i);
                    if (f == 0.0 || w == 0.0) {
                        continue;
                    }
                    cd a1;
                    cd a2;
                    const cd q = mode_value(i, tau, deriv ? &a1 : nullptr, deriv ? &a2 : nullptr);
                    v += f * (w * q).real();
                    if (deriv) {
                        d1 += f * (w * a1).real();
                        d2 += f * (w * a2).real();
                    }
                }
            } else {
                Eigen::VectorXd e;
                Eigen::VectorXd e1;
                Eigen::VectorXd e2;
                fallback_at(tau, e, deriv ? &e1 : nullptr, deriv ? &e2 : nullptr);
                v += g.gamma_real.dot(e);
                if (deriv) {
                    d1 += g.gamma_real.dot(e1);
                    d2 += g.gamma_real.dot(e2);
                }
            }
        }
        for (const auto& [j, h] : g.terms) {
            double a = 0.0;
            double a1 = 0.0;
            double a2 = 0.0;
            xb_at(j, tau, a, a1, a2);
            v += h * a;
            d1 += h * a1;
            d2 += h * a2;
        }
    }
    if (v1) {
        *v1 = d1;
    }
    if (v2) {
        *v2 = d2;
    }
}

double EventEngine::guard_tolerance(const GuardState& g) const
{
    double scale = std::fabs(g.c);
    for (const auto& [j, h] : g.terms) {
        scale += std::fabs(h * value(j));
    }
    return 1e-12 * (1e-3 + scale);
}

double EventEngine::guard_bound(const GuardState& g, double ta, double tb) const
{
    const auto& T = *topo_;
    const double dt = tb - ta;
    double bound = 0.0;
    auto exp_max = [&](cd s) { return std::exp(std::max(s.real() * ta, s.real() * tb)); };
    if (T.m > 0 && T.modal) {
        for (int i = 0; i < T.m; ++i) {
            const double w = g.gamma_weight(i);
            if (w == 0.0) {
                continue;
            }
            const cd qa = mode_value(i, ta, nullptr, nullptr);
            const cd l = T.lambda(i);
            const cd c0 = c0_(i);
            const cd c1 = c1_(i);
            double b2 = 0.0;
            double sine_part = 0.0;
            bool resonant = false;
            cd lam2h = l * l * qa + l * (c0 + c1 * ta) + c1;
            double bc = std::abs(c0 + c1 * ta) + std::abs(c1) * dt;
            double bc1 = std::abs(c1);
            for (const auto& sn : sines_) {
                const cd base = sn.ms(i);
                const cd dp = (base + sn.s * sn.mds(i)) * sn.a / kTwoI;
                const cd dm = -(base + std::conj(sn.s) * sn.mds(i)) * std::conj(sn.a) / kTwoI;
                for (const auto& [d, s] : {std::pair<cd, cd>{dp, sn.s}, std::pair<cd, cd>{dm, std::conj(sn.s)}}) {
                    const cd gap = s - l;
                    const double em = exp_max(s);
                    bc += std::abs(d) * em;
                    bc1 += std::abs(d) * std::abs(s) * em;
                    if (std::abs(gap) < 1e-9 * (std::abs(s) + std::abs(l) + 1.0)) {
                        resonant = true;
                        continue;
                    }
                    lam2h -= l * l * d * std::exp(s * ta) / gap;
                    sine_part += std::abs(d) * std::norm(s) / std::abs(gap) * em;
                }
            }
            if (T.fast[static_cast<std::size_t>(i)]) {
                b2 = sine_part;
            } else if (resonant) {
                const double grow = std::exp(std::max(0.0, l.real()) * dt);
                const double bq = grow * (std::abs(qa) + dt * bc);
                b2 = std::norm(l) * bq + std::abs(l) * bc + bc1;
            } else {
                b2 = std::abs(lam2h) * std::max(1.0, std::exp(l.real() * dt)) + sine_part;
            }
            bound += w * b2;
        }
    } else if (T.m > 0) {
        // Crude norm bound for the matrix-exponential fallback.
        Eigen::VectorXd e;
        fallback_at(ta, e, nullptr, nullptr);
        const double fn = T.F.cwiseAbs().rowwise().sum().maxCoeff();
        double bf = (f0_ + f1_ * ta).cwiseAbs().maxCoeff() + f1_.cwiseAbs().maxCoeff() * dt;
        double bf1 = f1_.cwiseAbs().maxCoeff();
        for (const auto& sn : sines_) {
            const double amp = ((sn.fs + sn.fds * std::abs(sn.s)).cwiseAbs().maxCoeff()) * std::abs(sn.a) * exp_max(sn.s);
            bf += amp;
            bf1 += amp * std::abs(sn.s);
        }
        const double be = std::exp(fn * dt) * (e.cwiseAbs().maxCoeff() + dt * bf);
        bound += g.gamma_real.cwiseAbs().sum() * (fn * fn * be + fn * bf + bf1);
    }
    for (const auto& [j, h] : g.terms) {
        for (const auto& sn : sines_) {
            bound += std::fabs(h) * std::abs((sn.ps(j) + sn.s * sn.pds(j)) * sn.a) * std::norm(sn.s) * exp_max(sn.s);
        }
    }
    return bound;
}

double EventEngine::find_root(const GuardState& g, double limit, double tol) const
{
    // G = sigma g + tol must stay >= 0; the first tau where it goes below.
    double sigma = 1.0;
    if (g.watch >= 0) {
        double v0 = 0.0;
        double v1 = 0.0;
        guard_at(g, 0.0, v0, &v1, nullptr);
        if (g.direction > 0) {
            sigma = -1.0;
        } else if (g.direction == 0) {
            sigma = (v0 > 0.0 || (v0 == 0.0 && v1 >= 0.0)) ? 1.0 : -1.0;
        }
        if (sigma * v0 < 0.0) {
            // Already on the far side: it fires only after coming back.
            sigma = -sigma;
        }
        tol = 0.0;
    }
    if (g.constant) {
        return sigma * g.c + tol < 0.0 ? 0.0 : kInf;
    }
    auto G = [&](double tau, double* d1) {
        double v = 0.0;
        double v1 = 0.0;
        guard_at(g, tau, v, d1 ? &v1 : nullptr, nullptr);
        if (d1) {
            *d1 = sigma * v1;
        }
        return sigma * v + tol;
    };
    // Without sine sources the second derivative of mode i over [ta, ta +
    // dt] is its value at ta times e^{lambda (tau - ta)} (v'' = lambda v' +
    // c1, so v''' = lambda v''): the bound is sum f |gamma| |v''(ta)|
    // max(1, e^{Re lambda dt}), from the evaluation at ta that the search
    // makes anyway. guard_bound gives the same number with a second
    // evaluation per bound; it stays for sines and the fallback.
    const auto& T = *topo_;
    const bool quick = sines_.empty() && (T.m == 0 || T.modal);
    if (quick) {
        bound_w_.assign(static_cast<std::size_t>(T.m), 0.0);
    }
    auto G_at = [&](double tau, double* d1) {
        if (!quick) {
            return G(tau, d1);
        }
        double v = g.c;
        double s1 = 0.0;
        for (int i = 0; i < T.m; ++i) {
            const double gw = g.gamma_weight(i);
            if (gw == 0.0) {
                continue;
            }
            const double f = T.weight[static_cast<std::size_t>(i)];
            const cd w = g.gamma(i);
            cd a1;
            cd a2;
            const cd q = mode_value(i, tau, &a1, &a2);
            v += f * (w * q).real();
            s1 += f * (w * a1).real();
            bound_w_[static_cast<std::size_t>(i)] = gw * std::sqrt(std::norm(a2));
        }
        for (const auto& [j, h] : g.terms) {
            v += h * (xb0_(j) + xb1_(j) * tau);
            s1 += h * xb1_(j);
        }
        *d1 = sigma * s1;
        return sigma * v + tol;
    };
    auto bound = [&](double ta, double dt) {
        if (!quick) {
            return guard_bound(g, ta, ta + dt);
        }
        double b = 0.0;
        for (int i = 0; i < T.m; ++i) {
            const double w = bound_w_[static_cast<std::size_t>(i)];
            if (w != 0.0) {
                const double re = T.lambda(i).real();
                b += re > 0.0 ? w * std::exp(re * dt) : w;
            }
        }
        return b;
    };
    double ta = 0.0;
    double ga1 = 0.0;
    double ga = G_at(0.0, &ga1);
    if (ga < 0.0) {
        return 0.0;
    }
    if (limit <= 0.0) {
        return kInf;
    }
    double step = limit;
    const double min_step = 1e-18 + 1e-15 * limit;
    auto refine = [&](double lo, double hi, double glo, double ghi) {
        int side = 0;
        for (int it = 0; it < 200; ++it) {
            if (hi - lo <= std::max(4.0 * std::numeric_limits<double>::epsilon() * hi, 1e-19)) {
                break;
            }
            double mid = lo + (hi - lo) * glo / (glo - ghi);
            if (!(mid > lo && mid < hi) || it % 8 == 7) {
                mid = 0.5 * (lo + hi);
            }
            const double gm = G(mid, nullptr);
            if (gm < 0.0) {
                hi = mid;
                ghi = gm;
                if (side == -1) {
                    glo *= 0.5;
                }
                side = -1;
            } else {
                lo = mid;
                glo = gm;
                if (side == 1) {
                    ghi *= 0.5;
                }
                side = 1;
            }
        }
        return hi;
    };
    // With a tolerance, any G in [-tol, 0) is an acceptable event instant
    // (the guard is past its boundary by tol to 2 tol). Newton aimed at the
    // middle of that band, from whichever end of the bracket is nearer,
    // lands in it after two or three evaluations where the bracketing
    // search above needs about seven; regula falsi and bisection take over
    // when a Newton step leaves the bracket.
    auto refine_newton = [&](double lo, double hi, double glo, double ghi, double g1lo, double g1hi) {
        const double aim = -0.5 * tol;
        for (int it = 0; it < 200; ++it) {
            if (hi - lo <= std::max(4.0 * std::numeric_limits<double>::epsilon() * hi, 1e-19)) {
                break;
            }
            const bool from_lo = std::fabs(glo - aim) <= std::fabs(ghi - aim);
            const double gp = from_lo ? glo : ghi;
            const double g1p = from_lo ? g1lo : g1hi;
            double mid = g1p != 0.0 ? (from_lo ? lo : hi) - (gp - aim) / g1p : lo;
            if (!(mid > lo && mid < hi)) {
                mid = lo + (hi - lo) * glo / (glo - ghi);
            }
            if (!(mid > lo && mid < hi) || it % 8 == 7) {
                mid = 0.5 * (lo + hi);
            }
            double gm1 = 0.0;
            const double gm = G_at(mid, &gm1);
            if (gm < 0.0) {
                if (gm >= -tol) {
                    return mid;
                }
                hi = mid;
                ghi = gm;
                g1hi = gm1;
            } else {
                lo = mid;
                glo = gm;
                g1lo = gm1;
            }
        }
        return hi;
    };
    while (ta < limit) {
        const double dt = std::min(step, limit - ta);
        if (dt <= 0.0) {
            break;
        }
        const double m2 = bound(ta, dt);
        const double lower = ga + ga1 * dt - 0.5 * m2 * dt * dt;
        if (lower > 0.0 && ga >= 0.0) {
            ta += dt;
            if (ta >= limit) {
                break;
            }
            ga = G_at(ta, &ga1);
            step = 2.0 * dt;
            continue;
        }
        if (std::fabs(ga1) > m2 * dt || dt <= min_step) {
            double gb1 = 0.0;
            const double gb = G_at(ta + dt, &gb1);
            if (gb < 0.0) {
                if (tol > 0.0 && gb >= -tol) {
                    return ta + dt;
                }
                return tol > 0.0 ? refine_newton(ta, ta + dt, ga, gb, ga1, gb1) : refine(ta, ta + dt, ga, gb);
            }
            ta += dt;
            ga = gb;
            ga1 = gb1;
            step = 2.0 * dt;
            continue;
        }
        // The longest stretch this bound clears: the positive root of
        // ga + ga1 x - m2 x^2 / 2. The bound over a shorter stretch is no
        // larger (every term grows with the interval), so it holds there;
        // halving towards it would cost a bound per halving (a stiff mode
        // just after an event: from the output step down to nanoseconds).
        if (ga > 0.0 && m2 > 0.0) {
            const double x = 0.999 * (ga1 + std::sqrt(ga1 * ga1 + 2.0 * m2 * ga)) / m2;
            if (x > min_step && x < dt) {
                ta += x;
                if (ta >= limit) {
                    break;
                }
                ga = G_at(ta, &ga1);
                step = dt;
                continue;
            }
        }
        step = 0.5 * dt;
    }
    return kInf;
}

void EventEngine::move_origin(double tau)
{
    if (tau <= 0.0) {
        return;
    }
    const auto& T = *topo_;
    if (T.m > 0) {
        if (T.modal) {
            modal_at(tau, qtmp_);
            q_.swap(qtmp_);
            if (slopes_) {
                c0_ += c1_ * tau;
            }
        } else {
            Eigen::VectorXd e;
            fallback_at(tau, e, nullptr, nullptr);
            eta_ = e;
            if (slopes_) {
                f0_ += f1_ * tau;
            }
            ++stats_.fallback_steps;
        }
    }
    for (auto& sn : sines_) {
        sn.a *= std::exp(sn.s * tau);
    }
    for (auto& p : pieces_) {
        p.p0 += p.p1 * tau;
        if (p.has_sine) {
            p.a *= std::exp(p.s * tau);
        }
    }
    if (slopes_) {
        b0_ += b1_ * tau;
        xb0_ += xb1_ * tau;
    }
    t_ += tau;
    ++stats_.steps;
}

void EventEngine::held_state()
{
    // Only the entries the sources read (the rest is not used).
    const int n = topo_->n;
    if (hx_.size() != n) {
        hx_.setZero(n);
        hd_.setZero(n);
        hxt_.setZero(n);
    }
    const auto& T = *topo_;
    if (T.m == 0 || !T.modal) {
        for (const int j : held_unknowns_) {
            hx_(j) = x_at(j);
            hd_(j) = slope(j);
        }
        return;
    }
    // slope(j) for each, with the modes' derivatives computed once.
    ha1_.resize(T.m);
    for (int i = 0; i < T.m; ++i) {
        cd a2;
        ha1_(i) = 0.0;
        if (T.weight[static_cast<std::size_t>(i)] != 0) {
            mode_value(i, 0.0, &ha1_(i), &a2);
        }
    }
    for (const int j : held_unknowns_) {
        hx_(j) = x_at(j);
        double d1 = 0.0;
        for (int i = 0; i < T.m; ++i) {
            const double f = T.weight[static_cast<std::size_t>(i)];
            const cd w = T.Wx(j, i);
            if (f == 0.0 || w == 0.0) {
                continue;
            }
            d1 += f * (w * ha1_(i)).real();
        }
        double a = 0.0;
        double a1 = 0.0;
        double a2 = 0.0;
        xb_at(j, 0.0, a, a1, a2);
        hd_(j) = d1 + a1;
    }
}

double EventEngine::x_at(int j) const
{
    // One entry of x_now, with the same arithmetic (the same value).
    const auto& T = *topo_;
    double x = xb0_(j);
    if (T.m > 0) {
        if (T.modal) {
            double s = 0.0;
            for (int i = 0; i < T.m; ++i) {
                const int w = T.weight[static_cast<std::size_t>(i)];
                if (w != 0) {
                    s += w * (T.Wx(j, i) * q_(i)).real();
                }
            }
            x += s;
        } else {
            x += T.Px.row(j).dot(eta_);
        }
    }
    for (const auto& sn : sines_) {
        x += ((sn.ps(j) + sn.s * sn.pds(j)) * sn.a).imag();
    }
    return x;
}

void EventEngine::x_now(Eigen::VectorXd& x) const
{
    const auto& T = *topo_;
    x = xb0_;
    if (T.m > 0) {
        if (T.modal) {
            for (int j = 0; j < T.n; ++j) {
                double s = 0.0;
                for (int i = 0; i < T.m; ++i) {
                    const int w = T.weight[static_cast<std::size_t>(i)];
                    if (w != 0) {
                        s += w * (T.Wx(j, i) * q_(i)).real();
                    }
                }
                x(j) += s;
            }
        } else {
            x.noalias() += T.Px * eta_;
        }
    }
    for (const auto& sn : sines_) {
        for (int j = 0; j < T.n; ++j) {
            x(j) += ((sn.ps(j) + sn.s * sn.pds(j)) * sn.a).imag();
        }
    }
}

void EventEngine::state(Eigen::VectorXd& x) const
{
    x_now(x);
}

void EventEngine::state(Eigen::VectorXd& x, std::span<const int> unknowns) const
{
    if (x.size() != topo_->n) {
        x.setZero(topo_->n);
    }
    for (const int j : unknowns) {
        x(j) = x_at(j);
    }
}

double EventEngine::value(int j) const
{
    return x_at(j);
}

double EventEngine::slope(int j) const
{
    // guard_at's first derivative for the guard x(j), without building one.
    const auto& T = *topo_;
    double d1 = 0.0;
    if (T.m > 0) {
        if (T.modal) {
            for (int i = 0; i < T.m; ++i) {
                const double f = T.weight[static_cast<std::size_t>(i)];
                const cd w = T.Wx(j, i);
                if (f == 0.0 || w == 0.0) {
                    continue;
                }
                cd a1;
                cd a2;
                mode_value(i, 0.0, &a1, &a2);
                d1 += f * (w * a1).real();
            }
        } else {
            Eigen::VectorXd e;
            Eigen::VectorXd e1;
            fallback_at(0.0, e, &e1, nullptr);
            d1 += T.Px.row(j).dot(e1);
        }
    }
    double a = 0.0;
    double a1 = 0.0;
    double a2 = 0.0;
    xb_at(j, 0.0, a, a1, a2);
    return d1 + a1;
}

void EventEngine::emit(bool event)
{
    if (!sink_) {
        return;
    }
    if (sink_unknowns_.empty()) {
        x_now(xout_);
    } else {
        state(xout_, sink_unknowns_);
    }
    sink_(t_, xout_, event);
}

EventEngine::Stop EventEngine::fire_watch(int watch)
{
    ++stats_.watch_events;
    watches_[static_cast<std::size_t>(watch)].enabled = false;
    refresh_watches();
    Stop stop;
    stop.kind = Stop::Kind::watch;
    stop.watch = watch;
    return stop;
}

EventEngine::Stop EventEngine::advance(double t_end)
{
    Stop stop;
    if (!ok() || !topo_) {
        stop.kind = Stop::Kind::error;
        return stop;
    }
    while (t_ < t_end) {
        const double target = std::min({t_end, next_break_, next_sample_});
        const double H = std::max(0.0, target - t_);
        double best = H;
        const GuardState* hit = nullptr;
        if (t_ + H >= clear_until_) {
            // Without sines the search reaches past the output samples to
            // the next breakpoint (at most 1000 samples ahead): a guard that
            // does not fire there needs no new search at each sample.
            double reach = H;
            if (sines_.empty() && (topo_->m == 0 || topo_->modal)) {
                const double ahead = o_.output_step > 0.0 ? 1000.0 * o_.output_step : 0.0;
                reach = std::max(H, std::min(next_break_, t_ + std::max(H, ahead)) - t_);
            }
            best = reach;
            auto consider = [&](const GuardState& g) {
                const double tol = g.slot >= 0 ? guard_tolerance(g) : 0.0;
                const double tau = find_root(g, best, tol);
                if (tau < best || (tau == 0.0 && best == 0.0 && !hit && tau <= H)) {
                    best = tau;
                    hit = &g;
                }
            };
            const auto& tr = *cur_;
            if (tr.constants_hold) {
                for (const int k : tr.active) {
                    consider(tr.guards[static_cast<std::size_t>(k)]);
                }
            } else {
                for (const auto& g : tr.guards) {
                    consider(g);
                }
            }
            for (const auto& g : watch_guards_) {
                consider(g);
            }
            if (hit && (best < H || best == 0.0)) {
                clear_until_ = -1.0;
            } else {
                // Nothing fires before t_ + best (a later root, or the reach).
                clear_until_ = t_ + best;
                hit = nullptr;
                best = H;
            }
        }
        if (next_settle_ - t_ <= (hit ? best : H)) {
            // The fast modes have settled within this interval: a sample
            // there, on the same flow (the interval is not cut).
            emit_ahead(std::max(0.0, next_settle_ - t_));
            next_settle_ = kInf;
        }
        if (!hit) {
            move_origin(H);
            t_ = std::max(t_, target);
        } else {
            move_origin(best);
        }
        if (hit) {
            const int slot = hit->slot;
            const int next_state = hit->next;
            const int watch = hit->watch;
            if (watch >= 0) {
                return fire_watch(watch);
            }
            // Zeno diagnostic: a run of mode events each less than 1 ps after
            // the previous one (chattering at a threshold without hysteresis,
            // a sliding mode) stops the run instead of crawling forever.
            if (t_ - events_here_t_ < 1e-12) {
                if (++events_here_ > o_.max_events_per_instant) {
                    const auto& sl = c_.slots[static_cast<std::size_t>(slot)];
                    char when[64];
                    std::snprintf(when, sizeof when, "%.12g", t_);
                    error_ = "Zeno: more than " + std::to_string(o_.max_events_per_instant)
                           + " mode events less than 1 ps apart at t = " + when + " s ("
                           + c_.deck().elements[static_cast<std::size_t>(sl.element)].name
                           + " switching back and forth)";
                    stop.kind = Stop::Kind::error;
                    return stop;
                }
            } else {
                events_here_ = 0;
            }
            events_here_t_ = t_;
            if (o_.event_samples) {
                emit(true);
            }
            const bool watching = !watch_guards_.empty();
            if (watching) {
                watch_values(watch_before_);
            }
            current_y1(y1_);
            next_ = cur_->modes;
            next_[static_cast<std::size_t>(slot)] = next_state;
            auto t = trial_for(next_);
            if (!t) {
                stop.kind = Stop::Kind::error;
                return stop;
            }
            load(std::move(t), y1_);
            if (!settle() || !resample_held()) {
                stop.kind = Stop::Kind::error;
                return stop;
            }
            arm_settle();
            ++stats_.events;
            if (o_.event_samples) {
                emit(true);
            }
            if (watching) {
                if (const int w = jumped_watch(watch_before_); w >= 0) {
                    return fire_watch(w);
                }
            }
            continue;
        }
        const double eps = 1e-15 + 1e-13 * std::fabs(t_);
        int jumped = -1;
        if (t_ + eps >= next_break_) {
            const bool watching = !watch_guards_.empty();
            if (watching) {
                watch_values(watch_before_);
            }
            update_pieces(false);
            if (!ok()) {
                stop.kind = Stop::Kind::error;
                return stop;
            }
            if (watching) {
                jumped = jumped_watch(watch_before_);
            }
        }
        if (o_.output_step > 0.0 && t_ + eps >= next_sample_) {
            emit(false);
            ++sample_index_;
            next_sample_ = static_cast<double>(sample_index_) * o_.output_step;
        }
        if (jumped >= 0) {
            return fire_watch(jumped); // after the grid sample of this instant
        }
    }
    return stop;
}

bool EventEngine::replace_circuit(Circuit circuit)
{
    if (!topo_) {
        c_ = std::move(circuit);
        *this = EventEngine(std::move(c_), o_);
        return ok();
    }
    Eigen::VectorXd x;
    x_now(x);
    std::map<std::string, double> by_name;
    for (int j = 0; j < c_.size(); ++j) {
        by_name[c_.names[static_cast<std::size_t>(j)]] = x(j);
    }
    std::map<std::string, double> inputs;
    for (std::size_t k = 0; k < c_.inputs.size(); ++k) {
        inputs[c_.inputs[k].name] = inputs_[k];
    }
    const double t = t_;
    auto watches = watches_;
    EventEngine fresh(std::move(circuit), o_);
    if (!fresh.ok()) {
        error_ = fresh.error();
        return false;
    }
    fresh.sink_ = sink_;
    fresh.sink_unknowns_ = sink_unknowns_;
    for (std::size_t k = 0; k < fresh.c_.inputs.size(); ++k) {
        auto it = inputs.find(fresh.c_.inputs[k].name);
        if (it != inputs.end()) {
            fresh.inputs_[k] = it->second;
        }
    }
    *this = std::move(fresh);
    watches_ = std::move(watches);
    t_ = t;
    {
        // The settled nodes go on from where they were (SN-326).
        std::vector<double> nodes(static_cast<std::size_t>(c_.node_count), 0.0);
        for (int j = 0; j < c_.node_count; ++j) {
            const auto it = by_name.find(c_.names[static_cast<std::size_t>(j)]);
            if (it != by_name.end()) {
                nodes[static_cast<std::size_t>(j)] = it->second;
            }
        }
        c_.reset_solves(&nodes);
    }
    c_.evaluate_parameters(inputs_, params_);
    update_pieces(true);
    Eigen::VectorXd xn = Eigen::VectorXd::Zero(c_.size());
    for (int j = 0; j < c_.size(); ++j) {
        const auto it = by_name.find(c_.names[static_cast<std::size_t>(j)]);
        if (it != by_name.end()) {
            xn(j) = it->second;
        }
    }
    const Eigen::VectorXd charge = c_.E() * xn;
    y1_ = st_.r > 0 ? Eigen::VectorXd(st_.E11inv * (st_.V1.transpose() * charge)) : Eigen::VectorXd();
    auto tr = trial_for(c_.initial_modes());
    if (!tr) {
        return false;
    }
    load(std::move(tr), y1_);
    if (!settle() || !resample_held()) {
        return false;
    }
    sample_index_ = o_.output_step > 0.0 ? static_cast<long long>(std::floor(t / o_.output_step)) + 1 : 0;
    next_sample_ = o_.output_step > 0.0 ? static_cast<double>(sample_index_) * o_.output_step : kInf;
    return true;
}

std::int64_t EventCircuitEngine::now_ns() const
{
    return static_cast<std::int64_t>(std::floor(e_->time() * 1e9 + 1e-6));
}

double EventCircuitEngine::now_fraction_ns() const
{
    return e_->time() * 1e9 - static_cast<double>(now_ns());
}

int EventCircuitEngine::advance_to(std::int64_t t_ns)
{
    const auto stop = e_->advance(static_cast<double>(t_ns) * 1e-9);
    if (stop.kind == EventEngine::Stop::Kind::error) {
        return -2;
    }
    return stop.kind == EventEngine::Stop::Kind::watch ? stop.watch : -1;
}

} // namespace simnodus::analog
