// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// SPICE netlist generation and pre-run checks (SIM-05). The result keeps the
// mapping from SPICE names back to schematic IDs, so that diagnostics,
// probes and live values refer to components and nets, never to ngspice
// names.
#pragma once

#include "connectivity.hpp"
#include "library/component_library.hpp"
#include "model/schematic.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace simnodus::netlist {

enum class Severity { Info, Warning, Error };

struct Diagnostic {
    Severity severity = Severity::Error;
    std::string code;    // stable key, e.g. "no-ground"
    std::string message; // plain-language text for the Messages panel
    std::vector<Id> items;
    std::optional<Point> at;
};

// One SPICE element produced by a component template.
struct Element {
    Id component = model::no_id;
    std::string name;  // as written in the netlist, e.g. "C_C1"
    char letter = 'X'; // element kind, upper case
    std::vector<std::string> nodes;
    std::string value_text; // rest of the line after the nodes
};

// External voltage source driving an interactive control (ADR 0080).
struct ControlSource {
    Id component = model::no_id;
    std::string source;    // element name, e.g. "V_ctl_SW1"
    std::string node;      // control node
    double initial = 0.0;  // 0/1, or 0..1 for a potentiometer
    library::Interactive::Kind kind = library::Interactive::Kind::Toggle;
    int slot = 0;        // 0: the part's first control; i + 1: interactive.controls[i] (SN-272)
    bool bounce = false; // parameter "bounce" = "yes": contacts bounce after each change
    double rate = 0.0;   // the library's rate: fastest change per second (0: at once)
    int detents = 0;     // the library's detents: the value rests on k / detents
};

// External voltage source set by the simulation, from a template's {ext:NAME}
// (microcontroller pin drivers). Its value is read through the same ngspice
// callback as the controls.
struct ExternalSource {
    Id component = model::no_id;
    std::string name;   // NAME of the template
    std::string source; // element name, e.g. "V_ext_U1_pa0_g"
    std::string node;
};

struct NetlistOptions {
    bool interactive = true; // control sources use the ngspice "external" option
    double t0 = 0.0;         // segment start time for periodic sources
    // Pins whose current is measured: a 0 V source is inserted between the
    // net and the pin; its branch current is the current into the pin.
    std::vector<PinRef> current_probes;
    // Parts with an event model (E-14) take its lines instead of their SPICE
    // model: only for SimNodus's event engine, which runs their logic.
    bool event_models = false;
};

struct Netlist {
    std::vector<std::string> lines;  // element lines, without title, analysis or .end
    std::vector<std::string> models; // unique .model lines
    std::vector<Element> elements;
    std::vector<ControlSource> controls;
    std::vector<ExternalSource> externals;
    // Pins of boards and chips connected to nothing, whose driver lines were
    // left out (SN-283): no circuit can tell what such a pin does, and its two
    // external sources cost the simulator time at every step. The pin's level
    // then comes from the emulator alone.
    std::set<PinRef> open_drivers;
    Connectivity connectivity;
    std::map<PinRef, std::string> pin_node;
    // Current probes: pin -> ngspice vector of the current into the pin.
    std::map<PinRef, std::string> pin_current;
    std::vector<Diagnostic> diagnostics;

    bool ok() const;
    // Number of diagnostics at or above `severity`.
    std::size_t count(Severity severity) const;
};

Netlist generate_netlist(const model::Schematic& schematic, const library::ComponentLibrary& library,
    const NetlistOptions& options = {});

// True when two netlists have the same elements on the same nodes, the same
// control and external sources and the same pin nodes: only values and
// models differ. A running interactive simulation takes such a change from
// its next segment on (SN-232).
bool same_topology(const Netlist& a, const Netlist& b);

// Element and control lines plus models; `extra` lines (analysis, .save)
// go before .end. ngspice reads the first line as the title.
std::vector<std::string> build_deck(const Netlist& netlist, const std::string& title,
    const std::vector<std::string>& extra);

} // namespace simnodus::netlist
