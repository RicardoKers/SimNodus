// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "netlist.hpp"

#include "library/blocks.hpp"
#include "library/spice_template.hpp"
#include "model/engineering.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace simnodus::netlist {
namespace {

using library::ComponentDefinition;
using model::Component;

class UnionFind {
public:
    int id(const std::string& node)
    {
        auto it = index_.find(node);
        if (it == index_.end()) {
            it = index_.emplace(node, static_cast<int>(parent_.size())).first;
            parent_.push_back(it->second);
        }
        return it->second;
    }
    int find(int x)
    {
        while (parent_[static_cast<std::size_t>(x)] != x) {
            x = parent_[static_cast<std::size_t>(x)] = parent_[static_cast<std::size_t>(parent_[static_cast<std::size_t>(x)])];
        }
        return x;
    }
    // Returns false if a and b were already connected.
    bool unite(const std::string& a, const std::string& b)
    {
        const int ra = find(id(a));
        const int rb = find(id(b));
        if (ra == rb) {
            return false;
        }
        parent_[static_cast<std::size_t>(std::max(ra, rb))] = std::min(ra, rb);
        return true;
    }
    bool connected(const std::string& a, const std::string& b) { return find(id(a)) == find(id(b)); }

private:
    std::map<std::string, int> index_;
    std::vector<int> parent_;
};

std::vector<std::string> split(const std::string& line)
{
    std::vector<std::string> words;
    std::istringstream in(line);
    std::string w;
    while (in >> w) {
        words.push_back(w);
    }
    return words;
}

// Node count of an element line by its letter (the remaining words are values).
std::size_t node_count(char letter)
{
    switch (letter) {
    case 'R':
    case 'C':
    case 'L':
    case 'V':
    case 'I':
    case 'D':
    case 'B':
        return 2;
    case 'Q':
        return 3;
    case 'S':
    case 'M':
        return 4;
    default:
        return 0;
    }
}

// Node index pairs that conduct at DC (for the "no DC path" check).
std::vector<std::pair<std::size_t, std::size_t>> dc_paths(char letter)
{
    switch (letter) {
    case 'R':
    case 'L':
    case 'V':
    case 'D':
    case 'B':
        return {{0, 1}};
    case 'S':
        return {{0, 1}};
    case 'Q':
        return {{0, 1}, {1, 2}};
    case 'M':
        return {{0, 2}, {2, 3}};
    default:
        return {}; // C, I: no DC path
    }
}

std::string lower(std::string s)
{
    for (auto& c : s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

} // namespace

bool Netlist::ok() const
{
    return count(Severity::Error) == 0;
}

std::size_t Netlist::count(Severity severity) const
{
    return static_cast<std::size_t>(std::count_if(diagnostics.begin(), diagnostics.end(),
        [severity](const Diagnostic& d) { return d.severity >= severity; }));
}

bool same_topology(const Netlist& a, const Netlist& b)
{
    const auto same_element = [](const Element& x, const Element& y) {
        return x.component == y.component && x.name == y.name && x.letter == y.letter && x.nodes == y.nodes;
    };
    const auto same_control = [](const ControlSource& x, const ControlSource& y) {
        return x.component == y.component && x.slot == y.slot && x.source == y.source && x.node == y.node;
    };
    const auto same_external = [](const ExternalSource& x, const ExternalSource& y) {
        return x.component == y.component && x.source == y.source && x.node == y.node;
    };
    return std::equal(a.elements.begin(), a.elements.end(), b.elements.begin(), b.elements.end(), same_element)
        && std::equal(a.controls.begin(), a.controls.end(), b.controls.begin(), b.controls.end(), same_control)
        && std::equal(a.externals.begin(), a.externals.end(), b.externals.begin(), b.externals.end(), same_external)
        && a.pin_node == b.pin_node && a.pin_current == b.pin_current;
}

namespace {

bool ground_label(const std::string& name)
{
    return name == "0" || lower(name) == "gnd";
}

// A schematic with the circuits of its blocks in their place (PRJ-06, ADR 0098),
// and for each element that came from a block, the block's component.
struct Flat {
    model::Schematic schematic;
    std::map<Id, Id> origin;
    std::set<Id> blocks; // block components that were expanded
    bool loop = false;   // a block contains itself: not expanded any further
};

// Blocks inside blocks, far deeper than a drawn circuit goes: a block that
// contains itself (a project file can say so) would never end.
constexpr int max_block_depth = 16;

void include_point(std::optional<std::pair<int, int>>& range, const Point& p)
{
    range = range ? std::make_pair(std::min(range->first, p.x), std::max(range->second, p.x)) : std::make_pair(p.x, p.x);
}

// Leftmost and rightmost x of a schematic's points.
std::optional<std::pair<int, int>> x_range(const model::Schematic& s)
{
    std::optional<std::pair<int, int>> range;
    for (const auto& c : s.components()) {
        include_point(range, c.position);
    }
    for (const auto& w : s.wires()) {
        for (const auto& p : w.points) {
            include_point(range, p);
        }
    }
    for (const auto& l : s.labels()) {
        include_point(range, l.position);
    }
    for (const auto& sp : s.splitters()) {
        include_point(range, sp.position);
    }
    return range;
}

Flat flatten(const model::Schematic& schematic, const library::ComponentLibrary& library, int depth = 0)
{
    Flat flat{schematic, {}, {}};
    if (depth > max_block_depth) {
        flat.loop = true;
        return flat;
    }
    auto& out = flat.schematic;
    for (const auto& c : schematic.components()) {
        const auto* d = library.find(c.type);
        if (!d || !d->block) {
            continue;
        }
        flat.blocks.insert(c.id);
        // The block's circuit, its own blocks already in place.
        const auto inner_library = library::with_blocks(library, *d->block);
        const Flat inner = flatten(*d->block, inner_library, depth + 1);
        if (inner.loop) {
            flat.loop = true;
            return flat;
        }
        const auto inner_nets = build_connectivity(inner.schematic, inner_library);
        const std::string prefix = c.designator;

        // Every net of the circuit gets a name of its own, so that its N001 is not
        // taken from the schematic around it. Nets reaching a port join the net on
        // the block's pin through hidden labels; ground stays ground.
        std::map<int, std::string> net_name;
        std::map<std::string, std::string> pin_label; // port name -> label at the block's pin
        for (const auto& port : inner.schematic.components()) {
            const auto* pd = inner_library.find(port.type);
            if (!pd || pd->ties_net_parameter.empty() || pd->pins.empty()) {
                continue;
            }
            const auto net = inner_nets.pin_net.find({port.id, pd->pins.front().name});
            if (net == inner_nets.pin_net.end()) {
                continue;
            }
            const auto& n = inner_nets.nets[static_cast<std::size_t>(net->second)];
            const std::string name = n.ground ? std::string("0")
                                              : std::string(1, hidden_label_mark) + prefix + "/#" + std::to_string(net->second);
            net_name[net->second] = name;
            const auto param = port.parameters.find(pd->ties_net_parameter);
            const auto* p = pd->parameter(pd->ties_net_parameter);
            pin_label.emplace(param != port.parameters.end() ? param->second : p ? p->default_value : "", name);
        }
        auto rename = [&](int net, const std::string& name) {
            if (const auto it = net_name.find(net); it != net_name.end()) {
                return it->second;
            }
            if (inner_nets.nets[static_cast<std::size_t>(net)].ground || ground_label(name)) {
                return std::string("0");
            }
            if (!name.empty() && name.front() == hidden_label_mark) {
                return std::string(1, hidden_label_mark) + prefix + "/" + name.substr(1);
            }
            return prefix + "/" + name;
        };

        // Beside everything placed so far, so that no point of the circuit meets another.
        const auto placed = x_range(out);
        const auto own = x_range(inner.schematic);
        const Point shift{placed && own ? placed->second - own->first + 100 : 0, 0};

        std::set<int> labelled;
        auto add_label = [&](const Point& at, const std::string& name) {
            const Id id = out.allocate_id();
            out.put(model::NetLabel{id, at, name});
            flat.origin[id] = c.id;
        };
        for (const auto& l : inner.schematic.labels()) {
            const int net = inner_nets.label_net.at(l.id);
            labelled.insert(net);
            add_label(l.position + shift, rename(net, l.name));
        }
        for (const auto& ic : inner.schematic.components()) {
            const auto* id = inner_library.find(ic.type);
            if (id && !id->ties_net_parameter.empty()) {
                // A port: its point joins the block's pin.
                for (const auto& pin : id->pins) {
                    const auto net = inner_nets.pin_net.find({ic.id, pin.name});
                    if (net != inner_nets.pin_net.end()) {
                        add_label(library::pin_position(*id, pin, ic) + shift, rename(net->second, ""));
                    }
                }
                continue;
            }
            if (inner.blocks.count(ic.id)) {
                continue; // its circuit is already in the inner schematic
            }
            if (id) {
                for (const auto& pin : id->pins) {
                    const auto net = inner_nets.pin_net.find({ic.id, pin.name});
                    if (net != inner_nets.pin_net.end() && !labelled.count(net->second)) {
                        // A net without a label gets one named after it ("U1/N002").
                        labelled.insert(net->second);
                        const auto& n = inner_nets.nets[static_cast<std::size_t>(net->second)];
                        add_label(library::pin_position(*id, pin, ic) + shift, rename(net->second, n.name));
                    }
                }
            }
            model::Component copy = ic;
            copy.id = out.allocate_id();
            copy.designator = prefix + "." + ic.designator;
            copy.position = copy.position + shift;
            out.put(copy);
            flat.origin[copy.id] = c.id;
        }
        for (const auto& w : inner.schematic.wires()) {
            model::Wire copy = w;
            copy.id = out.allocate_id();
            for (auto& p : copy.points) {
                p = p + shift;
            }
            out.put(copy);
            flat.origin[copy.id] = c.id;
        }
        for (const auto& sp : inner.schematic.splitters()) {
            model::Splitter copy = sp;
            copy.id = out.allocate_id();
            copy.position = copy.position + shift;
            copy.bus = prefix + "/" + sp.bus;
            out.put(copy);
            flat.origin[copy.id] = c.id;
        }
        // The block's pins meet the circuit through hidden labels.
        for (const auto& pin : d->pins) {
            if (const auto it = pin_label.find(pin.name); it != pin_label.end()) {
                add_label(library::pin_position(*d, pin, c), it->second);
            }
        }
    }
    return flat;
}

Netlist generate_circuit(const model::Schematic& schematic, const library::ComponentLibrary& library,
    const NetlistOptions& options);

} // namespace

Netlist generate_netlist(const model::Schematic& schematic, const library::ComponentLibrary& library,
    const NetlistOptions& options)
{
    const bool has_blocks = std::any_of(schematic.components().begin(), schematic.components().end(),
        [&](const Component& c) {
            const auto* d = library.find(c.type);
            return d && d->block;
        });
    if (!has_blocks) {
        return generate_circuit(schematic, library, options);
    }
    const Flat flat = flatten(schematic, library);
    if (flat.loop) {
        Netlist failed;
        failed.diagnostics.push_back({Severity::Error, "block-loop",
            "A block contains itself, directly or through another block; the circuit cannot be built.", {}, std::nullopt});
        return failed;
    }
    Netlist out = generate_circuit(flat.schematic, library, options);
    // Findings inside a block point at the block; its parts are named "U1.R1".
    for (auto& diagnostic : out.diagnostics) {
        std::vector<Id> items;
        const model::Component* block = nullptr;
        for (Id id : diagnostic.items) {
            const auto it = flat.origin.find(id);
            if (it != flat.origin.end()) {
                block = schematic.component(it->second);
                id = it->second;
            }
            if (std::find(items.begin(), items.end(), id) == items.end()) {
                items.push_back(id);
            }
        }
        if (block) {
            diagnostic.message = "In block " + block->designator + ": " + diagnostic.message;
            diagnostic.at = block->position;
        }
        diagnostic.items = std::move(items);
    }
    std::set<Id> fixed;
    for (const auto& control : out.controls) {
        if (const auto it = flat.origin.find(control.component); it != flat.origin.end() && fixed.insert(it->second).second) {
            const auto* block = schematic.component(it->second);
            out.diagnostics.push_back({Severity::Info, "block-control",
                (block ? block->designator : std::string("A block")) + ": switches and potentiometers inside a block "
                    "keep the position saved in the block's file.",
                {it->second}, block ? std::optional<Point>(block->position) : std::nullopt});
        }
    }
    return out;
}

namespace {

Netlist generate_circuit(const model::Schematic& schematic, const library::ComponentLibrary& library,
    const NetlistOptions& options)
{
    Netlist out;
    out.connectivity = build_connectivity(schematic, library);
    auto report = [&out](Severity severity, std::string code, std::string message, std::vector<Id> items,
                      std::optional<Point> at = std::nullopt) {
        out.diagnostics.push_back({severity, std::move(code), std::move(message), std::move(items), at});
    };

    for (const auto& [pin, net] : out.connectivity.pin_net) {
        out.pin_node[pin] = out.connectivity.nets[static_cast<std::size_t>(net)].name;
    }

    // Designators must stay unique after sanitizing (they name SPICE elements).
    std::map<std::string, Id> refs;
    for (const auto& c : schematic.components()) {
        const auto* d = library.find(c.type);
        if (d && (!d->ties_net.empty() || !d->ties_net_parameter.empty())) {
            continue; // ground symbols and block ports produce no element
        }
        const std::string key = lower(sanitize_name(c.designator));
        if (auto [it, inserted] = refs.emplace(key, c.id); !inserted) {
            report(Severity::Error, "duplicate-designator",
                "Two components are named " + c.designator + ". Rename one of them.", {it->second, c.id});
        }
    }

    bool has_elements = false;
    bool needs_ground = false; // a part references a node the user must ground
    std::set<std::string> model_lines;
    std::vector<std::string> probe_lines;
    // Pins connected to nothing and not watched by a probe (SN-283).
    std::set<PinRef> open_pins(out.connectivity.unconnected_pins.begin(), out.connectivity.unconnected_pins.end());
    for (const auto& p : schematic.probes()) {
        open_pins.erase({p.target.item, p.target.pin});
        if (p.reference) {
            open_pins.erase({p.reference->item, p.reference->pin});
        }
    }
    // Nets that reach only boards' and chips' pins, one of them a powerless
    // part's (SN-303: a digital LED matrix only reads levels): the boards and
    // chips resolve them at once, so the circuit needs no drivers there,
    // unless a probe watches the net or a chip reads its voltage.
    {
        const auto& c = out.connectivity;
        std::set<int> watched;
        auto watch = [&](const model::Anchor& a) {
            if (const auto pin = c.pin_net.find({a.item, a.pin}); !a.pin.empty() && pin != c.pin_net.end()) {
                watched.insert(pin->second);
            } else if (const auto wire = c.wire_net.find(a.item); wire != c.wire_net.end()) {
                watched.insert(wire->second);
            } else if (const auto label = c.label_net.find(a.item); label != c.label_net.end()) {
                watched.insert(label->second);
            }
        };
        for (const auto& p : schematic.probes()) {
            watch(p.target);
            if (p.reference) {
                watch(*p.reference);
            }
        }
        for (const auto& pin : options.current_probes) {
            if (const auto it = c.pin_net.find(pin); it != c.pin_net.end()) {
                watched.insert(it->second);
            }
        }
        for (std::size_t n = 0; n < c.nets.size(); ++n) {
            const auto& net = c.nets[n];
            if (net.ground || net.taps > 0 || watched.count(static_cast<int>(n))) {
                continue;
            }
            bool powerless = false;
            bool only_chips = true;
            for (const auto& [id, pin] : net.pins) {
                const auto* part = schematic.component(id);
                const auto* d = part ? library.find(part->type) : nullptr;
                const bool analog = d && d->device
                    && std::find(d->device->analog_pins.begin(), d->device->analog_pins.end(), pin)
                        != d->device->analog_pins.end();
                if (!d || (!d->mcu && !d->device) || analog) {
                    only_chips = false;
                    break;
                }
                powerless = powerless || (d->device && d->device->powerless);
            }
            if (powerless && only_chips) {
                open_pins.insert(net.pins.begin(), net.pins.end());
            }
        }
    }
    for (const auto& c : schematic.components()) {
        const ComponentDefinition* d = library.find(c.type);
        if (!d) {
            report(Severity::Error, "unknown-type",
                c.designator + " uses the component type \"" + c.type + "\", which is not in the library.", {c.id},
                c.position);
            continue;
        }
        if (d->spice.empty()) {
            continue;
        }
        has_elements = true;
        needs_ground = needs_ground || !d->hidden_ground;
        const std::string ref = sanitize_name(c.designator);

        // Parameter values: numbers for the template, or chosen words.
        std::map<std::string, double> numbers;
        std::map<std::string, std::string> words;
        std::vector<std::string> subcircuit_pins; // a vendor subcircuit replaces the template (ADR 0097)
        std::string subcircuit_name;
        bool values_ok = true;
        for (const auto& p : d->parameters) {
            const auto found = c.parameters.find(p.name);
            const std::string text = found == c.parameters.end() ? p.default_value : found->second;
            if (p.kind == library::Parameter::Kind::File || p.kind == library::Parameter::Kind::Text) {
                words[p.name] = text; // used by the run (firmware, an external I/O address), not by the template
                continue;
            }
            if (p.kind == library::Parameter::Kind::Model) {
                // ADR 0097: a vendor subcircuit kept in the component replaces the
                // part's template with an instance of it, wrapped in a subcircuit
                // of SimNodus's own name so that its models and blocks stay local.
                if (const auto kept = c.models.find(p.name); kept != c.models.end() && !p.subcircuit.empty()) {
                    std::string why;
                    if (const auto sub = library::parse_subcircuit_text(kept->second, &why); sub && sub->name == text) {
                        if (sub->ports.size() != p.subcircuit.size()) {
                            report(Severity::Error, "unknown-model",
                                c.designator + ": the subcircuit " + text + " has " + std::to_string(sub->ports.size())
                                    + " pins; this part needs " + std::to_string(p.subcircuit.size()) + ".",
                                {c.id}, c.position);
                            values_ok = false;
                            continue;
                        }
                        // Part pin of each subcircuit port: the kept assignment, else the usual order.
                        std::vector<std::string> pins = p.subcircuit;
                        if (const auto map = c.models.find(p.name + ".pins"); map != c.models.end()) {
                            std::vector<std::string> chosen_pins;
                            std::stringstream list(map->second);
                            for (std::string pin; std::getline(list, pin, ',');) {
                                chosen_pins.push_back(pin);
                            }
                            auto sorted_a = chosen_pins;
                            auto sorted_b = p.subcircuit;
                            std::sort(sorted_a.begin(), sorted_a.end());
                            std::sort(sorted_b.begin(), sorted_b.end());
                            if (sorted_a == sorted_b) {
                                pins = chosen_pins;
                            } else {
                                report(Severity::Warning, "model-pins",
                                    c.designator + ": the pin assignment of " + text
                                        + " is not valid; the usual order is used.",
                                    {c.id}, c.position);
                            }
                        }
                        const std::string wrapper = "UX_" + sanitize_name(c.designator) + "_" + sanitize_name(p.name);
                        std::string header = ".subckt " + wrapper;
                        std::string call = "X1";
                        for (std::size_t k = 0; k < pins.size(); ++k) {
                            header += " p" + std::to_string(k + 1);
                            call += " p" + std::to_string(k + 1);
                        }
                        out.models.push_back(header);
                        // The vendor's own name may hold characters ngspice treats specially
                        // ("LM358/NS"): the last block, the one the part uses, becomes SNX.
                        std::vector<std::string> lines;
                        std::stringstream body(kept->second);
                        for (std::string line; std::getline(body, line);) {
                            if (!line.empty() && line.back() == '\r') {
                                line.pop_back();
                            }
                            lines.push_back(line);
                        }
                        for (auto it = lines.rbegin(); it != lines.rend(); ++it) {
                            const auto words_of_line = split(*it);
                            if (!words_of_line.empty() && lower(words_of_line[0]) == ".subckt" && words_of_line.size() > 1) {
                                const auto at = it->find(words_of_line[1]);
                                it->replace(at, words_of_line[1].size(), "SNX");
                                break;
                            }
                        }
                        out.models.insert(out.models.end(), lines.begin(), lines.end());
                        out.models.push_back(call + " SNX");
                        out.models.push_back(".ends " + wrapper);
                        // Switches and XSPICE devices keep state that a segment start can
                        // lose (ADR 0099, SN-213): say so; a transient run is exact.
                        const bool stateful = std::any_of(lines.begin(), lines.end(), [](const std::string& line) {
                            const auto first = line.find_first_not_of(" \t");
                            if (first == std::string::npos) {
                                return false;
                            }
                            const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(line[first])));
                            return kind == 'S' || kind == 'W' || kind == 'A';
                        });
                        if (stateful && options.interactive) {
                            report(Severity::Info, "subcircuit-state",
                                c.designator + ": the subcircuit " + text
                                    + " has switches or digital models; in an interactive run their state may not "
                                      "carry across the 1 s segments. A transient run is exact.",
                                {c.id}, c.position);
                        }
                        subcircuit_pins = pins;
                        subcircuit_name = wrapper;
                        continue;
                    } else if (!sub && why.find("no .subckt") == std::string::npos) {
                        report(Severity::Error, "unknown-model",
                            c.designator + ": the subcircuit " + text + " cannot be used: " + why + ".", {c.id}, c.position);
                        values_ok = false;
                        continue;
                    }
                }
                // PRJ-07: a model kept in the component (not built in), else a
                // built-in one. Netlist names are SimNodus's own, so any model
                // name works and two parts never clash.
                std::optional<library::SpiceModel> chosen;
                if (const auto kept = c.models.find(p.name); kept != c.models.end()) {
                    chosen = library::parse_spice_model(kept->second);
                    if (chosen && chosen->name != text) {
                        chosen.reset();
                    }
                    // Parameters ngspice could not use stay out of the netlist; say so.
                    for (const auto& left_out : chosen ? chosen->dropped : std::vector<std::string>{}) {
                        report(Severity::Warning, "model-parameter",
                            c.designator + ": model " + text + " left out " + left_out + ".", {c.id}, c.position);
                    }
                }
                std::string as_name;
                if (chosen) {
                    as_name = "UM_" + sanitize_name(c.designator) + "_" + sanitize_name(p.name);
                } else if (const auto* built_in = library.model(p.model_type, text)) {
                    chosen = *built_in;
                    as_name = "BM_" + sanitize_name(p.model_type) + "_" + sanitize_name(text);
                }
                if (!chosen && p.model_type.empty() && text == p.default_value) {
                    continue; // the part's own template (an op-amp's behavioral model)
                }
                if (!chosen || chosen->type != p.model_type) {
                    report(Severity::Error, "unknown-model",
                        c.designator + ": the " + p.model_type + " model \"" + text
                            + "\" is not available. Choose another model in Properties.",
                        {c.id}, c.position);
                    values_ok = false;
                    continue;
                }
                const std::string card = chosen->card(as_name);
                if (model_lines.insert(card).second) {
                    out.models.push_back(card);
                }
                words[p.name] = as_name;
                continue;
            }
            if (!p.choices.empty()) {
                if (std::find(p.choices.begin(), p.choices.end(), text) == p.choices.end()) {
                    report(Severity::Error, "invalid-value",
                        c.designator + ": \"" + text + "\" is not a valid " + p.label + ".", {c.id}, c.position);
                    values_ok = false;
                }
                words[p.name] = text;
                continue;
            }
            const auto value = model::parse_engineering(text, p.unit);
            if (!value) {
                report(Severity::Error, "invalid-value",
                    c.designator + ": " + p.label + " \"" + text + "\" is not a number.", {c.id}, c.position);
                values_ok = false;
                continue;
            }
            if ((p.min && *value < *p.min) || (p.max && *value > *p.max)) {
                std::string range = p.min ? ">= " + model::format_engineering(*p.min) : "";
                if (p.max) {
                    range += std::string(range.empty() ? "" : " and ") + "<= " + model::format_engineering(*p.max);
                }
                report(Severity::Error, "value-out-of-range",
                    c.designator + ": " + p.label + " must be " + range + " " + p.unit + ".", {c.id}, c.position);
                values_ok = false;
                continue;
            }
            numbers[p.name] = *value;
        }
        if (!values_ok) {
            continue;
        }

        // Current probes on this component's pins.
        std::map<PinRef, std::string> probe_nodes;
        for (const auto& pin : options.current_probes) {
            if (pin.first == c.id && d->pin(pin.second) && out.pin_node.count(pin)) {
                const std::string node = "pm_" + ref + "_" + sanitize_name(pin.second);
                const std::string source = "V_pm_" + ref + "_" + sanitize_name(pin.second);
                probe_nodes[pin] = node;
                probe_lines.push_back(source + " " + out.pin_node.at(pin) + " " + node + " DC 0");
                out.pin_current[pin] = lower(source) + "#branch";
                out.elements.push_back({c.id, source, 'V', {out.pin_node.at(pin), node}, "DC 0"});
            }
        }

        std::map<std::string, std::string> control_nodes; // control name ("" for the first) -> node
        if (d->interactive) {
            const auto& interactive = *d->interactive;
            for (int slot = 0; slot < interactive.slot_count(); ++slot) {
                const std::string name = slot == 0 ? std::string() : interactive.controls[slot - 1].name;
                ControlSource control;
                control.component = c.id;
                control.slot = slot;
                control.kind = interactive.slot_kind(slot);
                control.source = "V_ctl_" + ref + (name.empty() ? "" : "_" + name);
                control.node = "ctl_" + ref + (name.empty() ? "" : "_" + name);
                if (const auto& parameter = interactive.slot_parameter(slot); !parameter.empty()) {
                    const auto* p = d->parameter(parameter);
                    if (p && !p->choices.empty()) {
                        control.initial = words[p->name] == p->choices.back() ? 1.0 : 0.0;
                    } else if (p && control.kind == library::Interactive::Kind::Potentiometer) {
                        control.initial = library::potentiometer_control(*p, interactive.slot_logarithmic(slot), numbers[p->name]);
                    } else if (p) {
                        control.initial = numbers[p->name] / (p->unit == "%" ? 100.0 : 1.0);
                    }
                }
                control.bounce = slot == 0 && words.count("bounce") && words["bounce"] == "yes";
                control.rate = slot == 0 ? interactive.rate : 0.0;
                control.detents = slot == 0 ? interactive.detents : 0;
                control_nodes[name] = control.node;
                out.controls.push_back(control);
            }
        }

        const library::ValueLookup lookup = [&](std::string_view name) -> std::optional<double> {
            if (name == "t0") {
                return options.t0;
            }
            const auto it = numbers.find(std::string(name));
            return it == numbers.end() ? std::nullopt : std::optional<double>(it->second);
        };
        if (!subcircuit_name.empty()) {
            Element e;
            e.component = c.id;
            e.name = "X_" + ref;
            e.letter = 'X';
            std::string line = e.name;
            for (const auto& pin : subcircuit_pins) {
                const PinRef pin_ref{c.id, pin};
                const auto probe = probe_nodes.find(pin_ref);
                const std::string node = probe == probe_nodes.end() ? out.pin_node.at(pin_ref) : probe->second;
                line += " " + node;
                e.nodes.push_back(node);
            }
            line += " " + subcircuit_name;
            e.value_text = subcircuit_name;
            out.lines.push_back(line);
            out.elements.push_back(e);
        }
        static const std::vector<std::string> no_template;
        const auto& template_lines = options.event_models && d->events ? d->events->spice : d->spice;
        for (const auto& line_template : subcircuit_name.empty() ? template_lines : no_template) {
            std::string error;
            const auto tokens = library::tokenize_template(line_template, error);
            // The driver of a board or chip pin connected to nothing is left out:
            // "{ext:pa0_g}" belongs to pin PA0.
            if (d->mcu || d->device) {
                bool open = false;
                for (const auto& t : *tokens) {
                    const auto split = t.text.rfind('_');
                    if (t.kind != library::TemplateToken::Kind::External || split == std::string::npos) {
                        continue;
                    }
                    std::string pin = t.text.substr(0, split);
                    for (auto& ch : pin) {
                        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                    }
                    const PinRef pin_ref{c.id, pin};
                    if (open_pins.count(pin_ref)) {
                        out.open_drivers.insert(pin_ref);
                        open = true;
                    }
                }
                if (open) {
                    continue;
                }
            }
            std::string line;
            for (const auto& t : *tokens) {
                switch (t.kind) {
                case library::TemplateToken::Kind::Literal:
                    line += t.text;
                    break;
                case library::TemplateToken::Kind::Ref:
                    line += ref;
                    break;
                case library::TemplateToken::Kind::Control:
                    line += control_nodes[t.text];
                    break;
                case library::TemplateToken::Kind::External: {
                    const std::string node = "ext_" + ref + "_" + t.text;
                    const bool known = std::any_of(out.externals.begin(), out.externals.end(),
                        [&](const ExternalSource& e) { return e.component == c.id && e.name == t.text; });
                    if (!known) {
                        out.externals.push_back({c.id, t.text, "V_ext_" + ref + "_" + t.text, node});
                    }
                    line += node;
                    break;
                }
                case library::TemplateToken::Kind::Node: {
                    const PinRef pin{c.id, t.text};
                    const auto probe = probe_nodes.find(pin);
                    line += probe == probe_nodes.end() ? out.pin_node.at(pin) : probe->second;
                    break;
                }
                case library::TemplateToken::Kind::Parameter:
                    if (words.count(t.text)) {
                        line += words[t.text];
                    } else {
                        line += model::spice_number(numbers[t.text]);
                    }
                    break;
                case library::TemplateToken::Kind::Expression:
                    if (const auto v = library::evaluate_expression(t.text, lookup, error)) {
                        line += model::spice_number(*v);
                    } else {
                        report(Severity::Error, "invalid-value",
                            c.designator + ": cannot compute \"" + t.text + "\" (" + error + ").", {c.id},
                            c.position);
                        line += "0";
                    }
                    break;
                }
            }
            out.lines.push_back(line);
            const auto words_of_line = split(line);
            if (!words_of_line.empty()) {
                Element e;
                e.component = c.id;
                e.name = words_of_line[0];
                e.letter = static_cast<char>(std::toupper(static_cast<unsigned char>(e.name[0])));
                const std::size_t n = node_count(e.letter);
                for (std::size_t i = 1; i <= n && i < words_of_line.size(); ++i) {
                    e.nodes.push_back(words_of_line[i]);
                }
                std::string rest;
                for (std::size_t i = n + 1; i < words_of_line.size(); ++i) {
                    rest += (rest.empty() ? "" : " ") + words_of_line[i];
                }
                e.value_text = rest;
                out.elements.push_back(e);
            }
        }
        // The sources the event engine samples (E-14 phase 3), as a comment
        // that ngspice ignores.
        if (subcircuit_name.empty() && &template_lines == &d->spice && !d->sampled.empty()) {
            std::string line = "* sampled";
            for (const auto& name : d->sampled) {
                std::string error;
                const auto tokens = library::tokenize_template(name, error);
                if (!tokens) {
                    continue;
                }
                line += ' ';
                for (const auto& t : *tokens) {
                    line += t.kind == library::TemplateToken::Kind::Ref ? ref : t.text;
                }
            }
            out.lines.push_back(line);
        }
        // The internal nodes whose settling the event engine leaves out
        // (E-14 SN-326), likewise.
        if (subcircuit_name.empty() && &template_lines == &d->spice && !d->settled.empty()) {
            std::string line = "* settled";
            for (const auto& name : d->settled) {
                std::string error;
                const auto tokens = library::tokenize_template(name, error);
                if (!tokens) {
                    continue;
                }
                line += ' ';
                for (const auto& t : *tokens) {
                    line += t.kind == library::TemplateToken::Kind::Ref ? ref : t.text;
                }
            }
            out.lines.push_back(line);
        }
        for (const auto& m : d->models) {
            if (model_lines.insert(m).second) {
                out.models.push_back(m);
            }
        }
    }
    out.lines.insert(out.lines.end(), probe_lines.begin(), probe_lines.end());
    for (const auto& control : out.controls) {
        // ngspice adds the DC value to an external source's value (vsrcload.c),
        // so an interactive control is DC 0 and the session supplies all of it.
        const double v = options.interactive ? 0.0 : control.initial;
        out.lines.push_back(control.source + " " + control.node + " 0 DC " + model::spice_number(v)
            + (options.interactive ? " external" : ""));
        out.elements.push_back({control.component, control.source, 'V', {control.node, "0"}, ""});
    }
    for (const auto& external : out.externals) {
        out.lines.push_back(external.source + " " + external.node + " 0 DC 0" + (options.interactive ? " external" : ""));
        out.elements.push_back({external.component, external.source, 'V', {external.node, "0"}, ""});
    }

    // ---- Pre-run checks -------------------------------------------------
    const auto& nets = out.connectivity.nets;
    const bool any_ground = std::any_of(nets.begin(), nets.end(), [](const Net& n) { return n.ground; });
    if (has_elements && needs_ground && !any_ground) {
        report(Severity::Error, "no-ground",
            "The circuit has no ground. Place a ground symbol (G) on the reference point.", {});
    }
    for (const auto& pin : out.connectivity.unconnected_pins) {
        const auto* c = schematic.component(pin.first);
        const auto* d = c ? library.find(c->type) : nullptr;
        const auto* p = d ? d->pin(pin.second) : nullptr;
        if (d && d->mcu) {
            continue; // most pins of a microcontroller board stay unused
        }
        report(Severity::Warning, "unconnected-pin",
            (c ? c->designator : std::string("?")) + ": pin " + pin.second + " is not connected.", {pin.first},
            c && d && p ? std::optional<Point>(library::pin_position(*d, *p, *c)) : std::nullopt);
    }
    // A powerless part (SN-303: the digital LED matrix) takes the levels of
    // boards and chips, through a resistor at most. A transistor, a button or a
    // decoder simulated in the circuit on its nets may give other dots than
    // real LEDs (a cathode on an open collector floats, but reads as low).
    for (const auto& c : schematic.components()) {
        const auto* d = library.find(c.type);
        if (!d || !d->device || !d->device->powerless) {
            continue;
        }
        std::vector<std::string> pins;
        std::vector<Id> items{c.id};
        std::string others;
        for (const auto& pin : d->pins) {
            const auto it = out.connectivity.pin_net.find({c.id, pin.name});
            if (it == out.connectivity.pin_net.end() || nets[static_cast<std::size_t>(it->second)].ground) {
                continue;
            }
            for (const auto& [id, other_pin] : nets[static_cast<std::size_t>(it->second)].pins) {
                const auto* other = schematic.component(id);
                const auto* od = other ? library.find(other->type) : nullptr;
                if (!od || od->mcu || od->device || !od->ties_net.empty() || !od->ties_net_parameter.empty()
                    || other->type == "resistor" || other->type == "vdc" || other->type == "battery") {
                    continue;
                }
                if (pins.empty() || pins.back() != pin.name) {
                    pins.push_back(pin.name);
                }
                if (std::find(items.begin(), items.end(), id) == items.end()) {
                    items.push_back(id);
                    others += (others.empty() ? "" : ", ") + other->designator;
                }
            }
        }
        if (pins.empty()) {
            continue;
        }
        std::string list;
        for (std::size_t i = 0; i < pins.size(); ++i) {
            list += (i == 0 ? "" : i + 1 == pins.size() ? " and " : ", ") + pins[i];
        }
        report(Severity::Warning, "digital-display-net",
            c.designator + " is a digital display: it reads logic levels only and draws no current. " + list
                + (pins.size() == 1 ? " is on a net with " : " are on nets with ") + others
                + (items.size() > 2 ? ", which are not boards, chips or resistors" : ", which is not a board, a chip or a resistor")
                + ", so it may light other dots than real LEDs would; the same display without \"(digital)\" "
                  "simulates its LEDs in the circuit.",
            items, c.position);
    }
    for (const auto& end : out.connectivity.dangling_ends) {
        Id wire = model::no_id;
        for (const auto& w : schematic.wires()) {
            if (w.points.front() == end || w.points.back() == end) {
                wire = w.id;
            }
        }
        report(Severity::Warning, "open-wire-end", "A wire ends without a connection.", {wire}, end);
    }

    // Different names on one net: labels touching the same point, or joined
    // through wires and pins, silently tie their nets together.
    for (const auto& net : nets) {
        std::vector<std::string> names; // distinct, in order of appearance; 0 and GND are one name
        auto add_name = [&names](const std::string& name) {
            const std::string shown = is_ground_name(name) ? std::string("GND") : name;
            if (std::find(names.begin(), names.end(), shown) == names.end()) {
                names.push_back(shown);
            }
        };
        if (net.ground) {
            add_name("GND");
        }
        for (const auto& name : net.label_names) {
            if (name.empty() || name.front() != hidden_label_mark) {
                add_name(name);
            }
        }
        if (names.size() < 2) {
            continue;
        }
        // The point: two labels with different names on one spot, else a
        // label whose name is not the first one.
        std::vector<Id> items = net.labels;
        std::optional<Point> at;
        std::vector<const model::NetLabel*> labels;
        for (const Id id : net.labels) {
            for (const auto& l : schematic.labels()) {
                if (l.id == id && (l.name.empty() || l.name.front() != hidden_label_mark)) {
                    labels.push_back(&l);
                }
            }
        }
        for (std::size_t i = 0; i < labels.size() && !at; ++i) {
            for (std::size_t j = i + 1; j < labels.size(); ++j) {
                if (labels[i]->position == labels[j]->position && labels[i]->name != labels[j]->name
                    && !(is_ground_name(labels[i]->name) && is_ground_name(labels[j]->name))) {
                    at = labels[i]->position;
                    break;
                }
            }
        }
        for (std::size_t i = 0; i < labels.size() && !at; ++i) {
            if (!(is_ground_name(labels[i]->name) ? names.front() == "GND" : labels[i]->name == names.front())) {
                at = labels[i]->position;
            }
        }
        // Parts that tie a net by name (power symbols, block ports) count too.
        for (const auto& pin : net.pins) {
            const auto* c = schematic.component(pin.first);
            const auto* d = c ? library.find(c->type) : nullptr;
            if (d && (!d->ties_net.empty() || !d->ties_net_parameter.empty())
                && std::find(items.begin(), items.end(), pin.first) == items.end()) {
                items.push_back(pin.first);
            }
        }
        std::string list;
        for (std::size_t i = 0; i < names.size(); ++i) {
            list += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + ("\"" + names[i] + "\"");
        }
        report(Severity::Warning, "label-conflict",
            "The names " + list + " are on the same net, so these nets are joined into one. "
                + "Move or rename a label if they should stay apart.",
            items, at);
    }

    // Splitters (UI-19): both sides carry the same bits; a bus pin needs a bus.
    for (const auto& sp : schematic.splitters()) {
        int left = 0, right = 0;
        for (const int w : sp.inputs) {
            left += w;
        }
        for (const int w : sp.outputs) {
            right += w;
        }
        if (left != right) {
            report(Severity::Warning, "splitter-width",
                "A splitter has " + std::to_string(left) + " bits on the left and " + std::to_string(right)
                    + " on the right; the extra bits connect nothing.",
                {sp.id}, sp.position);
        }
        for (const auto& pin : model::splitter_layout(sp)) {
            if (pin.width == 1 || (pin.left && !sp.bus.empty())) {
                continue;
            }
            const bool on_bus = std::any_of(schematic.buses().begin(), schematic.buses().end(), [&](const model::Bus& b) {
                for (std::size_t i = 0; i + 1 < b.points.size(); ++i) {
                    if (model::on_segment(pin.at, b.points[i], b.points[i + 1])) {
                        return true;
                    }
                }
                return false;
            });
            if (!on_bus) {
                report(Severity::Warning, "splitter-bus",
                    "A splitter pin of " + std::to_string(pin.width) + " bits is not on a bus; draw a bus to it.",
                    {sp.id}, pin.at);
            }
        }
    }

    // Voltage sources and inductors in a loop (or a shorted source).
    UnionFind vl;
    for (const auto& e : out.elements) {
        if ((e.letter == 'V' || e.letter == 'L') && e.nodes.size() == 2) {
            if (e.nodes[0] == e.nodes[1]) {
                const auto* c = schematic.component(e.component);
                report(Severity::Error, "shorted-source",
                    (c ? c->designator : e.name) + " is short-circuited: both terminals are on the same net.",
                    {e.component});
            } else if (!vl.unite(e.nodes[0], e.nodes[1])) {
                const auto* c = schematic.component(e.component);
                report(Severity::Error, "source-loop",
                    (c ? c->designator : e.name)
                        + " closes a loop of voltage sources and inductors. Add a resistor in the loop.",
                    {e.component});
            }
        }
    }

    // Every node needs a DC path to ground.
    if (any_ground) {
        UnionFind dc;
        std::set<std::string> nodes;
        for (const auto& e : out.elements) {
            for (const auto& n : e.nodes) {
                nodes.insert(n);
                dc.id(n);
            }
            for (const auto& [a, b] : dc_paths(e.letter)) {
                if (a < e.nodes.size() && b < e.nodes.size()) {
                    dc.unite(e.nodes[a], e.nodes[b]);
                }
            }
            // A subcircuit's inside is not known here: assume its pins are joined.
            for (std::size_t k = 1; e.letter == 'X' && k < e.nodes.size(); ++k) {
                dc.unite(e.nodes[0], e.nodes[k]);
            }
        }
        dc.id("0");
        // One message per group of nets joined by DC paths (a resistor between
        // two floating nets is one problem, not two), in the order of the nets.
        std::vector<int> groups;
        std::map<int, std::vector<Id>> group_items;
        for (const auto& net : nets) {
            if (net.ground || !nodes.count(net.name) || dc.connected(net.name, "0")) {
                continue;
            }
            const int group = dc.find(dc.id(net.name));
            if (!group_items.count(group)) {
                groups.push_back(group);
            }
            auto& items = group_items[group];
            for (const auto& pin : net.pins) {
                if (const auto* c = schematic.component(pin.first)) {
                    if (std::find(items.begin(), items.end(), c->id) == items.end()) {
                        items.push_back(c->id);
                    }
                }
            }
        }
        for (const int group : groups) {
            const auto& items = group_items[group];
            std::string names;
            for (const Id id : items) {
                names += (names.empty() ? "" : ", ") + schematic.component(id)->designator;
            }
            report(Severity::Error, "floating-net",
                "The net connecting " + names
                    + " has no DC path to ground (only capacitors or current sources reach it). Add a resistor to ground or connect it.",
                items);
        }
    }

    for (const auto& probe : schematic.probes()) {
        auto valid = [&](const model::Anchor& a) {
            if (const auto* c = schematic.component(a.item)) {
                const auto* d = library.find(c->type);
                return d && d->pin(a.pin);
            }
            return schematic.wire(a.item) != nullptr;
        };
        if (!valid(probe.target) || (probe.reference && !valid(*probe.reference))) {
            report(Severity::Warning, "invalid-probe", "A probe points at an item that no longer exists.", {probe.id});
        }
    }
    return out;
}

} // namespace

std::vector<std::string> build_deck(const Netlist& netlist, const std::string& title,
    const std::vector<std::string>& extra)
{
    std::vector<std::string> deck{"* " + title};
    deck.insert(deck.end(), netlist.lines.begin(), netlist.lines.end());
    deck.insert(deck.end(), netlist.models.begin(), netlist.models.end());
    deck.insert(deck.end(), extra.begin(), extra.end());
    deck.push_back(".end");
    return deck;
}

} // namespace simnodus::netlist
