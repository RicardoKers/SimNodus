// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/topology.hpp"

#include <Eigen/Eigenvalues>
#include <Eigen/LU>
#include <Eigen/SVD>

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <numeric>

namespace simnodus::analog {

namespace {

int find_root(std::vector<int>& parent, int i)
{
    while (parent[static_cast<std::size_t>(i)] != i) {
        parent[static_cast<std::size_t>(i)] = parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(i)])];
        i = parent[static_cast<std::size_t>(i)];
    }
    return i;
}

bool finite(const Eigen::MatrixXd& m)
{
    return m.allFinite();
}

} // namespace

void equilibrate(const Eigen::MatrixXd& A, Eigen::VectorXd& dr, Eigen::VectorXd& dc)
{
    const auto rows = A.rows();
    const auto cols = A.cols();
    dr = Eigen::VectorXd::Ones(rows);
    dc = Eigen::VectorXd::Ones(cols);
    for (int iteration = 0; iteration < 30; ++iteration) {
        bool done = true;
        Eigen::VectorXd rmax = Eigen::VectorXd::Zero(rows);
        Eigen::VectorXd cmax = Eigen::VectorXd::Zero(cols);
        for (Eigen::Index j = 0; j < cols; ++j) {
            for (Eigen::Index i = 0; i < rows; ++i) {
                const double v = std::fabs(dr(i) * A(i, j) * dc(j));
                rmax(i) = std::max(rmax(i), v);
                cmax(j) = std::max(cmax(j), v);
            }
        }
        for (Eigen::Index i = 0; i < rows; ++i) {
            if (rmax(i) > 0.0) {
                if (std::fabs(rmax(i) - 1.0) > 0.25) {
                    done = false;
                }
                dr(i) /= std::sqrt(rmax(i));
            }
        }
        for (Eigen::Index j = 0; j < cols; ++j) {
            if (cmax(j) > 0.0) {
                if (std::fabs(cmax(j) - 1.0) > 0.25) {
                    done = false;
                }
                dc(j) /= std::sqrt(cmax(j));
            }
        }
        if (done) {
            break;
        }
    }
}

