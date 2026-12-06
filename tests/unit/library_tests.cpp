// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "test_support.hpp"

#include "library/component_library.hpp"
#include "library/spice_model.hpp"
#include "library/spice_template.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace simnodus;
using library::ComponentLibrary;

namespace {

const char* minimal = R"({
  "type": "t", "name": "T", "category": "Passive", "prefix": "T",
  "symbol": {"graphics": [{"line": [0, -3, 0, 3]}],
             "pins": [{"name": "1", "at": [0, -3], "dir": "up"}, {"name": "2", "at": [0, 3], "dir": "down"}]},
  "parameters": [{"name": "R", "unit": "Ohm", "default": "1k"}],
  "spice": ["R_{ref} {node:1} {node:2} {R}"]
})";

std::string with(const std::string& from, const std::string& to)
{
    std::string text = minimal;
    const auto at = text.find(from);
    return at == std::string::npos ? text : text.replace(at, from.size(), to);
}

} // namespace

TEST_CASE("component set A loads without errors")
{
    ComponentLibrary library;
    const auto messages = library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    for (const auto& m : messages) {
        std::printf("  %s: %s\n", m.file.string().c_str(), m.text.c_str());
    }
    CHECK(messages.empty());
    for (const char* type : {"resistor", "capacitor", "inductor", "potentiometer", "vdc", "idc", "battery", "vpulse",
             "vsine", "ground", "spst", "spdt", "button_no", "button_nc", "diode", "led", "npn", "nmos", "voltmeter",
             "ammeter"}) {
        if (!library.find(type)) {
            std::printf("  missing %s\n", type);
        }
        CHECK(library.find(type) != nullptr);
    }
    const auto categories = library.categories();
    REQUIRE(!categories.empty());
    CHECK(categories.front() == "Passive");
    const auto* resistor = library.find("resistor");
    REQUIRE(resistor != nullptr);
    CHECK(resistor->prefix == "R");
    CHECK(resistor->pins.size() == 2);
    CHECK(resistor->default_parameters().at("R") == "1k");
    CHECK(library.find("ground")->ties_net == "0");
    CHECK(library.find("spst")->interactive.has_value());
    CHECK(library.find("spst")->state_graphics.count("1") == 1);
    CHECK(library.find("led")->parameter("color")->choices.size() == 5);
}

TEST_CASE("pin positions follow placement and orientation")
{
    ComponentLibrary library;
    REQUIRE(!library.add_from_json(minimal));
    const auto* d = library.find("t");
    REQUIRE(d != nullptr);
    model::Component c;
    c.position = {10, 20};
    CHECK((library::pin_position(*d, d->pins[0], c) == model::Point{10, 17}));
    c.orientation.rotation = 90;
    CHECK((library::pin_position(*d, d->pins[0], c) == model::Point{13, 20}));
}

TEST_CASE("invalid definitions are rejected with a reason")
{
    ComponentLibrary library;
    CHECK(library.add_from_json("{ not json").has_value());
    CHECK(library.add_from_json(with("\"prefix\": \"T\",", "")).has_value());
    CHECK(library.add_from_json(with("{node:2}", "{node:9}")).has_value());
    CHECK(library.add_from_json(with("{R}", "{Q}")).has_value());
    CHECK(library.add_from_json(with("{R}", "{R")).has_value());
    CHECK(library.add_from_json(with("\"default\": \"1k\"", "\"default\": \"abc\"")).has_value());
    CHECK(library.add_from_json(with("[0, 3], \"dir\": \"down\"", "[0, 2.5], \"dir\": \"down\"")).has_value());
    CHECK(library.add_from_json(with("[0, 3], \"dir\": \"down\"", "[0, -3], \"dir\": \"down\"")).has_value());
    CHECK(library.add_from_json(with("\"dir\": \"up\"", "\"dir\": \"sideways\"")).has_value());
    CHECK(library.add_from_json(with("{R}", "{control}")).has_value());
    CHECK(library.add_from_json(with("{R}", "{= R * X}")).has_value());
    CHECK(library.empty());
    CHECK(!library.add_from_json(minimal));
    const auto duplicate = library.add_from_json(minimal);
    REQUIRE(duplicate.has_value());
    CHECK(duplicate->find("duplicate") != std::string::npos);
}

TEST_CASE("a part's sampled sources are behavioral sources of its template (E-14 phase 3)")
{
    const std::string spice = "\"spice\": [\"R_{ref} {node:1} {node:2} {R}\"]";
    const std::string with_b = "\"spice\": [\"R_{ref} {node:1} {node:2} {R}\", "
                               "\"B_{ref}_load {node:1} {node:2} I=0.001*tanh(V({node:1},{node:2}))\"]";
    ComponentLibrary library;
    // A resistor is not a behavioral source; a name the template lacks is none.
    CHECK(library.add_from_json(with(spice, spice + ", \"sampled\": [\"R_{ref}\"]")).has_value());
    CHECK(library.add_from_json(with(spice, with_b + ", \"sampled\": [\"B_{ref}_other\"]")).has_value());
    // A prefix of a source's name is not its name.
    CHECK(library.add_from_json(with(spice, with_b + ", \"sampled\": [\"B_{ref}_lo\"]")).has_value());
    CHECK(library.empty());
    CHECK(!library.add_from_json(with(spice, with_b + ", \"sampled\": [\"B_{ref}_load\"]")));
    const auto* d = library.find("t");
    REQUIRE(d != nullptr);
    CHECK((d->sampled == std::vector<std::string>{"B_{ref}_load"}));
}

