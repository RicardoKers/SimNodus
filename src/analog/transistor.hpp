// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Transistors of the analog engine (E-14 phase 2, SN-322): the bipolar
// transistor (Gummel-Poon, ngspice's level 1) and the MOSFET (ngspice's
// LEVEL 1) as piecewise-linear elements.
//
// The DC currents of a transistor are a function of two control voltages
// (vbe and vbc; vgs and vds). The engine tabulates that function, exactly as
// ngspice computes it, at the points of a grid and interpolates it linearly
// over the triangles of the grid (a Mesh): each triangle is one mode, in
// which the terminal currents are affine in the control voltages, and the
// triangle's edges are its guards. The grid is fine where the function
// bends (knots at constant current ratios on the junctions' exponentials,
// half a volt apart on the MOSFET's square law, a few volts apart on the
// Early effect) and coarse where it is nearly linear. The series
// resistances become resistors to internal nodes; the junction and overlap
// capacitances, capacitors at their zero-bias values between the external
// terminals (outside the series resistances, so the internal nodes carry no
// picosecond modes); the transit times (TF, TR) are left out and reported.
#pragma once

#include "analog/deck.hpp"

#include <array>
#include <map>
#include <string>
#include <vector>

namespace simnodus::analog {

// A piecewise-linear map from two control voltages (u, w) to a few currents
// over the triangulation of a rectangular grid. Cell (i, j) is
// [u_i, u_i+1] x [w_j, w_j+1], split by its diagonal from (u_i, w_j) to
// (u_i+1, w_j+1) into a lower triangle (index 2 (i (nw - 1) + j)) and an
// upper one (that + 1). In a triangle every current is gu u + gw w + i0,
// equal to the tabulated values at the triangle's corners. A guard
// a u + b w + c >= 0 holds inside; crossing it moves to `next`. The
// outermost knots lie far outside the tabulated range (values extrapolated
// linearly) and have no guards: beyond them the outer triangles extend.
struct Mesh {
    std::vector<double> u;
    std::vector<double> w;
    int currents = 0;
    struct Edge {
        double a = 0.0;
        double b = 0.0;
        double c = 0.0;
        int next = -1;
    };
    struct Triangle {
        std::array<Edge, 3> edges{};
        int edge_count = 0;
    };
    std::vector<Triangle> triangles;
    std::vector<double> coef; // per triangle and current: gu, gw, i0

    int triangle_count() const { return static_cast<int>(triangles.size()); }
    int locate(double u_value, double w_value) const;
    const double* plane(int triangle, int current) const
    {
        return &coef[(static_cast<std::size_t>(triangle) * static_cast<std::size_t>(currents)
                      + static_cast<std::size_t>(current)) * 3];
    }
    double value(int triangle, int current, double u_value, double w_value) const;
};

// The mesh over the knots `u` x `w` (ascending, at least two each) with the
// values f(u_i, w_j) of `currents` currents at values[(i nw + j) currents + k].
// Adds the far knots.
Mesh make_mesh(const std::vector<double>& u, const std::vector<double>& w, int currents,
               const std::vector<double>& values);

// --- bipolar transistor --------------------------------------------------------

struct BjtParams {
    int type = 1; // +1 NPN, -1 PNP
    double is = 1e-16, bf = 100.0, nf = 1.0, vaf = 0.0, ikf = 0.0, ise = 0.0, ne = 1.5;
    double br = 1.0, nr = 1.0, var = 0.0, ikr = 0.0, isc = 0.0, nc = 2.0, nkf = 0.5;
    double rb = 0.0, re = 0.0, rc = 0.0;
    double cje = 0.0, cjc = 0.0, cjs = 0.0;
    double area = 1.0;
    double gmin = 1e-12;
    std::vector<std::string> left_out; // model parameters the engine does not model
};

BjtParams bjt_params(const DeckModel& model, double area, double gmin);

// ngspice's DC collector and base currents (into the device, NPN frame:
// vbe = V(b) - V(e), vbc = V(b) - V(c)) of the intrinsic transistor.
void bjt_currents(const BjtParams& p, double vbe, double vbc, double& ic, double& ib);

// The grid of the intrinsic transistor in its own frame (u = vbe, w = vbc,
// PNP voltages negated) with three currents into C, B and E, signed for the
// transistor's type.
Mesh bjt_mesh(const BjtParams& p);

// --- MOSFET --------------------------------------------------------------------

struct MosParams {
    int type = 1; // +1 NMOS, -1 PMOS
    double vto = 0.0;    // as given (negative for an enhancement PMOS)
    double beta = 2e-5;  // KP W / Leff, times the multiplier
    double lambda = 0.0;
    double gamma = 0.0;  // body effect: modeled only with the bulk on the source (no effect)
    double rd = 0.0, rs = 0.0;
    double cgs = 0.0, cgd = 0.0, cgb = 0.0; // overlap capacitances (CGSO W m ...)
    double cbd = 0.0, cbs = 0.0;            // junction capacitances at zero bias
    double drain_is = 1e-14, source_is = 1e-14, n = 1.0;
    double gmin = 1e-12;
    std::vector<std::string> left_out;
    std::string unsupported; // a reason the engine cannot model it, or empty
};

MosParams mos_params(const DeckModel& model, const std::map<std::string, double>& instance, double gmin);

// ngspice's LEVEL 1 drain current (into the drain) in the transistor's own
// frame (vgs, vds; PMOS voltages negated), body effect not included.
double mos_current(const MosParams& p, double vgs, double vds);

// The grid of the channel in its own frame (u = vgs, w = vds) with two
// currents into D and S, signed for the transistor's type.
Mesh mos_mesh(const MosParams& p);

} // namespace simnodus::analog
