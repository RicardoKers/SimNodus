// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// Bounded acquisition buffer for one channel (SIM-02, AN-09). Analog samples
// are irregular in time (SPICE steps), so each sample keeps its timestamp.
// Writers and readers may be on different threads.
//
// The newest `capacity` samples are kept as they came. Once a plot asks for
// it (keep_envelope), the samples that fall out are not simply lost: for each
// bucket of time the ring keeps their lowest and highest value, in time
// order, back to a span before the newest sample, like the peak-detect mode
// of a digital oscilloscope. Only envelope_since returns that envelope; every
// other reader sees the full-resolution samples alone, so measurements, logic
// lanes, exports and the engine's transfers keep their meaning.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <limits>
#include <mutex>
#include <utility>
#include <vector>

namespace simnodus::sim {

struct Sample {
    double time = 0.0;
    double value = 0.0;
};

class SampleRing {
public:
    // The envelope's defaults: the analyzer's longest triggered view looks
    // 2.5 windows of 10 s back; 250 us buckets stay under half a pixel of
    // the plot from 50 ms/div on.
    static constexpr double envelope_bucket = 250e-6;
    static constexpr double envelope_span = 25.0;

    explicit SampleRing(std::size_t capacity) : data_(capacity == 0 ? 1 : capacity) {}

    void push(double time, double value)
    {
        std::lock_guard lock(mutex_);
        if (size_ == data_.size() && bucket_ > 0.0) {
            absorb(data_[head_]); // the oldest sample, about to be overwritten
        }
        data_[head_] = {time, value};
        head_ = (head_ + 1) % data_.size();
        if (size_ < data_.size()) {
            ++size_;
        } else {
            ++dropped_;
        }
        newest_ = time;
    }

    // From now on, keep the envelope of the samples that fall out. A ring
    // nobody plots never pays for it.
    void keep_envelope(double bucket = envelope_bucket, double span = envelope_span)
    {
        std::lock_guard lock(mutex_);
        if (bucket_ <= 0.0 && bucket > 0.0 && span > 0.0) {
            bucket_ = bucket;
            span_ = span;
        }
    }

    // Oldest first.
    std::vector<Sample> snapshot() const
    {
        std::lock_guard lock(mutex_);
        std::vector<Sample> result;
        result.reserve(size_);
        const std::size_t start = (head_ + data_.size() - size_) % data_.size();
        for (std::size_t i = 0; i < size_; ++i) {
            result.push_back(data_[(start + i) % data_.size()]);
        }
        return result;
    }

    // Samples with time >= `from`, oldest first (plus the one just before,
    // so that a plot can draw into the window's left edge). With `bucket`
    // (seconds), they are thinned for display: per bucket of time the first,
    // lowest, highest and last sample, in time order. Buckets are fixed in
    // absolute time (k * bucket), so a scrolling plot groups the same samples
    // in every frame and does not flicker.
    std::vector<Sample> since(double from, double bucket = 0.0) const
    {
        std::lock_guard lock(mutex_);
        std::vector<Sample> result;
        const std::size_t first = first_since(from);
        if (bucket <= 0.0) {
            result.reserve(size_ - first);
        }
        thin_into(result, [this](std::size_t i) { return at(i); }, first, size_, bucket);
        return result;
    }

    // For a plot: as since(), but a `from` older than the full-resolution
    // samples reaches into the envelope (see keep_envelope), which comes
    // first, thinned the same way.
    std::vector<Sample> envelope_since(double from, double bucket = 0.0) const
    {
        std::lock_guard lock(mutex_);
        std::vector<Sample> result;
        const std::size_t older = older_size();
        if (older > 0 && (size_ == 0 || from < at(0).time)) {
            std::size_t lo = 0;
            std::size_t hi = older;
            while (lo < hi) {
                const std::size_t mid = (lo + hi) / 2;
                if (older_at(mid).time < from) {
                    lo = mid + 1;
                } else {
                    hi = mid;
                }
            }
            thin_into(result, [this](std::size_t i) { return older_at(i); }, lo > 0 ? lo - 1 : 0, older, bucket);
            thin_into(result, [this](std::size_t i) { return at(i); }, 0, size_, bucket);
            return result;
        }
        thin_into(result, [this](std::size_t i) { return at(i); }, first_since(from), size_, bucket);
        return result;
    }

    // Level changes of the samples with time >= `from` against `threshold`
    // (time, new level), and the level at the first of them; nothing is copied.
    std::vector<std::pair<double, bool>> transitions(double from, double threshold, bool& initial) const
    {
        std::lock_guard lock(mutex_);
        std::vector<std::pair<double, bool>> changes;
        initial = false;
        if (size_ == 0) {
            return changes;
        }
        const std::size_t first = first_since(from);
        bool level = at(first).value > threshold;
        initial = level;
        for (std::size_t i = first + 1; i < size_; ++i) {
            const Sample& s = at(i);
            const bool now = s.value > threshold;
            if (now != level) {
                changes.emplace_back(s.time, now);
                level = now;
            }
        }
        return changes;
    }