TEST_CASE("a part's settled nodes are internal nodes of its template (E-14 SN-326)")
{
    const std::string with_st = "\"spice\": [\"R_{ref} {node:1} st_{ref} {R}\", \"C_{ref}_st st_{ref} 0 1n\"]";
    ComponentLibrary library;
    // A name the template lacks, a prefix of a node, a pin's node: refused.
    CHECK(library.add_from_json(with("\"spice\": [\"R_{ref} {node:1} {node:2} {R}\"]", with_st + ", \"settled\": [\"q_{ref}\"]")).has_value());
    CHECK(library.add_from_json(with("\"spice\": [\"R_{ref} {node:1} {node:2} {R}\"]", with_st + ", \"settled\": [\"st_\"]")).has_value());
    CHECK(library.add_from_json(with("\"spice\": [\"R_{ref} {node:1} {node:2} {R}\"]", with_st + ", \"settled\": [\"{node:1}\"]")).has_value());
    CHECK(library.empty());
    CHECK(!library.add_from_json(with("\"spice\": [\"R_{ref} {node:1} {node:2} {R}\"]", with_st + ", \"settled\": [\"st_{ref}\"]")));
    const auto* d = library.find("t");
    REQUIRE(d != nullptr);
    CHECK((d->settled == std::vector<std::string>{"st_{ref}"}));
}

TEST_CASE("a missing library folder is reported")
{
    ComponentLibrary library;
    const auto messages = library.load_directory("no/such/folder");
    CHECK(messages.size() == 1);
    CHECK(library.empty());
}

TEST_CASE("templates are tokenized")
{
    std::string error;
    const auto tokens = library::tokenize_template("R_{ref} {node:1} {node: 2} {R} {= 1/f} {control}", error);
    REQUIRE(tokens.has_value());
    using K = library::TemplateToken::Kind;
    std::vector<K> kinds;
    for (const auto& t : *tokens) {
        if (t.kind != K::Literal) {
            kinds.push_back(t.kind);
        }
    }
    CHECK((kinds == std::vector<K>{K::Ref, K::Node, K::Node, K::Parameter, K::Expression, K::Control}));
    CHECK((*tokens)[0].text == "R_");
    CHECK((*tokens)[5].text == "2"); // "R_", ref, " ", node 1, " ", node 2
    CHECK(!library::tokenize_template("{}", error));
    CHECK(!library::tokenize_template("a}", error));
    CHECK(!library::tokenize_template("{a b}", error));
}

TEST_CASE("template expressions evaluate parameters")
{
    const library::ValueLookup lookup = [](std::string_view name) -> std::optional<double> {
        if (name == "f") {
            return 1000.0;
        }
        if (name == "duty") {
            return 25.0;
        }
        return std::nullopt;
    };
    std::string error;
    auto v = library::evaluate_expression("duty/100/f", lookup, error);
    CHECK(v && std::abs(*v - 2.5e-4) < 1e-15);
    v = library::evaluate_expression("max(duty/100/f - 1e-3, 1e-6)", lookup, error);
    CHECK(v && std::abs(*v - 1e-6) < 1e-18);
    v = library::evaluate_expression("-(2 + 3) * 2", lookup, error);
    CHECK(v && *v == -10.0);
    CHECK(!library::evaluate_expression("1/0", lookup, error));
    CHECK(error == "division by zero");
    CHECK(!library::evaluate_expression("g * 2", lookup, error));
    CHECK(!library::evaluate_expression("2 +", lookup, error));
    CHECK(!library::evaluate_expression("(2", lookup, error));
    CHECK((library::expression_names("max(duty/100/f - 1e-3, rise)") == std::vector<std::string>{"duty", "f", "rise"}));
}

