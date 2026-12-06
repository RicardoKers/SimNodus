// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "test_support.hpp"

#include "circuit_builder.hpp"
#include "netlist/netlist.hpp"

#include <algorithm>
#include <cmath>

using namespace simnodus;
using namespace simnodus::model;
using netlist::Severity;

namespace {

library::ComponentLibrary load()
{
    library::ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    return library;
}

bool has(const netlist::Netlist& n, const std::string& code)
{
    return std::any_of(n.diagnostics.begin(), n.diagnostics.end(),
        [&](const netlist::Diagnostic& d) { return d.code == code; });
}

void dump(const netlist::Netlist& n)
{
    for (const auto& d : n.diagnostics) {
        std::printf("  [%s] %s\n", d.code.c_str(), d.message.c_str());
    }
    for (const auto& l : n.lines) {
        std::printf("  | %s\n", l.c_str());
    }
}

} // namespace

TEST_CASE("wires connect at ends and T junctions but not at crossings")
{
    const auto lib = load();
    Schematic s;
    Id a = 0, b = 0, c = 0;
    editing::add_wire(s, {{0, 0}, {10, 0}}, &a).apply(s);
    editing::add_wire(s, {{5, 0}, {5, 8}}, &b).apply(s);   // T onto a
    editing::add_wire(s, {{8, -4}, {8, 4}}, &c).apply(s);  // crosses a
    const auto conn = netlist::build_connectivity(s, lib);
    CHECK(conn.wire_net.at(a) == conn.wire_net.at(b));
    CHECK(conn.wire_net.at(a) != conn.wire_net.at(c));
    CHECK((conn.junctions == std::vector<Point>{{5, 0}}));
    // Open ends: (0,0), (10,0), (5,8) and both ends of c.
    CHECK(conn.dangling_ends.size() == 5);
}

TEST_CASE("labels join nets by name and ground is node 0")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    const Id r1 = b.add("resistor", {{"1", "IN"}, {"2", "MID"}});
    const Id r2 = b.add("resistor", {{"1", "MID"}, {"2", "GND"}});
    const Id gnd = b.add("ground", {});
    (void)gnd;
    const auto conn = netlist::build_connectivity(b.schematic, lib);
    CHECK(conn.net_of_pin({r1, "2"}) == conn.net_of_pin({r2, "1"}));
    CHECK(conn.net_of_pin({r2, "2"})->name == "0");
    CHECK(conn.net_of_pin({r2, "2"})->ground);
    CHECK(conn.net_of_pin({r1, "1"})->name == "IN");
    CHECK(conn.unconnected_pins.empty()); // labels count as connections
}

TEST_CASE("net names are unique ignoring case")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    const Id r1 = b.add("resistor", {{"1", "out"}, {"2", "0"}});
    const Id r2 = b.add("resistor", {{"1", "OUT"}, {"2", "0"}});
    const auto conn = netlist::build_connectivity(b.schematic, lib);
    const auto* n1 = conn.net_of_pin({r1, "1"});
    const auto* n2 = conn.net_of_pin({r2, "1"});
    CHECK(n1 != n2);
    CHECK(n1->name != n2->name);
}

TEST_CASE("different label names on one net give a label-conflict warning with both names and the point")
{
    const auto lib = load();
    auto conflicts = [](const netlist::Netlist& n) {
        std::vector<netlist::Diagnostic> found;
        std::copy_if(n.diagnostics.begin(), n.diagnostics.end(), std::back_inserter(found),
            [](const auto& d) { return d.code == "label-conflict"; });
        return found;
    };
    {
        // R1 and R2 touch at (0,3); a VCC label and an SCL label sit on that point.
        Schematic s;
        Id r1 = 0, r2 = 0, vcc = 0, scl = 0;
        editing::add_component(s, *lib.find("resistor"), {0, 0}, {}, &r1).apply(s); // pins (0,-3), (0,3)
        editing::add_component(s, *lib.find("resistor"), {0, 6}, {}, &r2).apply(s); // pins (0,3), (0,9)
        editing::add_label(s, {0, 3}, "VCC", &vcc).apply(s);
        editing::add_label(s, {0, 3}, "SCL", &scl).apply(s);
        editing::add_label(s, {0, -3}, "A").apply(s);
        editing::add_label(s, {0, 9}, "0").apply(s);
        const auto n = netlist::generate_netlist(s, lib);
        const auto found = conflicts(n);
        REQUIRE(found.size() == 1);
        CHECK(found[0].severity == Severity::Warning);
        CHECK(found[0].message.find("\"VCC\"") != std::string::npos);
        CHECK(found[0].message.find("\"SCL\"") != std::string::npos);
        CHECK(found[0].at == std::optional<Point>(Point{0, 3}));
        CHECK(std::find(found[0].items.begin(), found[0].items.end(), vcc) != found[0].items.end());
        CHECK(std::find(found[0].items.begin(), found[0].items.end(), scl) != found[0].items.end());
        CHECK(n.ok()); // a warning, not an error
    }
    {
        // Two names joined through a wire, and a label on the ground net.
        Schematic s;
        editing::add_component(s, *lib.find("resistor"), {0, 0}, {}).apply(s);  // pins (0,-3), (0,3)
        editing::add_component(s, *lib.find("resistor"), {10, 0}, {}).apply(s); // pins (10,-3), (10,3)
        editing::add_wire(s, {{0, -3}, {10, -3}}).apply(s);
        editing::add_label(s, {0, -3}, "IN").apply(s);
        editing::add_label(s, {10, -3}, "OUT").apply(s);
        editing::add_label(s, {0, 3}, "GND").apply(s);
        editing::add_label(s, {10, 3}, "0").apply(s); // same as GND: no conflict
        editing::add_label(s, {10, 3}, "VREF").apply(s);
        const auto found = conflicts(netlist::generate_netlist(s, lib));
        REQUIRE(found.size() == 2);
        CHECK(found[0].message.find("\"IN\" and \"OUT\"") != std::string::npos);
        CHECK(found[0].at == std::optional<Point>(Point{10, -3}));
        CHECK(found[1].message.find("\"GND\" and \"VREF\"") != std::string::npos);
        CHECK(found[1].at == std::optional<Point>(Point{10, 3}));
    }
    {
        // The same name twice, and 0 next to GND, are not conflicts.
        test::CircuitBuilder b(lib);
        b.add("vdc", {{"+", "A"}, {"-", "0"}});
        b.add("resistor", {{"1", "A"}, {"2", "GND"}});
        CHECK(conflicts(netlist::generate_netlist(b.schematic, lib)).empty());
    }
}

