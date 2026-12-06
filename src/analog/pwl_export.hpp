// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// The "equivalent PWL netlist" of experiment E-13 (SN-312): the circuit as
// the event engine models it, written for ngspice. Every approximation is
// spelled out as a behavioral source: a diode becomes its piecewise-linear
// fit as a sum of max() terms, tanh of an unknown becomes its segments as a
// pwl() (or max(-1, min(1, x)) when the optional ramp is on), and a table of
// one unknown its segments with the end lines (SN-326). ngspice then solves the same model with
// its own integrator, so the difference measures the numerical error alone.
#pragma once

#include "analog/circuit.hpp"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace simnodus::analog {

struct ExportOptions {
    double step = 1e-6;       // .tran step
    double stop = 1e-3;       // .tran stop
    double max_step = 1e-6;   // .tran maximum step
    std::string method = "gear";
    double reltol = 1e-6;
    double vntol = 1e-9;
    double abstol = 1e-12;
    // Inputs (external sources) as PWL waveforms: name -> (t, value) pairs.
    std::map<std::string, std::vector<std::pair<double, double>>> input_waves;
    std::vector<std::string> control; // lines for a .control block (empty: none)
};

std::vector<std::string> export_pwl_deck(const Circuit& circuit, const ExportOptions& options);

// The text of an expression as the engine models it (tanh of an unknown
// written as the ramp when `tanh_ramp` is set, as its segments otherwise).
std::string expression_text(const Expression& e, bool tanh_ramp);

} // namespace simnodus::analog
