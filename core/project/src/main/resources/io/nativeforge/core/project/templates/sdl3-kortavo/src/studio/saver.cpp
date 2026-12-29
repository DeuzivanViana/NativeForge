#include "studio/saver.h"

#include <utility>

namespace kortavo::studio {

Saver::Saver(const storage::ProjectStore& store, std::string id) : store_(store), id_(std::move(id)), thread_([this] { work(); }) {}

Saver::~Saver() {
    {
        const std::lock_guard lock(mutex_);
        ends_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

void Saver::save(const timeline::Project& project) {
    auto copy = std::make_unique<const timeline::Project>(project);
    {
        const std::lock_guard lock(mutex_);
        next_ = std::move(copy);
    }
    changed_.notify_all();
}

void Saver::finish() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return !next_ && !writing_; });
}

Status Saver::takeProblem() {
    const std::lock_guard lock(mutex_);
    return std::exchange(problem_, Status::success());
}

void Saver::work() {
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock, [this] { return ends_ || next_; });
        if (!next_) return;
        const std::unique_ptr<const timeline::Project> project = std::move(next_);
        writing_ = true;
        lock.unlock();
        const Status status = store_.save(id_, *project);
        lock.lock();
        writing_ = false;
        if (!status.ok()) problem_ = status;
        changed_.notify_all();
    }
}

}  // namespace kortavo::studio
