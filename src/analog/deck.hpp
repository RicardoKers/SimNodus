// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Minimal SPICE deck reader of the analog engine (experiment E-13, SN-312).
// It reads the decks the simulation session builds (netlist::build_deck) and
// the reference decks of the prototype into one intermediate form: elements
// with lowercase node names, values, source waveforms, models and the text
// of behavioral expressions. Subcircuit instances (X) are flattened (E-14
// phase 2): each element of the definition becomes an element named
// "X1.R1" with its internal nodes "x1.node", as ngspice names them; models
// and subcircuits defined inside a subcircuit are local to it (their keys in
// `models` are "subckt.model"). Subcircuit parameters and brace expressions
// are refused with a line error. Nothing here decides what the engine
// supports; circuit.cpp does, and refuses with a readable list.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace simnodus::analog {

// An independent source's time function, with ngspice's parameter order.
struct Waveform {
    enum class Kind { dc, pulse, sin, pwl };
    Kind kind = Kind::dc;
    // dc: {value}; pulse: {v1, v2, td, tr, tf, pw, per}; sin: {vo, va, freq,
    // td, theta, phase in degrees}; pwl: {t0, v0, t1, v1, ...}.
    std::vector<double> p{0.0};
};

struct DeckElement {
    char type = 0;                  // first letter, upper case: R C L K V I E G F H S W D B Q M J X A ...
    std::string name;               // as written (designator)
    std::vector<std::string> nodes; // lowercase; ground is "0"; Q: c b e [substrate]; M: d g s b
    double value = 0.0;             // R, C, L, K coupling, E/G/F/H gain
    std::optional<double> ic;       // C and L "IC="
    Waveform wave;                  // V and I
    bool external = false;          // V ... external: an input set at run time
    std::string model;              // S, W, D, Q, M, J: model key (lowercase); X: subcircuit name
    double area = 1.0;              // D, Q
    std::map<std::string, double> params; // Q, M: instance parameters (lowercase keys: w, l, m, ad ...)
    std::string control;            // F, H, W: controlling V source; K: second inductor
    std::string expression;         // B: the expression after "V=" or "I="
    bool voltage = false;           // B: V= (true) or I= (false)
    bool initially_on = false;      // S: "ON"
    int line = 0;                   // 1-based line in the deck
};

struct DeckModel {
    std::string name; // lowercase
    std::string type; // upper case: D, SW, CSW, NPN, NMOS ...
    std::map<std::string, double> params; // lowercase names
    double get(const std::string& key, double fallback) const;
    bool has(const std::string& key) const { return params.count(key) != 0; }
};

struct Deck {
    std::string title;
    std::vector<DeckElement> elements;
    std::map<std::string, DeckModel> models;
    double tran_step = 0.0;
    double tran_stop = 0.0;
    double tran_max_step = 0.0;
    bool uic = false;
    std::map<std::string, double> options;   // lowercase name -> value (method is in `method`)
    std::string method;                      // "trap", "gear" or empty
    std::map<std::string, double> node_ic;   // .ic v(node)=value
    // Behavioral sources the event engine samples instead of solving (E-14
    // phase 3, "slow states as inputs"): named by comment lines
    // "* sampled B_M1_eu B_M1_t ...", which ngspice ignores. Lowercase.
    std::vector<std::string> sampled;
    // Internal nodes of a part whose fast settling the event engine leaves
    // out (E-14 SN-326): a latch's state behind a small capacitor, solved
    // from the inputs at each change. Named by "* settled st_U2 ...".
    // Lowercase.
    std::vector<std::string> settled;
    std::vector<std::string> errors;         // "line N: ..." for lines that could not be read

    const DeckElement* find(std::string_view name) const;
};

// Reads a deck given as lines (the first line is the title, as in SPICE).
Deck read_deck(const std::vector<std::string>& lines);
// Reads a deck file; an unreadable file gives a deck with one error.
Deck read_deck_file(const std::string& path);

// A SPICE number with an optional scale suffix (f p n u m k meg g t mil) and
// trailing unit letters, as ngspice reads it. Returns nullopt for text that
// is not a number.
std::optional<double> parse_number(std::string_view text);

std::string lower(std::string_view text);

} // namespace simnodus::analog