TEST_CASE("the ESP32-C3-DevKitM-1 board loads with its headers and chip")
{
    // SN-246 (ADR 0106): J1 and J3 of the DevKitM-1, 15 pins each.
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* d = library.find("esp32c3_devkitm1");
    REQUIRE(d != nullptr);
    CHECK(d->pins.size() == 30);
    REQUIRE(d->mcu.has_value());
    CHECK(d->mcu->chip == "esp32c3");
    CHECK(!d->mcu->led.has_value()); // the board's LED is a WS2812 on GPIO8
    CHECK(d->mcu->reset_button.has_value());
    for (const char* name : {"GPIO0", "GPIO10", "GPIO18", "GPIO21", "EN", "5V_1", "3V3_2", "G1", "G10"}) {
        CHECK(d->pin(name) != nullptr);
    }
    CHECK(d->pin("GPIO11") == nullptr); // used by the flash on the module
    REQUIRE(d->mcu->uarts.size() == 2);
    CHECK(d->mcu->uarts[0].name == "uart0");
    CHECK(d->mcu->uarts[0].tx_pin == "GPIO21");
    CHECK(d->mcu->uarts[1].name == "usb");
    CHECK(d->parameter(d->mcu->firmware_parameter)->filter == "*.bin");
    CHECK(library.find("bluepill")->mcu->chip == "stm32f103");
    // A chip the emulator does not have is refused.
    std::ifstream in(std::filesystem::path(SIMNODUS_TEST_LIBRARY_DIR) / "mcu" / "esp32c3_devkitm1.json");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto at = text.find("\"esp32c3\"");
    REQUIRE(at != std::string::npos);
    text.replace(at, 9, "\"esp32\"");
    ComponentLibrary other;
    const auto refused = other.add_from_json(text);
    REQUIRE(refused.has_value());
    CHECK(refused->find("mcu.chip") != std::string::npos);
}

TEST_CASE("the ESP32-C3 SuperMini board loads with its 16 pins, its LED and the chip's USB")
{
    // SN-301: the owner's board. Seen from above with the USB connector at the
    // top: GPIO5 to GPIO21 down the left, 5V, G, 3V3, GPIO4 to GPIO0 down the right.
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* d = library.find("esp32c3_supermini");
    REQUIRE(d != nullptr);
    REQUIRE(d->pins.size() == 16);
    const char* left[] = {"GPIO5", "GPIO6", "GPIO7", "GPIO8", "GPIO9", "GPIO10", "GPIO20", "GPIO21"};
    const char* right[] = {"5V", "G1", "3V3", "GPIO4", "GPIO3", "GPIO2", "GPIO1", "GPIO0"};
    for (int i = 0; i < 8; ++i) {
        const auto* l = d->pin(left[i]);
        const auto* r = d->pin(right[i]);
        REQUIRE(l != nullptr);
        REQUIRE(r != nullptr);
        CHECK(l->at.x < 0);
        CHECK(r->at.x > 0);
        CHECK(l->at.y == -6 + 2 * i);
        CHECK(r->at.y == -6 + 2 * i);
    }
    for (const char* absent : {"EN", "GPIO18", "GPIO19", "GPIO11"}) {
        CHECK(d->pin(absent) == nullptr);
    }
    REQUIRE(d->mcu.has_value());
    CHECK(d->mcu->chip == "esp32c3");
    REQUIRE(d->mcu->led.has_value());
    CHECK(d->mcu->led->pin == "GPIO8");
    CHECK(d->mcu->led->active_low);
    CHECK(d->mcu->reset_button.has_value());
    // The connector is the chip's USB Serial/JTAG; UART0 is on the pins alone.
    REQUIRE(d->mcu->uarts.size() == 2);
    CHECK(d->mcu->uarts[0].name == "usb");
    CHECK(d->mcu->uarts[0].link_parameter == "usb_link");
    CHECK(d->mcu->uarts[0].reset_circuit == "usb_jtag");
    CHECK(d->mcu->uarts[1].name == "uart0");
    CHECK(d->mcu->uarts[1].tx_pin == "GPIO21");
    CHECK(d->mcu->uarts[1].rx_pin == "GPIO20");
    CHECK(d->mcu->uarts[1].link_parameter.empty());
    CHECK(d->parameter("uart0_link") == nullptr);
    // The same pin model as the DevKitM-1: it is the same chip.
    const auto* devkit = library.find("esp32c3_devkitm1");
    REQUIRE(devkit != nullptr);
    CHECK(d->mcu->pin_model.output_resistance == devkit->mcu->pin_model.output_resistance);
    CHECK(d->mcu->pin_model.input_high == devkit->mcu->pin_model.input_high);
}

TEST_CASE("the Blue Pill board loads with its real pins and board profile")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* d = library.find("bluepill");
    REQUIRE(d != nullptr);
    CHECK(d->category == "Microcontrollers");
    CHECK(d->prefix == "U");
    CHECK(d->pins.size() == 40);
    int gpio = 0;
    for (const auto& p : d->pins) {
        gpio += p.name.size() >= 3 && p.name[0] == 'P' ? 1 : 0;
    }
    CHECK(gpio == 32);
    for (const char* name : {"PA0", "PA15", "PB12", "PC13", "PC15", "NRST", "5V", "VB", "G1", "3V3_2"}) {
        CHECK(d->pin(name) != nullptr);
    }
    REQUIRE(d->mcu.has_value());
    REQUIRE(d->mcu->led.has_value());
    CHECK(d->mcu->led->pin == "PC13");
    CHECK(d->mcu->led->active_low);
    CHECK(d->mcu->reset_button.has_value());
    const auto* firmware = d->parameter(d->mcu->firmware_parameter);
    REQUIRE(firmware != nullptr);
    CHECK(firmware->kind == library::Parameter::Kind::File);
    CHECK(firmware->filter == "*.elf");
}

