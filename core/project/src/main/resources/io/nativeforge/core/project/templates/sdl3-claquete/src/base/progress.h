#pragma once

#include <atomic>

namespace claquete {

// Shared by a worker, which reports here, and the screen, which reads it with every frame and may cancel.
class Progress {
public:
    void report(double fraction) { fraction_.store(static_cast<float>(fraction), std::memory_order_relaxed); }
    float fraction() const { return fraction_.load(std::memory_order_relaxed); }

    void cancel() { cancelled_.store(true, std::memory_order_relaxed); }
    bool cancelled() const { return cancelled_.load(std::memory_order_relaxed); }

private:
    std::atomic<float> fraction_{0};
    std::atomic<bool> cancelled_{false};
};

}  // namespace claquete
