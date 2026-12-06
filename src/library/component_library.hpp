// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Component library (PRJ-04): one JSON file per component type, describing
// the symbol (graphics and pins, in grid units), the parameters, the SPICE
// template and optional interactive behavior. Nothing in C++ is specific to
// one component type; a future Symbol Editor writes the same files.
// Format: docs/architecture/COMPONENT_LIBRARY.md.
#pragma once

#include "model/geometry.hpp"
#include "model/schematic.hpp"
#include "spice_model.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace simnodus::library {

enum class PinDirection { Left, Right, Up, Down };

struct Pin {
    std::string name;
    model::Point at; // grid units, relative to the symbol origin
    PinDirection direction = PinDirection::Up;
    bool optional = false; // may stay unconnected without a warning (an unused Q-bar or clear input)
};

struct Graphic {
    enum class Kind { Line, Rect, Circle, Arc, Polyline, Polygon, Text };
    Kind kind = Kind::Line;
    std::vector<model::PointF> points; // line: 2; rect: top-left + size; circle/arc: center
    double radius = 0.0;
    double start_degrees = 0.0; // arc: counter-clockwise from 3 o'clock, as drawn on screen
    double span_degrees = 0.0;
    bool filled = false;
    std::string text;
    double text_size = 1.0; // grid units
};

struct Parameter {
    // Number (engineering notation), Choice (one of `choices`), File (a path,
    // stored relative to the project when possible; `filter` like "*.elf"),
    // Model (the name of a SPICE model of type `model_type`, PRJ-07) or Text
    // (any words, a block port's name).
    enum class Kind { Number, Choice, File, Model, Text };
    Kind kind = Kind::Number;
    std::string name;
    std::string label;
    std::string unit; // "Ohm", "F", "H", "V", "A", "Hz", "s", "%", "deg" or empty
    std::string default_value;
    std::optional<double> min;
    std::optional<double> max;
    std::vector<std::string> choices; // non-empty: the value is one of these words
    std::string description;
    std::string filter;
    std::string symbol;     // shown before the value on the schematic ("β" gives "β=100"); empty: the value alone
    std::string model_type; // Model: "NPN", "PNP", "D", "NMOS" or "PMOS"; empty: subcircuits only
    // A chip's parameter that may change while running (an LM75's temperature):
    // the editor sends a new value to the running chip.
    bool live = false;
    // Text: the name of a serial port of the computer (SN-237); the editor offers the ports it finds.
    bool serial_port = false;
    // A board's link to the computer (SN-252): the serial ports, "tcp:4000"
    // and none (empty) to choose from.
    bool host_link = false;
    // Model: the part's pins in the usual port order of vendor subcircuits
    // ("IN+", "IN-", "V+", "V-", "OUT"); empty: no subcircuits (ADR 0097).
    std::vector<std::string> subcircuit;
    // Model: the "type=" values of the models this part offers ("schottky"); an
    // empty string stands for models without one. Empty list: any model of the type.
    std::vector<std::string> model_kinds;
    // Choice: the part's orientation for some values (a block port's side turns
    // the port so that its wire attaches on that side).
    std::map<std::string, model::Orientation> orientations;
    // Kept in the project and set by automation, but not listed in the
    // Properties panel (SN-281: a chart's reference data, imported from a CSV).
    bool hidden = false;
};

// The bare AVR chips (experiment E-10): .hex or .elf firmware with fuses and
// an EEPROM kept in the project.
inline bool avr_chip(const std::string& chip)
{
    return chip == "atmega8" || chip == "atmega8a" || chip == "atmega328" || chip == "atmega328p" || chip == "atmega32"
           || chip == "atmega32a";
}