TEST_CASE("model parameters choose a built-in model or one kept in the component")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("vdc", {{"+", "VCC"}, {"-", "0"}}, {{"V", "5"}});
    const Id q1 = b.add("npn", {{"C", "VCC"}, {"B", "B"}, {"E", "0"}}, {{"model", "2N2222A"}});
    const Id q2 = b.add("npn", {{"C", "VCC"}, {"B", "B"}, {"E", "0"}});
    b.add("resistor", {{"1", "VCC"}, {"2", "B"}}, {{"R", "100k"}});
    auto n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok()) {
        dump(n);
    }
    REQUIRE(n.ok());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "Q_Q1 VCC B 0 BM_NPN_2N2222A") != n.lines.end());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "Q_Q2 VCC B 0 BM_NPN_Generic") != n.lines.end());
    CHECK(n.models.size() == 2);
    CHECK(n.models.front().rfind(".model BM_NPN_2N2222A NPN(", 0) == 0);
    // A model from the user's folder travels inside the component.
    editing::set_model(b.schematic, q2, "model", "MY-NPN", ".model MY-NPN NPN(BF=50)").apply(b.schematic);
    n = netlist::generate_netlist(b.schematic, lib);
    REQUIRE(n.ok());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "Q_Q2 VCC B 0 UM_Q2_model") != n.lines.end());
    CHECK(std::find(n.models.begin(), n.models.end(), ".model UM_Q2_model NPN(BF=50)") != n.models.end());
    // Parameters ngspice cannot use are left out of the deck, with a warning for the part.
    editing::set_model(b.schematic, q2, "model", "MY-NPN", ".model MY-NPN NPN(BF=50 IS=abc FOO=1)").apply(b.schematic);
    n = netlist::generate_netlist(b.schematic, lib);
    CHECK(n.ok());
    CHECK(has(n, "model-parameter"));
    CHECK(std::find(n.models.begin(), n.models.end(), ".model UM_Q2_model NPN(BF=50)") != n.models.end());
    // An unknown model, or one of the wrong type, is an error that names the part.
    editing::set_parameter(b.schematic, q1, "model", "NOPE").apply(b.schematic);
    n = netlist::generate_netlist(b.schematic, lib);
    CHECK(has(n, "unknown-model"));
    editing::set_model(b.schematic, q1, "model", "D1", ".model D1 D(IS=1n)").apply(b.schematic);
    CHECK(has(netlist::generate_netlist(b.schematic, lib), "unknown-model"));
}