Structure make_structure(const Eigen::MatrixXd& E, int node_count, const std::vector<std::pair<int, int>>& capacitor_edges,
                         const std::vector<int>& inductor_branches)
{
    Structure s;
    const int n = static_cast<int>(E.rows());
    s.n = n;
    const int ground = node_count;
    std::vector<int> parent(static_cast<std::size_t>(node_count + 1));
    std::iota(parent.begin(), parent.end(), 0);
    std::vector<char> touched(static_cast<std::size_t>(node_count + 1), 0);
    for (auto [a, b] : capacitor_edges) {
        const int ia = a < 0 ? ground : a;
        const int ib = b < 0 ? ground : b;
        if (ia == ib) {
            continue;
        }
        touched[static_cast<std::size_t>(ia)] = 1;
        touched[static_cast<std::size_t>(ib)] = 1;
        parent[static_cast<std::size_t>(find_root(parent, ia))] = find_root(parent, ib);
    }
    std::vector<Eigen::VectorXd> v1;
    std::vector<Eigen::VectorXd> v2;
    auto unit = [&](int i) {
        Eigen::VectorXd e = Eigen::VectorXd::Zero(n);
        e(i) = 1.0;
        return e;
    };
    std::map<int, std::vector<int>> components;
    for (int i = 0; i < node_count; ++i) {
        if (touched[static_cast<std::size_t>(i)]) {
            components[find_root(parent, i)].push_back(i);
        } else {
            v2.push_back(unit(i));
        }
    }
    const int ground_root = find_root(parent, ground);
    for (const auto& [root, nodes] : components) {
        if (root == ground_root) {
            for (int i : nodes) {
                v1.push_back(unit(i));
            }
            continue;
        }
        // Floating: Helmert basis of the zero-sum subspace, and the common mode.
        const int m = static_cast<int>(nodes.size());
        for (int k = 1; k < m; ++k) {
            Eigen::VectorXd h = Eigen::VectorXd::Zero(n);
            const double scale = 1.0 / std::sqrt(static_cast<double>(k) * (k + 1));
            for (int j = 0; j < k; ++j) {
                h(nodes[static_cast<std::size_t>(j)]) = scale;
            }
            h(nodes[static_cast<std::size_t>(k)]) = -k * scale;
            v1.push_back(h);
        }
        Eigen::VectorXd c = Eigen::VectorXd::Zero(n);
        for (int i : nodes) {
            c(i) = 1.0 / std::sqrt(static_cast<double>(m));
        }
        v2.push_back(c);
    }
    std::vector<char> is_inductor(static_cast<std::size_t>(n), 0);
    for (int j : inductor_branches) {
        is_inductor[static_cast<std::size_t>(j)] = 1;
    }
    for (int j = node_count; j < n; ++j) {
        (is_inductor[static_cast<std::size_t>(j)] ? v1 : v2).push_back(unit(j));
    }
    s.r = static_cast<int>(v1.size());
    s.V1.resize(n, s.r);
    s.V2.resize(n, n - s.r);
    for (int k = 0; k < s.r; ++k) {
        s.V1.col(k) = v1[static_cast<std::size_t>(k)];
    }
    for (int k = 0; k < n - s.r; ++k) {
        s.V2.col(k) = v2[static_cast<std::size_t>(k)];
    }
    auto nonzeros = [n](const Eigen::MatrixXd& V) {
        std::vector<std::vector<std::pair<int, double>>> c(static_cast<std::size_t>(V.cols()));
        for (Eigen::Index k = 0; k < V.cols(); ++k) {
            for (int i = 0; i < n; ++i) {
                if (V(i, k) != 0.0) {
                    c[static_cast<std::size_t>(k)].emplace_back(i, V(i, k));
                }
            }
        }
        return c;
    };
    s.V1c = nonzeros(s.V1);
    s.V2c = nonzeros(s.V2);
    s.E11 = s.V1.transpose() * E * s.V1;
    if (s.r > 0) {
        Eigen::VectorXd dr;
        Eigen::VectorXd dc;
        equilibrate(s.E11, dr, dc);
        Eigen::FullPivLU<Eigen::MatrixXd> slu(dr.asDiagonal() * s.E11 * dc.asDiagonal());
        if (slu.rank() < s.r) {
            s.error = "the capacitance/inductance matrix is singular (perfectly coupled inductors?)";
            return s;
        }
        s.E11inv = dc.asDiagonal() * slu.inverse() * dr.asDiagonal();
    }
    const double residual = s.r < n ? (E * s.V2).cwiseAbs().maxCoeff() : 0.0;
    if (residual > 1e-9 * std::max(1e-300, E.cwiseAbs().maxCoeff())) {
        s.error = "internal: the algebraic basis is not in the null space of E";
    }
    return s;
}

std::size_t Topology::bytes() const
{
    const auto real = [](const Eigen::MatrixXd& m) { return static_cast<std::size_t>(m.size()) * sizeof(double); };
    const auto cplx = [](const Eigen::MatrixXcd& m) { return static_cast<std::size_t>(m.size()) * 2 * sizeof(double); };
    return real(F) + real(Gb) + real(Gd) + real(Px) + real(Pb) + real(Pd) + real(Z) + real(Zt) + real(Ycon) + real(Yd)
         + real(N) + real(Wb) + real(Jp) + cplx(X) + cplx(Xinv) + cplx(Wx) + cplx(XGb) + cplx(XGd) + sizeof(Topology);
}

