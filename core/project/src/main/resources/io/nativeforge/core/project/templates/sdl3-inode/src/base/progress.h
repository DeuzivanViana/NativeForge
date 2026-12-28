#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

#include "base/status.h"

namespace inode {

// Shared between a worker thread (which updates it) and the UI (which reads it every frame).
class Progress {
public:
    struct Snapshot {
        uint64_t bytes = 0, totalBytes = 0;
        uint64_t items = 0, totalItems = 0;
        std::string current;  // the file being worked on
    };

    void setTotals(uint64_t bytes, uint64_t items);
    // Starts counting again from zero (a second phase of the same job); keeps a Cancel.
    void restart();
    void addBytes(uint64_t count) { bytes_.fetch_add(count, std::memory_order_relaxed); }
    void addItem() { items_.fetch_add(1, std::memory_order_relaxed); }
    void setCurrent(std::string_view name);

    void cancel() { cancelled_.store(true); }
    bool cancelled() const { return cancelled_.load(std::memory_order_relaxed); }
    const std::atomic<bool>& cancelFlag() const { return cancelled_; }

    Snapshot snapshot() const;

private:
    std::atomic<uint64_t> bytes_{0}, totalBytes_{0}, items_{0}, totalItems_{0};
    std::atomic<bool> cancelled_{false};
    mutable std::mutex mutex_;
    std::string current_;
};

// What a copy, move, delete or extraction did, for the message shown afterwards.
struct Report {
    uint64_t done = 0, skipped = 0, failed = 0, bytes = 0;
    std::string firstError;  // the first failure, when some items failed but the rest went on

    void fail(const Status& status);
};

}  // namespace inode