TEST_CASE("splitter bit pins join nets by bus name; buses connect nothing by themselves")
{
    const auto lib = load();
    Schematic s;
    // R1 from VCC to the first splitter's bit 0; R2 from the second splitter's
    // bit 0 to ground; R3 on bit 1 of the first splitter only.
    Id r1 = 0, r2 = 0, r3 = 0;
    editing::add_component(s, *lib.find("resistor"), {0, 0}, {}, &r1).apply(s);  // pins (0,-3), (0,3)
    editing::add_component(s, *lib.find("resistor"), {20, 0}, {}, &r2).apply(s); // pins (20,-3), (20,3)
    editing::add_component(s, *lib.find("resistor"), {4, 8}, {}, &r3).apply(s);  // pins (4,5), (4,11)
    editing::add_label(s, {0, -3}, "VCC").apply(s);
    editing::add_label(s, {20, 3}, "0").apply(s);
    editing::add_label(s, {4, 11}, "0").apply(s);
    Id a = 0, b = 0;
    editing::add_splitter(s, {-2, 3}, "D", 0, {4}, {1, 1, 1, 1}, &a).apply(s); // bits at (0,3), (0,5), (0,7), (0,9)
    editing::add_splitter(s, {18, -3}, "D", 0, {2}, {1, 1}, &b).apply(s);      // bits at (20,-3), (20,-1)
    editing::add_wire(s, {{0, 5}, {4, 5}}).apply(s);              // bit 1 of the first to R3
    editing::add_bus(s, {{-2, 3}, {-2, -10}, {18, -10}, {18, -3}}, "D").apply(s);
    CHECK((model::splitter_pins(*s.splitter(a)) == std::vector<Point>{{-2, 3}, {0, 3}, {0, 5}, {0, 7}, {0, 9}}));
    const auto conn = netlist::build_connectivity(s, lib);
    const auto& d0 = conn.nets[static_cast<std::size_t>(conn.pin_net.at({r1, "2"}))];
    CHECK(d0.name == "D0");
    CHECK(conn.pin_net.at({r1, "2"}) == conn.pin_net.at({r2, "1"})); // D0 on both splitters
    CHECK(conn.nets[static_cast<std::size_t>(conn.pin_net.at({r3, "1"}))].name == "D1");
    CHECK(conn.pin_net.at({r3, "1"}) != conn.pin_net.at({r1, "2"}));
    // A wire ending on a bit pin is not an open end; a pin on a bit pin is connected.
    CHECK(std::find(conn.dangling_ends.begin(), conn.dangling_ends.end(), Point{0, 5}) == conn.dangling_ends.end());
    CHECK(std::find(conn.unconnected_pins.begin(), conn.unconnected_pins.end(), netlist::PinRef{r2, "1"})
        == conn.unconnected_pins.end());
    CHECK(conn.net_at(s, lib, {0, 7}).has_value()); // hover name of an unused bit
    // Renaming the bus renames the splitters on it: the bits stay joined, as "E0".
    for (const auto& bus : s.buses()) {
        editing::rename_bus(s, bus.id, "E").apply(s);
    }
    CHECK(s.splitter(a)->bus == "E");
    CHECK(s.splitter(b)->bus == "E");
    const auto renamed = netlist::build_connectivity(s, lib);
    CHECK(renamed.nets[static_cast<std::size_t>(renamed.pin_net.at({r1, "2"}))].name == "E0");
    const auto n = netlist::generate_netlist(s, lib);
    if (!n.ok()) {
        dump(n);
    }
    CHECK(n.ok());
}

TEST_CASE("a vendor subcircuit replaces the part's template, wrapped and with its pins in port order")
{
    const auto lib = load();
    const std::string opamp = "* SNOPAMP: op-amp macro model written for the tests (MIT)\n"
    ".SUBCKT SN/OPAMP 1 2 3 4 5\n"
    "* connections: in+ in- v+ v- out\n"
    "RIN 1 2 1MEG\n"
    "RS 3 4 1MEG\n"
    "EGAIN 6 0 POLY(1) 1 2 0 1E5\n"
    "RP 6 7 1K\n"
    "CP 7 0 1.59U\n"
    "EBUF 8 0 7 0 1\n"
    "RO 8 5 50\n"
    ".ENDS\n";
    test::CircuitBuilder b(lib);
    b.add("vdc", {{"+", "VCC"}, {"-", "0"}}, {{"V", "5"}});
    b.add("vdc", {{"+", "IN"}, {"-", "0"}}, {{"V", "1"}});
    const Id u = b.add("opamp", {{"IN+", "IN"}, {"IN-", "FB"}, {"OUT", "OUT"}, {"V+", "VCC"}, {"V-", "0"}});
    b.add("resistor", {{"1", "OUT"}, {"2", "FB"}}, {{"R", "10k"}});
    b.add("resistor", {{"1", "FB"}, {"2", "0"}}, {{"R", "10k"}});
    auto n = netlist::generate_netlist(b.schematic, lib);
    REQUIRE(n.ok()); // the behavioral default: no subcircuit
    CHECK(std::none_of(n.lines.begin(), n.lines.end(), [](const std::string& l) { return l.rfind("X_", 0) == 0; }));
    editing::set_model(b.schematic, u, "model", "SN/OPAMP", opamp).apply(b.schematic);
    n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok()) {
        dump(n);
    }
    REQUIRE(n.ok());
    // Port order of op-amp subcircuits: in+ in- v+ v- out.
    CHECK(std::find(n.lines.begin(), n.lines.end(), "X_U1 IN FB VCC 0 OUT UX_U1_model") != n.lines.end());
    CHECK(std::none_of(n.lines.begin(), n.lines.end(), [](const std::string& l) { return l.rfind("E_U1", 0) == 0; }));
    REQUIRE(n.models.size() >= 4);
    CHECK(n.models.front() == ".subckt UX_U1_model p1 p2 p3 p4 p5");
    CHECK(std::find(n.models.begin(), n.models.end(), ".SUBCKT SNX 1 2 3 4 5") != n.models.end()); // the vendor's name is local
    CHECK(std::find(n.models.begin(), n.models.end(), "X1 p1 p2 p3 p4 p5 SNX") != n.models.end());
    CHECK(n.models.back() == ".ends UX_U1_model");
    // Another assignment of the ports (for a file with another order).
    editing::set_model_pins(b.schematic, u, "model", {"IN-", "IN+", "V+", "V-", "OUT"}).apply(b.schematic);
    n = netlist::generate_netlist(b.schematic, lib);
    CHECK(std::find(n.lines.begin(), n.lines.end(), "X_U1 FB IN VCC 0 OUT UX_U1_model") != n.lines.end());
    // A subcircuit with the wrong number of ports is an error for the part.
    editing::set_model(b.schematic, u, "model", "SNDARL", ".SUBCKT SNDARL 1 2 3\n"
    "* TERMINALS: C B E\n"
    "Q1 1 2 4 QD\n"
    "Q2 1 4 3 QD\n"
    "R1 2 4 10K\n"
    "R2 4 3 150\n"
    ".ENDS\n"
    ".MODEL QD NPN(BF=100 IS=1E-14)\n").apply(b.schematic);
    CHECK(has(netlist::generate_netlist(b.schematic, lib), "unknown-model"));
}

