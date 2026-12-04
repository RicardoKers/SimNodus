// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Logic of the parts' event models (experiment E-14, SN-321): gates,
// flip-flops, counters, decoders, converters and the 555 that SimNodus's event
// engine runs in step with the circuit. The session gives each input's level
// at its exact crossing time; an output changes `delay` after the input that
// asked for it, as an inertial delay: if the inputs ask for the old value
// again before then, the change does not happen (a pulse shorter than the
// delay does not pass, as the SPICE models' RC filters it). Each kind follows
// its part's SPICE model (tools/generate_*_parts.py), not a datasheet, where
// they differ; the comments say where. Qt-free.
#pragma once

#include "devices/device.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace simnodus::devices {

class LogicDevice : public Device {
public:
    // `reads`: the pins whose net the kind reads; `drives`: the pins it
    // drives (both for a bidirectional pin).
    LogicDevice(std::vector<std::string> pins, std::vector<bool> reads, std::vector<bool> drives,
        std::uint64_t delay_ns);

    void set_input(std::size_t pin, bool level, std::uint64_t time_ns) final;
    // Inputs that change at one instant, together: the part never sees a
    // combination between them (an SR latch's S and R released at once hold
    // its state instead of setting it).
    void set_inputs(const std::vector<std::pair<std::size_t, bool>>& changes, std::uint64_t time_ns);
    void initial_input(std::size_t pin, bool level) final;
    // An input read as a code (an A/D converter's: a step of its reference).
    void set_code(std::size_t pin, std::uint32_t code, std::uint64_t time_ns);
    void initial_code(std::size_t pin, std::uint32_t code);
    // Every read pin's level and code at the start, at once (initial_input
    // pin by pin passes through combinations that never were: a preset seen
    // low before the clear that is low with it); the outputs follow one delay
    // later, as the SPICE models' start (UIC) has them rise.
    void initial_levels(const std::vector<bool>& start_levels, const std::vector<std::uint32_t>& start_codes);
    Output output(std::size_t pin) const final;
    std::uint64_t next_event_ns() const final;
    void advance(std::uint64_t time_ns) final;

    bool reads(std::size_t pin) const { return pin < reads_.size() && reads_[pin]; }
    bool drives(std::size_t pin) const { return pin < drives_.size() && drives_[pin]; }

protected:
    bool in(std::size_t pin) const { return levels_[pin]; }
    std::uint32_t code(std::size_t pin) const { return codes_[pin]; }
    std::size_t pin_count() const { return levels_.size(); }
    const std::string& pin_name(std::size_t pin) const { return names_[pin]; }
    // The output's value at the start, where the model's is not a low drive.
    void start(std::size_t pin, const Output& output);
    // An input changed (not at the start): edge-triggered kinds update their state.
    virtual void changed(std::size_t pin, bool level, std::uint64_t time_ns)
    {
        (void)pin;
        (void)level;
        (void)time_ns;
    }
    // After any input change and at the start: level-sensitive state
    // (preset and clear, transparent latches, the 555's flip-flop).
    virtual void levels() {}
    // The outputs the present inputs and state ask for (entries of other pins are ignored).
    virtual void evaluate(std::vector<Output>& out) const = 0;
    // The delay of output `pin` (the model's RC; none where the model has none).
    virtual std::uint64_t delay_of(std::size_t pin) const
    {
        (void)pin;
        return delay_ns_;
    }

private:
    void schedule(std::uint64_t time_ns);

    std::vector<std::string> names_;
    std::vector<bool> reads_;
    std::vector<bool> drives_;
    std::vector<bool> levels_;
    std::vector<std::uint32_t> codes_;
    std::vector<Output> outputs_;
    struct Pending {
        Output output;
        std::uint64_t at = 0;
    };
    std::vector<std::optional<Pending>> pending_;
    std::uint64_t delay_ns_ = 0;
};

// The logic of kind `kind` with signal pins `pins`, of which `outputs` are
// outputs and `bidirectional` outputs are read as well; parameters
// "@delay_ns" (the inertial delay) and the part's own. nullptr: `error` says
// why, or is empty when `kind` is no logic kind.
std::unique_ptr<LogicDevice> make_logic_device(const std::string& kind, const std::vector<std::string>& pins,
    const std::vector<std::string>& outputs, const std::vector<std::string>& bidirectional,
    const std::map<std::string, std::string>& parameters, std::string& error);

// Outputs equal for the circuit (driven, level, kind of drive, strength).
bool same_output(const Output& a, const Output& b);

} // namespace simnodus::devices
