// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "devices/logic.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <type_traits>
#include <utility>

namespace simnodus::devices {

bool same_output(const Output& a, const Output& b)
{
    return a.driven == b.driven && a.high == b.high && a.open_drain == b.open_drain && a.pull_up == b.pull_up
        && a.strength == b.strength;
}

LogicDevice::LogicDevice(std::vector<std::string> pins, std::vector<bool> reads, std::vector<bool> drives,
    std::uint64_t delay_ns)
    : names_(std::move(pins)),
      reads_(std::move(reads)),
      drives_(std::move(drives)),
      levels_(names_.size(), false),
      codes_(names_.size(), 0),
      outputs_(names_.size()),
      pending_(names_.size()),
      delay_ns_(delay_ns)
{
    // As the SPICE models start (UIC: their delay capacitors empty), every
    // output starts driving low (a bidirectional one released); the inputs at
    // the start then ask for their values one delay later.
    for (std::size_t i = 0; i < names_.size(); ++i) {
        if (drives_[i] && !reads_[i]) {
            outputs_[i] = push_pull(false);
        }
    }
}

void LogicDevice::set_input(std::size_t pin, bool level, std::uint64_t time_ns)
{
    if (pin >= levels_.size() || !reads_[pin] || levels_[pin] == level) {
        return;
    }
    levels_[pin] = level;
    changed(pin, level, time_ns);
    levels();
    schedule(time_ns);
}

void LogicDevice::set_inputs(const std::vector<std::pair<std::size_t, bool>>& changes, std::uint64_t time_ns)
{
    std::vector<std::pair<std::size_t, bool>> applied;
    for (const auto& [pin, level] : changes) {
        if (pin < levels_.size() && reads_[pin] && levels_[pin] != level) {
            levels_[pin] = level;
            applied.emplace_back(pin, level);
        }
    }
    if (applied.empty()) {
        return;
    }
    for (const auto& [pin, level] : applied) {
        changed(pin, level, time_ns);
    }
    levels();
    schedule(time_ns);
}

void LogicDevice::initial_input(std::size_t pin, bool level)
{
    if (pin < levels_.size() && reads_[pin]) {
        levels_[pin] = level;
        levels();
        schedule(0);
    }
}

void LogicDevice::set_code(std::size_t pin, std::uint32_t code, std::uint64_t time_ns)
{
    if (pin >= codes_.size() || !reads_[pin] || codes_[pin] == code) {
        return;
    }
    codes_[pin] = code;
    levels_[pin] = code != 0;
    changed(pin, code != 0, time_ns);
    levels();
    schedule(time_ns);
}

void LogicDevice::initial_code(std::size_t pin, std::uint32_t code)
{
    if (pin < codes_.size() && reads_[pin]) {
        codes_[pin] = code;
        levels_[pin] = code != 0;
        levels();
        schedule(0);
    }
}

void LogicDevice::initial_levels(const std::vector<bool>& start_levels, const std::vector<std::uint32_t>& start_codes)
{
    for (std::size_t i = 0; i < levels_.size(); ++i) {
        if (reads_[i]) {
            codes_[i] = i < start_codes.size() ? start_codes[i] : 0;
            levels_[i] = i < start_levels.size() ? start_levels[i] : codes_[i] != 0;
        }
    }
    levels();
    schedule(0);
}

Output LogicDevice::output(std::size_t pin) const
{
    return pin < outputs_.size() ? outputs_[pin] : Output{};
}

std::uint64_t LogicDevice::next_event_ns() const
{
    std::uint64_t next = no_event;
    for (const auto& p : pending_) {
        if (p) {
            next = std::min(next, p->at);
        }
    }
    return next;
}

void LogicDevice::advance(std::uint64_t time_ns)
{
    for (std::size_t i = 0; i < pending_.size(); ++i) {
        if (pending_[i] && pending_[i]->at <= time_ns) {
            outputs_[i] = pending_[i]->output;
            pending_[i].reset();
        }
    }
}

void LogicDevice::start(std::size_t pin, const Output& output)
{
    outputs_[pin] = output;
}

void LogicDevice::schedule(std::uint64_t time_ns)
{
    std::vector<Output> wanted(outputs_);
    evaluate(wanted);
    for (std::size_t i = 0; i < outputs_.size(); ++i) {
        if (!drives_[i]) {
            continue;
        }
        if (same_output(wanted[i], outputs_[i])) {
            pending_[i].reset(); // inertial: asked back before it changed
        } else if (!pending_[i] || !same_output(pending_[i]->output, wanted[i])) {
            pending_[i] = Pending{wanted[i], time_ns + delay_of(i)};
        }
    }
}

namespace {

constexpr std::size_t none = static_cast<std::size_t>(-1);

// A kind whose pins are found by name; the factory reports the missing ones.
class Kind : public LogicDevice {
public:
    using LogicDevice::LogicDevice;
    const std::string& missing() const { return missing_; }

protected:
    std::size_t find(const std::string& name) const
    {
        for (std::size_t i = 0; i < pin_count(); ++i) {
            if (pin_name(i) == name) {
                return i;
            }
        }
        return none;
    }
    std::size_t need_in(const std::string& name) { return need(name, true); }
    std::size_t need_out(const std::string& name) { return need(name, false); }
    // Pins name0, name1, ... while they exist (a converter's data pins).
    std::vector<std::size_t> numbered(const std::string& name, bool input)
    {
        std::vector<std::size_t> found;
        for (std::size_t k = 0; find(name + std::to_string(k)) != none; ++k) {
            found.push_back(need(name + std::to_string(k), input));
        }
        if (found.empty()) {
            note(name + "0");
        }
        return found;
    }

private:
    std::size_t need(const std::string& name, bool input)
    {
        const std::size_t i = find(name);
        if (i == none) {
            note(name);
            return 0;
        }
        if (input ? !reads(i) : !drives(i)) {
            note(name + (input ? " (an input)" : " (an output)"));
        }
        return i;
    }
    void note(const std::string& what) { missing_ += (missing_.empty() ? "" : ", ") + what; }

