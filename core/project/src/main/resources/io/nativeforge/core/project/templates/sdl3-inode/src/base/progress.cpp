#include "base/progress.h"

namespace inode {

void Progress::setTotals(uint64_t bytes, uint64_t items) {
    totalBytes_.store(bytes);
    totalItems_.store(items);
}

void Progress::restart() {
    bytes_.store(0);
    items_.store(0);
    totalBytes_.store(0);
    totalItems_.store(0);
}

void Progress::setCurrent(std::string_view name) {
    std::lock_guard lock(mutex_);
    current_.assign(name);
}

Progress::Snapshot Progress::snapshot() const {
    Snapshot s;
    s.bytes = bytes_.load(std::memory_order_relaxed);
    s.totalBytes = totalBytes_.load(std::memory_order_relaxed);
    s.items = items_.load(std::memory_order_relaxed);
    s.totalItems = totalItems_.load(std::memory_order_relaxed);
    std::lock_guard lock(mutex_);
    s.current = current_;
    return s;
}

void Report::fail(const Status& status) {
    failed++;
    if (firstError.empty()) firstError = status.message();
}

}  // namespace inode