TEST_CASE("an mcu section needs a file parameter for the firmware")
{
    ComponentLibrary library;
    const auto error = library.add_from_json(R"({"type": "board", "name": "Board", "category": "Microcontrollers",
        "prefix": "U", "symbol": {"graphics": [], "pins": [{"name": "PA0", "at": [0, 0], "dir": "up"}]},
        "parameters": [{"name": "firmware", "default": "1"}],
        "mcu": {"firmware_parameter": "firmware"},
        "spice": ["R_{ref} {node:PA0} 0 1k"]})");
    REQUIRE(error.has_value());
    CHECK(error->find("file parameter") != std::string::npos);
}

TEST_CASE("SPICE model files: .model statements are read, the rest is skipped")
{
    const std::string text = "* Models pasted from a vendor library\n"
                             "* 2N2222A: general purpose NPN\n"
                             ".MODEL 2N2222A npn (IS=14.34f BF=255.9 ; end-of-line comment\n"
                             "+ VAF=74.03 IKF=.2847)\n"
                             "\n"
                             ".model D1N4148 D IS=2.52n RS=.568\n"
                             ".subckt OPAMP 1 2 3\n"
                             ".model INNER NPN(BF=50)\n"
                             ".ends OPAMP\n"
                             ".model JF1 NJF(VTO=-2)\n"
                             ".model BAD NPN(BF={beta} IS=1f)\n"
                             "R1 1 2 1k\n"
                             ".control\n";
    std::vector<library::ModelIssue> issues;
    const auto models = library::parse_spice_models(text, &issues);
    REQUIRE(models.size() == 3);
    CHECK(models[0].name == "2N2222A");
    CHECK(models[0].type == "NPN");
    CHECK(models[0].parameters == "IS=14.34f BF=255.9 VAF=74.03 IKF=.2847");
    CHECK(models[0].description == "2N2222A: general purpose NPN");
    CHECK(models[0].card("BM_X") == ".model BM_X NPN(IS=14.34f BF=255.9 VAF=74.03 IKF=.2847)");
    CHECK(models[1].name == "D1N4148");
    CHECK(models[1].parameters == "IS=2.52n RS=.568");
    CHECK(models[1].description.empty());
    // The JFET is skipped (no subcircuit uses it); BAD keeps IS but not the expression.
    CHECK(models[2].name == "BAD");
    CHECK(models[2].parameters == "IS=1f");
    REQUIRE(issues.size() == 2);
    CHECK(issues[0].line == 11);
    CHECK(issues[0].text == "left out BF={beta} (not a number)");
    CHECK(issues[1].model == "JF1");
    CHECK(issues[1].text.find("NJF is not supported") != std::string::npos);
    // Only the statement itself is kept: text after the parameters is dropped.
    CHECK(library::parse_spice_model(".model X NPN(BF=100) .control")->card() == ".model X NPN(BF=100)");
    CHECK(!library::parse_spice_model(".model X$Y NPN(BF=100)").has_value());
}

TEST_CASE("SPICE models: parameters ngspice cannot use are left out and reported")
{
    // As in vendor and LTspice files: descriptive fields, a wrong value, an unknown name.
    const auto m = library::parse_spice_model(
        ".model Q1 NPN(IS=1E-14 Bf=300 mfg=NXP Vceo=40 Icrating=200m FOO=3 Rb=abc VAF = 100 Iave=\"1 A\")");
    REQUIRE(m.has_value());
    CHECK(m->parameters == "IS=1E-14 Bf=300 VAF=100");
    CHECK((m->dropped == std::vector<std::string>{"FOO=3 (not a NPN parameter)", "Rb=abc (not a number)"}));
    // A diode with LTspice fields keeps what ngspice knows.
    const auto d = library::parse_spice_model(".model 1N4007 D(Is=7n Rs=.04 N=1.8 Cjo=15p Iave=1 Vpk=1000 mfg=Diodes type=silicon)");
    REQUIRE(d.has_value());
    CHECK(d->parameters == "Is=7n Rs=.04 N=1.8 Cjo=15p");
    CHECK(d->dropped.empty());
    // MOSFET levels above 3 have too many parameters to list: only values are checked.
    const auto bsim = library::parse_spice_model(".model M1 NMOS(LEVEL=49 VERSION=3.3 K1=0.5 TOXM=x)");
    REQUIRE(bsim.has_value());
    CHECK(bsim->parameters == "LEVEL=49 VERSION=3.3 K1=0.5");
    CHECK((bsim->dropped == std::vector<std::string>{"TOXM=x (not a number)"}));
    std::string why;
    CHECK(!library::parse_spice_model(".model X NPN(BF=100", &why).has_value());
    CHECK(why == "a parenthesis is not closed");
}