// Microcontroller board (MCU-01, INT-06): runs firmware in SimNodus's own
// emulator (ADR 0089, 0094, 0106). The chip's GPIO pins are named as on the
// chip ("PA0" on the STM32F103, "GPIO0" on the ESP32-C3); the others are power
// or control pins.
struct McuBoard {
    // "esp32c3" (experimental, ADR 0106), "atmega8", "atmega8a" (E-10),
    // "atmega328", "atmega328p" (SN-260), "atmega32", "atmega32a" (SN-263).
    std::string chip = "stm32f103";
    std::string firmware_parameter;       // a File parameter
    std::string ground_pin = "G1";        // reference of the pin voltages
    // Electrical GPIO model (MCU-03): driven outputs through a resistance to the
    // supply or ground, internal pull resistors of inputs.
    struct PinModel {
        double supply = 3.3;              // V, relative to the board ground pin
        double output_resistance = 40.0;  // Ohm
        double pull_resistance = 40000.0; // Ohm
        double input_high = 1.83;         // V: an input reads 1 above this (Schmitt, rising)
        double input_low = 1.16;          // V: and 0 below this (falling)
    };
    PinModel pin_model;
    struct Led {
        std::string pin;         // GPIO driving the on-board LED
        bool active_low = false; // lit while the pin is low
        model::PointF at;        // symbol coordinates
        double radius = 0.6;
    };
    std::optional<Led> led;
    std::optional<std::vector<model::PointF>> reset_button; // top-left and size, symbol coordinates
    struct Uart {
        std::string name;  // peripheral ("usart1")
        std::string label; // terminal text ("USART1 (PA9 TX, PA10 RX)")
        std::string tx_pin; // "PA9": held high while the transmitter is on; empty if unknown
        std::string rx_pin; // "PA10": a board's TX on the same net sends it bytes (SN-175)
        // The board's USB connector (SN-252): the parameter holding the link
        // to the computer ("COM7", "tcp:4000", empty: none), and the board's
        // circuit from the link's DTR and RTS ("auto_reset", "usb_jtag", empty).
        std::string link_parameter;
        std::string reset_circuit;
    };
    std::vector<Uart> uarts; // serial ports for the terminal (MCU-05)
    // What the board fixes for its chip (SN-261, the Arduino UNO): fuses,
    // "crystal_hz", "bootloader" (a file the application ships), as run
    // parameters (McuRunOptions::parameters).
    std::map<std::string, std::string> parameters;
};

// A character display area of a symbol (SN-206): the editor draws the text of
// the part's display chip there, in the rows and columns its parameters give.
struct Screen {
    model::PointF at;   // top-left, symbol coordinates
    model::PointF size;
    std::string rows_parameter = "rows";
    std::string columns_parameter = "columns";
    // A graphic display (SN-223: SSD1306 OLED): the chip's text is "WxH" and one
    // row of hex digits per line (4 pixels each, the leftmost in the high bit);
    // the pixels are lit in the color of the parameter `color_parameter`.
    bool pixels = false;
    std::string color_parameter;
    // A listing (SN-308: the teaching RAM's words): the chip's lines as text in
    // the theme's ink, a line starting with '>' marked, one with '*' marked as
    // written; the first character of every line is the mark. While nothing
    // runs, the text of a chip made from the part's parameters.
    bool listing = false;
};

// A chart recorder (SN-281, AN-11): a plot on the schematic of the voltage of
// each channel's + pin relative to its - pin over the run. The plot's top-left
// corner is `at` (symbol coordinates); its size in grid units comes from the
// parameters `width_parameter` and `height_parameter`, so it can be resized
// on the canvas. A channel whose + pin is not connected is off; one whose -
// pin is not connected is measured relative to ground.
struct Chart {
    model::PointF at;
    std::string width_parameter = "width";
    std::string height_parameter = "height";
    struct Channel {
        std::string plus;
        std::string minus;
        std::string reference_parameter; // a hidden Text parameter with the reference data (io::encode_series)
    };
    std::vector<Channel> channels;
    double min_width = 16;
    double min_height = 10;
    double max_width = 160;
    double max_height = 100;
};

