// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "component_library.hpp"

#include "spice_template.hpp"

#include "model/engineering.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>

namespace simnodus::library {
namespace {

using nlohmann::json;

const std::vector<std::string> category_order{
    "Passive", "Sources", "Switches & Controls", "Semiconductors", "Simplified models", "Integrated circuits",
    "Electromechanical", "Instruments", "Microcontrollers", "Logic gates", "Flip-flops & counters", "Displays", "Blocks"};

[[noreturn]] void invalid(const std::string& message)
{
    throw std::runtime_error(message);
}

double number(const json& value, const char* what)
{
    if (!value.is_number()) {
        invalid(std::string(what) + ": expected a number");
    }
    return value.get<double>();
}

std::vector<double> numbers(const json& value, std::size_t minimum, const char* what)
{
    if (!value.is_array() || value.size() < minimum) {
        invalid(std::string(what) + ": expected at least " + std::to_string(minimum) + " numbers");
    }
    std::vector<double> result;
    for (const auto& v : value) {
        result.push_back(number(v, what));
    }
    return result;
}

std::string text(const json& object, const char* key, bool required = false)
{
    const auto it = object.find(key);
    if (it == object.end()) {
        if (required) {
            invalid(std::string("missing \"") + key + "\"");
        }
        return {};
    }
    if (!it->is_string()) {
        invalid(std::string("\"") + key + "\" must be a string");
    }
    return it->get<std::string>();
}

std::vector<std::string> strings(const json& object, const char* key)
{
    std::vector<std::string> result;
    const auto it = object.find(key);
    if (it == object.end()) {
        return result;
    }
    if (!it->is_array()) {
        invalid(std::string("\"") + key + "\" must be a list of strings");
    }
    for (const auto& v : *it) {
        if (!v.is_string()) {
            invalid(std::string("\"") + key + "\" must be a list of strings");
        }
        result.push_back(v.get<std::string>());
    }
    return result;
}

model::Point grid_point(const json& value, const char* what)
{
    const auto v = numbers(value, 2, what);
    if (v[0] != static_cast<int>(v[0]) || v[1] != static_cast<int>(v[1])) {
        invalid(std::string(what) + ": pins and offsets must be on integer grid points");
    }
    return {static_cast<int>(v[0]), static_cast<int>(v[1])};
}

Graphic parse_graphic(const json& g)
{
    Graphic result;
    if (!g.is_object()) {
        invalid("graphic entries must be objects");
    }
    result.filled = g.value("fill", false);
    if (g.contains("line")) {
        const auto v = numbers(g["line"], 4, "line");
        result.kind = Graphic::Kind::Line;
        result.points = {{v[0], v[1]}, {v[2], v[3]}};
    } else if (g.contains("rect")) {
        const auto v = numbers(g["rect"], 4, "rect");
        result.kind = Graphic::Kind::Rect;
        result.points = {{v[0], v[1]}, {v[2], v[3]}};
    } else if (g.contains("circle")) {
        const auto v = numbers(g["circle"], 3, "circle");
        result.kind = Graphic::Kind::Circle;
        result.points = {{v[0], v[1]}};
        result.radius = v[2];
    } else if (g.contains("arc")) {
        const auto v = numbers(g["arc"], 5, "arc");
        result.kind = Graphic::Kind::Arc;
        result.points = {{v[0], v[1]}};
        result.radius = v[2];
        result.start_degrees = v[3];
        result.span_degrees = v[4];
    } else if (g.contains("polyline") || g.contains("polygon")) {
        const bool polygon = g.contains("polygon");
        const auto v = numbers(polygon ? g["polygon"] : g["polyline"], 4, "polyline");
        if (v.size() % 2 != 0) {
            invalid("polyline: odd number of coordinates");
        }
        result.kind = polygon ? Graphic::Kind::Polygon : Graphic::Kind::Polyline;
        for (std::size_t i = 0; i + 1 < v.size(); i += 2) {
            result.points.push_back({v[i], v[i + 1]});
        }
    } else if (g.contains("text")) {
        result.kind = Graphic::Kind::Text;
        result.text = text(g, "text", true);
        const auto at = numbers(g.value("at", json::array({0, 0})), 2, "text.at");
        result.points = {{at[0], at[1]}};
        result.text_size = g.value("size", 1.0);
    } else {
        invalid("unknown graphic (expected line, rect, circle, arc, polyline, polygon or text)");
    }
    return result;
}

std::vector<Graphic> parse_graphics(const json& list)
{
    if (!list.is_array()) {
        invalid("graphics must be a list");
    }
    std::vector<Graphic> result;
    for (const auto& g : list) {
        result.push_back(parse_graphic(g));
    }
    return result;
}

PinDirection parse_direction(const std::string& d)
{
    if (d == "left") {
        return PinDirection::Left;
    }
    if (d == "right") {
        return PinDirection::Right;
    }
    if (d == "up") {
        return PinDirection::Up;
    }
    if (d == "down") {
        return PinDirection::Down;
    }
    invalid("pin direction must be left, right, up or down");
}

std::optional<double> bound(const json& p, const char* key, const std::string& unit)
{
    const std::string value = text(p, key);
    if (value.empty()) {
        return std::nullopt;
    }
    auto parsed = model::parse_engineering(value, unit);
    if (!parsed) {
        invalid(std::string("parameter ") + key + " \"" + value + "\" is not a number");
    }
    return parsed;
}

void validate_templates(const ComponentDefinition& d, const std::vector<std::string>& spice)
{
    for (const auto& line : spice) {
        std::string error;
        const auto tokens = tokenize_template(line, error);
        if (!tokens) {
            invalid("spice template \"" + line + "\": " + error);
        }
        for (const auto& t : *tokens) {
            if (t.kind == TemplateToken::Kind::Node && !d.pin(t.text)) {
                invalid("spice template uses unknown pin \"" + t.text + "\"");
            }
            if (t.kind == TemplateToken::Kind::Parameter && !d.parameter(t.text)) {
                invalid("spice template uses unknown parameter \"" + t.text + "\"");
            }
            if (t.kind == TemplateToken::Kind::Control && !d.interactive) {
                invalid("spice template uses {control} but the component is not interactive");
            }
            if (t.kind == TemplateToken::Kind::Control && d.interactive && d.interactive->slot(t.text) < 0) {
                invalid("spice template uses {control:" + t.text + "} but the part has no such control");
            }
            if (t.kind == TemplateToken::Kind::Expression) {
                for (const auto& name : expression_names(t.text)) {
                    if (name != "t0" && !d.parameter(name)) {
                        invalid("expression \"" + t.text + "\" uses unknown parameter \"" + name + "\"");
                    }
                }
            }
        }
    }
}

// A threshold: a fraction, [fall, rise], {"ratio": fraction or [fall, rise],
// "of": pin, "steps": count, "offset": volts or [fall, rise]}, or
// {"volts": volts or [fall, rise]}.
EventModel::Threshold parse_threshold(const json& value, const ComponentDefinition& d)
{
    EventModel::Threshold t;
    const json* ratio = &value;
    if (value.is_object()) {
        if (value.contains("ratio") == value.contains("volts")) {
            invalid("events: a threshold object needs \"ratio\" or \"volts\"");
        }
        t.volts = value.contains("volts");
        ratio = t.volts ? &value["volts"] : &value["ratio"];
        t.of = text(value, "of");
        if (!t.of.empty() && !d.pin(t.of)) {
            invalid("events: a threshold's \"of\" must be a pin of the part: " + t.of);
        }
        if (t.volts && !t.of.empty()) {
            invalid("events: a threshold in volts has no \"of\"");
        }
        if (value.contains("steps")) {
            const double steps = number(value["steps"], "events threshold steps");
            if (t.volts || steps < 2 || steps > 65536 || steps != std::floor(steps)) {
                invalid("events: \"steps\" is a whole number from 2 to 65536, with a ratio");
            }
            t.steps = static_cast<int>(steps);
        }
        if (value.contains("offset")) {
            if (t.volts || t.steps > 0) {
                invalid("events: \"offset\" goes with a ratio, without \"steps\"");
            }
            const json& offset = value["offset"];
            if (offset.is_array()) {
                const auto pair = numbers(offset, 2, "events threshold offset");
                t.fall_offset = pair[0];
                t.rise_offset = pair[1];
            } else {
                t.fall_offset = t.rise_offset = number(offset, "events threshold offset");
            }
        }
    }
    if (ratio->is_array()) {
        const auto pair = numbers(*ratio, 2, "events threshold");
        t.fall = pair[0];
        t.rise = pair[1];
    } else {
        t.fall = t.rise = number(*ratio, "events threshold");
    }
    if (t.fall <= 0 || t.rise <= 0 || t.fall > t.rise) {
        invalid("events: thresholds are positive fractions with fall <= rise");
    }
    return t;
}

EventModel parse_event_model(const json& m, const ComponentDefinition& d)
{
    EventModel e;
    e.kind = text(m, "kind", true);
    e.pins = strings(m, "pins");
    e.outputs = strings(m, "outputs");
    e.supply_pin = text(m, "supply_pin");
    e.supply_parameter = text(m, "supply_parameter");
    e.ground_pin = text(m, "ground_pin");
    if (m.contains("threshold")) {
        e.threshold = parse_threshold(m["threshold"], d);
    }
    if (m.contains("inputs")) {
        if (!m["inputs"].is_object()) {
            invalid("events.inputs must map input pins to thresholds");
        }
        for (const auto& [pin, value] : m["inputs"].items()) {
            e.inputs[pin] = parse_threshold(value, d);
        }
    }
    if (m.contains("delay")) {
        e.delay = number(m["delay"], "events.delay");
    }
    e.spice = strings(m, "spice");
    if (m.contains("bidirectional")) {
        e.bidirectional = strings(m, "bidirectional");
    }
    for (const auto& pin : e.bidirectional) {
        if (!e.is_output(pin) || !d.pin(pin)) {
            invalid("events.bidirectional must name outputs that are pins of the part: " + pin);
        }
    }
    if (e.pins.empty() || e.spice.empty()) {
        invalid("events needs its pins and spice lines");
    }
    if (e.supply_pin.empty() == e.supply_parameter.empty()) {
        invalid("events needs either a supply_pin or a supply_parameter");
    }
    if ((!e.supply_pin.empty() && !d.pin(e.supply_pin)) || (!e.ground_pin.empty() && !d.pin(e.ground_pin))) {
        invalid("events.supply_pin and events.ground_pin must be pins of the part");
    }
    if (!e.supply_parameter.empty() && !d.parameter(e.supply_parameter)) {
        invalid("events.supply_parameter must name a parameter of the part");
    }
    if (e.delay < 0 || e.delay > 1e-3) {
        invalid("events.delay must be between 0 and 1 ms");
    }
    for (const auto& pin : e.pins) {
        if (!d.pin(pin) && !e.is_output(pin)) {
            invalid("events.pins names an input the part does not have: " + pin);
        }
    }
    for (const auto& pin : e.outputs) {
        if (std::find(e.pins.begin(), e.pins.end(), pin) == e.pins.end()) {
            invalid("events.outputs must be among events.pins: " + pin);
        }
    }
    for (const auto& [pin, threshold] : e.inputs) {
        if (!d.pin(pin) || !e.is_input(pin) || std::find(e.pins.begin(), e.pins.end(), pin) == e.pins.end()) {
            invalid("events.inputs names a pin that is not an input of the event model: " + pin);
        }
    }
    validate_templates(d, e.spice);
    // {ext:<output>_s} and {ext:<output>_e}, by the output's lower-case name.
    for (const auto& line : e.spice) {
        std::string error;
        // Kept in a variable: a range-for over *temporary would iterate a
        // vector the optional's destruction has freed (C++20).
        const auto tokens = tokenize_template(line, error);
        if (!tokens) {
            invalid("events.spice: " + error);
        }
        for (const auto& t : *tokens) {
            if (t.kind != TemplateToken::Kind::External) {
                continue;
            }
            const auto split = t.text.rfind('_');
            const std::string suffix = split == std::string::npos ? std::string() : t.text.substr(split + 1);
            const std::string name = split == std::string::npos ? t.text : t.text.substr(0, split);
            const bool known = std::any_of(e.outputs.begin(), e.outputs.end(), [&](const std::string& o) {
                std::string lower = o;
                for (auto& c : lower) {
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                }
                return lower == name;
            });
            if (!known || (suffix != "s" && suffix != "e")) {
                invalid("events spice uses {ext:" + t.text + "}: only {ext:<output>_s} and {ext:<output>_e}");
            }
        }
    }
    return e;
}

ComponentDefinition parse_definition(const json& j)
{
    if (!j.is_object()) {
        invalid("a component definition must be a JSON object");
    }
    ComponentDefinition d;
    d.type = text(j, "type", true);
    d.name = text(j, "name", true);
    d.category = text(j, "category", true);
    d.prefix = text(j, "prefix", true);
    d.description = text(j, "description");
    d.value_parameter = text(j, "value_parameter");
    if (j.contains("more_values")) {
        for (const auto& name : j["more_values"]) {
            d.more_values.push_back(name.get<std::string>());
        }
    }
    d.ties_net = text(j, "ties_net");
    d.ties_net_parameter = text(j, "ties_net_parameter");
    d.show_designator = j.value("show_designator", true);
    if (j.contains("designator_offset")) {
        d.designator_offset = grid_point(j["designator_offset"], "designator_offset");
    }
    if (j.contains("value_offset")) {
        d.value_offset = grid_point(j["value_offset"], "value_offset");
    }

    const auto symbol = j.find("symbol");
    if (symbol == j.end() || !symbol->is_object()) {
        invalid("missing \"symbol\"");
    }
    d.graphics = parse_graphics(symbol->value("graphics", json::array()));
    if (symbol->contains("states")) {
        const auto& states = (*symbol)["states"];
        if (!states.is_object()) {
            invalid("symbol.states must map a state to graphics");
        }
        for (const auto& [state, list] : states.items()) {
            d.state_graphics[state] = parse_graphics(list);
        }
    }
    const auto pins = symbol->find("pins");
    if (pins == symbol->end() || !pins->is_array() || pins->empty()) {
        invalid("a symbol needs at least one pin");
    }
    std::set<std::string> pin_names;
    std::set<model::Point> pin_points;
    for (const auto& p : *pins) {
        Pin pin;
        pin.name = text(p, "name", true);
        pin.at = grid_point(p.value("at", json()), "pin.at");
        pin.direction = parse_direction(text(p, "dir", true));
        pin.optional = p.value("optional", false);
        if (!pin_names.insert(pin.name).second) {
            invalid("duplicate pin \"" + pin.name + "\"");
        }
        if (!pin_points.insert(pin.at).second) {
            invalid("two pins at the same point");
        }
        d.pins.push_back(pin);
    }

    if (j.contains("parameters")) {
        if (!j["parameters"].is_array()) {
            invalid("\"parameters\" must be a list");
        }
        for (const auto& p : j["parameters"]) {
            Parameter parameter;
            parameter.name = text(p, "name", true);
            parameter.label = text(p, "label");
            if (parameter.label.empty()) {
                parameter.label = parameter.name;
            }
            parameter.unit = text(p, "unit");
            parameter.live = p.value("live", false);
            parameter.serial_port = p.value("serial_port", false);
            parameter.host_link = p.value("host_link", false);
            parameter.hidden = p.value("hidden", false);
            parameter.default_value = text(p, "default", true);
            parameter.description = text(p, "description");
            parameter.choices = strings(p, "choices");
            parameter.filter = text(p, "filter");
            parameter.symbol = text(p, "symbol");
            const std::string kind = text(p, "kind");
            if (kind == "file") {
                parameter.kind = Parameter::Kind::File;
            } else if (kind == "text") {
                parameter.kind = Parameter::Kind::Text;
            } else if (kind == "model") {
                parameter.kind = Parameter::Kind::Model;
                parameter.model_type = text(p, "model_type");
                parameter.subcircuit = strings(p, "subcircuit");
                parameter.model_kinds = strings(p, "model_kinds");
                if (!parameter.model_type.empty() && !supported_model_type(parameter.model_type)) {
                    invalid("model_type must be NPN, PNP, D, NMOS or PMOS");
                }
                if (parameter.model_type.empty() && parameter.subcircuit.empty()) {
                    invalid("a model parameter needs model_type or subcircuit");
                }
            } else if (!kind.empty() && kind != "number" && kind != "choice") {
                invalid("parameter kind must be number, choice, file, model or text");
            } else if (!parameter.choices.empty()) {
                parameter.kind = Parameter::Kind::Choice;
                if (p.contains("orientations")) {
                    if (!p["orientations"].is_object()) {
                        invalid("orientations must map choices to {\"rotation\", \"mirrored\"}");
                    }
                    for (const auto& [choice, o] : p["orientations"].items()) {
                        if (std::find(parameter.choices.begin(), parameter.choices.end(), choice)
                            == parameter.choices.end()) {
                            invalid("orientation for \"" + choice + "\", which is not a choice");
                        }
                        const int rotation = o.value("rotation", 0);
                        if (rotation % 90 != 0) {
                            invalid("orientation rotation must be a multiple of 90 degrees");
                        }
                        parameter.orientations[choice] = {model::normalized_rotation(rotation), o.value("mirrored", false)};
                    }
                }
            }
            parameter.min = bound(p, "min", parameter.unit);
            parameter.max = bound(p, "max", parameter.unit);
            if (parameter.kind == Parameter::Kind::File || parameter.kind == Parameter::Kind::Model
                || parameter.kind == Parameter::Kind::Text) {
                // any text; a model name is checked against the models when the netlist is made
            } else if (parameter.choices.empty()) {
                if (!model::parse_engineering(parameter.default_value, parameter.unit)) {
                    invalid("default of \"" + parameter.name + "\" is not a number");
                }
            } else if (std::find(parameter.choices.begin(), parameter.choices.end(), parameter.default_value)
                == parameter.choices.end()) {
                invalid("default of \"" + parameter.name + "\" is not one of its choices");
            }
            if (d.parameter(parameter.name)) {
                invalid("duplicate parameter \"" + parameter.name + "\"");
            }
            d.parameters.push_back(parameter);
        }
    }
    for (const auto& parameter : d.parameters) {
        for (const auto& pin : parameter.subcircuit) {
            if (!d.pin(pin)) {
                invalid("subcircuit pin \"" + pin + "\" of \"" + parameter.name + "\" is not a pin");
            }
        }
    }
    if (!d.value_parameter.empty() && !d.parameter(d.value_parameter)) {
        invalid("value_parameter \"" + d.value_parameter + "\" is not a parameter");
    }
    for (const auto& name : d.more_values) {
        if (!d.parameter(name)) {
            invalid("more_values \"" + name + "\" is not a parameter");
        }
    }

    if (j.contains("interactive") && !j["interactive"].is_null()) {
        const auto& i = j["interactive"];
        Interactive interactive;
        const std::string kind = text(i, "kind", true);
        if (kind == "toggle") {
            interactive.kind = Interactive::Kind::Toggle;
        } else if (kind == "button") {
            interactive.kind = Interactive::Kind::Button;
        } else if (kind == "potentiometer") {
            interactive.kind = Interactive::Kind::Potentiometer;
        } else if (kind == "keypad") {
            interactive.kind = Interactive::Kind::Keypad;
            if (!i.contains("keys") || !i["keys"].is_array() || i["keys"].empty()) {
                invalid("interactive.keys must list the keypad's keys");
            }
            for (const auto& key : i["keys"]) {
                const auto r = numbers(key, 4, "interactive.keys");
                if (r.size() != 4) {
                    invalid("each of interactive.keys needs four numbers");
                }
                interactive.keys.push_back({r[0], r[1], r[2], r[3]});
            }
        } else {
            invalid("interactive.kind must be toggle, button, potentiometer or keypad");
        }
        interactive.parameter = text(i, "parameter");
        interactive.logarithmic = i.value("scale", std::string()) == "log";
        interactive.rate = i.value("rate", 0.0);
        interactive.detents = i.value("detents", 0);
        if (interactive.rate < 0 || interactive.detents < 0) {
            invalid("an interactive control's rate and detents cannot be negative");
        }
        const auto check_parameter = [&d](Interactive::Kind kind, const std::string& name, bool logarithmic) {
            if (name.empty()) {
                return;
            }
            const auto* p = d.parameter(name);
            if (!p) {
                invalid("interactive parameter \"" + name + "\" is not a parameter");
            }
            if (kind == Interactive::Kind::Potentiometer) {
                if (p->unit != "%" && (!p->min || !p->max || *p->max <= *p->min)) {
                    invalid("a potentiometer's parameter needs the unit % or a min and a max");
                }
                if (logarithmic && p->unit != "%" && *p->min <= 0) {
                    invalid("a logarithmic potentiometer's parameter needs a min above 0");
                }
            }
        };
        check_parameter(interactive.kind, interactive.parameter, interactive.logarithmic);
        interactive.key_parameter = text(i, "key_parameter");
        if (!interactive.key_parameter.empty()) {
            const auto* key = d.parameter(interactive.key_parameter);
            if (!key || key->kind != Parameter::Kind::Text) {
                invalid("interactive.key_parameter must be a text parameter");
            }
            if (interactive.kind != Interactive::Kind::Toggle && interactive.kind != Interactive::Kind::Button) {
                invalid("interactive.key_parameter is for a toggle or a button");
            }
        }
        const auto rect = [](const json& value, const std::string& what) {
            const auto r = numbers(value, 4, what.c_str());
            if (r.size() != 4 || r[2] <= 0 || r[3] <= 0) {
                invalid(what + " needs x, y, width and height");
            }
            return std::array<double, 4>{r[0], r[1], r[2], r[3]};
        };
        if (i.contains("controls")) {
            if (!i["controls"].is_array()) {
                invalid("interactive.controls must be a list");
            }
            for (const auto& entry : i["controls"]) {
                Interactive::Control control;
                control.name = text(entry, "name", true);
                const bool identifier = std::all_of(control.name.begin(), control.name.end(),
                    [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) || ch == '_'; });
                if (!identifier || interactive.slot(control.name) >= 0) {
                    invalid("interactive control \"" + control.name + "\" needs a new name of letters, digits and _");
                }
                const std::string control_kind = text(entry, "kind", true);
                if (control_kind == "toggle") {
                    control.kind = Interactive::Kind::Toggle;
                } else if (control_kind == "button") {
                    control.kind = Interactive::Kind::Button;
                } else if (control_kind == "potentiometer") {
                    control.kind = Interactive::Kind::Potentiometer;
                } else {
                    invalid("interactive.controls kind must be toggle, button or potentiometer");
                }
                control.parameter = text(entry, "parameter");
                control.logarithmic = entry.value("scale", std::string()) == "log";
                check_parameter(control.kind, control.parameter, control.logarithmic);
                if (entry.contains("area")) {
                    control.area = rect(entry["area"], "interactive control " + control.name + " area");
                }
                interactive.controls.push_back(control);
            }
        }
        if (i.contains("stick")) {
            const auto& s = i["stick"];
            Interactive::Stick stick;
            stick.area = rect(s.value("area", json()), "interactive.stick.area");
            stick.y = text(s, "y", true);
            stick.spring = s.value("spring", true);
            stick.spring_parameter = text(s, "spring_parameter");
            if (!stick.spring_parameter.empty() && !d.parameter(stick.spring_parameter)) {
                invalid("interactive.stick.spring_parameter is not a parameter");
            }
            const int y = interactive.slot(stick.y);
            if (interactive.kind != Interactive::Kind::Potentiometer || y <= 0
                || interactive.slot_kind(y) != Interactive::Kind::Potentiometer) {
                invalid("a stick needs a potentiometer first and a potentiometer control named by y");
            }
            interactive.stick = stick;
        }
        if (i.contains("wiper")) {
            const auto& w = i["wiper"];
            const auto track = numbers(w.value("track", json()), 4, "interactive.wiper.track");
            if (track.size() != 4) {
                invalid("interactive.wiper.track needs four numbers");
            }
            Interactive::Wiper wiper{{track[0], track[1]}, {track[2], track[3]}, text(w, "pin", true)};
            if (!d.pin(wiper.pin)) {
                invalid("interactive.wiper.pin is not a pin");
            }
            interactive.wiper = wiper;
        }
        d.interactive = interactive;
    }
    if (j.contains("lights")) {
        const auto& l = j["lights"];
        Lights lights;
        if (l.contains("full")) {
            const auto full = model::parse_engineering(text(l, "full"), "A");
            if (!full || *full <= 0) {
                invalid("lights.full must be a positive current");
            }
            lights.full = *full;
        }
        lights.color = text(l, "color");
        lights.color_parameter = text(l, "color_parameter");
        lights.from_device = l.value("device", false);
        if (!l.contains("segments") || !l["segments"].is_array()) {
            invalid("lights needs a list of segments");
        }
        for (const auto& s : l["segments"]) {
            Lights::Light light;
            light.element = text(s, "element", !lights.from_device);
            light.graphic = s.value("graphic", -1);
            if (light.graphic < 0 || light.graphic >= static_cast<int>(d.graphics.size())) {
                invalid("lights segment graphic must be the index of a symbol graphic");
            }
            lights.lights.push_back(light);
        }
        d.lights = lights;
    }
    if (j.contains("readout") && !j["readout"].is_null()) {
        const auto& r = j["readout"];
        Readout readout;
        const std::string kind = text(r, "kind", true);
        if (kind == "voltage") {
            readout.kind = Readout::Kind::Voltage;
            readout.pins = strings(r, "pins");
            if (readout.pins.size() != 2 || !d.pin(readout.pins[0]) || !d.pin(readout.pins[1])) {
                invalid("a voltage readout needs two existing pins");
            }
        } else if (kind == "current") {
            readout.kind = Readout::Kind::Current;
            readout.element = text(r, "element", true);
            if (r.contains("glow")) {
                const auto& g = r["glow"];
                if (g.contains("full")) {
                    const auto full = model::parse_engineering(text(g, "full"), "A");
                    if (!full || *full <= 0) {
                        invalid("readout.glow.full must be a positive current");
                    }
                    readout.glow_full = *full;
                }
                readout.glow_full_parameter = text(g, "full_parameter");
                readout.glow_color = text(g, "color");
                readout.glow_color_parameter = text(g, "color_parameter");
                if (!readout.glows()) {
                    invalid("readout.glow needs full or full_parameter");
                }
            }
            if (r.contains("switch")) {
                readout.switch_on = text(r["switch"], "on", true);
                readout.switch_off = text(r["switch"], "off", true);
            }
        } else if (kind == "node") {
            readout.kind = Readout::Kind::Node;
            readout.element = text(r, "element", true);
            readout.unit = text(r, "unit");
            if (r.contains("scale")) {
                readout.scale = number(r["scale"], "readout.scale");
            }
        } else {
            invalid("readout.kind must be voltage, current or node");
        }
        d.readout = readout;
    }