TEST_CASE("an RC circuit gives the expected netlist")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("vdc", {{"+", "IN"}, {"-", "0"}}, {{"V", "3.3"}});
    b.add("resistor", {{"1", "IN"}, {"2", "OUT"}}, {{"R", "4k7"}});
    b.add("capacitor", {{"1", "OUT"}, {"2", "0"}}, {{"C", "100n"}});
    const auto n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok()) {
        dump(n);
    }
    CHECK(n.ok());
    CHECK((n.lines == std::vector<std::string>{"V_V1 IN 0 DC 3.3", "R_R1 IN OUT 4700", "C_C1 OUT 0 1e-07 IC=0"}));
    CHECK(n.models.empty());
    REQUIRE(n.elements.size() == 3);
    CHECK(n.elements[2].letter == 'C');
    CHECK((n.elements[2].nodes == std::vector<std::string>{"OUT", "0"}));
    const auto deck = netlist::build_deck(n, "test", {".op"});
    CHECK(deck.front() == "* test");
    CHECK(deck.back() == ".end");
}

TEST_CASE("a motor names the sources the event engine samples in a comment line (E-14 phase 3)")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("vdc", {{"+", "A"}, {"-", "0"}}, {{"V", "6"}});
    b.add("dcmotor", {{"+", "A"}, {"-", "0"}});
    const auto n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok()) {
        dump(n);
    }
    CHECK(n.ok());
    const auto line = std::find(n.lines.begin(), n.lines.end(), "* sampled B_M1_load");
    CHECK(line != n.lines.end());
    // After the part's own lines, which name the source.
    const auto source = std::find_if(n.lines.begin(), n.lines.end(),
        [](const std::string& l) { return l.rfind("B_M1_load ", 0) == 0; });
    CHECK(source < line);
    // A part without sampled sources adds no such line.
    test::CircuitBuilder plain(lib);
    plain.add("vdc", {{"+", "A"}, {"-", "0"}});
    plain.add("resistor", {{"1", "A"}, {"2", "0"}});
    const auto p = netlist::generate_netlist(plain.schematic, lib);
    CHECK(std::none_of(p.lines.begin(), p.lines.end(), [](const std::string& l) { return l.rfind("* sampled", 0) == 0; }));
}

TEST_CASE("a Hall sensor names its settled latch state in a comment line (E-14 SN-326)")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("vdc", {{"+", "VCC"}, {"-", "0"}}, {{"V", "5"}});
    b.add("a3144", {{"VCC", "VCC"}, {"GND", "0"}, {"OUT", "OUT"}});
    const auto n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok()) {
        dump(n);
    }
    CHECK(n.ok());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "* settled st_U1") != n.lines.end());
}

TEST_CASE("interactive parts get external control sources")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("vdc", {{"+", "VCC"}, {"-", "0"}});
    const Id sw = b.add("button_no", {{"1", "VCC"}, {"2", "A"}});
    b.add("potentiometer", {{"1", "VCC"}, {"W", "W"}, {"2", "0"}}, {{"position", "25"}});
    b.add("spst", {{"1", "A"}, {"2", "0"}}, {{"closed", "closed"}});
    auto n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok()) {
        dump(n);
    }
    CHECK(n.ok());
    REQUIRE(n.controls.size() == 3);
    CHECK(n.controls[0].component == sw);
    CHECK(n.controls[0].source == "V_ctl_SW1");
    CHECK(n.controls[0].initial == 0.0);
    CHECK(n.controls[1].initial == 0.25);
    CHECK(n.controls[2].initial == 1.0);
    CHECK(std::find(n.lines.begin(), n.lines.end(), "V_ctl_SW1 ctl_SW1 0 DC 0 external") != n.lines.end());
    // ngspice adds DC to the external value: the session supplies the position.
    CHECK(std::find(n.lines.begin(), n.lines.end(), "V_ctl_RV1 ctl_RV1 0 DC 0 external") != n.lines.end());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "V_ctl_SW2 ctl_SW2 0 DC 0 external") != n.lines.end());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "S_SW1 VCC A ctl_SW1 0 SW_SN") != n.lines.end());
    CHECK(n.models.size() == 2); // switch models emitted once
    n = netlist::generate_netlist(b.schematic, lib, {false, 0.0, {}});
    CHECK(std::find(n.lines.begin(), n.lines.end(), "V_ctl_SW1 ctl_SW1 0 DC 0") != n.lines.end());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "V_ctl_RV1 ctl_RV1 0 DC 0.25") != n.lines.end());
}