// A digital device on a microcontroller's nets (SN-203, ADR 0102): its logic
// runs in the microcontroller runner (src/devices); its template only gives
// each output pin a driver ({ext:<pin>_g}, {ext:<pin>_i}) like a board pin.
struct DigitalDevice {
    std::string kind;              // "74hc595"
    std::string supply_pin = "VCC";
    // A fixed supply instead of a supply pin (SN-237: a serial port's TTL level):
    // the volts at the start of this parameter's value ("3.3 V"); supply_pin is empty.
    std::string supply_parameter;
    // Empty with a supply_parameter and no such pin: levels against the circuit's ground.
    std::string ground_pin = "GND";
    // A part without power pins that only reads levels (SN-303: the digital
    // LED matrix): supply_pin and ground_pin are empty, levels read from the
    // circuit count as high above 0.7 of `logic_volts` and as low below 0.3 of
    // it, and a net with nothing else than boards' and chips' pins needs no
    // drivers in the circuit (unless probed).
    bool powerless = false;
    double logic_volts = 2.0;
    double output_resistance = 50.0; // Ohm, of driven outputs
    // The lowest high input as a fraction of the supply when the datasheet
    // gives one (CMOS inputs: 0.7); a board whose outputs give less gets a
    // warning when the run starts. 0: not checked (TTL-like inputs, servos).
    double input_high_ratio = 0.0;
    // Push-pull outputs that always drive: a net with one of them never needs
    // the circuit's view (SN-206).
    std::vector<std::string> driven_pins;
    // Pins whose voltage the chip reads (SN-224: an A/D converter's inputs and
    // reference); they reach the device as volts as well as levels.
    std::vector<std::string> analog_pins;
    // Outputs inside the part (SN-224: a digital potentiometer's wiper): device
    // pins with no pin on the symbol, whose drive the template reads through
    // {ext:<name>_g}, the output's strength divided by output_resistance.
    std::vector<std::string> internal_pins;
    // Memory chips (SN-208): their size in bytes and the File parameter with the
    // contents they start with (empty: erased). A parallel memory (SN-212) takes
    // its size from a parameter ("2K" words of a byte) and starts with `memory_fill`.
    std::size_t memory_size = 0;
    std::string memory_size_parameter;
    std::size_t memory_default = 0; // bytes at the size parameter's default
    std::uint8_t memory_fill = 0xFF;
    std::string contents_parameter;

    // The size of a placed memory with these parameters (0 for other chips).
    std::size_t memory_bytes(const std::map<std::string, std::string>& parameters) const;
};

// An event model (experiment E-14, SN-321): how the part runs on SimNodus's
// event engine, next to its SPICE model for ngspice. The logic runs in C++
// (devices::make_device with `kind`) in step with the circuit: each input is
// a watch of the engine at a fraction of the supply (or of another pin), so a
// crossing is an event at its exact time; each output changes `delay`
// seconds later (inertial: a shorter pulse does not pass) and drives the
// circuit through the event model's own template lines, which read the
// output's state as {ext:<output>_s} (0 low, 1 high, a fraction for an analog
// level) and its enable as {ext:<output>_e} (0 released, 1 driving). The
// session uses these lines instead of `spice` only on the event engine; on
// ngspice, or when the event engine cannot run the rest of the circuit, the
// SPICE model runs.
struct EventModel {
    std::string kind; // "nand", "d_flipflop", ...
    // Signal pins in the order the kind expects, inputs and outputs; an output
    // may be a name that is not a pin of the symbol (an internal state such
    // as a lamp's light).
    std::vector<std::string> pins;
    std::vector<std::string> outputs;
    // The supply the thresholds are fractions of: a pin, or a parameter in
    // volts (the hidden supply of the gates); ground_pin empty: the circuit's ground.
    std::string supply_pin;
    std::string supply_parameter;
    std::string ground_pin;
    // An input's thresholds: it reads high when its voltage to ground rises
    // above `rise` x the reference's and low when it falls below `fall` x it
    // (equal for a plain input, a Schmitt trigger's differ). The reference is
    // the supply, or the voltage of pin `of` to ground (the 555's control
    // pin); `volts`: the thresholds are volts (the 555's reset at 0.7 V, TTL
    // inputs at 1.4 V). `steps` > 0: the input reads a code 0..steps-1,
    // floor(steps x voltage / (rise x reference)) limited to that range (an
    // A/D converter's input against its reference), with an event at each step.
    struct Threshold {
        double fall = 0.5;
        double rise = 0.5;
        std::string of;
        bool volts = false;
        int steps = 0;
        double fall_offset = 0.0; // volts added to a ratio's threshold
        double rise_offset = 0.0;
    };
    Threshold threshold;                          // every input's, unless listed in `inputs`
    std::map<std::string, Threshold> inputs;      // per input pin
    double delay = 0.0;                           // seconds from an input's crossing to the output's change
    std::vector<std::string> spice;               // template lines used instead of the part's `spice`
    // Outputs that are inputs as well (a bus transceiver's tri-state pins):
    // the kind reads their net and drives it only while enabled.
    std::vector<std::string> bidirectional;