TEST_CASE("diode parts offer the models of their kind")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    auto offered = [&library](const char* type) {
        std::vector<std::string> names;
        const auto* p = library.find(type)->parameter("model");
        for (const auto& m : library.models()) {
            if (library::model_fits(*p, m)) {
                names.push_back(m.name);
            }
        }
        return names;
    };
    const auto diode = offered("diode");
    const auto schottky = offered("schottky");
    const auto germanium = offered("germanium");
    CHECK(std::find(diode.begin(), diode.end(), "1N4007") != diode.end());
    CHECK(std::find(diode.begin(), diode.end(), "1N5819") == diode.end());
    CHECK((schottky == std::vector<std::string>{"1N5819", "BAT54", "1N5822"}));
    CHECK((germanium == std::vector<std::string>{"1N34A", "1N60"}));
    // A vendor model's "type=" decides where it appears; one without it is a plain diode.
    const auto ss = library::parse_spice_model(".model SS24 D(Is=.4mA N=2.1 mfg=Fairchild type=Schottky)");
    REQUIRE(ss.has_value());
    CHECK(ss->kind == "schottky");
    CHECK(library::model_fits(*library.find("schottky")->parameter("model"), *ss));
    CHECK(!library::model_fits(*library.find("diode")->parameter("model"), *ss));
    const auto plain = library::parse_spice_model(".model D1 D(IS=1n)");
    CHECK(library::model_fits(*library.find("diode")->parameter("model"), *plain));
}

TEST_CASE("the built-in models cover the semiconductor parts")
{
    ComponentLibrary library;
    const auto messages = library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    CHECK(messages.empty());
    for (const char* type : {"npn", "pnp", "diode", "nmos", "pmos"}) {
        const auto* d = library.find(type);
        REQUIRE(d != nullptr);
        const auto* p = d->parameter("model");
        REQUIRE(p != nullptr);
        CHECK(p->kind == library::Parameter::Kind::Model);
        CHECK(library.model(p->model_type, "Generic") != nullptr);
    }
    CHECK(library.model("NPN", "2N2222A") != nullptr);
    CHECK(library.model("D", "1N5819") != nullptr);
    CHECK(library.model("NPN", "1N5819") == nullptr); // names are looked up per type
    CHECK(library.models().size() >= 20);
}

TEST_CASE("a part may have several named controls and a stick (SN-272, SN-273)")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* d = library.find("joystick_ky023");
    REQUIRE(d != nullptr && d->interactive.has_value());
    const auto& i = *d->interactive;
    CHECK(i.slot_count() == 3);
    CHECK(i.slot("") == 0);
    CHECK(i.slot("y") == 1);
    CHECK(i.slot("press") == 2);
    CHECK(i.slot("z") == -1);
    CHECK(i.slot_kind(2) == library::Interactive::Kind::Button);
    CHECK(i.slot_parameter(1) == "y");
    REQUIRE(i.stick.has_value());
    CHECK(i.stick->y == "y");
    CHECK(i.controls[1].area.has_value());
    // {control:NAME} must name one of the part's controls.
    const std::string part = R"j({"type": "t", "name": "T", "category": "Passive", "prefix": "T",
        "symbol": {"graphics": [{"line": [0, -3, 0, 3]}],
                   "pins": [{"name": "1", "at": [0, -3], "dir": "up"}, {"name": "2", "at": [0, 3], "dir": "down"}]},
        "parameters": [{"name": "a", "label": "A", "unit": "%", "default": "50"}],
        "interactive": {"kind": "potentiometer", "parameter": "a", "controls": [{"name": "b", "kind": "button"}]},
        "spice": ["R_{ref} {node:1} {node:2} 1k", "B_{ref} 0 {node:2} I=V({control:NAME})"]})j";
    auto with = [&](const std::string& name) {
        std::string text = part;
        text.replace(text.find("NAME"), 4, name);
        return text;
    };
    ComponentLibrary scratch;
    const auto error = scratch.add_from_json(with("b"));
    CHECK(!error.has_value());
    if (error) {
        std::printf("    %s\n", error->c_str());
    }
    CHECK(scratch.add_from_json(with("c")).has_value());
}