    // Samples pushed since the first `count` pushes (oldest first; overwritten ones
    // are skipped); `count` becomes the number of pushes so far. The engine
    // process sends a ring's new samples this way (SN-151).
    std::vector<Sample> take_new(std::size_t& count) const
    {
        std::lock_guard lock(mutex_);
        const std::size_t total = dropped_ + size_;
        const std::size_t first = std::max(count, dropped_);
        std::vector<Sample> result;
        if (first < total) {
            result.reserve(total - first);
            for (std::size_t i = first - dropped_; i < size_; ++i) {
                result.push_back(at(i));
            }
        }
        count = total;
        return result;
    }

    // Empties the ring and its envelope; an envelope asked for stays on.
    void clear()
    {
        std::lock_guard lock(mutex_);
        head_ = 0;
        size_ = 0;
        dropped_ = 0;
        envelope_.clear();
        open_ = 0;
        newest_ = -std::numeric_limits<double>::infinity();
    }

    std::size_t capacity() const { return data_.size(); }

    std::size_t size() const
    {
        std::lock_guard lock(mutex_);
        return size_;
    }

    // Samples overwritten since construction or the last clear().
    std::size_t dropped() const
    {
        std::lock_guard lock(mutex_);
        return dropped_;
    }

private:
    // Logical position i (0 = oldest); the caller holds the lock.
    const Sample& at(std::size_t i) const { return data_[(head_ + data_.size() - size_ + i) % data_.size()]; }

    // Position of the last sample before `from` (or 0); the caller holds the lock.
    std::size_t first_since(double from) const
    {
        // Times increase along the ring: binary search over logical positions.
        std::size_t lo = 0;
        std::size_t hi = size_;
        while (lo < hi) {
            const std::size_t mid = (lo + hi) / 2;
            if (at(mid).time < from) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return lo > 0 ? lo - 1 : 0;
    }

    // Positions [first, end) of a sequence read through `get`, appended to
    // `out` whole (bucket <= 0) or thinned as since() describes.
    template <class Get>
    static void thin_into(std::vector<Sample>& out, const Get& get, std::size_t first, std::size_t end, double bucket)
    {
        if (bucket <= 0.0) {
            for (std::size_t i = first; i < end; ++i) {
                out.push_back(get(i));
            }
            return;
        }
        std::size_t i = first;
        while (i < end) {
            const double key = std::floor(get(i).time / bucket);
            const std::size_t begin = i;
            std::size_t lo = i, hi = i;
            while (i < end && std::floor(get(i).time / bucket) == key) {
                if (get(i).value < get(lo).value) {
                    lo = i;
                }
                if (get(i).value > get(hi).value) {
                    hi = i;
                }
                ++i;
            }
            const std::size_t last = i - 1;
            std::size_t previous = static_cast<std::size_t>(-1);
            for (const std::size_t k : {begin, std::min(lo, hi), std::max(lo, hi), last}) {
                if (k != previous) {
                    out.push_back(get(k));
                    previous = k;
                }
            }
        }
    }

    // A sample leaving the full-resolution part joins its bucket of the
    // envelope; the caller holds the lock.
    void absorb(const Sample& s)
    {
        if (s.time < newest_ - span_) {
            return; // beyond the span already (a long time step)
        }
        const double key = std::floor(s.time / bucket_);
        if (open_ > 0 && key != open_key_) {
            close_bucket();
        }
        if (open_ == 0) {
            open_key_ = key;
            low_ = high_ = s;
            low_order_ = high_order_ = 0;
        } else {
            if (s.value < low_.value) {
                low_ = s;
                low_order_ = open_;
            }
            if (s.value > high_.value) {
                high_ = s;
                high_order_ = open_;
            }
        }
        ++open_;
    }

    // The open bucket's lowest and highest sample, in the order they came (one
    // when they are the same sample), go to the envelope; the caller holds the lock.
    void close_bucket()
    {
        const std::size_t count = open_samples();
        for (std::size_t k = 0; k < count; ++k) {
            envelope_.push_back(open_at(k));
        }
        open_ = 0;
        const double limit = newest_ - span_;
        const auto most = static_cast<std::size_t>(2 * std::ceil(span_ / bucket_) + 4);
        while (!envelope_.empty() && (envelope_.front().time < limit || envelope_.size() > most)) {
            envelope_.pop_front();
        }
    }

    std::size_t open_samples() const { return open_ == 0 ? 0 : low_order_ == high_order_ ? 1 : 2; }

    const Sample& open_at(std::size_t k) const { return (k == 0) == (low_order_ < high_order_) ? low_ : high_; }

    // The envelope with the open bucket after it, oldest first; the caller holds the lock.
    std::size_t older_size() const { return envelope_.size() + open_samples(); }

    const Sample& older_at(std::size_t i) const
    {
        return i < envelope_.size() ? envelope_[i] : open_at(i - envelope_.size());
    }

    mutable std::mutex mutex_;
    std::vector<Sample> data_;
    std::size_t head_ = 0;
    std::size_t size_ = 0;
    std::size_t dropped_ = 0;
    double newest_ = -std::numeric_limits<double>::infinity();
    // The envelope (keep_envelope): off while bucket_ is 0.
    double bucket_ = 0.0;
    double span_ = 0.0;
    std::deque<Sample> envelope_;
    std::size_t open_ = 0; // samples in the open bucket
    double open_key_ = 0.0;
    Sample low_;
    Sample high_;
    std::size_t low_order_ = 0;
    std::size_t high_order_ = 0;
};

} // namespace simnodus::sim