    const Threshold& threshold_of(const std::string& pin) const;
    bool is_output(const std::string& pin) const;
    bool is_input(const std::string& pin) const; // read by the kind: not an output, or bidirectional
};

// Interactive control (INT-02). The netlist generator creates an external
// voltage source on node "{control}" whose value is the control state:
// 0/1 for toggle and button, 0..1 for a potentiometer position, and for a
// keypad the number of the key held (1 for the first of `keys`), 0 for none.
struct Interactive {
    enum class Kind { Toggle, Button, Potentiometer, Keypad };
    Kind kind = Kind::Toggle;
    std::string parameter; // parameter holding the initial state ("closed", "position")
    // Toggle and button: a Text parameter naming a key of the keyboard ("A",
    // "1", "Up", "Space") that works the control while running; empty: none.
    std::string key_parameter;
    // Potentiometer (UI-18): the wiper arrow's tip moves along this track, from
    // the first point (0 %) to the second (100 %), and joins the wiper pin.
    struct Wiper {
        model::PointF start;
        model::PointF end;
        std::string pin;
    };
    std::optional<Wiper> wiper;
    // Keypad (SN-210): the keys' rectangles in symbol coordinates (x, y, width, height).
    std::vector<std::array<double, 4>> keys;
    // Potentiometer on a quantity (SN-221: a sensor's temperature or light): a
    // parameter with a unit other than % and a min and max goes from min (0) to
    // max (1), on a logarithmic scale when `logarithmic` (light from 0.1 to 100k lux).
    bool logarithmic = false;
    // Fastest change of the first control in the simulation, of its 0..1 range
    // per simulated second (0: at once). A rotary encoder turns through every
    // contact state of each detent instead of jumping to the next detent.
    double rate = 0.0;
    // Detents of the first control over its range (0: none): it rests only
    // on a whole detent, like an encoder's knob.
    int detents = 0;
    // Further live controls of the same part (SN-272), read in the template as
    // {control:NAME}: toggles, buttons and potentiometers with the same values
    // as the first control. Control slot 0 is the first control, slot i + 1 is
    // controls[i]. A toggle or button with an `area` (x, y, width, height in
    // symbol coordinates) is worked by a click inside it; potentiometers by the
    // stick, by Shift with the wheel (the first of them) or by sim.control.
    struct Control {
        std::string name;
        Kind kind = Kind::Button;
        std::string parameter;
        bool logarithmic = false;
        std::optional<std::array<double, 4>> area;
    };
    std::vector<Control> controls;
    // A two-axis stick (SN-273): dragging inside `area` moves the first control
    // (x, 0 at the left, 1 at the right) and the potentiometer named `y` (0 at
    // the bottom, 1 at the top) together; with `spring` both go back to 0.5
    // when the mouse is released.
    struct Stick {
        std::array<double, 4> area{};
        std::string y;
        bool spring = true;
        std::string spring_parameter; // a yes/no parameter that may turn the spring off per part
    };
    std::optional<Stick> stick;