    if (j.contains("live")) {
        for (const auto& l : j["live"]) {
            LiveValue value;
            value.label = text(l, "label", true);
            const std::string kind = text(l, "kind", true);
            if (kind != "node" && kind != "current") {
                invalid("live.kind must be node or current");
            }
            value.current = kind == "current";
            value.element = text(l, "element", true);
            value.unit = text(l, "unit");
            if (l.contains("scale")) {
                value.scale = number(l["scale"], "live.scale");
            }
            d.live_values.push_back(std::move(value));
        }
    }

    if (j.contains("mcu") && !j["mcu"].is_null()) {
        const auto& m = j["mcu"];
        McuBoard board;
        board.firmware_parameter = text(m, "firmware_parameter", true);
        const auto* firmware = d.parameter(board.firmware_parameter);
        if (!firmware || firmware->kind != Parameter::Kind::File) {
            invalid("mcu.firmware_parameter must name a file parameter");
        }
        if (m.contains("chip")) {
            board.chip = text(m, "chip", true);
        }
        if (board.chip != "stm32f103" && board.chip != "stm32f407" && board.chip != "esp32c3" && !avr_chip(board.chip)) {
            invalid("mcu.chip must be stm32f103, esp32c3, atmega8, atmega8a, atmega328, atmega328p, atmega32 or atmega32a");
        }
        if (m.contains("ground_pin")) {
            board.ground_pin = text(m, "ground_pin", true);
        }
        if (!d.pin(board.ground_pin)) {
            invalid("mcu.ground_pin is not a pin of the board");
        }
        if (m.contains("pin_model")) {
            const auto& pm = m["pin_model"];
            board.pin_model.supply = number(pm.value("supply", json(3.3)), "mcu.pin_model.supply");
            board.pin_model.output_resistance =
                number(pm.value("output_resistance", json(40.0)), "mcu.pin_model.output_resistance");
            board.pin_model.pull_resistance =
                number(pm.value("pull_resistance", json(40000.0)), "mcu.pin_model.pull_resistance");
            board.pin_model.input_high = number(pm.value("input_high", json(1.83)), "mcu.pin_model.input_high");
            board.pin_model.input_low = number(pm.value("input_low", json(1.16)), "mcu.pin_model.input_low");
            if (board.pin_model.supply <= 0 || board.pin_model.output_resistance <= 0
                || board.pin_model.pull_resistance <= 0) {
                invalid("mcu.pin_model values must be positive");
            }
            if (!(board.pin_model.input_low < board.pin_model.input_high)
                || board.pin_model.input_high > board.pin_model.supply) {
                invalid("mcu.pin_model needs input_low < input_high <= supply");
            }
        }
        if (m.contains("led")) {
            McuBoard::Led led;
            led.pin = text(m["led"], "pin", true);
            led.active_low = m["led"].value("active_low", false);
            const auto at = numbers(m["led"]["at"], 2, "mcu.led.at");
            led.at = {at[0], at[1]};
            if (m["led"].contains("radius")) {
                led.radius = number(m["led"]["radius"], "mcu.led.radius");
            }
            if (!d.pin(led.pin)) {
                invalid("mcu.led.pin is not a pin of the board");
            }
            board.led = led;
        }
        if (m.contains("uarts")) {
            for (const auto& u : m["uarts"]) {
                McuBoard::Uart uart{text(u, "name", true), text(u, "label"), text(u, "tx_pin"), text(u, "rx_pin"),
                    text(u, "link_parameter"), text(u, "reset_circuit")};
                if (!uart.link_parameter.empty() && !d.parameter(uart.link_parameter)) {
                    invalid("mcu.uarts.link_parameter is not a parameter of the part");
                }
                if (uart.label.empty()) {
                    uart.label = uart.name;
                }
                board.uarts.push_back(uart);
            }
        }
        if (m.contains("parameters")) {
            if (!m["parameters"].is_object()) {
                invalid("mcu.parameters must be an object of texts");
            }
            for (const auto& [name, value] : m["parameters"].items()) {
                if (!value.is_string()) {
                    invalid("mcu.parameters must be an object of texts");
                }
                board.parameters[name] = value.get<std::string>();
            }
        }
        if (m.contains("reset_button")) {
            const auto r = numbers(m["reset_button"], 4, "mcu.reset_button");
            board.reset_button = std::vector<model::PointF>{{r[0], r[1]}, {r[2], r[3]}};
        }
        d.mcu = board;
    }
    d.sound = j.value("sound", false);
    d.hidden_ground = j.value("hidden_ground", false);
    if (d.sound && (!d.readout || d.readout->kind != Readout::Kind::Node)) {
        invalid("a part with sound needs a node readout of its frequency");
    }
    if (j.contains("screen") && !j["screen"].is_null()) {
        const auto& s = j["screen"];
        const auto r = numbers(s["rect"], 4, "screen.rect");
        Screen screen;
        screen.at = {r[0], r[1]};
        screen.size = {r[2], r[3]};
        if (s.contains("rows_parameter")) {
            screen.rows_parameter = text(s, "rows_parameter", true);
        }
        if (s.contains("columns_parameter")) {
            screen.columns_parameter = text(s, "columns_parameter", true);
        }
        screen.pixels = s.value("pixels", false);
        screen.listing = s.value("listing", false);
        if (s.contains("color_parameter")) {
            screen.color_parameter = text(s, "color_parameter", true);
        }
        if (screen.size.x <= 0 || screen.size.y <= 0
            || (!screen.pixels && !screen.listing
                && (!d.parameter(screen.rows_parameter) || !d.parameter(screen.columns_parameter)))) {
            invalid("screen needs a positive rect and the rows and columns parameters");
        }
        d.screen = screen;
    }
    if (j.contains("chart") && !j["chart"].is_null()) {
        const auto& s = j["chart"];
        Chart chart;
        const auto at = numbers(s["at"], 2, "chart.at");
        chart.at = {at[0], at[1]};
        if (s.contains("width_parameter")) {
            chart.width_parameter = text(s, "width_parameter", true);
        }
        if (s.contains("height_parameter")) {
            chart.height_parameter = text(s, "height_parameter", true);
        }
        if (s.contains("limits")) {
            const auto l = numbers(s["limits"], 4, "chart.limits");
            chart.min_width = l[0];
            chart.min_height = l[1];
            chart.max_width = l[2];
            chart.max_height = l[3];
        }
        if (!s.contains("channels") || !s["channels"].is_array() || s["channels"].empty()) {
            invalid("chart needs a list of channels");
        }
        for (const auto& c : s["channels"]) {
            Chart::Channel channel;
            channel.plus = text(c, "plus", true);
            channel.minus = text(c, "minus", true);
            channel.reference_parameter = text(c, "reference_parameter");
            if (!d.pin(channel.plus) || !d.pin(channel.minus)) {
                invalid("chart channel pins must be pins of the part");
            }
            if (!channel.reference_parameter.empty() && !d.parameter(channel.reference_parameter)) {
                invalid("chart reference_parameter must be a parameter of the part");
            }
            chart.channels.push_back(channel);
        }
        if (!d.parameter(chart.width_parameter) || !d.parameter(chart.height_parameter) || chart.min_width <= 0
            || chart.min_height <= 0 || chart.max_width < chart.min_width || chart.max_height < chart.min_height) {
            invalid("chart needs its width and height parameters and positive limits");
        }
        d.chart = chart;
    }
    if (j.contains("device") && !j["device"].is_null()) {
        const auto& m = j["device"];
        DigitalDevice device;
        device.kind = text(m, "kind", true);
        if (m.contains("supply_pin")) {
            device.supply_pin = text(m, "supply_pin", true);
        }
        if (m.contains("ground_pin")) {
            device.ground_pin = text(m, "ground_pin", true);
        }
        if (m.contains("supply_parameter")) {
            device.supply_parameter = text(m, "supply_parameter", true);
            device.supply_pin.clear();
            if (!d.parameter(device.supply_parameter)) {
                invalid("device.supply_parameter must name a parameter of the part");
            }
        }
        if (m.contains("output_resistance")) {
            device.output_resistance = number(m["output_resistance"], "device.output_resistance");
        }
        if (m.contains("input_high_ratio")) {
            device.input_high_ratio = number(m["input_high_ratio"], "device.input_high_ratio");
            if (device.input_high_ratio < 0 || device.input_high_ratio > 1) {
                invalid("device.input_high_ratio must be between 0 and 1");
            }
        }
        if (m.value("powerless", false)) {
            device.powerless = true;
            device.supply_pin.clear();
            device.ground_pin.clear();
            if (m.contains("logic_volts")) {
                device.logic_volts = number(m["logic_volts"], "device.logic_volts");
            }
            if (device.logic_volts <= 0 || m.contains("supply_pin") || m.contains("ground_pin")
                || m.contains("supply_parameter")) {
                invalid("a powerless device has no supply or ground and positive logic_volts");
            }
        }
        device.driven_pins = strings(m, "driven_pins");
        device.analog_pins = strings(m, "analog_pins");
        device.internal_pins = strings(m, "internal_pins");
        for (const auto& pin : device.analog_pins) {
            if (!d.pin(pin)) {
                invalid("device.analog_pins names a pin the part does not have: " + pin);
            }
        }
        for (const auto& pin : device.internal_pins) {
            if (d.pin(pin)) {
                invalid("device.internal_pins must not be pins of the symbol: " + pin);
            }
        }
        if (m.contains("memory_size_parameter")) {
            device.memory_size_parameter = text(m, "memory_size_parameter", true);
            const auto* size = d.parameter(device.memory_size_parameter);
            if (!size || size->choices.empty()) {
                invalid("device.memory_size_parameter must name a parameter with choices");
            }
            for (const auto& choice : size->choices) {
                device.memory_size = std::max(device.memory_size, device.memory_bytes({{device.memory_size_parameter, choice}}));
            }
            device.memory_default = device.memory_bytes({{device.memory_size_parameter, size->default_value}});
        }
        if (m.contains("memory_fill")) {
            device.memory_fill = static_cast<std::uint8_t>(number(m["memory_fill"], "device.memory_fill"));
        }
        if (m.contains("memory_size") || !device.memory_size_parameter.empty()) {
            if (m.contains("memory_size")) {
                device.memory_size = static_cast<std::size_t>(number(m["memory_size"], "device.memory_size"));
            }
            device.contents_parameter = text(m, "contents_parameter");
            const auto* p = d.parameter(device.contents_parameter);
            if (device.memory_size == 0 || (!device.contents_parameter.empty() && (!p || p->kind != Parameter::Kind::File))) {
                invalid("device.memory_size must be positive and device.contents_parameter a file parameter");
            }
        }
        for (const auto& pin : device.driven_pins) {
            if (!d.pin(pin)) {
                invalid("device.driven_pins names a pin the part does not have: " + pin);
            }
        }
        // A level chosen in the properties and no ground pin (SN-308: the teaching
        // RAM): the part's levels are against the circuit's ground.
        if (!device.supply_parameter.empty() && !m.contains("ground_pin") && !d.pin(device.ground_pin)) {
            device.ground_pin.clear();
        }
        if (!device.powerless
            && ((device.supply_parameter.empty() && !d.pin(device.supply_pin))
                || (!device.ground_pin.empty() && !d.pin(device.ground_pin)))) {
            invalid("device.supply_pin and device.ground_pin must be pins of the part");
        }
        if (device.output_resistance <= 0) {
            invalid("device.output_resistance must be positive");
        }
        d.device = device;
    }