TEST_CASE("parts list further shown values and their live values (SN-279)")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* pv = library.find("solar_10w_12v");
    REQUIRE(pv != nullptr);
    CHECK(pv->more_values == std::vector<std::string>{"temperature"});
    REQUIRE(!pv->live_values.empty());
    CHECK(pv->live_values[0].label == "I");
    CHECK(pv->live_values[0].current);
    CHECK(pv->live_values[0].element == "V_{ref}_i");
    const auto* battery = library.find("li_ion_battery");
    REQUIRE(battery != nullptr && !battery->live_values.empty());
    CHECK(battery->live_values[0].scale == -1.0); // delivered current
    // The control position and the parameter value convert both ways.
    const auto* irradiance = pv->parameter("irradiance");
    REQUIRE(irradiance != nullptr);
    CHECK(library::potentiometer_value(*irradiance, false, 0.5) == 600.0);
    CHECK(library::potentiometer_control(*irradiance, false, 600.0) == 0.5);
    const auto* load = library.find("dcmotor")->parameter("load");
    CHECK(std::abs(library::potentiometer_value(*load, false, 0.35) - 35.0) < 1e-9);
}

TEST_CASE("sensor chips are worked with the mouse; the encoder turns through its detents (SN-280)")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    for (const char* type : {"lm75", "ds18b20", "hcsr04", "dht22"}) {
        const auto* d = library.find(type);
        REQUIRE(d != nullptr);
        REQUIRE(d->interactive.has_value());
        CHECK(d->interactive->kind == library::Interactive::Kind::Potentiometer);
        const auto* p = d->parameter(d->interactive->parameter);
        REQUIRE(p != nullptr);
        CHECK(p->live); // the chip takes the value while running
    }
    const auto* dht = library.find("dht22");
    CHECK((dht->more_values == std::vector<std::string>{"temperature", "humidity"}));
    CHECK(dht->interactive->slot_parameter(1) == "humidity");
    const auto* encoder = library.find("encoder");
    CHECK(encoder->interactive->detents == 20);
    CHECK(encoder->interactive->rate > 0.0);
    // Capacitors and inductors start from a chosen voltage or current.
    CHECK(library.find("capacitor")->parameter("V0") != nullptr);
    CHECK(library.find("inductor")->parameter("I0") != nullptr);
}

TEST_CASE("switches, buttons and the digital input take a key of the keyboard")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    for (const char* type : {"spst", "spdt", "button_no", "button_nc", "digital_input"}) {
        const auto* d = library.find(type);
        REQUIRE(d != nullptr && d->interactive.has_value());
        CHECK(d->interactive->key_parameter == "key");
        const auto* key = d->parameter("key");
        REQUIRE(key != nullptr);
        CHECK(key->kind == library::Parameter::Kind::Text);
        CHECK(key->default_value.empty());
        CHECK(d->value_parameter == "key"); // shown next to the symbol when one is given
    }
    const auto* input = library.find("digital_input");
    CHECK(input->interactive->kind == library::Interactive::Kind::Toggle);
    CHECK(input->interactive->parameter == "state");
    CHECK((input->parameter("Vhigh")->choices == std::vector<std::string>{"3.3", "5"}));
    CHECK(input->state_graphics.count("0") == 1);
    CHECK(input->state_graphics.count("1") == 1);
    CHECK(input->pins.size() == 1);
}

TEST_CASE("the digital input and output fit a chip's pin pitch; optocouplers and the RAM 16x4 (SN-306..SN-308)")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    // Stacked on pins 2 grid units apart, the bodies do not overlap: at most 1.6 high,
    // the pin where it was (projects saved before keep their wires).
    for (const char* type : {"digital_input", "digital_output"}) {
        const auto* d = library.find(type);
        REQUIRE(d != nullptr);
        CHECK(d->hidden_ground);
        REQUIRE(d->pins.size() == 1);
        for (const auto& g : d->graphics) {
            if (g.kind == library::Graphic::Kind::Rect) {
                CHECK(g.points[1].y <= 1.6);
            }
        }
        CHECK(d->designator_offset.y == 0); // beside the body, not above it
    }
    CHECK((library.find("digital_input")->pins[0].at == model::Point{2, 0}));
    const auto* output = library.find("digital_output");
    CHECK((output->pins[0].at == model::Point{-2, 0}));
    REQUIRE(output->readout.has_value());
    CHECK(output->readout->switches());
    REQUIRE(output->lights.has_value());
    CHECK(output->lights->color_parameter == "color");
    for (const char* type : {"and_gate", "not_gate"}) {
        REQUIRE(library.find(type) != nullptr);
        CHECK(library.find(type)->hidden_ground);
    }
    CHECK(!library.find("resistor")->hidden_ground);

    const auto* pc817 = library.find("pc817");
    const auto* n25 = library.find("opto_4n25");
    REQUIRE(pc817 != nullptr);
    REQUIRE(n25 != nullptr);
    CHECK(pc817->pins.size() == 4);
    CHECK(n25->pins.size() == 5);
    CHECK(n25->pin("B")->optional);
    CHECK(pc817->parameter("CTR")->default_value == "100");
    CHECK(n25->parameter("CTR")->default_value == "50");

    const auto* ram = library.find("ram16x4");
    REQUIRE(ram != nullptr);
    REQUIRE(ram->device.has_value());
    CHECK(ram->device->kind == "ram16x4");
    CHECK(ram->device->ground_pin.empty()); // levels against the circuit's ground
    CHECK(ram->device->supply_parameter == "Vhigh");
    CHECK(ram->device->memory_size == 16);
    REQUIRE(ram->screen.has_value());
    CHECK(ram->screen->listing);
    CHECK(ram->hidden_ground);
    CHECK(ram->pins.size() == 13);
    CHECK(ram->category == "Memories");
}