    // The slot of the control named `name` ("" for the first), or -1.
    int slot(std::string_view name) const;
    // The control at `slot`: kind, parameter and scale (slot 0 is the first control).
    Kind slot_kind(int slot) const;
    const std::string& slot_parameter(int slot) const;
    bool slot_logarithmic(int slot) const;
    int slot_count() const { return 1 + static_cast<int>(controls.size()); }
};

// The control value (0..1) of a potentiometer whose parameter has `value`.
double potentiometer_control(const Parameter& parameter, bool logarithmic, double value);
// The inverse: the parameter value a control position 0..1 stands for.
double potentiometer_value(const Parameter& parameter, bool logarithmic, double control);

// Value shown on the symbol while running (INT-03).
struct Readout {
    enum class Kind { Voltage, Current, Node };
    Kind kind = Kind::Voltage;
    std::vector<std::string> pins; // voltage: + and - pin
    std::string element;           // current: template element name, e.g. "V_{ref}"; node: internal node, "w_{ref}"
    double scale = 1.0;            // node: shown value = scale x node voltage
    std::string unit;              // node: unit of the shown value
    // Current readouts may make the symbol glow: full brightness at glow_full
    // amperes, or at the value of parameter glow_full_parameter; the color is
    // glow_color ("#rrggbb") or the value of parameter glow_color_parameter.
    double glow_full = 0.0;
    std::string glow_full_parameter;
    std::string glow_color;
    std::string glow_color_parameter;
    bool glows() const { return glow_full > 0 || !glow_full_parameter.empty(); }
    // Current readouts may switch the symbol's state graphics instead (a relay's
    // contact): state "1" above `switch_on` amperes, back to "0" below
    // `switch_off`; both are expressions of the parameters ("0.42 * 0.36 / Vcoil").
    std::string switch_on;
    std::string switch_off;
    bool switches() const { return !switch_on.empty(); }
};

// A line of the Properties panel's live values (SN-279): an internal node
// or the current of a measuring source, times a scale. The line labeled "I"
// is the part's current (into its first pin, or delivered by a source), used
// with the voltage between its two pins for the power.
struct LiveValue {
    std::string label;
    bool current = false;  // the branch current of `element` (a voltage source), else its node voltage
    std::string element;   // "V_{ref}_i", "r_{ref}"
    double scale = 1.0;
    std::string unit;
};

// Shapes of the symbol that light with their own current (SN-202: the segments
// of a 7-segment display). Each graphic, by its index in `graphics`, is filled
// with the color at the brightness of the current through `element`.
struct Lights {
    struct Light {
        std::string element; // measuring source, "V_{ref}_sa"; empty with `from_device`
        int graphic = 0;
    };
    std::vector<Light> lights;
    double full = 0.01;          // amperes for full brightness
    std::string color;           // "#rrggbb" or an LED color name
    std::string color_parameter; // or the value of this parameter
    // Lit by the part's chip instead of a current (SN-303): the chip's text has
    // one character per light, in order ('#' lit, any other dark; line breaks skipped).
    bool from_device = false;
};

