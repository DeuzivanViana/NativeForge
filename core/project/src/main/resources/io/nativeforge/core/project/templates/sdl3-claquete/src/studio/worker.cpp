#include "studio/worker.h"

#include <utility>

namespace claquete::studio {

void Worker::run(std::string title, Job::Work work, Job::Done done) {
    waiting_.push_back({std::move(title), std::move(work), std::move(done)});
    update();
}

void Worker::update() {
    while (true) {
        if (current_) {
            if (!current_->finished()) return;
            // Away first: what it calls may start another.
            const std::unique_ptr<Job> done = std::move(current_);
            done->complete();
            continue;
        }
        if (waiting_.empty()) return;
        Waiting next = std::move(waiting_.front());
        waiting_.pop_front();
        current_ = std::make_unique<Job>(std::move(next.title), std::move(next.work), std::move(next.done), wake_);
    }
}

void Worker::cancel() {
    waiting_.clear();
    if (current_) current_->progress().cancel();
}

}  // namespace claquete::studio