TEST_CASE("the potentiometer's wiper moves along its track")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* d = library.find("potentiometer");
    REQUIRE(d != nullptr && d->interactive.has_value() && d->interactive->wiper.has_value());
    const auto& w = *d->interactive->wiper;
    CHECK(w.pin == "W");
    CHECK(w.start.y < w.end.y); // 0 % at pin 1 (top), 100 % at pin 2
    CHECK(d->pin("1")->at.y < d->pin("2")->at.y);
}

TEST_CASE("vendor subcircuits are read with the models and blocks they use")
{
    const std::string text = "* Op-amp macro model\n"
                             ".SUBCKT AMP/X 1 2 99 50 28 PARAMS: GAIN=1e5\n"
                             "* connections: in+ in- v+ v- out\n"
                             "Q1 5 2 4 QX\n"
                             "E1 28 0 POLY(1) 1 2 0 {GAIN}\n"
                             "XB 28 50 BUF\n"
                             ".MODEL INNER D(IS=1f)\n"
                             ".ENDS\n"
                             ".SUBCKT BUF 1 2\n"
                             "R1 1 2 1k\n"
                             "D1 1 2 DLIM\n"
                             ".ENDS BUF\n"
                             ".SUBCKT BAD 1 2\n"
                             ".include secrets.lib\n"
                             "R1 1 2 1k\n"
                             ".ENDS\n"
                             ".SUBCKT USESBAD 1 2\n"
                             "X1 1 2 BAD\n"
                             ".ENDS\n"
                             ".MODEL QX PNP(BF=200)\n"
                             ".MODEL DLIM D(IS=1e-15)\n"
                             ".MODEL UNUSED D(IS=1n)\n"
                             ".MODEL RT RES(TC1=1m)\n";
    std::vector<library::ModelIssue> issues;
    const auto lib = library::parse_spice_library(text, &issues);
    REQUIRE(lib.subcircuits.size() == 2); // AMP/X and BUF; BAD and USESBAD are skipped
    const auto& amp = lib.subcircuits[0];
    CHECK(amp.name == "AMP/X");
    CHECK((amp.ports == std::vector<std::string>{"1", "2", "99", "50", "28"}));
    CHECK(amp.description == "Op-amp macro model\nconnections: in+ in- v+ v- out");
    // Self-contained: the models and the block it uses, then its own block last.
    CHECK(amp.text.find(".MODEL QX PNP(BF=200)") != std::string::npos);
    CHECK(amp.text.find(".MODEL DLIM D(IS=1e-15)") != std::string::npos);
    CHECK(amp.text.find(".SUBCKT BUF 1 2") < amp.text.find(".SUBCKT AMP/X"));
    CHECK(amp.text.find("UNUSED") == std::string::npos);
    CHECK(amp.text.find(".include") == std::string::npos);
    CHECK(lib.subcircuits[1].name == "BUF");
    // The kept text reads back as the same subcircuit.
    const auto kept = library::parse_subcircuit_text(amp.text);
    REQUIRE(kept.has_value());
    CHECK(kept->name == "AMP/X");
    CHECK(kept->ports.size() == 5);
    bool include_reported = false;
    bool uses_bad_reported = false;
    for (const auto& issue : issues) {
        include_reported = include_reported || (issue.model == "BAD" && issue.text.find(".INCLUDE") != std::string::npos);
        uses_bad_reported = uses_bad_reported || (issue.model == "USESBAD" && issue.text.find("BAD") != std::string::npos);
    }
    CHECK(include_reported);
    CHECK(uses_bad_reported);
    std::string why;
    CHECK(!library::parse_subcircuit_text(".SUBCKT S 1 2\n.control\nshell rm x\n.endc\n.ENDS\n", &why).has_value());
    CHECK(why.find(".CONTROL") != std::string::npos);
    // Kept text goes into the deck whole: nothing ngspice would run or read
    // may stand outside the block either, and no "*#" command line anywhere.
    const std::string block = ".SUBCKT S 1 2\nR1 1 2 1k\n.ENDS\n";
    CHECK(library::parse_subcircuit_text(".MODEL DX D(IS=1e-14)\n" + block).has_value());
    CHECK(!library::parse_subcircuit_text(".control\nshell calc.exe\n.endc\n" + block, &why).has_value());
    CHECK(why.find(".CONTROL") != std::string::npos);
    CHECK(!library::parse_subcircuit_text(block + ".include C:/secret.txt\n").has_value());
    CHECK(!library::parse_subcircuit_text(".SUBCKT S 1 2\n*#shell calc.exe\nR1 1 2 1k\n.ENDS\n").has_value());
    CHECK(!library::parse_subcircuit_text("  *# shell calc.exe\n" + block).has_value());
    std::vector<library::ModelIssue> command_issues;
    CHECK(library::parse_spice_library(".SUBCKT S 1 2\n*#shell calc.exe\nR1 1 2 1k\n.ENDS\n", &command_issues)
              .subcircuits.empty());
    // A number out of range in a model is no exception.
    CHECK(library::parse_spice_library(".model M NMOS(LEVEL=1e99999)\n", nullptr).subcircuits.empty());
}

