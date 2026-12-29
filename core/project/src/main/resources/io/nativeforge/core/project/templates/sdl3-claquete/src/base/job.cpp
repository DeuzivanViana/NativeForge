#include "base/job.h"

#include <utility>

namespace claquete {

Job::Job(std::string title, Work work, Done done, std::function<void()> wake) : title_(std::move(title)), done_(std::move(done)) {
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

void Job::complete() {
    if (thread_.joinable()) thread_.join();
    if (const Done done = std::exchange(done_, nullptr)) done(result_);
}

}  // namespace claquete
