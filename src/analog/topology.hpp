// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Reduction of one topology of E x' + A x = b to an exact flow (E-13,
// SN-312).
//
// E is constant, so its range is fixed: `Structure` splits the unknowns
// with an orthonormal basis built from the capacitor and inductor graph,
// x = V1 y1 + V2 y2, where y1 holds the charges and fluxes (node voltages of
// capacitor components tied to ground, differences inside floating ones,
// inductor currents) and y2 the algebraic rest. y1 is the state carried
// across topologies.
//
// Per topology, A22 = V2' A V2 is equilibrated and factored. Index 1 (A22
// regular): the algebraic part is a Schur complement. Index 2 (A22 singular:
// capacitors with voltage sources in a loop, inductors in a cutset with
// current sources): the null spaces give constraints N y1 = W b on the state
// and multipliers (the loop currents or cutset voltages); the state is
// parametrized on the constraint, y1 = Yp W b + Z eta, and a topology change
// projects y1 onto the new constraint along the multiplier directions, which
// conserves charge and flux. Anything of higher index is refused.
//
// The result is eta' = F eta + Gb b + Gd b', x = Px eta + Pb b + Pd b'.
// States whose own rate |F_ii| exceeds TopologyOptions::fast_rate are then
// eliminated before any eigenvalue is computed (singular perturbation: they
// follow their quasi-static value), provided the fast block is fast as a
// whole; otherwise an eigen-solver would see eigenvalues 18 decades apart
// and lose the slow ones (1 fF on 1 mohm next to 1 nF on 1 Gohm). The rest
// is balanced and diagonalized (complex modal form, eigenvector conditioning
// checked); when that is poor the flow uses the matrix exponential by
// scaling and squaring (Higham 2005).
#pragma once

#include <Eigen/Core>

#include <string>
#include <utility>
#include <vector>

namespace simnodus::analog {

struct Structure {
    int n = 0;
    int r = 0;                // dimension of y1
    Eigen::MatrixXd V1;       // n x r
    Eigen::MatrixXd V2;       // n x (n - r)
    // Their columns' nonzeros (row, value): nearly every column is a unit
    // vector, so a product with them costs a few columns instead of n^3.
    std::vector<std::vector<std::pair<int, double>>> V1c, V2c;
    // The columns of b that can be nonzero (sorted; empty: all of them). A
    // regular topology's Pb and Gb are right only in these columns.
    std::vector<int> b_columns;
    Eigen::MatrixXd E11;      // r x r
    Eigen::MatrixXd E11inv;
    std::string error;
};

// `node_count` node unknowns first; `capacitor_edges` (a, b) with -1 for
// ground; inductor branch unknowns.
Structure make_structure(const Eigen::MatrixXd& E, int node_count, const std::vector<std::pair<int, int>>& capacitor_edges,
                         const std::vector<int>& inductor_branches);

struct TopologyOptions {
    double fast_rate = 1e12;     // modes faster than this (1/s) are algebraic (singular perturbation)
    // Relative pivot (after equilibration) below which A22 is singular. A
    // real loop of voltage sources or cutset of current sources cancels
    // exactly (pivots of 0 to n eps); a circuit part held only by GMIN or a
    // 1e15-ohm open switch is regular at 1e-12 to 1e-13 (ngspice's own
    // pivot tolerance is 1e-13).
    double rank_tolerance = 1e-14;
    double max_condition = 1e10; // eigenvector conditioning above which expm is used
    // Exact modes faster than this (1/s) settle within Topology::settle; a
    // sample there shows where a step goes (EngineOptions::settle_samples).
    double settle_rate = 1e8;
};

struct Topology {
    bool ok = false;
    std::string error;
    int n = 0;
    int r = 0;   // y1
    int k = 0;   // index-2 constraints
    int m = 0;   // states eta (r - k)

    // Real reduced system.
    Eigen::MatrixXd F;   // m x m
    Eigen::MatrixXd Gb;  // m x n
    Eigen::MatrixXd Gd;  // m x n
    Eigen::MatrixXd Px;  // n x m
    Eigen::MatrixXd Pb;  // n x n
    Eigen::MatrixXd Pd;  // n x n
    bool has_pd = false;

    // State map: y1 = Ycon b + Yd b' + Z eta, eta = Zt y1.
    Eigen::MatrixXd Z;     // r x m
    Eigen::MatrixXd Zt;    // m x r
    Eigen::MatrixXd Ycon;  // r x n
    Eigen::MatrixXd Yd;    // r x n (has_pd only)
    int eliminated = 0;    // fast states removed before the modal form
    // Constraint N y1 = Wb b and its projection y1 <- y1 - Jp (N y1 - Wb b).
    Eigen::MatrixXd N;     // k x r
    Eigen::MatrixXd Wb;    // k x n
    Eigen::MatrixXd Jp;    // r x k

    // Modal form: eta = Re(X q).
    bool modal = false;
    double condition = 0.0;
    Eigen::VectorXcd lambda;
    std::vector<char> fast;
    // Ten time constants of the slowest exact mode faster than settle_rate
    // (0: none): a step through such a mode (a node held by a 10 Mohm
    // resistor and a coil) is over a few picoseconds to nanoseconds later.
    double settle = 0.0;
    // A complex-conjugate pair is evaluated once: weight 2 for its first
    // mode, 0 for its partner; 1 for a real mode. Sums over modes take
    // weight * Re(...).
    std::vector<signed char> weight;
    Eigen::MatrixXcd X;
    Eigen::MatrixXcd Xinv;
    Eigen::MatrixXcd Wx;   // n x m: Px X
    Eigen::MatrixXcd XGb;  // m x n
    Eigen::MatrixXcd XGd;  // m x n

    std::size_t bytes() const;
};

Topology build_topology(const Structure& s, const Eigen::MatrixXd& A, const TopologyOptions& options);

// exp(M) by scaling and squaring with a [13/13] Pade approximant (Higham,
// SIAM J. Matrix Anal. Appl. 26(4), 2005).
Eigen::MatrixXd expm(const Eigen::MatrixXd& M);

// Diagonal equilibration (Ruiz): dr, dc so that diag(dr) A diag(dc) has rows
// and columns of max-norm close to 1.
void equilibrate(const Eigen::MatrixXd& A, Eigen::VectorXd& dr, Eigen::VectorXd& dc);

} // namespace simnodus::analog
