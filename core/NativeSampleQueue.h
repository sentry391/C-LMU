#pragma once
#include "data/types.h"
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <utility>

// Single producer, single consumer. All data and diagnostic counters are
// transferred under the same mutex. No simulator lock is held here.
class NativeSampleQueue {
public:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        GameState state;
        Clock::time_point capturedAt;
    };
    struct Batch {
        std::deque<Entry> samples;
        bool discontinuity = false;
    };
    struct Status {
        std::string description = "Waiting for native worker";
        bool mapped = false;
        std::uint64_t dropped = 0;
        std::uint64_t captured = 0;
        std::size_t pending = 0;
        Clock::time_point lastCapture{};
    };
    explicit NativeSampleQueue(std::size_t capacity = 256)
        : capacity_(capacity > 0 ? capacity : 1) {}
    void publish(GameState state, Clock::time_point capturedAt = Clock::now()) {
        std::lock_guard guard(mutex_);
        if (queue_.size() == capacity_) {
            queue_.pop_front();
            ++status_.dropped;
            discontinuity_ = true;
        }
        queue_.push_back({std::move(state), capturedAt});
        ++status_.captured;
        status_.lastCapture = capturedAt;
    }
    // A remap invalidates pending data from the previous mapping.
    void markDiscontinuity() {
        std::lock_guard guard(mutex_);
        status_.dropped += queue_.size();
        queue_.clear();
        discontinuity_ = true;
    }
    Batch drain() {
        std::lock_guard guard(mutex_);
        Batch result;
        result.samples.swap(queue_);
        result.discontinuity = std::exchange(discontinuity_, false);
        return result;
    }
    void setStatus(std::string description, bool mapped) {
        std::lock_guard guard(mutex_);
        status_.description = std::move(description);
        status_.mapped = mapped;
    }
    Status status() const {
        std::lock_guard guard(mutex_);
        auto result = status_;
        result.pending = queue_.size();
        return result;
    }
    void reset() {
        std::lock_guard guard(mutex_);
        queue_.clear();
        status_ = {};
        discontinuity_ = false;
    }
private:
    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::deque<Entry> queue_;
    Status status_;
    bool discontinuity_ = false;
};