namespace {

using Columns = std::vector<std::vector<std::pair<int, double>>>;

// M V, V given by its columns' nonzeros.
Eigen::MatrixXd times(const Eigen::MatrixXd& M, const Columns& V)
{
    Eigen::MatrixXd out = Eigen::MatrixXd::Zero(M.rows(), static_cast<Eigen::Index>(V.size()));
    for (std::size_t k = 0; k < V.size(); ++k) {
        for (const auto& [i, v] : V[k]) {
            out.col(static_cast<Eigen::Index>(k)) += v * M.col(i);
        }
    }
    return out;
}

// V' M.
Eigen::MatrixXd transposed_times(const Columns& V, const Eigen::MatrixXd& M)
{
    Eigen::MatrixXd out = Eigen::MatrixXd::Zero(static_cast<Eigen::Index>(V.size()), M.cols());
    for (std::size_t k = 0; k < V.size(); ++k) {
        for (const auto& [i, v] : V[k]) {
            out.row(static_cast<Eigen::Index>(k)) += v * M.row(i);
        }
    }
    return out;
}

// V M, V with `rows` rows.
Eigen::MatrixXd times(const Columns& V, Eigen::Index rows, const Eigen::MatrixXd& M)
{
    Eigen::MatrixXd out = Eigen::MatrixXd::Zero(rows, M.cols());
    for (std::size_t k = 0; k < V.size(); ++k) {
        for (const auto& [i, v] : V[k]) {
            out.row(i) += v * M.row(static_cast<Eigen::Index>(k));
        }
    }
    return out;
}

Eigen::MatrixXd pick(const Eigen::MatrixXd& M, const std::vector<int>& rows, const std::vector<int>& cols)
{
    Eigen::MatrixXd out(static_cast<Eigen::Index>(rows.size()), static_cast<Eigen::Index>(cols.size()));
    for (std::size_t i = 0; i < rows.size(); ++i) {
        for (std::size_t j = 0; j < cols.size(); ++j) {
            out(static_cast<Eigen::Index>(i), static_cast<Eigen::Index>(j)) = M(rows[i], cols[j]);
        }
    }
    return out;
}

Eigen::MatrixXd pick_rows(const Eigen::MatrixXd& M, const std::vector<int>& rows)
{
    Eigen::MatrixXd out(static_cast<Eigen::Index>(rows.size()), M.cols());
    for (std::size_t i = 0; i < rows.size(); ++i) {
        out.row(static_cast<Eigen::Index>(i)) = M.row(rows[i]);
    }
    return out;
}

Eigen::MatrixXd pick_cols(const Eigen::MatrixXd& M, const std::vector<int>& cols)
{
    Eigen::MatrixXd out(M.rows(), static_cast<Eigen::Index>(cols.size()));
    for (std::size_t j = 0; j < cols.size(); ++j) {
        out.col(static_cast<Eigen::Index>(j)) = M.col(cols[j]);
    }
    return out;
}

// Singular perturbation of the states whose own rate exceeds the fast rate:
// eta_f = -Fff^-1 (Ffs eta_s + Gb_f b + Gd_f b'), substituted everywhere.
// Skipped (left to the modal form) when the fast block has an eigenvalue
// slower than the fast rate, i.e. the split by the diagonal is not a split
// of time scales.
void eliminate_fast(Topology& t, const TopologyOptions& o)
{
    const int m = t.m;
    std::vector<int> fast;
    std::vector<int> slow;
    for (int i = 0; i < m; ++i) {
        (std::fabs(t.F(i, i)) > o.fast_rate ? fast : slow).push_back(i);
    }
    if (fast.empty()) {
        return;
    }
    const Eigen::MatrixXd Fff = pick(t.F, fast, fast);
    {
        Eigen::EigenSolver<Eigen::MatrixXd> fe(Fff, false);
        if (fe.info() != Eigen::Success) {
            return;
        }
        for (Eigen::Index i = 0; i < fe.eigenvalues().size(); ++i) {
            if (!(fe.eigenvalues()(i).real() < -o.fast_rate)) {
                return;
            }
        }
    }
    Eigen::VectorXd dr;
    Eigen::VectorXd dc;
    equilibrate(Fff, dr, dc);
    Eigen::FullPivLU<Eigen::MatrixXd> lu(dr.asDiagonal() * Fff * dc.asDiagonal());
    if (!lu.isInvertible()) {
        return;
    }
    auto solve = [&](const Eigen::MatrixXd& rhs) -> Eigen::MatrixXd {
        return dc.asDiagonal() * lu.solve(dr.asDiagonal() * rhs);
    };
    const Eigen::MatrixXd K = solve(pick(t.F, fast, slow));     // nf x ns
    const Eigen::MatrixXd Kb = solve(pick_rows(t.Gb, fast));    // nf x n
    const Eigen::MatrixXd Fsf = pick(t.F, slow, fast);
    const Eigen::MatrixXd Pxf = pick_cols(t.Px, fast);
    const Eigen::MatrixXd Zf = pick_cols(t.Z, fast);
    Eigen::MatrixXd F = pick(t.F, slow, slow) - Fsf * K;
    Eigen::MatrixXd Gb = pick_rows(t.Gb, slow) - Fsf * Kb;
    Eigen::MatrixXd Gd = pick_rows(t.Gd, slow);
    Eigen::MatrixXd Px = pick_cols(t.Px, slow) - Pxf * K;
    Eigen::MatrixXd Pb = t.Pb - Pxf * Kb;
    Eigen::MatrixXd Z = pick_cols(t.Z, slow) - Zf * K;
    Eigen::MatrixXd Ycon = t.Ycon - Zf * Kb;
    if (t.has_pd) {
        const Eigen::MatrixXd Kd = solve(pick_rows(t.Gd, fast));
        Gd -= Fsf * Kd;
        t.Pd -= Pxf * Kd;
        t.Yd = -Zf * Kd;
    }
    t.Zt = pick_rows(t.Zt, slow);
    t.F = std::move(F);
    t.Gb = std::move(Gb);
    t.Gd = std::move(Gd);
    t.Px = std::move(Px);
    t.Pb = std::move(Pb);
    t.Z = std::move(Z);
    t.Ycon = std::move(Ycon);
    t.m = static_cast<int>(slow.size());
    t.eliminated = static_cast<int>(fast.size());
}

// Parlett-Reinsch balancing with powers of two: A <- D^-1 A D. Returns D.
Eigen::VectorXd balance(Eigen::MatrixXd& A)
{
    const Eigen::Index n = A.rows();
    Eigen::VectorXd d = Eigen::VectorXd::Ones(n);
    bool done = false;
    for (int sweep = 0; sweep < 64 && !done; ++sweep) {
        done = true;
        for (Eigen::Index i = 0; i < n; ++i) {
            double c = 0.0;
            double r = 0.0;
            for (Eigen::Index j = 0; j < n; ++j) {
                if (j != i) {
                    c += std::fabs(A(j, i));
                    r += std::fabs(A(i, j));
                }
            }
            if (c == 0.0 || r == 0.0) {
                continue;
            }
            const double s = c + r;
            double f = 1.0;
            double g = r / 2.0;
            while (c < g) {
                f *= 2.0;
                c *= 4.0;
            }
            g = r * 2.0;
            while (c > g) {
                f /= 2.0;
                c /= 4.0;
            }
            if ((c + r) / f < 0.95 * s) {
                done = false;
                d(i) *= f;
                A.row(i) /= f;
                A.col(i) *= f;
            }
        }
    }
    return d;
}

} // namespace