    std::string missing_;
};

// Units of `arity` inputs and their output, in the pins' order: A B Y A B Y ...
class Gates final : public LogicDevice {
public:
    enum class Function { and_, or_, nand, nor, xor_, xnor, not_, buffer };
    Gates(Function f, std::size_t arity, std::vector<std::string> pins, std::vector<bool> reads,
        std::vector<bool> drives, std::uint64_t delay_ns)
        : LogicDevice(std::move(pins), std::move(reads), std::move(drives), delay_ns), f_(f), arity_(arity)
    {
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        for (std::size_t base = 0; base + arity_ < pin_count(); base += arity_ + 1) {
            std::size_t ones = 0;
            for (std::size_t k = 0; k < arity_; ++k) {
                ones += in(base + k) ? 1 : 0;
            }
            bool y = false;
            switch (f_) {
            case Function::and_: y = ones == arity_; break;
            case Function::or_: y = ones > 0; break;
            case Function::nand: y = ones != arity_; break;
            case Function::nor: y = ones == 0; break;
            case Function::xor_: y = ones % 2 == 1; break;
            case Function::xnor: y = ones % 2 == 0; break;
            case Function::not_: y = ones == 0; break;
            case Function::buffer: y = ones == 1; break;
            }
            out[base + arity_] = push_pull(y);
        }
    }

private:
    Function f_;
    std::size_t arity_;
};

// --- one-bit storage (resources/library/storage, ADR 0099) --------------------

// Q and QN from one stored bit.
class OneBit : public Kind {
public:
    template <typename... A>
    explicit OneBit(A&&... a) : Kind(std::forward<A>(a)...)
    {
        q_ = need_out("Q");
        qn_ = need_out("QN");
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        out[q_] = push_pull(s_);
        out[qn_] = push_pull(!s_);
    }
    bool s_ = false;

private:
    std::size_t q_ = 0;
    std::size_t qn_ = 0;
};

// Transparent while EN is high; holds while it is low.
class DLatch final : public OneBit {
public:
    template <typename... A>
    explicit DLatch(A&&... a) : OneBit(std::forward<A>(a)...)
    {
        d_ = need_in("D");
        en_ = need_in("EN");
    }

protected:
    void levels() override
    {
        if (in(en_)) {
            s_ = in(d_);
        }
    }

private:
    std::size_t d_ = 0;
    std::size_t en_ = 0;
};

// S sets, R resets; R wins when both are high.
class SrLatch final : public OneBit {
public:
    template <typename... A>
    explicit SrLatch(A&&... a) : OneBit(std::forward<A>(a)...)
    {
        s_pin_ = need_in("S");
        r_pin_ = need_in("R");
    }

protected:
    void levels() override
    {
        if (in(r_pin_)) {
            s_ = false;
        } else if (in(s_pin_)) {
            s_ = true;
        }
    }

private:
    std::size_t s_pin_ = 0;
    std::size_t r_pin_ = 0;
};

// Edge-triggered: D, JK or T at the rising edge of CLK.
class FlipFlop final : public OneBit {
public:
    enum class Type { d, jk, t };
    template <typename... A>
    explicit FlipFlop(Type type, A&&... a) : OneBit(std::forward<A>(a)...), type_(type)
    {
        clk_ = need_in("CLK");
        if (type == Type::d) {
            a_ = need_in("D");
        } else if (type == Type::jk) {
            a_ = need_in("J");
            b_ = need_in("K");
        } else {
            a_ = need_in("T");
        }
    }

protected:
    void changed(std::size_t pin, bool level, std::uint64_t) override
    {
        if (pin != clk_ || !level) {
            return;
        }
        switch (type_) {
        case Type::d: s_ = in(a_); break;
        case Type::jk: s_ = (in(a_) && !s_) || (!in(b_) && s_); break;
        case Type::t: s_ = s_ != in(a_); break;
        }
    }

private:
    Type type_;
    std::size_t clk_ = 0;
    std::size_t a_ = 0;
    std::size_t b_ = 0;
};

// Four bits Q0..Q3: a binary or decade counter or a shift register (Q0
// takes D), at the rising edge of CLK; a high CLR clears it at once.
class Register4 final : public Kind {
public:
    enum class Type { binary, decade, shift };
    template <typename... A>
    explicit Register4(Type type, A&&... a) : Kind(std::forward<A>(a)...), type_(type)
    {
        clk_ = need_in("CLK");
        clr_ = need_in("CLR");
        if (type == Type::shift) {
            d_ = need_in("D");
        }
        for (std::size_t k = 0; k < 4; ++k) {
            q_[k] = need_out("Q" + std::to_string(k));
        }
    }

protected:
    void changed(std::size_t pin, bool level, std::uint64_t) override
    {
        if (pin != clk_ || !level || in(clr_)) {
            return;
        }
        switch (type_) {
        case Type::binary: c_ = (c_ + 1) & 15; break;
        // From 9 (1001), or any code with bits 0 and 3, the SPICE model goes to 0.
        case Type::decade: c_ = (c_ & 9) == 9 ? 0 : (c_ + 1) & 15; break;
        case Type::shift: c_ = ((c_ << 1) | (in(d_) ? 1u : 0u)) & 15; break;
        }
    }
    void levels() override
    {
        if (in(clr_)) {
            c_ = 0;
        }
    }
    void evaluate(std::vector<Output>& out) const override
    {
        for (std::size_t k = 0; k < 4; ++k) {
            out[q_[k]] = push_pull(((c_ >> k) & 1) != 0);
        }
    }

private:
    Type type_;
    std::size_t clk_ = 0;
    std::size_t clr_ = 0;
    std::size_t d_ = 0;
    std::array<std::size_t, 4> q_{};
    unsigned c_ = 0;
};

// --- logic chips (resources/library/logic_chips, SN-222) ---------------------

// 74HC74: two D flip-flops with active-low preset and clear, which act at
// once and block the clock. Both low: Q and QN at half the supply, as the
// SPICE model's master settles between them (the chip drives both high).
class DualDff final : public Kind {
public:
    template <typename... A>
    explicit DualDff(A&&... a) : Kind(std::forward<A>(a)...)
    {
        for (std::size_t f = 0; f < 2; ++f) {
            const std::string n = std::to_string(f + 1);
            u_[f] = {need_in(n + "CLRN"), need_in(n + "D"), need_in(n + "CLK"), need_in(n + "PREN"), need_out(n + "Q"),
                need_out(n + "QN"), false};
        }
    }

protected:
    void changed(std::size_t pin, bool level, std::uint64_t) override
    {
        for (auto& u : u_) {
            if (pin == u.clk && level && in(u.pren) && in(u.clrn)) {
                u.s = in(u.d);
            }
        }
    }
    void levels() override
    {
        for (auto& u : u_) {
            if (!in(u.pren) && in(u.clrn)) {
                u.s = true;
            } else if (in(u.pren) && !in(u.clrn)) {
                u.s = false;
            }
        }
    }
    void evaluate(std::vector<Output>& out) const override
    {
        for (const auto& u : u_) {
            if (!in(u.pren) && !in(u.clrn)) {
                out[u.q] = push_pull(true, 0.5);
                out[u.qn] = push_pull(true, 0.5);
            } else {
                out[u.q] = push_pull(u.s);
                out[u.qn] = push_pull(!u.s);
            }
        }
    }

private:
    struct Unit {
        std::size_t clrn, d, clk, pren, q, qn;
        bool s;
    };
    std::array<Unit, 2> u_{};
};

// 74HC138: with E1 and E2 low and E3 high, Y(A2 A1 A0) goes low.
class Decoder138 final : public Kind {
public:
    template <typename... A>
    explicit Decoder138(A&&... a) : Kind(std::forward<A>(a)...)
    {
        for (std::size_t b = 0; b < 3; ++b) {
            a_[b] = need_in("A" + std::to_string(b));
        }
        e1_ = need_in("E1N");
        e2_ = need_in("E2N");
        e3_ = need_in("E3");
        for (std::size_t n = 0; n < 8; ++n) {
            y_[n] = need_out("Y" + std::to_string(n) + "N");
        }
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        const bool enabled = !in(e1_) && !in(e2_) && in(e3_);
        std::size_t select = 0;
        for (std::size_t b = 0; b < 3; ++b) {
            select |= in(a_[b]) ? std::size_t{1} << b : 0;
        }
        for (std::size_t n = 0; n < 8; ++n) {
            out[y_[n]] = push_pull(!(enabled && select == n));
        }
    }

private:
    std::array<std::size_t, 3> a_{};
    std::size_t e1_ = 0;
    std::size_t e2_ = 0;
    std::size_t e3_ = 0;
    std::array<std::size_t, 8> y_{};
};

// 74HC157: with EN low each Y follows I0 while S is low, I1 while high; EN high: Y low.
class Mux157 final : public Kind {
public:
    template <typename... A>
    explicit Mux157(A&&... a) : Kind(std::forward<A>(a)...)
    {
        s_ = need_in("S");
        en_ = need_in("EN");
        for (std::size_t g = 0; g < 4; ++g) {
            const std::string n = std::to_string(g + 1);
            i0_[g] = need_in(n + "I0");
            i1_[g] = need_in(n + "I1");
            y_[g] = need_out(n + "Y");
        }
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        for (std::size_t g = 0; g < 4; ++g) {
            out[y_[g]] = push_pull(!in(en_) && (in(s_) ? in(i1_[g]) : in(i0_[g])));
        }
    }

private:
    std::size_t s_ = 0;
    std::size_t en_ = 0;
    std::array<std::size_t, 4> i0_{};
    std::array<std::size_t, 4> i1_{};
    std::array<std::size_t, 4> y_{};
};

// 74HC245: with OE low, DIR high drives B from A and DIR low A from B; OE
// high releases both sides. The enable acts after the delay, as the data
// (the SPICE model switches it at once: within the delay's few ns).
class Transceiver245 final : public Kind {
public:
    template <typename... A>
    explicit Transceiver245(A&&... a) : Kind(std::forward<A>(a)...)
    {
        dir_ = need_in("DIR");
        oen_ = need_in("OEN");
        for (std::size_t i = 0; i < 8; ++i) {
            const std::string n = std::to_string(i + 1);
            a_[i] = need_out("A" + n);
            b_[i] = need_out("B" + n);
        }
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        const bool a_to_b = !in(oen_) && in(dir_);
        const bool b_to_a = !in(oen_) && !in(dir_);
        for (std::size_t i = 0; i < 8; ++i) {
            out[b_[i]] = a_to_b ? push_pull(in(a_[i])) : Output{};
            out[a_[i]] = b_to_a ? push_pull(in(b_[i])) : Output{};
        }
    }

private:
    std::size_t dir_ = 0;
    std::size_t oen_ = 0;
    std::array<std::size_t, 8> a_{};
    std::array<std::size_t, 8> b_{};
};

// --- 7-segment decoders (resources/library/display, SN-202) ------------------

// Segments a..g (bit 0 = a) of 0-9 as the 4511 and 7447 draw them, the
// 7447's symbols for 10-15, and the hexadecimal digits of the generic decoders.
constexpr std::array<std::uint8_t, 16> chip_digits = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7c, 0x07, 0x7f, 0x67, 0, 0,
    0, 0, 0, 0};
constexpr std::array<std::uint8_t, 16> ttl_digits = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7c, 0x07, 0x7f, 0x67, 0x58,
    0x4c, 0x62, 0x69, 0x78, 0x00};