    d.spice = strings(j, "spice");
    d.models = strings(j, "models");
    if (d.spice.empty() && d.ties_net.empty() && d.ties_net_parameter.empty()) {
        invalid("a component needs a spice template, ties_net or ties_net_parameter");
    }
    if (!d.ties_net_parameter.empty()) {
        const auto* p = d.parameter(d.ties_net_parameter);
        if (!p || p->kind != Parameter::Kind::Text) {
            invalid("ties_net_parameter must name a text parameter");
        }
    }
    validate_templates(d, d.spice);
    d.sampled = strings(j, "sampled");
    for (const auto& name : d.sampled) {
        const bool found = !name.empty() && (name[0] == 'B' || name[0] == 'b')
            && std::any_of(d.spice.begin(), d.spice.end(),
                           [&](const std::string& line) { return line.rfind(name + " ", 0) == 0; });
        if (!found) {
            invalid("sampled names \"" + name + "\", which is not a behavioral source (B) of the spice template");
        }
    }
    d.settled = strings(j, "settled");
    for (const auto& name : d.settled) {
        // A node of the template: a word after a line's element name.
        const bool found = !name.empty() && name.find("{node:") == std::string::npos
            && std::any_of(d.spice.begin(), d.spice.end(), [&](const std::string& line) {
                   std::size_t at = line.find(' ');
                   while (at != std::string::npos) {
                       const std::size_t start = at + 1;
                       at = line.find(' ', start);
                       if (line.compare(start, at == std::string::npos ? std::string::npos : at - start, name) == 0) {
                           return true;
                       }
                   }
                   return false;
               });
        if (!found) {
            invalid("settled names \"" + name + "\", which is not an internal node of the spice template");
        }
    }
    if (j.contains("events") && !j["events"].is_null()) {
        d.events = parse_event_model(j["events"], d);
    }
    return d;
}

} // namespace

