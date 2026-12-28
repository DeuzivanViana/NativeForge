// All recordings on the phone. It finishes them on a thread of its own and deletes the oldest when there are too many.
#pragma once

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "storage/clip.h"

namespace vigil::storage {

class ClipStore {
public:
    // `limit` is how many bytes the recordings may take.
    ClipStore(std::string folder, const security::Key& master, uint64_t limit);
    ~ClipStore();
    ClipStore(const ClipStore&) = delete;
    ClipStore& operator=(const ClipStore&) = delete;

    std::unique_ptr<ClipRecorder> record(vision::Kind kind, uint8_t confidence, int64_t startedAt, const std::vector<uint8_t>& thumbnail);
    // Takes a while; the recording appears in the list when it is done.
    void finish(std::unique_ptr<ClipRecorder> recorder);

    void setLimit(uint64_t bytes);
    std::vector<ClipInfo> list() const;  // the newest first
    uint64_t usedBytes() const;
    std::unique_ptr<ClipReader> open(const std::string& id) const;
    bool remove(const std::string& id);
    void removeAll();

private:
    struct Entry {
        ClipInfo info;
        uint64_t fileSize = 0;
    };
    struct Task {
        std::string part;
        bool interrupted = false;
    };

    void work();
    void scan();
    void addToList(const ClipInfo& info);
    void deleteOldest();
    std::string pathOf(const std::string& id) const { return folder_ + "/" + id + ".clip"; }

    const std::string folder_;
    const security::Key master_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    uint64_t limit_;
    std::vector<Entry> entries_;  // the oldest first
    std::deque<Task> tasks_;
    bool stopping_ = false;
    std::thread worker_;
};

// Names of files come from browsers too: only what this program itself makes is one.
bool isClipId(const std::string& id);

}  // namespace vigil::storage