constexpr std::array<std::uint8_t, 16> hex_digits = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f, 0x77,
    0x7c, 0x39, 0x5e, 0x79, 0x71};

class SevenSegment : public Kind {
public:
    template <typename... A>
    explicit SevenSegment(A&&... a) : Kind(std::forward<A>(a)...)
    {
        for (std::size_t b = 0; b < 4; ++b) {
            bit_[b] = need_in(std::string(1, static_cast<char>('A' + b)));
        }
        for (std::size_t s = 0; s < 7; ++s) {
            seg_[s] = need_out(std::string(1, static_cast<char>('a' + s)));
        }
    }

protected:
    unsigned input_code() const
    {
        unsigned c = 0;
        for (std::size_t b = 0; b < 4; ++b) {
            c |= in(bit_[b]) ? 1u << b : 0u;
        }
        return c;
    }
    std::size_t segment(std::size_t s) const { return seg_[s]; }

private:
    std::array<std::size_t, 4> bit_{};
    std::array<std::size_t, 7> seg_{};
};

// 4511: LE low lets the code through, high holds it; LT low lights every
// segment, BI low blanks them; codes 10-15 blank; outputs high = on.
class Decoder4511 final : public SevenSegment {
public:
    template <typename... A>
    explicit Decoder4511(A&&... a) : SevenSegment(std::forward<A>(a)...)
    {
        lt_ = need_in("LT");
        bi_ = need_in("BI");
        le_ = need_in("LE");
    }

protected:
    void levels() override
    {
        if (!in(le_)) {
            latch_ = input_code();
        }
    }
    void evaluate(std::vector<Output>& out) const override
    {
        for (std::size_t s = 0; s < 7; ++s) {
            const bool lit = !in(lt_) || (in(bi_) && ((chip_digits[latch_] >> s) & 1) != 0);
            out[segment(s)] = push_pull(lit);
        }
    }

private:
    std::size_t lt_ = 0;
    std::size_t bi_ = 0;
    std::size_t le_ = 0;
    unsigned latch_ = 0;
};

