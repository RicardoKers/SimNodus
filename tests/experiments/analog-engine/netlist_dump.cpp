// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// E-13 coverage inventory (SN-311): writes the netlist every example project
// gives the session (interactive mode, segment start 0), as the deck the
// session would load, so the element kinds can be counted and classified.
//
//   analog-netlist-dump <library dir> <examples dir> <output dir>
//
// Each example gives <output dir>/<file stem>.cir. Comment lines before the
// deck name the external sources (pin drivers), the controls and the
// diagnostics, which the deck itself does not show.
#include "io/project_file.hpp"
#include "library/blocks.hpp"
#include "library/component_library.hpp"
#include "netlist/netlist.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace simnodus;

int main(int argc, char** argv)
{
    if (argc != 4) {
        std::fprintf(stderr, "usage: analog-netlist-dump <library dir> <examples dir> <output dir>\n");
        return 2;
    }
    library::ComponentLibrary base;
    for (const auto& m : base.load_directory(argv[1])) {
        std::fprintf(stderr, "component file %s skipped: %s\n", m.file.string().c_str(), m.text.c_str());
    }
    std::vector<fs::path> projects;
    for (const auto& entry : fs::recursive_directory_iterator(argv[2])) {
        if (entry.is_regular_file() && entry.path().extension() == ".snx"
            && entry.path().parent_path().filename() != "blocks") {
            projects.push_back(entry.path());
        }
    }
    std::sort(projects.begin(), projects.end());
    const fs::path out_dir = argv[3];
    fs::create_directories(out_dir);
    int written = 0;
    for (const auto& file : projects) {
        auto loaded = io::load_project(file);
        if (!loaded.schematic) {
            std::fprintf(stderr, "%s: cannot load\n", file.string().c_str());
            continue;
        }
        const auto library = library::with_blocks(base, *loaded.schematic);
        const auto n = netlist::generate_netlist(*loaded.schematic, library, {true, 0.0, {}});
        std::ofstream out(out_dir / (file.stem().string() + ".cir"), std::ios::binary);
        out << "* example " << file.parent_path().filename().string() << "/" << file.filename().string() << "\n";
        for (const auto& e : n.externals) {
            out << "* external " << e.source << " " << e.node << " " << e.name << "\n";
        }
        for (const auto& c : n.controls) {
            out << "* control " << c.source << " " << c.node << " initial=" << c.initial << " bounce=" << c.bounce
                << " rate=" << c.rate << " detents=" << c.detents << "\n";
        }
        for (const auto& d : n.diagnostics) {
            out << "* diagnostic " << (d.severity == netlist::Severity::Error ? "error" : "note") << " " << d.code << "\n";
        }
        for (const auto& line : netlist::build_deck(n, "SimNodus", {})) {
            out << line << "\n";
        }
        ++written;
    }
    std::printf("%d netlists written to %s\n", written, out_dir.string().c_str());
    return written > 0 ? 0 : 1;
}
