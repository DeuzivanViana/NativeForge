// The worker thread behind every long operation.
#include "base/job.h"

namespace inode {

Job::Job(std::string title, Work work, Done done, std::function<void()> wake)
    : title_(std::move(title)), done_(std::move(done)), start_(std::chrono::steady_clock::now()) {
    thread_ = std::thread([this, work = std::move(work), wake = std::move(wake)] {
        result_ = work(progress_);
        finished_.store(true, std::memory_order_release);  // publishes result_
        if (wake) wake();
    });
}

Job::~Job() {
    progress_.cancel();
    if (thread_.joinable()) thread_.join();
}

double Job::elapsed() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
}

void Job::complete() {
    if (thread_.joinable()) thread_.join();
    if (done_) {
        Done done = std::move(done_);
        done_ = nullptr;
        done(result_);
    }
}

}  // namespace inode
