// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Protocol decoders for the logic lanes (SN-286, SN-318): I2C, SPI, UART and
// 1-Wire frames read from the levels of digital signals, as a logic analyzer
// shows them over its lanes. The signals are what the lanes hold: a level at
// the start and the changes after it. A decoder that starts in the middle of
// a frame finds its place at the next start condition, chip select, idle line
// or 1-Wire reset.
#pragma once

#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace simnodus::sim {

struct LogicSignal {
    bool initial = false;                          // level before the first change
    std::vector<std::pair<double, bool>> changes; // seconds, new level; in time order
    // Since when `initial` holds (the start of the part read), when known: a
    // 1-Wire line low from there is a reset if it stays low long enough.
    double start = -std::numeric_limits<double>::infinity();
};

struct DecodedItem {
    enum class Kind {
        Start,   // I2C start or repeated start
        Stop,    // I2C stop
        Address, // I2C address byte with its direction and acknowledge
        Data,    // a byte or word
        Error,   // a UART framing or parity error
        Reset,   // a 1-Wire reset with the devices' presence pulse (not acknowledged: none)
    };
    double start = 0.0; // seconds
    double end = 0.0;
    Kind kind = Kind::Data;
    std::string text;         // "S", "50 W A", "3C A", "41 'A'", "9F/EF"
    unsigned value = 0;       // the byte or word (SPI: MOSI's); the 7-bit address
    unsigned second = 0;      // SPI: MISO's word
    bool acknowledged = true; // I2C bytes

    friend bool operator==(const DecodedItem&, const DecodedItem&) = default;
};

// Level of a signal at a time (the change at exactly that time counts).
bool level_at(const LogicSignal& signal, double time);

// I2C: start (S), repeated start (Sr), stop (P), the address byte ("50 W A":
// 7-bit address, direction, A or N) and data bytes ("3C A").
std::vector<DecodedItem> decode_i2c(const LogicSignal& scl, const LogicSignal& sda);

struct SpiOptions {
    int mode = 0;          // 0..3: CPOL in bit 1, CPHA in bit 0
    int bits = 8;          // per word, 1..32
    bool msb_first = true;
    bool use_select = false; // words start anew when the select line becomes active
    bool select_active_low = true;
    bool has_miso = true;
};
// SPI: one item per word, "9F/EF" (MOSI/MISO) or "9F" without MISO.
std::vector<DecodedItem> decode_spi(const LogicSignal& clock, const LogicSignal& mosi, const LogicSignal& miso,
    const LogicSignal& select, const SpiOptions& options);

struct UartOptions {
    double baud = 0.0; // 0: taken from the shortest pulse of the signal (uart_baud)
    int data_bits = 8; // 5..9
    char parity = 'N'; // 'N', 'E' or 'O'
    bool inverted = false; // idle low (an RS-232 line before its receiver)
};
// UART: one item per frame, "41 'A'" or "0A"; Error items for a missing stop
// bit ("frame error") or a wrong parity bit ("parity error").
std::vector<DecodedItem> decode_uart(const LogicSignal& line, const UartOptions& options);

// The standard rate nearest to the shortest pulse of the line; 0 without a pulse.
double uart_baud(const LogicSignal& line);

// 1-Wire at standard speed on a line that idles high: "Reset" for a reset and
// the devices' presence pulse ("Reset (no presence)" not acknowledged), then
// bytes, least significant bit first. The first byte after a reset is the ROM
// command, with its name ("CC Skip ROM"); the others are hex ("BE"). A slot
// whose line is still low 15 us after its falling edge is a 0: the read and
// write slots look alike on the wire, so a byte does not tell which side sent
// it. After Search ROM or Alarm Search, each of the next eight bytes holds the
// ROM bits the master chose (every third slot). Bits that a reset or a pause
// of more than 1 ms ends before they make a byte are shown as they came ("bit
// 0", "bits 101"): a master polling one bit at a time while a device
// converts. Nothing is read before the first reset, nor after an overdrive
// command until the next reset. A line low from `start` until at least 360 us
// later is a reset (a pin that starts low until the master's first reset ends).
std::vector<DecodedItem> decode_onewire(const LogicSignal& line);

} // namespace simnodus::sim