TEST_CASE("a part with several controls gets a control source for each (SN-272)")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    const Id js = b.add("joystick_ky023", {{"GND", "0"}, {"+5V", "VCC"}, {"VRx", "X"}, {"VRy", "Y"}, {"SW", "S"}},
                        {{"x", "20"}, {"y", "70"}});
    b.add("vdc", {{"+", "VCC"}, {"-", "0"}});
    auto n = netlist::generate_netlist(b.schematic, lib);
    REQUIRE(n.controls.size() == 3);
    CHECK(n.controls[0].component == js);
    CHECK(n.controls[0].slot == 0);
    CHECK(std::abs(n.controls[0].initial - 0.2) < 1e-9);
    CHECK(n.controls[1].slot == 1);
    CHECK(n.controls[1].source == "V_ctl_JS1_y");
    CHECK(std::abs(n.controls[1].initial - 0.7) < 1e-9);
    CHECK(n.controls[2].source == "V_ctl_JS1_press");
    CHECK(n.controls[2].initial == 0.0);
    CHECK(std::find(n.lines.begin(), n.lines.end(), "S_JS1 S 0 ctl_JS1_press 0 SW_JS") != n.lines.end());
}

TEST_CASE("periodic sources keep their phase across segments")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("vpulse", {{"+", "P"}, {"-", "0"}}, {{"f", "1k"}, {"duty", "50"}, {"rise", "1u"}});
    b.add("vsine", {{"+", "S"}, {"-", "0"}}, {{"f", "1k"}, {"phase", "0"}});
    b.add("resistor", {{"1", "P"}, {"2", "S"}});
    auto n = netlist::generate_netlist(b.schematic, lib, {true, 0.0, {}});
    CHECK(n.lines[0] == "V_V1 P 0 PULSE(0 5 0 1e-06 1e-06 0.000499 0.001)");
    CHECK(n.lines[1] == "V_V2 S 0 SIN(0 1 1000 0 0 0)");
    n = netlist::generate_netlist(b.schematic, lib, {true, 1.0003, {}});
    // 0.3 ms into the period: delay -0.3 ms, sine phase 108 degrees.
    CHECK(n.lines[0].rfind("V_V1 P 0 PULSE(0 5 -0.000", 0) == 0);
    CHECK(n.elements[0].value_text.find("-0.0003") != std::string::npos
        || n.elements[0].value_text.find("-0.000299999") != std::string::npos);
    CHECK(n.lines[1].rfind("V_V2 S 0 SIN(0 1 1000 0 0 10", 0) == 0);
}

TEST_CASE("pre-run checks find common mistakes")
{
    const auto lib = load();
    {
        test::CircuitBuilder b(lib);
        b.add("resistor", {{"1", "A"}, {"2", "B"}});
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(has(n, "no-ground"));
        CHECK(!n.ok());
    }
    {
        test::CircuitBuilder b(lib);
        b.add("vdc", {{"+", "A"}, {"-", "0"}});
        b.add("capacitor", {{"1", "A"}, {"2", "B"}});
        b.add("capacitor", {{"1", "B"}, {"2", "0"}});
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(has(n, "floating-net"));
    }
    {
        // A resistor between two floating nets is one problem: one message.
        test::CircuitBuilder b(lib);
        b.add("vdc", {{"+", "A"}, {"-", "0"}});
        b.add("capacitor", {{"1", "A"}, {"2", "B"}});
        b.add("resistor", {{"1", "B"}, {"2", "C"}});
        b.add("capacitor", {{"1", "C"}, {"2", "0"}});
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(std::count_if(n.diagnostics.begin(), n.diagnostics.end(),
                  [](const auto& d) { return d.code == "floating-net"; })
            == 1);
    }
    {
        test::CircuitBuilder b(lib);
        b.add("vdc", {{"+", "A"}, {"-", "0"}});
        b.add("vdc", {{"+", "A"}, {"-", "0"}});
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(has(n, "source-loop"));
    }
    {
        test::CircuitBuilder b(lib);
        b.add("vdc", {{"+", "0"}, {"-", "0"}});
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(has(n, "shorted-source"));
    }
    {
        test::CircuitBuilder b(lib);
        b.add("vdc", {{"+", "A"}, {"-", "0"}});
        b.add("resistor", {{"1", "A"}, {"2", "0"}}, {{"R", "abc"}});
        b.add("resistor", {{"1", "A"}, {"2", "0"}}, {{"R", "-5"}});
        b.add("led", {{"A", "A"}, {"K", "0"}}, {{"color", "purple"}});
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(std::count_if(n.diagnostics.begin(), n.diagnostics.end(),
                  [](const auto& d) { return d.code == "invalid-value" || d.code == "value-out-of-range"; })
            == 3);
    }
    {
        test::CircuitBuilder b(lib);
        const Id r1 = b.add("resistor", {{"1", "A"}, {"2", "0"}});
        b.add("resistor", {{"1", "A"}, {"2", "0"}});
        editing::set_designator(b.schematic, r1, "R2").apply(b.schematic);
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(has(n, "duplicate-designator"));
    }
    {
        test::CircuitBuilder b(lib);
        b.add("vdc", {{"+", "A"}, {"-", "0"}});
        b.add("resistor", {{"1", "A"}}); // pin 2 left open
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(has(n, "unconnected-pin"));
        CHECK(n.ok()); // a warning, not an error
    }
    {
        Schematic s;
        Component c;
        c.id = s.allocate_id();
        c.type = "flux_capacitor";
        c.designator = "X1";
        s.put(c);
        const auto n = netlist::generate_netlist(s, lib);
        CHECK(has(n, "unknown-type"));
    }
}