struct ComponentDefinition {
    std::string type;
    std::string name;
    std::string category;
    std::string prefix;
    std::string description;
    std::vector<Graphic> graphics;
    // Extra graphics drawn for a control state ("0", "1"); toggles and buttons.
    std::map<std::string, std::vector<Graphic>> state_graphics;
    std::vector<Pin> pins;
    model::Point designator_offset{2, -1};
    model::Point value_offset{2, 1};
    bool show_designator = true;
    std::string value_parameter; // shown next to the symbol
    // Further parameters shown after it (SN-279: a solar panel's temperature, a
    // motor's load), live while running when an interactive control sets them.
    std::vector<std::string> more_values;
    std::vector<Parameter> parameters;
    std::vector<std::string> spice;  // template lines
    // Behavioral sources of the template (names, "B_{ref}_eu") that the event
    // engine samples instead of solving (E-14 phase 3): a motor's back-EMF and
    // torque, products and smooth functions of its slow speed and angle. The
    // netlist names them in a "* sampled" comment line; ngspice ignores it.
    std::vector<std::string> sampled;
    // Internal nodes of the template (names, "st_{ref}") whose settling the
    // event engine leaves out (E-14 SN-326): a latch's state behind a small
    // capacitor, solved from the inputs at each change. The netlist names
    // them in a "* settled" comment line; ngspice ignores it.
    std::vector<std::string> settled;
    std::vector<std::string> models; // .model lines, emitted once per netlist
    // Kept in each placed component (`Component::models`): a vendor
    // subcircuit part (SN-214) brings its subcircuit text this way.
    std::map<std::string, std::string> initial_models;
    std::string ties_net;            // non-empty: all pins belong to this net ("0" for ground)
    std::string ties_net_parameter;  // non-empty: all pins belong to the net named by this parameter (block ports)
    std::optional<Interactive> interactive;
    std::optional<Readout> readout;
    std::vector<LiveValue> live_values;
    std::optional<Lights> lights;
    std::optional<McuBoard> mcu;  // unconnected pins of a board are not reported
    std::optional<DigitalDevice> device;
    std::optional<EventModel> events; // E-14: the part on the event engine
    std::optional<Screen> screen;
    std::optional<Chart> chart;
    // A buzzer (SN-228): its node readout is the frequency it sounds at (0: silent).
    bool sound = false;
    // Every element of the template is referenced to the circuit's ground (node
    // 0) inside the part (SN-306: the digital input and output, logic gates): a
    // circuit of such parts alone needs no ground symbol.
    bool hidden_ground = false;
    std::filesystem::path source; // file it was loaded from
    // A user block (PRJ-06): the circuit behind the symbol, whose port parts are
    // the pins. It has no template; the netlist puts the circuit in its place.
    std::shared_ptr<const model::Schematic> block;

    const Pin* pin(const std::string& pin_name) const;
    const Parameter* parameter(const std::string& parameter_name) const;
    // Parameter values of a new instance.
    std::map<std::string, std::string> default_parameters() const;
};

// Whether a model fits a model parameter's kinds (see Parameter::model_kinds).
bool model_fits(const Parameter& parameter, const SpiceModel& model);

struct LoadMessage {
    std::filesystem::path file;
    std::string text;
};

class ComponentLibrary {
public:
    // Loads every *.json below `directory` and the SPICE models of every *.lib
    // file there. Invalid files are reported and skipped; the rest of the
    // library stays usable.
    std::vector<LoadMessage> load_directory(const std::filesystem::path& directory);
    // Parses one definition; returns an error message on failure.
    std::optional<std::string> add_from_json(const std::string& text, const std::filesystem::path& source = {});
    // Adds a definition made in code (a block's), replacing one of the same type.
    void add_definition(ComponentDefinition definition);

    const ComponentDefinition* find(const std::string& type) const;
    const std::vector<ComponentDefinition>& definitions() const { return definitions_; }
    // Categories in display order (fixed order first, then alphabetical).
    std::vector<std::string> categories() const;
    bool empty() const { return definitions_.empty(); }

    // Built-in SPICE models (PRJ-07), in file order.
    const std::vector<SpiceModel>& models() const { return models_; }
    const SpiceModel* model(const std::string& type, const std::string& name) const;
    void add_models(const std::vector<SpiceModel>& models);

private:
    std::vector<ComponentDefinition> definitions_;
    std::vector<SpiceModel> models_;
};

// The plot of a chart recorder (SN-281) in symbol coordinates: x, y, width,
// height, the size from the component's parameters within the chart's limits.
std::array<double, 4> chart_rect(const Chart& chart, const ComponentDefinition& definition,
    const std::map<std::string, std::string>& parameters);

// Schematic position of a pin of a placed component.
model::Point pin_position(const ComponentDefinition& definition, const Pin& pin, const model::Component& component);

// Library folder candidates for an application in `application_dir`.
std::vector<std::filesystem::path> library_candidates(const std::filesystem::path& application_dir);

} // namespace simnodus::library