// 7447: open-collector outputs that sink while the segment is on; LT low
// lights every segment, BI/RBO low blanks them; RBI low with a zero (and LT
// high) blanks it by pulling BI/RBO low through the internal output "rbo",
// at once (the SPICE model has no delay there).
class Decoder7447 final : public SevenSegment {
public:
    template <typename... A>
    explicit Decoder7447(A&&... a) : SevenSegment(std::forward<A>(a)...)
    {
        lt_ = need_in("LT");
        rbi_ = need_in("RBI");
        bi_ = need_in("BI/RBO");
        rbo_ = need_out("rbo");
        for (std::size_t s = 0; s < 7; ++s) {
            start(segment(s), Output{});
        }
        start(rbo_, Output{});
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        const unsigned c = input_code();
        out[rbo_] = !in(rbi_) && in(lt_) && c == 0 ? open_drain_low() : Output{};
        for (std::size_t s = 0; s < 7; ++s) {
            const bool on = in(bi_) && (!in(lt_) || ((ttl_digits[c] >> s) & 1) != 0);
            out[segment(s)] = on ? open_drain_low() : Output{};
        }
    }
    std::uint64_t delay_of(std::size_t pin) const override { return pin == rbo_ ? 0 : LogicDevice::delay_of(pin); }

private:
    std::size_t lt_ = 0;
    std::size_t rbi_ = 0;
    std::size_t bi_ = 0;
    std::size_t rbo_ = 0;
};