TEST_CASE("a block port's side turns it; a relay's contact follows its coil current")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* side = library.find("port")->parameter("side");
    REQUIRE(side);
    REQUIRE(side->orientations.size() == 4);
    CHECK(side->orientations.at("right").mirrored);
    CHECK(side->orientations.at("top").rotation == 90);
    const auto* relay = library.find("relay");
    REQUIRE((relay->readout && relay->readout->switches()));
    CHECK(relay->state_graphics.count("0") == 1);
    CHECK(relay->state_graphics.count("1") == 1);
    CHECK(!library.add_from_json(R"({"type": "x", "name": "X", "category": "C", "prefix": "X",
        "symbol": {"pins": [{"name": "1", "at": [0, 0], "dir": "up"}]}, "spice": ["R_{ref} {node:1} 0 1"],
        "parameters": [{"name": "s", "default": "a", "choices": ["a"], "orientations": {"b": {"rotation": 90}}}]})")
               .value_or("")
               .empty()); // an orientation for a value that is not a choice
}

TEST_CASE("a 7-segment display lights each segment with its own current")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    for (const char* type : {"seven_segment_cc", "seven_segment_ca"}) {
        const auto* d = library.find(type);
        REQUIRE(d);
        REQUIRE(d->lights);
        CHECK(d->lights->lights.size() == 8); // a-g and the decimal point
        CHECK(d->lights->color_parameter == "color");
        for (const auto& light : d->lights->lights) {
            CHECK(light.graphic > 0);
            CHECK(light.graphic < static_cast<int>(d->graphics.size()));
        }
        CHECK(d->pin("dp")->optional);
    }
    const auto* decoder = library.find("decoder_4511");
    REQUIRE(decoder);
    CHECK((decoder->pin("A") && decoder->pin("a"))); // BCD input A and segment output a
    CHECK(library.find("decoder_7447") != nullptr);
    CHECK(library.find("counter10") != nullptr);
}

TEST_CASE("decoders have the real parts' pins; displays have theirs on top and bottom")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* cmos = library.find("decoder_4511");
    for (const char* pin : {"A", "B", "C", "D", "LT", "BI", "LE", "a", "g", "VDD", "VSS"}) {
        CHECK(cmos->pin(pin) != nullptr);
    }
    const auto* ttl = library.find("decoder_7447");
    for (const char* pin : {"LT", "RBI", "BI/RBO", "VCC", "GND"}) {
        CHECK(ttl->pin(pin) != nullptr);
    }
    CHECK(ttl->pin("RBI")->optional); // TTL inputs float high
    CHECK(!cmos->pin("LT")->optional); // CMOS inputs must be tied
    CHECK((library.find("decoder_hex_cc") && library.find("decoder_hex_ca")));
    const auto* display = library.find("seven_segment_cc");
    for (const auto& pin : display->pins) {
        CHECK((pin.direction == library::PinDirection::Up || pin.direction == library::PinDirection::Down));
    }
}

TEST_CASE("the chart recorder has two channels and a plot sized by its parameters")
{
    ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    const auto* chart = library.find("chart_recorder");
    REQUIRE(chart != nullptr);
    REQUIRE(chart->chart.has_value());
    CHECK(chart->chart->channels.size() == 2);
    CHECK(chart->chart->channels[1].plus == "CH2+");
    CHECK(chart->parameter("ch1_reference")->hidden);
    CHECK(!chart->parameter("width")->hidden);
    auto r = library::chart_rect(*chart->chart, *chart, chart->default_parameters());
    CHECK(r[2] == 30.0);
    CHECK(r[3] == 18.0);
    r = library::chart_rect(*chart->chart, *chart, {{"width", "500"}, {"height", "3"}});
    CHECK(r[2] == 160.0); // within the chart's limits
    CHECK(r[3] == 10.0);
    for (const auto& pin : chart->pins) {
        CHECK(pin.optional);
    }
    // A chart needs its size parameters and pins of the part.
    ComponentLibrary other;
    const std::string chart_json = "\"prefix\": \"T\", \"chart\": {\"at\": [0, 0], \"channels\": [{\"plus\": \"1\", \"minus\": \"2\"}]},";
    const auto problem = other.add_from_json(with("\"prefix\": \"T\",", chart_json));
    REQUIRE(problem.has_value());
    CHECK(problem->find("width") != std::string::npos);
}