const EventModel::Threshold& EventModel::threshold_of(const std::string& pin) const
{
    const auto it = inputs.find(pin);
    return it == inputs.end() ? threshold : it->second;
}

bool EventModel::is_output(const std::string& pin) const
{
    return std::find(outputs.begin(), outputs.end(), pin) != outputs.end();
}

bool EventModel::is_input(const std::string& pin) const
{
    return !is_output(pin) || std::find(bidirectional.begin(), bidirectional.end(), pin) != bidirectional.end();
}

const Pin* ComponentDefinition::pin(const std::string& pin_name) const
{
    for (const auto& p : pins) {
        if (p.name == pin_name) {
            return &p;
        }
    }
    return nullptr;
}

const Parameter* ComponentDefinition::parameter(const std::string& parameter_name) const
{
    for (const auto& p : parameters) {
        if (p.name == parameter_name) {
            return &p;
        }
    }
    return nullptr;
}

std::map<std::string, std::string> ComponentDefinition::default_parameters() const
{
    std::map<std::string, std::string> result;
    for (const auto& p : parameters) {
        result[p.name] = p.default_value;
    }
    return result;
}

std::optional<std::string> ComponentLibrary::add_from_json(const std::string& text, const std::filesystem::path& source)
{
    try {
        auto definition = parse_definition(json::parse(text));
        if (find(definition.type)) {
            return "duplicate component type \"" + definition.type + "\"";
        }
        definition.source = source;
        definitions_.push_back(std::move(definition));
        return std::nullopt;
    } catch (const std::exception& error) {
        return std::string(error.what());
    }
}

