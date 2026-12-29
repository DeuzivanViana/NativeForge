#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

#include "base/progress.h"
#include "base/status.h"

namespace claquete {

// Long work on its own thread, such as an export. The work touches only its Progress and what it captured; `done` then
// runs on the thread that calls complete(), the one of the screen.
class Job {
public:
    using Work = std::function<Status(Progress&)>;
    using Done = std::function<void(const Status&)>;

    // Starts at once. `wake` is called from the worker when it ends.
    Job(std::string title, Work work, Done done, std::function<void()> wake);
    ~Job();  // cancels and waits
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;

    const std::string& title() const { return title_; }
    Progress& progress() { return progress_; }
    bool finished() const { return finished_.load(std::memory_order_acquire); }
    void complete();

private:
    std::string title_;
    Progress progress_;
    Done done_;
    Status result_ = Status::success();
    std::atomic<bool> finished_{false};
    std::thread thread_;  // last: starts when everything above exists
};

}  // namespace claquete
