#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <string>

#include "base/job.h"

namespace claquete::studio {

// Runs long work away from the screen, one job after the other.
class Worker {
public:
    explicit Worker(std::function<void()> wake) : wake_(std::move(wake)) {}

    void run(std::string title, Job::Work work, Job::Done done);
    // The one running now; null when there is nothing to do.
    Job* current() const { return current_.get(); }
    bool busy() const { return current_ != nullptr; }
    // Ends the jobs that have finished and starts the next. Called with every frame.
    void update();
    void cancel();

private:
    struct Waiting {
        std::string title;
        Job::Work work;
        Job::Done done;
    };

    std::function<void()> wake_;
    std::deque<Waiting> waiting_;
    std::unique_ptr<Job> current_;
};

}  // namespace claquete::studio