// Generic hex decoders: push-pull, high = on (common cathode) or low = on (common anode).
class DecoderHex final : public SevenSegment {
public:
    template <typename... A>
    explicit DecoderHex(bool common_anode, A&&... a) : SevenSegment(std::forward<A>(a)...), anode_(common_anode)
    {
        for (std::size_t s = 0; s < 7; ++s) {
            start(segment(s), push_pull(anode_)); // off, as the model's empty delay capacitor
        }
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        const unsigned c = input_code();
        for (std::size_t s = 0; s < 7; ++s) {
            const bool lit = ((hex_digits[c] >> s) & 1) != 0;
            out[segment(s)] = push_pull(lit != anode_);
        }
    }

private:
    bool anode_;
};

// --- 555 and converters ---------------------------------------------------------

// 555 (resources/library/ics, SN-213): with the supply above 3 V, RESET
// below 0.7 V clears the flip-flop, else TRIG below CTRL/2 sets it, else THR
// above CTRL clears it; OUT follows it (the event model's lines also switch
// DIS by it). Below 3 V of supply it keeps its state.
class Timer555 final : public Kind {
public:
    template <typename... A>
    explicit Timer555(A&&... a) : Kind(std::forward<A>(a)...)
    {
        trig_ = need_in("TRIG");
        thr_ = need_in("THR");
        reset_ = need_in("RESET");
        vcc_ = need_in("VCC");
        out_ = need_out("OUT");
    }

protected:
    void levels() override
    {
        if (!in(vcc_)) {
            return;
        }
        if (!in(reset_)) {
            s_ = false;
        } else if (!in(trig_)) {
            s_ = true;
        } else if (in(thr_)) {
            s_ = false;
        }
    }
    void evaluate(std::vector<Output>& out) const override { out[out_] = push_pull(s_); }

private:
    std::size_t trig_ = 0;
    std::size_t thr_ = 0;
    std::size_t reset_ = 0;
    std::size_t vcc_ = 0;
    std::size_t out_ = 0;
    bool s_ = false;
};

