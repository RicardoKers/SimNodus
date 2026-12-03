// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analog/deck.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>

namespace simnodus::analog {

namespace {

std::string upper(std::string_view text)
{
    std::string out(text);
    for (auto& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string trim(std::string_view text)
{
    std::size_t a = 0;
    std::size_t b = text.size();
    while (a < b && std::isspace(static_cast<unsigned char>(text[a]))) {
        ++a;
    }
    while (b > a && std::isspace(static_cast<unsigned char>(text[b - 1]))) {
        --b;
    }
    return std::string(text.substr(a, b - a));
}

// Splits on white space, commas and parentheses; "a = b" and "a= b" become
// one token "a=b".
std::vector<std::string> tokens(std::string_view text)
{
    std::vector<std::string> raw;
    std::string current;
    auto flush = [&] {
        if (!current.empty()) {
            raw.push_back(current);
            current.clear();
        }
    };
    for (char c : text) {
        if (std::isspace(static_cast<unsigned char>(c)) || c == ',' || c == '(' || c == ')') {
            flush();
        } else if (c == '=') {
            flush();
            raw.emplace_back("=");
        } else {
            current += c;
        }
    }
    flush();
    std::vector<std::string> out;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == "=" && !out.empty() && i + 1 < raw.size()) {
            out.back() += "=" + raw[i + 1];
            ++i;
        } else if (raw[i] != "=") {
            out.push_back(raw[i]);
        }
    }
    return out;
}

std::string normalize_node(const std::string& node)
{
    auto n = lower(node);
    return n == "gnd" ? "0" : n;
}

bool split_key(const std::string& token, std::string& key, std::string& value)
{
    const auto eq = token.find('=');
    if (eq == std::string::npos) {
        return false;
    }
    key = lower(token.substr(0, eq));
    value = token.substr(eq + 1);
    return true;
}

std::optional<Waveform> parse_waveform(const std::vector<std::string>& t, std::size_t from, bool& external)
{
    Waveform w;
    external = false;
    std::size_t i = from;
    bool have_value = false;
    while (i < t.size()) {
        const auto word = upper(t[i]);
        if (word == "EXTERNAL") {
            external = true;
            ++i;
        } else if (word == "DC") {
            if (i + 1 < t.size()) {
                if (auto v = parse_number(t[i + 1])) {
                    w.kind = Waveform::Kind::dc;
                    w.p = {*v};
                    have_value = true;
                    i += 2;
                    continue;
                }
            }
            ++i;
        } else if (word == "AC") {
            i += 2; // AC magnitude, ignored in a transient
            if (i < t.size() && parse_number(t[i])) {
                ++i;
            }
        } else if (word == "PULSE" || word == "SIN" || word == "PWL") {
            std::vector<double> values;
            std::size_t j = i + 1;
            while (j < t.size()) {
                auto v = parse_number(t[j]);
                if (!v) {
                    break;
                }
                values.push_back(*v);
                ++j;
            }
            if (word == "PULSE") {
                w.kind = Waveform::Kind::pulse;
            } else if (word == "SIN") {
                w.kind = Waveform::Kind::sin;
            } else {
                w.kind = Waveform::Kind::pwl;
                if (values.size() % 2 != 0 || values.empty()) {
                    return std::nullopt;
                }
            }
            w.p = values;
            have_value = true;
            i = j;
        } else if (auto v = parse_number(t[i]); v && !have_value) {
            w.kind = Waveform::Kind::dc;
            w.p = {*v};
            have_value = true;
            ++i;
        } else {
            return std::nullopt;
        }
    }
    return w;
}

} // namespace

std::string lower(std::string_view text)
{
    std::string out(text);
    for (auto& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

double DeckModel::get(const std::string& key, double fallback) const
{
    const auto it = params.find(key);
    return it == params.end() ? fallback : it->second;
}

const DeckElement* Deck::find(std::string_view name) const
{
    const auto key = lower(name);
    for (const auto& e : elements) {
        if (lower(e.name) == key) {
            return &e;
        }
    }
    return nullptr;
}

std::optional<double> parse_number(std::string_view text)
{
    const std::string s(trim(text));
    if (s.empty()) {
        return std::nullopt;
    }
    const char* begin = s.c_str();
    char* end = nullptr;
    const double base = std::strtod(begin, &end);
    if (end == begin) {
        return std::nullopt;
    }
    std::string rest = lower(std::string_view(end));
    double scale = 1.0;
    if (rest.rfind("meg", 0) == 0) {
        scale = 1e6;
    } else if (rest.rfind("mil", 0) == 0) {
        scale = 25.4e-6;
    } else if (!rest.empty()) {
        switch (rest[0]) {
        case 'f': scale = 1e-15; break;
        case 'p': scale = 1e-12; break;
        case 'n': scale = 1e-9; break;
        case 'u': scale = 1e-6; break;
        case 'm': scale = 1e-3; break;
        case 'k': scale = 1e3; break;
        case 'g': scale = 1e9; break;
        case 't': scale = 1e12; break;
        default:
            if (!std::isalpha(static_cast<unsigned char>(rest[0]))) {
                return std::nullopt;
            }
            break; // a unit such as "V" or "Ohm"
        }
    }
    for (char c : rest) {
        if (!std::isalpha(static_cast<unsigned char>(c))) {
            return std::nullopt;
        }
    }
    return base * scale;
}

Deck read_deck(const std::vector<std::string>& input)
{
    Deck deck;
    // Join continuation lines, drop comments, remember line numbers.
    std::vector<std::pair<int, std::string>> lines;
    bool in_control = false;
    for (std::size_t i = 0; i < input.size(); ++i) {
        std::string line = input[i];
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (i == 0) {
            deck.title = line;
            continue;
        }
        const auto t = trim(line);
        if (t.empty() || t[0] == '*') {
            continue;
        }
        const auto head = lower(t.substr(0, std::min<std::size_t>(t.size(), 8)));
        if (head.rfind(".control", 0) == 0) {
            in_control = true;
            continue;
        }
        if (head.rfind(".endc", 0) == 0) {
            in_control = false;
            continue;
        }
        if (in_control) {
            continue;
        }
        if (t[0] == '+' && !lines.empty()) {
            lines.back().second += " " + t.substr(1);
            continue;
        }
        // Inline comments: "$ " and ";" as ngspice accepts them.
        std::string body = t;
        if (const auto p = body.find(" $ "); p != std::string::npos) {
            body = body.substr(0, p);
        }
        lines.emplace_back(static_cast<int>(i + 1), body);
    }

    for (const auto& [number, text] : lines) {
        auto fail = [&, n = number](const std::string& why) {
            deck.errors.push_back("line " + std::to_string(n) + ": " + why);
        };
        if (text[0] == '.') {
            auto t = tokens(text);
            const auto card = lower(t[0]);
            if (card == ".end") {
                break;
            }
            if (card == ".model" && t.size() >= 3) {
                DeckModel m;
                m.name = lower(t[1]);
                m.type = upper(t[2]);
                for (std::size_t k = 3; k < t.size(); ++k) {
                    std::string key;
                    std::string value;
                    if (split_key(t[k], key, value)) {
                        if (auto v = parse_number(value)) {
                            m.params[key] = *v;
                        }
                    }
                }
                deck.models[m.name] = m;
            } else if (card == ".tran") {
                std::vector<double> values;
                for (std::size_t k = 1; k < t.size(); ++k) {
                    if (lower(t[k]) == "uic") {
                        deck.uic = true;
                    } else if (auto v = parse_number(t[k])) {
                        values.push_back(*v);
                    }
                }
                if (values.size() >= 2) {
                    deck.tran_step = values[0];
                    deck.tran_stop = values[1];
                }
                if (values.size() >= 4) {
                    deck.tran_max_step = values[3];
                }
            } else if (card == ".options" || card == ".option") {
                for (std::size_t k = 1; k < t.size(); ++k) {
                    std::string key;
                    std::string value;
                    if (split_key(t[k], key, value)) {
                        if (key == "method") {
                            deck.method = lower(value);
                        } else if (auto v = parse_number(value)) {
                            deck.options[key] = *v;
                        }
                    }
                }
            } else if (card == ".ic") {
                // ".ic v(node)=value": the tokenizer gives "v" "node=value".
                for (std::size_t k = 1; k + 1 < t.size(); ++k) {
                    if (lower(t[k]) == "v") {
                        std::string key;
                        std::string value;
                        if (split_key(t[k + 1], key, value)) {
                            if (auto v = parse_number(value)) {
                                deck.node_ic[normalize_node(key)] = *v;
                            }
                        }
                        ++k;
                    }
                }
            }
            continue;
        }

        DeckElement e;
        e.line = number;
        e.type = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
        if (e.type == 'B') {
            // B name n+ n- V=expr | I=expr: the expression keeps its own syntax.
            std::size_t pos = 0;
            std::vector<std::string> head;
            while (head.size() < 3 && pos < text.size()) {
                while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) {
                    ++pos;
                }
                const auto start = pos;
                while (pos < text.size() && !std::isspace(static_cast<unsigned char>(text[pos]))) {
                    ++pos;
                }
                if (pos > start) {
                    head.push_back(text.substr(start, pos - start));
                }
            }
            const auto rest = trim(std::string_view(text).substr(std::min(pos, text.size())));
            if (head.size() < 3 || rest.size() < 2) {
                fail("behavioral source without nodes or expression");
                continue;
            }
            e.name = head[0];
            e.nodes = {normalize_node(head[1]), normalize_node(head[2])};
            const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(rest[0])));
            auto eq = rest.find('=');
            if ((kind != 'V' && kind != 'I') || eq == std::string::npos || trim(rest.substr(1, eq - 1)).size() != 0) {
                fail("behavioral source needs V= or I=");
                continue;
            }
            e.voltage = kind == 'V';
            e.expression = trim(rest.substr(eq + 1));
            deck.elements.push_back(e);
            continue;
        }

        auto t = tokens(text);
        e.name = t[0];
        auto need = [&](std::size_t count) {
            if (t.size() < count) {
                fail("too few fields for " + e.name);
                return false;
            }
            return true;
        };
        auto value_at = [&](std::size_t k) -> std::optional<double> {
            if (k >= t.size()) {
                return std::nullopt;
            }
            return parse_number(t[k]);
        };
        auto keyed = [&](std::size_t from) {
            for (std::size_t k = from; k < t.size(); ++k) {
                std::string key;
                std::string value;
                if (split_key(t[k], key, value) && key == "ic") {
                    e.ic = parse_number(value);
                }
            }
        };
        switch (e.type) {
        case 'R':
        case 'C':
        case 'L': {
            if (!need(4)) {
                continue;
            }
            e.nodes = {normalize_node(t[1]), normalize_node(t[2])};
            auto v = value_at(3);
            if (!v) {
                std::string key;
                std::string value;
                if (split_key(t[3], key, value) && (key == "r" || key == "c" || key == "l")) {
                    v = parse_number(value);
                }
            }
            if (!v) {
                fail("no value for " + e.name);
                continue;
            }
            e.value = *v;
            keyed(4);
            break;
        }
        case 'K': {
            if (!need(4)) {
                continue;
            }
            e.nodes = {lower(t[1]), lower(t[2])}; // the two inductors
            auto v = value_at(3);
            if (!v) {
                fail("no coupling for " + e.name);
                continue;
            }
            e.value = *v;
            break;
        }
        case 'V':
        case 'I': {
            if (!need(3)) {
                continue;
            }
            e.nodes = {normalize_node(t[1]), normalize_node(t[2])};
            bool external = false;
            auto w = parse_waveform(t, 3, external);
            if (!w) {
                fail("source " + e.name + ": unsupported waveform");
                continue;
            }
            e.wave = *w;
            e.external = external;
            break;
        }
        case 'E':
        case 'G': {
            if (!need(4)) {
                continue;
            }
            e.nodes = {normalize_node(t[1]), normalize_node(t[2])};
            if (t.size() >= 6 && value_at(5)) {
                e.nodes.push_back(normalize_node(t[3]));
                e.nodes.push_back(normalize_node(t[4]));
                e.value = *value_at(5);
            } else {
                e.expression = text; // VALUE=, POLY, TABLE: refused by the circuit
            }
            break;
        }
        case 'F':
        case 'H': {
            if (!need(5)) {
                continue;
            }
            e.nodes = {normalize_node(t[1]), normalize_node(t[2])};
            e.control = lower(t[3]);
            auto v = value_at(4);
            if (!v) {
                e.expression = text;
            } else {
                e.value = *v;
            }
            break;
        }
        case 'S':
        case 'W': {
            const std::size_t control_nodes = e.type == 'S' ? 2 : 0;
            if (!need(4 + control_nodes)) {
                continue;
            }
            e.nodes = {normalize_node(t[1]), normalize_node(t[2])};
            std::size_t k = 3;
            if (e.type == 'S') {
                e.nodes.push_back(normalize_node(t[3]));
                e.nodes.push_back(normalize_node(t[4]));
                k = 5;
            } else {
                e.control = lower(t[3]);
                k = 4;
            }
            e.model = lower(t[k]);
            for (std::size_t j = k + 1; j < t.size(); ++j) {
                if (upper(t[j]) == "ON") {
                    e.initially_on = true;
                }
            }
            break;
        }
        case 'D': {
            if (!need(4)) {
                continue;
            }
            e.nodes = {normalize_node(t[1]), normalize_node(t[2])};
            e.model = lower(t[3]);
            if (auto a = value_at(4)) {
                e.area = *a;
            }
            keyed(4);
            break;
        }
        default:
            // Q, M, J, X, A and anything else: kept with its tokens as nodes so
            // the circuit can name it in the list of what is not supported.
            for (std::size_t k = 1; k < t.size(); ++k) {
                e.nodes.push_back(lower(t[k]));
            }
            break;
        }
        deck.elements.push_back(std::move(e));
    }
    return deck;
}

Deck read_deck_file(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        Deck deck;
        deck.errors.push_back("cannot read " + path);
        return deck;
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        lines.push_back(line);
    }
    return read_deck(lines);
}

} // namespace simnodus::analog
