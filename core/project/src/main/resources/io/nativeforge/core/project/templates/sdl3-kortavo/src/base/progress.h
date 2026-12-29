#pragma once

#include <atomic>

namespace kortavo {

// Shared by a worker, which reports here, and the screen, which reads it with every frame and may cancel.
class Progress {
public:
    void report(double fraction) { fraction_.store(static_cast<float>(from_ + (to_ - from_) * fraction), std::memory_order_relaxed); }
    float fraction() const { return fraction_.load(std::memory_order_relaxed); }
    // For the worker, when its work has parts that each report from 0 to 1: the next one goes between these two.
    void beginPart(double from, double to) {
        from_ = from;
        to_ = to;
    }

    void cancel() {
        cancelled_.store(true, std::memory_order_relaxed);
        hold(false);
    }
    bool cancelled() const { return cancelled_.load(std::memory_order_relaxed); }

    // Work that is in the way for a moment stands still while it is held.
    void hold(bool held) {
        held_.store(held);
        held_.notify_all();
    }
    // For the worker, between two pieces of its work.
    void waitWhileHeld() const { held_.wait(true); }

private:
    std::atomic<float> fraction_{0};
    std::atomic<bool> cancelled_{false}, held_{false};
    double from_ = 0, to_ = 1;
};

}  // namespace kortavo