// A/D converter (SN-211): VIN read as a code (its steps of VREF, limited to
// 0..2^N-1) on D0 (LSB) .. D(N-1).
class Adc final : public Kind {
public:
    template <typename... A>
    explicit Adc(A&&... a) : Kind(std::forward<A>(a)...)
    {
        vin_ = need_in("VIN");
        d_ = numbered("D", false);
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        for (std::size_t k = 0; k < d_.size(); ++k) {
            out[d_[k]] = push_pull(((code(vin_) >> k) & 1) != 0);
        }
    }

private:
    std::size_t vin_ = 0;
    std::vector<std::size_t> d_;
};

// D/A converter (SN-211): OUT's state is code / 2^N, the fraction of VREF
// the event model's lines put out.
class Dac final : public Kind {
public:
    template <typename... A>
    explicit Dac(A&&... a) : Kind(std::forward<A>(a)...)
    {
        d_ = numbered("D", true);
        out_ = need_out("OUT");
    }

protected:
    void evaluate(std::vector<Output>& out) const override
    {
        unsigned c = 0;
        for (std::size_t k = 0; k < d_.size(); ++k) {
            c |= in(d_[k]) ? 1u << k : 0u;
        }
        out[out_] = c == 0 ? push_pull(false) : push_pull(true, c / static_cast<double>(1u << d_.size()));
    }

private:
    std::vector<std::size_t> d_;
    std::size_t out_ = 0;
};

} // namespace

