// Long operations (copy, move, delete, extract, open a big archive, add up a folder) run on a
// worker thread so the screen keeps moving and Cancel works. The worker only touches the
// Progress it is given; when it ends, the UI thread runs the completion, so screen state is
// only ever changed on the UI thread.
#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

#include "base/progress.h"

namespace inode {

class Job {
public:
    using Work = std::function<Status(Progress&)>;
    using Done = std::function<void(const Status&)>;

    // Starts `work` at once. `wake` (optional) is called from the worker when it ends, to wake
    // up an event loop that is waiting.
    Job(std::string title, Work work, Done done, std::function<void()> wake = {});
    ~Job();  // cancels and waits for the worker
    Job(const Job&) = delete;
    Job& operator=(const Job&) = delete;

    const std::string& title() const { return title_; }
    Progress& progress() { return progress_; }
    bool finished() const { return finished_.load(std::memory_order_acquire); }
    double elapsed() const;
    // On the UI thread, once finished(): runs the completion with the result.
    void complete();

private:
    std::string title_;
    Progress progress_;
    Done done_;
    Status result_;
    std::atomic<bool> finished_{false};
    std::chrono::steady_clock::time_point start_;
    std::thread thread_;  // last: starts after everything above exists
};

}  // namespace inode