TEST_CASE("current probes insert a 0 V source in series with the pin")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("vdc", {{"+", "IN"}, {"-", "0"}});
    const Id r = b.add("resistor", {{"1", "IN"}, {"2", "0"}});
    netlist::NetlistOptions options;
    options.current_probes = {{r, "1"}};
    const auto n = netlist::generate_netlist(b.schematic, lib, options);
    CHECK(n.ok());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "R_R1 pm_R1_1 0 1000") != n.lines.end());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "V_pm_R1_1 IN pm_R1_1 DC 0") != n.lines.end());
    CHECK(n.pin_current.at({r, "1"}) == "v_pm_r1_1#branch");
}

TEST_CASE("digital inputs, gates and outputs need no ground symbol; other parts still do (SN-306)")
{
    const auto lib = load();
    {
        test::CircuitBuilder b(lib);
        b.add("digital_input", {{"1", "A"}});
        b.add("digital_input", {{"1", "B"}});
        b.add("and_gate", {{"A", "A"}, {"B", "B"}, {"Y", "Y"}});
        b.add("digital_output", {{"1", "Y"}});
        const auto n = netlist::generate_netlist(b.schematic, lib);
        CHECK(!has(n, "no-ground"));
        CHECK(n.ok());
    }
    {
        test::CircuitBuilder b(lib);
        b.add("digital_input", {{"1", "A"}});
        b.add("resistor", {{"1", "A"}, {"2", "B"}});
        b.add("digital_output", {{"1", "B"}});
        CHECK(has(netlist::generate_netlist(b.schematic, lib), "no-ground"));
    }
}

TEST_CASE("an optocoupler copies CTR / (BF + 1) of the LED current into the phototransistor's base (SN-307)")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("pc817", {{"A", "A"}, {"K", "0"}, {"C", "C"}, {"E", "0"}}, {{"CTR", "150"}});
    b.add("opto_4n25", {{"A", "A"}, {"K", "0"}, {"C", "C"}, {"E", "0"}});
    const auto n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok() || !n.diagnostics.empty()) {
        dump(n);
    }
    CHECK(n.diagnostics.empty()); // the 4N25's base may stay open
    CHECK(std::find(n.lines.begin(), n.lines.end(), "F_U1 C b_U1 V_U1_led 0.00498338870432") != n.lines.end());
    CHECK(std::find(n.lines.begin(), n.lines.end(), "Q_U1 C b_U1 0 OPTO_PHOTO_NPN") != n.lines.end());
    CHECK(std::count(n.models.begin(), n.models.end(),
              ".model OPTO_PHOTO_NPN NPN(IS=1e-14 BF=300 VAF=100 CJE=10p CJC=20p RB=10 RC=10)")
        == 1);
}

TEST_CASE("every library component generates a netlist line")
{
    const auto lib = load();
    for (const auto& d : lib.definitions()) {
        if (d.spice.empty()) {
            continue;
        }
        test::CircuitBuilder b(lib);
        std::map<std::string, std::string> nets;
        int i = 0;
        for (const auto& p : d.pins) {
            nets[p.name] = i++ == 0 ? "0" : "N" + std::to_string(i);
        }
        b.add(d.type, nets);
        const auto n = netlist::generate_netlist(b.schematic, lib);
        const bool values_ok = std::none_of(n.diagnostics.begin(), n.diagnostics.end(),
            [](const auto& diag) { return diag.code == "invalid-value" || diag.code == "value-out-of-range"; });
        if (!values_ok || n.lines.empty()) {
            std::printf("  %s\n", d.type.c_str());
            dump(n);
        }
        CHECK(values_ok);
        CHECK(!n.lines.empty());
    }
}

TEST_CASE("a Blue Pill gives its regulator and high-impedance pins, without unconnected-pin warnings")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("bluepill", {{"G1", "0"}}, {{"firmware", "firmware/blink.elf"}});
    const auto n = netlist::generate_netlist(b.schematic, lib);
    if (!n.ok() || !n.diagnostics.empty()) {
        dump(n);
    }
    CHECK(n.ok());
    CHECK(!has(n, "unconnected-pin"));
    CHECK(std::find(n.lines.begin(), n.lines.end(), "V_U1_reg reg_U1 0 DC 3.3") != n.lines.end());
    const auto high_impedance = std::count_if(n.lines.begin(), n.lines.end(),
        [](const std::string& l) { return l.size() > 7 && l.compare(l.size() - 7, 7, " 100Meg") == 0; });
    if (high_impedance != 32) {
        dump(n);
    }
    CHECK(high_impedance == 32);
}