Topology build_topology(const Structure& s, const Eigen::MatrixXd& A, const TopologyOptions& options)
{
    Topology t;
    const int n = s.n;
    const int r = s.r;
    const int n2 = n - r;
    t.n = n;
    t.r = r;
    if (!s.error.empty()) {
        t.error = s.error;
        return t;
    }
    const Eigen::MatrixXd& V1 = s.V1;
    const Eigen::MatrixXd& V2 = s.V2;
    const Eigen::MatrixXd AV1 = times(A, s.V1c);
    const Eigen::MatrixXd AV2 = times(A, s.V2c);
    const Eigen::MatrixXd A11 = transposed_times(s.V1c, AV1);
    const Eigen::MatrixXd A12 = transposed_times(s.V1c, AV2);
    const Eigen::MatrixXd A21 = transposed_times(s.V2c, AV1);
    const Eigen::MatrixXd A22 = transposed_times(s.V2c, AV2);
    const Eigen::MatrixXd V2t = V2.transpose();
    t.Pd = Eigen::MatrixXd::Zero(0, 0);

    if (n2 == 0) {
        t.m = r;
        t.F = -s.E11inv * A11;
        t.Gb = s.E11inv * V1.transpose();
        t.Gd = Eigen::MatrixXd::Zero(r, n);
        t.Px = V1;
        t.Pb = Eigen::MatrixXd::Zero(n, n);
        t.Z = Eigen::MatrixXd::Identity(r, r);
        t.Ycon = Eigen::MatrixXd::Zero(r, n);
    } else {
        Eigen::VectorXd dr;
        Eigen::VectorXd dc;
        equilibrate(A22, dr, dc);
        const Eigen::MatrixXd As = dr.asDiagonal() * A22 * dc.asDiagonal();
        // A clearly regular A22 (every pivot finite and above 1e-12 of the
        // largest, estimated condition below 1e12) is factored with partial
        // pivoting, several times faster; any other goes through the
        // full-pivoting rank decision. The estimate alone is not enough: an
        // exactly zero pivot can leave it finite.
        const Eigen::PartialPivLU<Eigen::MatrixXd> plu(As);
        const Eigen::VectorXd pivots = plu.matrixLU().diagonal().cwiseAbs();
        const bool clear = pivots.allFinite() && pivots.minCoeff() > 1e-12 * pivots.maxCoeff() && plu.rcond() > 1e-12;
        Eigen::FullPivLU<Eigen::MatrixXd> lu;
        if (!clear) {
            lu.compute(As);
            lu.setThreshold(options.rank_tolerance);
        }
        if (clear || lu.rank() == n2) {
            auto solve22 = [&](const Eigen::MatrixXd& rhs) -> Eigen::MatrixXd {
                return clear ? Eigen::MatrixXd(plu.solve(rhs)) : Eigen::MatrixXd(lu.solve(rhs));
            };
            const Eigen::MatrixXd T21 = dc.asDiagonal() * solve22(dr.asDiagonal() * A21);
            // Only the columns b can use (most of b is always zero: one
            // solve of a few dozen columns instead of n).
            Eigen::MatrixXd T2b;
            if (s.b_columns.empty()) {
                T2b = dc.asDiagonal() * solve22(dr.asDiagonal() * V2t);
            } else {
                const auto used = static_cast<Eigen::Index>(s.b_columns.size());
                Eigen::MatrixXd rhs(n2, used);
                for (Eigen::Index k = 0; k < used; ++k) {
                    rhs.col(k) = dr.cwiseProduct(V2t.col(s.b_columns[static_cast<std::size_t>(k)]));
                }
                const Eigen::MatrixXd part = dc.asDiagonal() * solve22(rhs);
                T2b = Eigen::MatrixXd::Zero(n2, n);
                for (Eigen::Index k = 0; k < used; ++k) {
                    T2b.col(s.b_columns[static_cast<std::size_t>(k)]) = part.col(k);
                }
            }
            t.m = r;
            if (r > 0) {
                const Eigen::MatrixXd S = A11 - A12 * T21;
                t.F = -s.E11inv * S;
                t.Gb = s.E11inv * (V1.transpose() - A12 * T2b);
            } else {
                t.F.resize(0, 0);
                t.Gb.resize(0, n);
            }
            t.Gd = Eigen::MatrixXd::Zero(r, n);
            t.Px = V1 - times(s.V2c, n, T21);
            t.Pb = times(s.V2c, n, T2b);
            t.Z = Eigen::MatrixXd::Identity(r, r);
            t.Ycon = Eigen::MatrixXd::Zero(r, n);
        } else {
            Eigen::JacobiSVD<Eigen::MatrixXd> svd(As, Eigen::ComputeFullU | Eigen::ComputeFullV);
            const Eigen::VectorXd sv = svd.singularValues();
            int rho = 0;
            const double top = sv.size() > 0 ? sv(0) : 0.0;
            for (Eigen::Index i = 0; i < sv.size(); ++i) {
                if (sv(i) > options.rank_tolerance * top) {
                    ++rho;
                }
            }
            const int k = n2 - rho;
            const Eigen::MatrixXd U = svd.matrixU();
            const Eigen::MatrixXd Vv = svd.matrixV();
            const Eigen::MatrixXd W = U.rightCols(k).transpose() * dr.asDiagonal();
            const Eigen::MatrixXd Wc = U.leftCols(rho).transpose() * dr.asDiagonal();
            const Eigen::MatrixXd Q = dc.asDiagonal() * Vv.leftCols(rho);
            const Eigen::MatrixXd R = dc.asDiagonal() * Vv.rightCols(k);
            const Eigen::VectorXd sinv = sv.head(rho).cwiseInverse();
            const Eigen::MatrixXd N = W * A21; // k x r
            if (k > r) {
                t.error = "a loop of voltage sources or a cutset of current sources";
                return t;
            }
            Eigen::JacobiSVD<Eigen::MatrixXd> nsvd(N, Eigen::ComputeFullU | Eigen::ComputeFullV);
            const Eigen::VectorXd ns = nsvd.singularValues();
            const double ntop = ns.size() > 0 ? ns(0) : 0.0;
            int nrank = 0;
            for (Eigen::Index i = 0; i < ns.size(); ++i) {
                if (ns(i) > 1e-9 * std::max(ntop, 1e-300) && ntop > 0.0) {
                    ++nrank;
                }
            }
            if (nrank < k) {
                t.error = "a loop of voltage sources or a cutset of current sources";
                return t;
            }
            const Eigen::MatrixXd Vn = nsvd.matrixV();
            const Eigen::MatrixXd Un = nsvd.matrixU();
            const Eigen::MatrixXd Np = Vn.leftCols(k) * ns.head(k).cwiseInverse().asDiagonal() * Un.transpose();
            const int m = r - k;
            t.k = k;
            t.m = m;
            t.Z = Vn.rightCols(m);
            const Eigen::MatrixXd A12q = A12 * Q * sinv.asDiagonal();
            const Eigen::MatrixXd WcA21 = Wc * A21;
            const Eigen::MatrixXd Asch = A11 - A12q * WcA21;
            const Eigen::MatrixXd WV2t = W * V2t;
            t.Ycon = Np * WV2t;
            const Eigen::MatrixXd Bb = V1.transpose() - A12q * (Wc * V2t) - Asch * t.Ycon;
            const Eigen::MatrixXd Bd = -s.E11 * t.Ycon;
            Eigen::MatrixXd M(r, r);
            M.leftCols(m) = s.E11 * t.Z;
            M.rightCols(k) = A12 * R;
            Eigen::VectorXd mr;
            Eigen::VectorXd mc;
            equilibrate(M, mr, mc);
            Eigen::FullPivLU<Eigen::MatrixXd> mlu(mr.asDiagonal() * M * mc.asDiagonal());
            mlu.setThreshold(options.rank_tolerance);
            if (mlu.rank() < r) {
                t.error = "a structure of index higher than 2";
                return t;
            }
            auto solve = [&](const Eigen::MatrixXd& rhs) -> Eigen::MatrixXd {
                return mc.asDiagonal() * mlu.solve(mr.asDiagonal() * rhs);
            };
            const Eigen::MatrixXd T1 = solve(-Asch * t.Z);
            const Eigen::MatrixXd T2 = solve(Bb);
            const Eigen::MatrixXd T3 = solve(Bd);
            t.F = T1.topRows(m);
            t.Gb = T2.topRows(m);
            t.Gd = T3.topRows(m);
            const Eigen::MatrixXd Mmu_eta = T1.bottomRows(k);
            const Eigen::MatrixXd Mmu_b = T2.bottomRows(k);
            const Eigen::MatrixXd Mmu_d = T3.bottomRows(k);
            const Eigen::MatrixXd QS = Q * sinv.asDiagonal();
            t.Px = V1 * t.Z - V2 * (QS * (WcA21 * t.Z)) + V2 * (R * Mmu_eta);
            t.Pb = V1 * t.Ycon + V2 * (QS * (Wc * V2t - WcA21 * t.Ycon)) + V2 * (R * Mmu_b);
            t.Pd = V2 * (R * Mmu_d);
            t.has_pd = true;
            t.N = N;
            t.Wb = WV2t;
            const Eigen::MatrixXd J = s.E11inv * (A12 * R);
            const Eigen::MatrixXd Sk = N * J;
            Eigen::FullPivLU<Eigen::MatrixXd> klu(Sk);
            if (klu.rank() < k) {
                t.error = "no charge-conserving projection onto the constraints";
                return t;
            }
            t.Jp = J * klu.inverse();
        }
    }
    if (!finite(t.F) || !finite(t.Gb) || !finite(t.Px) || !finite(t.Pb) || (t.has_pd && (!finite(t.Gd) || !finite(t.Pd)))) {
        t.error = "the reduction gave values that are not finite";
        return t;
    }

    t.Zt = t.Z.transpose();
    if (t.m > 0) {
        eliminate_fast(t, options);
    }

    // Modal form.
    const int m = t.m;
    t.modal = true;
    t.condition = 1.0;
    if (m > 0) {
        Eigen::MatrixXd B = t.F;
        const Eigen::VectorXd D = balance(B);
        Eigen::EigenSolver<Eigen::MatrixXd> es(B, true);
        if (es.info() != Eigen::Success) {
            t.modal = false;
        } else {
            t.lambda = es.eigenvalues();
            double slowest = 0.0;
            for (int i = 0; i < m; ++i) {
                const double rate = -t.lambda(i).real();
                if (rate > options.settle_rate && rate <= options.fast_rate && (slowest == 0.0 || rate < slowest)) {
                    slowest = rate;
                }
            }
            t.settle = slowest > 0.0 ? 10.0 / slowest : 0.0;
            t.X = D.cast<std::complex<double>>().asDiagonal() * es.eigenvectors();
            Eigen::JacobiSVD<Eigen::MatrixXcd> xs(t.X);
            const auto sv = xs.singularValues();
            t.condition = sv(sv.size() - 1) > 0.0 ? sv(0) / sv(sv.size() - 1) : std::numeric_limits<double>::infinity();
            if (!std::isfinite(t.condition) || t.condition > options.max_condition) {
                t.modal = false;
            }
        }
        if (t.modal) {
            t.Xinv = t.X.inverse();
            t.Wx = t.Px.cast<std::complex<double>>() * t.X;
            t.XGb = t.Xinv * t.Gb.cast<std::complex<double>>();
            if (t.has_pd) {
                t.XGd = t.Xinv * t.Gd.cast<std::complex<double>>();
            }
            t.fast.assign(static_cast<std::size_t>(m), 0);
            for (int i = 0; i < m; ++i) {
                if (t.lambda(i).real() < -options.fast_rate) {
                    t.fast[static_cast<std::size_t>(i)] = 1;
                }
            }
            // Eigen returns a conjugate pair adjacent, with exactly conjugate
            // eigenvectors; q of the partner is then the conjugate (the
            // system is real), up to rounding.
            t.weight.assign(static_cast<std::size_t>(m), 1);
            for (int i = 0; i + 1 < m; ++i) {
                if (t.lambda(i).imag() != 0.0 && t.lambda(i + 1) == std::conj(t.lambda(i))
                    && t.fast[static_cast<std::size_t>(i)] == t.fast[static_cast<std::size_t>(i + 1)]
                    && t.X.col(i + 1) == t.X.col(i).conjugate()) {
                    t.weight[static_cast<std::size_t>(i)] = 2;
                    t.weight[static_cast<std::size_t>(i + 1)] = 0;
                    ++i;
                }
            }
        }
    }
    t.ok = true;
    return t;
}