std::unique_ptr<LogicDevice> make_logic_device(const std::string& kind, const std::vector<std::string>& pins,
    const std::vector<std::string>& outputs, const std::vector<std::string>& bidirectional,
    const std::map<std::string, std::string>& parameters, std::string& error)
{
    error.clear();
    std::vector<bool> reads(pins.size(), false);
    std::vector<bool> drives(pins.size(), false);
    for (std::size_t i = 0; i < pins.size(); ++i) {
        drives[i] = std::find(outputs.begin(), outputs.end(), pins[i]) != outputs.end();
        reads[i] = !drives[i] || std::find(bidirectional.begin(), bidirectional.end(), pins[i]) != bidirectional.end();
    }
    std::uint64_t delay_ns = 0;
    if (const auto it = parameters.find("@delay_ns"); it != parameters.end()) {
        delay_ns = std::strtoull(it->second.c_str(), nullptr, 10);
    }
    static const std::map<std::string, std::pair<Gates::Function, std::size_t>> gates = {
        {"and", {Gates::Function::and_, 2}}, {"or", {Gates::Function::or_, 2}},
        {"nand", {Gates::Function::nand, 2}}, {"nor", {Gates::Function::nor, 2}},
        {"xor", {Gates::Function::xor_, 2}}, {"xnor", {Gates::Function::xnor, 2}},
        {"not", {Gates::Function::not_, 1}}, {"buffer", {Gates::Function::buffer, 1}},
    };
    if (const auto g = gates.find(kind); g != gates.end()) {
        const std::size_t unit = g->second.second + 1;
        bool layout = !pins.empty() && pins.size() % unit == 0;
        for (std::size_t i = 0; layout && i < pins.size(); ++i) {
            layout = drives[i] == (i % unit == unit - 1) && reads[i] != drives[i];
        }
        if (!layout) {
            error = "logic kind " + kind + ": the pins are units of " + std::to_string(unit - 1)
                + " inputs and their output";
            return nullptr;
        }
        return std::make_unique<Gates>(g->second.first, g->second.second, pins, std::move(reads), std::move(drives),
            delay_ns);
    }
    std::unique_ptr<Kind> made;
    auto make = [&](auto tag, auto... extra) {
        using T = typename decltype(tag)::type;
        made = std::make_unique<T>(extra..., pins, reads, drives, delay_ns);
    };
    if (kind == "d_latch") {
        make(std::type_identity<DLatch>{});
    } else if (kind == "sr_latch") {
        make(std::type_identity<SrLatch>{});
    } else if (kind == "d_flipflop") {
        make(std::type_identity<FlipFlop>{}, FlipFlop::Type::d);
    } else if (kind == "jk_flipflop") {
        make(std::type_identity<FlipFlop>{}, FlipFlop::Type::jk);
    } else if (kind == "t_flipflop") {
        make(std::type_identity<FlipFlop>{}, FlipFlop::Type::t);
    } else if (kind == "counter4") {
        make(std::type_identity<Register4>{}, Register4::Type::binary);
    } else if (kind == "counter10") {
        make(std::type_identity<Register4>{}, Register4::Type::decade);
    } else if (kind == "shift4") {
        make(std::type_identity<Register4>{}, Register4::Type::shift);
    } else if (kind == "dual_d_flipflop") {
        make(std::type_identity<DualDff>{});
    } else if (kind == "decoder_3to8") {
        make(std::type_identity<Decoder138>{});
    } else if (kind == "mux_2to1") {
        make(std::type_identity<Mux157>{});
    } else if (kind == "bus_transceiver") {
        make(std::type_identity<Transceiver245>{});
    } else if (kind == "decoder_4511") {
        make(std::type_identity<Decoder4511>{});
    } else if (kind == "decoder_7447") {
        make(std::type_identity<Decoder7447>{});
    } else if (kind == "decoder_hex_cc") {
        make(std::type_identity<DecoderHex>{}, false);
    } else if (kind == "decoder_hex_ca") {
        make(std::type_identity<DecoderHex>{}, true);
    } else if (kind == "timer_555") {
        make(std::type_identity<Timer555>{});
    } else if (kind == "adc") {
        make(std::type_identity<Adc>{});
    } else if (kind == "dac") {
        make(std::type_identity<Dac>{});
    } else {
        return nullptr;
    }
    if (!made->missing().empty()) {
        error = "logic kind " + kind + " needs the pins " + made->missing();
        return nullptr;
    }
    return made;
}

} // namespace simnodus::devices