TEST_CASE("only the wired or probed pins of a board get drivers (SN-283)")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    const auto board = b.add("bluepill", {{"G1", "0"}, {"PA5", "LED"}}, {{"firmware", "firmware/blink.elf"}});
    b.add("resistor", {{"1", "LED"}, {"2", "0"}});
    auto n = netlist::generate_netlist(b.schematic, lib);
    CHECK(n.ok());
    // Two sources a driven pin: its conductance and its current.
    REQUIRE(n.externals.size() == 2);
    CHECK(n.externals[0].component == board);
    CHECK(n.externals[0].name.rfind("pa5_", 0) == 0);
    CHECK(n.open_drivers.size() == 31);
    CHECK(!n.open_drivers.count({board, "PA5"}));
    CHECK(n.open_drivers.count({board, "PC13"}));
    const auto drivers = [](const netlist::Netlist& net) {
        return std::count_if(net.lines.begin(), net.lines.end(),
            [](const std::string& l) { return l.rfind("B_U1_", 0) == 0; });
    };
    CHECK(drivers(n) == 1);
    // A probe on a pin connected to nothing keeps the pin in the circuit.
    model::Probe probe;
    probe.id = b.schematic.allocate_id();
    probe.target = {board, "PC13", {}};
    b.schematic.put(probe);
    n = netlist::generate_netlist(b.schematic, lib);
    CHECK(n.externals.size() == 4);
    CHECK(!n.open_drivers.count({board, "PC13"}));
    CHECK(drivers(n) == 2);
}

TEST_CASE("nets between boards, chips and a digital LED matrix get no drivers unless probed (SN-303)")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    const auto board = b.add("bluepill", {{"G1", "0"}, {"PA0", "ROW1"}, {"PA1", "COL1"}, {"PA2", "COL2"}},
        {{"firmware", "firmware/blink.elf"}});
    const auto chip = b.add("max7219", {{"VCC", "VCC5"}, {"GND", "0"}, {"DIG1", "ROW2"}, {"SEGA", "COL3"}});
    b.add("vdc", {{"+", "VCC5"}, {"-", "0"}}, {{"V", "5"}});
    b.add("led_matrix_8x8_digital", {{"R1", "ROW1"}, {"R2", "ROW2"}, {"C1", "COL1"}, {"C2", "COL2"}, {"C3", "COL3"}});
    b.add("resistor", {{"1", "COL2"}, {"2", "0"}}); // something else in the circuit: COL2 keeps its driver
    auto n = netlist::generate_netlist(b.schematic, lib);
    CHECK(n.ok());
    CHECK(!has(n, "digital-display-net")); // boards, chips and resistors only
    CHECK(n.open_drivers.count({board, "PA0"}));
    CHECK(n.open_drivers.count({board, "PA1"}));
    CHECK(!n.open_drivers.count({board, "PA2"}));
    CHECK(n.open_drivers.count({chip, "DIG1"}));
    CHECK(n.open_drivers.count({chip, "SEGA"}));
    // The matrix's pins are only high resistances in the circuit.
    CHECK(std::count_if(n.lines.begin(), n.lines.end(),
              [](const std::string& l) { return l.rfind("R_DS", 0) == 0 && l.find(" 100Meg") != std::string::npos; })
        == 16);
    // A probe on the net keeps its drivers, for the analyzer.
    model::Probe probe;
    probe.id = b.schematic.allocate_id();
    probe.target = {board, "PA1", {}};
    b.schematic.put(probe);
    n = netlist::generate_netlist(b.schematic, lib);
    CHECK(!n.open_drivers.count({board, "PA1"}));
    CHECK(n.open_drivers.count({board, "PA0"}));
}

TEST_CASE("a digital LED matrix on a transistor's net gets a warning (SN-303)")
{
    const auto lib = load();
    test::CircuitBuilder b(lib);
    b.add("bluepill", {{"G1", "0"}, {"PA0", "BASE"}, {"PA1", "COL1"}}, {{"firmware", "firmware/blink.elf"}});
    b.add("resistor", {{"1", "BASE"}, {"2", "B1"}});
    b.add("npn", {{"B", "B1"}, {"C", "ROW1"}, {"E", "0"}});
    const auto matrix = b.add("led_matrix_8x8_digital", {{"R1", "ROW1"}, {"C1", "COL1"}});
    const auto n = netlist::generate_netlist(b.schematic, lib);
    CHECK(n.ok());
    REQUIRE(has(n, "digital-display-net"));
    for (const auto& d : n.diagnostics) {
        if (d.code == "digital-display-net") {
            CHECK(d.message.find("R1 is on a net with Q1") != std::string::npos);
            CHECK(d.items.front() == matrix);
        }
    }
}