void ComponentLibrary::add_definition(ComponentDefinition definition)
{
    for (auto& d : definitions_) {
        if (d.type == definition.type) {
            d = std::move(definition);
            return;
        }
    }
    definitions_.push_back(std::move(definition));
}

std::vector<LoadMessage> ComponentLibrary::load_directory(const std::filesystem::path& directory)
{
    std::vector<LoadMessage> messages;
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) {
        messages.push_back({directory, "library folder not found"});
        return messages;
    }
    std::vector<std::filesystem::path> files;
    for (auto it = std::filesystem::recursive_directory_iterator(directory, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_regular_file(ec) && (it->path().extension() == ".json" || it->path().extension() == ".lib")) {
            files.push_back(it->path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& file : files) {
        std::ifstream input(file, std::ios::binary);
        std::ostringstream content;
        content << input.rdbuf();
        if (file.extension() == ".lib") {
            std::vector<ModelIssue> issues;
            add_models(parse_spice_models(content.str(), &issues));
            for (const auto& issue : issues) {
                messages.push_back({file, "line " + std::to_string(issue.line) + ", " + issue.model + ": " + issue.text});
            }
        } else if (auto error = add_from_json(content.str(), file)) {
            messages.push_back({file, *error});
        }
    }
    // Every model parameter's default must be a built-in model of its type.
    for (const auto& d : definitions_) {
        for (const auto& p : d.parameters) {
            // Without a model type the default is the part's own template (an op-amp's behavioral model).
            if (p.kind == Parameter::Kind::Model && !p.model_type.empty() && !model(p.model_type, p.default_value)) {
                messages.push_back({d.source, "default model \"" + p.default_value + "\" (" + p.model_type
                        + ") of \"" + p.name + "\" is not a built-in model"});
            }
        }
    }
    return messages;
}

bool model_fits(const Parameter& parameter, const SpiceModel& model)
{
    if (model.type != parameter.model_type) {
        return false;
    }
    return parameter.model_kinds.empty()
        || std::find(parameter.model_kinds.begin(), parameter.model_kinds.end(), model.kind) != parameter.model_kinds.end();
}

const SpiceModel* ComponentLibrary::model(const std::string& type, const std::string& name) const
{
    for (const auto& m : models_) {
        if (m.type == type && m.name == name) {
            return &m;
        }
    }
    return nullptr;
}

void ComponentLibrary::add_models(const std::vector<SpiceModel>& models)
{
    for (const auto& m : models) {
        if (!model(m.type, m.name)) {
            models_.push_back(m);
        }
    }
}

int Interactive::slot(std::string_view name) const
{
    if (name.empty()) {
        return 0;
    }
    for (std::size_t i = 0; i < controls.size(); ++i) {
        if (controls[i].name == name) {
            return static_cast<int>(i) + 1;
        }
    }
    return -1;
}

Interactive::Kind Interactive::slot_kind(int slot) const
{
    return slot <= 0 || slot > static_cast<int>(controls.size()) ? kind : controls[slot - 1].kind;
}

const std::string& Interactive::slot_parameter(int slot) const
{
    return slot <= 0 || slot > static_cast<int>(controls.size()) ? parameter : controls[slot - 1].parameter;
}

bool Interactive::slot_logarithmic(int slot) const
{
    return slot <= 0 || slot > static_cast<int>(controls.size()) ? logarithmic : controls[slot - 1].logarithmic;
}

double potentiometer_control(const Parameter& parameter, bool logarithmic, double value)
{
    if (parameter.unit == "%" || !parameter.min || !parameter.max || *parameter.max <= *parameter.min) {
        return std::clamp(value / 100.0, 0.0, 1.0);
    }
    const double low = *parameter.min;
    const double high = *parameter.max;
    value = std::clamp(value, low, high);
    if (logarithmic && low > 0) {
        return std::log(value / low) / std::log(high / low);
    }
    return (value - low) / (high - low);
}

double potentiometer_value(const Parameter& parameter, bool logarithmic, double control)
{
    control = std::clamp(control, 0.0, 1.0);
    if (parameter.unit == "%" || !parameter.min || !parameter.max || *parameter.max <= *parameter.min) {
        return control * 100.0;
    }
    const double low = *parameter.min;
    const double high = *parameter.max;
    if (logarithmic && low > 0) {
        return low * std::pow(high / low, control);
    }
    return low + control * (high - low);
}

std::size_t DigitalDevice::memory_bytes(const std::map<std::string, std::string>& parameters) const
{
    if (memory_size_parameter.empty()) {
        return memory_size;
    }
    const auto it = parameters.find(memory_size_parameter);
    if (it == parameters.end()) {
        return memory_default;
    }
    char* end = nullptr;
    std::size_t words = std::strtoul(it->second.c_str(), &end, 10);
    if (end && (*end == 'K' || *end == 'k')) {
        words *= 1024;
    } else if (end && *end == 'M') {
        words *= 1024 * 1024; // a memory card image (SN-224)
    }
    return words;
}

const ComponentDefinition* ComponentLibrary::find(const std::string& type) const
{
    for (const auto& d : definitions_) {
        if (d.type == type) {
            return &d;
        }
    }
    return nullptr;
}

std::vector<std::string> ComponentLibrary::categories() const
{
    std::vector<std::string> result;
    for (const auto& c : category_order) {
        if (std::any_of(definitions_.begin(), definitions_.end(), [&](const auto& d) { return d.category == c; })) {
            result.push_back(c);
        }
    }
    std::set<std::string> others;
    for (const auto& d : definitions_) {
        if (std::find(category_order.begin(), category_order.end(), d.category) == category_order.end()) {
            others.insert(d.category);
        }
    }
    result.insert(result.end(), others.begin(), others.end());
    return result;
}

std::array<double, 4> chart_rect(const Chart& chart, const ComponentDefinition& definition,
    const std::map<std::string, std::string>& parameters)
{
    auto size = [&](const std::string& name, double low, double high) {
        const auto* p = definition.parameter(name);
        const auto it = parameters.find(name);
        const std::string value = it != parameters.end() ? it->second : p ? p->default_value : std::string();
        const auto v = model::parse_engineering(value, "");
        return std::clamp(std::round(v.value_or(low)), low, high);
    };
    return {chart.at.x, chart.at.y, size(chart.width_parameter, chart.min_width, chart.max_width),
        size(chart.height_parameter, chart.min_height, chart.max_height)};
}

model::Point pin_position(const ComponentDefinition&, const Pin& pin, const model::Component& component)
{
    return model::transform(pin.at, component.position, component.orientation);
}

std::vector<std::filesystem::path> library_candidates(const std::filesystem::path& application_dir)
{
    return {
        application_dir / "library",
        application_dir / ".." / "share" / "simnodus" / "library",
#ifdef SIMNODUS_SOURCE_LIBRARY_DIR
        std::filesystem::path(SIMNODUS_SOURCE_LIBRARY_DIR),
#endif
    };
}

} // namespace simnodus::library
