#pragma once

#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "storage/project_store.h"

namespace kortavo::studio {

// Writes a project to the disk while the user goes on: a long one takes more than the time of a frame. Of projects that
// come faster than they can be written, only the last one is.
class Saver {
public:
    Saver(const storage::ProjectStore& store, std::string id);
    ~Saver();  // writes what is left
    Saver(const Saver&) = delete;
    Saver& operator=(const Saver&) = delete;

    void save(const timeline::Project& project);
    void finish();  // waits until all is written
    // What went wrong since the last call.
    Status takeProblem();

private:
    void work();

    const storage::ProjectStore& store_;
    std::string id_;
    std::mutex mutex_;
    std::condition_variable changed_;
    std::unique_ptr<const timeline::Project> next_;
    bool writing_ = false, ends_ = false;
    Status problem_ = Status::success();
    std::thread thread_;
};

}  // namespace kortavo::studio