TEST_CASE("optional pins may stay unconnected without a warning")
{
    library::ComponentLibrary library;
    library.load_directory(SIMNODUS_TEST_LIBRARY_DIR);
    REQUIRE(library.find("d_flipflop")->pin("QN")->optional);
    REQUIRE(!library.find("d_flipflop")->pin("Q")->optional);
    test::CircuitBuilder b(library);
    b.add("vdc", {{"+", "D"}, {"-", "0"}});
    b.add("vpulse", {{"+", "CLK"}, {"-", "0"}});
    b.add("d_flipflop", {{"D", "D"}, {"CLK", "CLK"}}); // Q and QN open
    const auto n = netlist::generate_netlist(b.schematic, library);
    std::vector<std::string> open;
    for (const auto& d : n.diagnostics) {
        if (d.code == "unconnected-pin") {
            open.push_back(d.message);
        }
    }
    REQUIRE(open.size() == 1);
    CHECK(open[0].find("pin Q ") != std::string::npos);
}

TEST_CASE("splitters join wires into buses and split buses like hneemann's Digital")
{
    const auto lib = load();
    // Four wires A0..A3 join into bus Q (1,1,1,1 -> 4); a second splitter splits
    // Q into buses L and H (4 -> 2,2); a third takes L and a wire into bus M (2,1 -> 3).
    Schematic s;
    Id join = 0, split = 0;
    editing::add_splitter(s, {0, 0}, "", 0, {1, 1, 1, 1}, {4}, &join).apply(s); // left pins (0,0)..(0,6), right (2,0)
    for (int k = 0; k < 4; ++k) {
        editing::add_label(s, {0, 2 * k}, "A" + std::to_string(k)).apply(s);
    }
    editing::add_bus(s, {{2, 0}, {20, 0}}, "Q").apply(s);
    editing::add_splitter(s, {20, 0}, "", 0, {4}, {2, 2}, &split).apply(s); // right (22,0) and (22,2)
    editing::add_bus(s, {{22, 0}, {40, 0}}, "L").apply(s);
    editing::add_bus(s, {{22, 2}, {30, 2}, {30, 20}}, "H").apply(s);
    editing::add_splitter(s, {40, 0}, "", 0, {2, 1}, {3}).apply(s); // left (40,0) bus L, (40,2) a wire
    editing::add_label(s, {40, 2}, "W").apply(s);
    editing::add_bus(s, {{42, 0}, {50, 0}}, "M").apply(s);
    const auto c = netlist::build_connectivity(s, lib);
    auto same = [&](const std::string& a, const std::string& b) {
        int na = -1, nb = -1;
        for (std::size_t i = 0; i < c.nets.size(); ++i) {
            const auto& names = c.nets[i].label_names;
            if (std::find(names.begin(), names.end(), a) != names.end()) {
                na = static_cast<int>(i);
            }
            if (std::find(names.begin(), names.end(), b) != names.end()) {
                nb = static_cast<int>(i);
            }
        }
        return na >= 0 && na == nb;
    };
    CHECK(same("A0", "Q0"));
    CHECK(same("A3", "Q3"));
    CHECK(same("Q1", "L1"));
    CHECK(same("Q2", "H0")); // bits 2 and 3 of Q are bus H's 0 and 1
    CHECK(same("Q3", "H1"));
    CHECK(same("A1", "M1"));
    CHECK(same("W", "M2"));
    CHECK(!same("A0", "A1"));
    CHECK((model::parse_widths("1,1,1,1") == std::vector<int>{1, 1, 1, 1}));
    CHECK((model::parse_widths(" 8*1 ") == std::vector<int>(8, 1)));
    CHECK((model::parse_widths("3,1") == std::vector<int>{3, 1}));
    CHECK(!model::parse_widths("0"));
    CHECK(!model::parse_widths("65"));
    CHECK(!model::parse_widths("4,,4"));
    CHECK(model::widths_text({1, 1, 1, 1}) == "4*1");
    CHECK(model::widths_text({3, 1}) == "3,1");
}

TEST_CASE("a new value keeps the topology; a new part does not (SN-232)")
{
    const auto library = load();
    test::CircuitBuilder b(library);
    b.add("vdc", {{"+", "IN"}, {"-", "0"}}, {{"V", "5"}});
    const model::Id r = b.add("resistor", {{"1", "IN"}, {"2", "OUT"}}, {{"R", "10k"}});
    b.add("capacitor", {{"1", "OUT"}, {"2", "0"}}, {{"C", "4.7u"}});
    const auto before = netlist::generate_netlist(b.schematic, library);
    REQUIRE(before.ok());

    model::Component changed = *b.schematic.component(r);
    changed.parameters["R"] = "22k";
    b.schematic.put(changed);
    const auto valued = netlist::generate_netlist(b.schematic, library);
    CHECK(valued.lines != before.lines);
    CHECK(netlist::same_topology(before, valued));

    b.add("resistor", {{"1", "OUT"}, {"2", "0"}}, {{"R", "100k"}});
    CHECK(!netlist::same_topology(before, netlist::generate_netlist(b.schematic, library)));
}