Eigen::MatrixXd expm(const Eigen::MatrixXd& M)
{
    const auto n = M.rows();
    const Eigen::MatrixXd I = Eigen::MatrixXd::Identity(n, n);
    if (n == 0) {
        return I;
    }
    const double norm = M.cwiseAbs().colwise().sum().maxCoeff();
    static const double theta[] = {1.495585217958292e-2, 2.539398330063230e-1, 9.504178996162932e-1,
                                   2.097847961257068e0, 5.371920351148152e0};
    auto pade = [&](const Eigen::MatrixXd& X, int degree) {
        static const double b3[] = {120, 60, 12, 1};
        static const double b5[] = {30240, 15120, 3360, 420, 30, 1};
        static const double b7[] = {17297280, 8648640, 1995840, 277200, 25200, 1512, 56, 1};
        static const double b9[] = {17643225600.0, 8821612800.0, 2075673600.0, 302702400.0, 30270240.0,
                                    2162160.0,     110880.0,     3960.0,       90.0,        1.0};
        static const double b13[] = {64764752532480000.0, 32382376266240000.0, 7771770303897600.0,
                                     1187353796428800.0,  129060195264000.0,   10559470521600.0,
                                     670442572800.0,      33522128640.0,       1323241920.0,
                                     40840800.0,          960960.0,            16380.0,
                                     182.0,               1.0};
        const Eigen::MatrixXd X2 = X * X;
        Eigen::MatrixXd U;
        Eigen::MatrixXd V;
        if (degree < 13) {
            const double* b = degree == 3 ? b3 : degree == 5 ? b5 : degree == 7 ? b7 : b9;
            Eigen::MatrixXd P = I;
            Eigen::MatrixXd odd = b[1] * I;
            V = b[0] * I;
            for (int k = 2; k <= degree; k += 2) {
                P = P * X2;
                V += b[k] * P;
                odd += b[k + 1] * P;
            }
            U = X * odd;
        } else {
            const Eigen::MatrixXd X4 = X2 * X2;
            const Eigen::MatrixXd X6 = X4 * X2;
            U = X * (X6 * (b13[13] * X6 + b13[11] * X4 + b13[9] * X2) + b13[7] * X6 + b13[5] * X4 + b13[3] * X2
                     + b13[1] * I);
            V = X6 * (b13[12] * X6 + b13[10] * X4 + b13[8] * X2) + b13[6] * X6 + b13[4] * X4 + b13[2] * X2 + b13[0] * I;
        }
        return Eigen::MatrixXd((V - U).partialPivLu().solve(V + U));
    };
    static const int degrees[] = {3, 5, 7, 9};
    for (int i = 0; i < 4; ++i) {
        if (norm <= theta[i]) {
            return pade(M, degrees[i]);
        }
    }
    int s = std::max(0, static_cast<int>(std::ceil(std::log2(norm / theta[4]))));
    Eigen::MatrixXd R = pade(M / std::ldexp(1.0, s), 13);
    for (int k = 0; k < s; ++k) {
        R = R * R;
    }
    return R;
}

} // namespace simnodus::analog
