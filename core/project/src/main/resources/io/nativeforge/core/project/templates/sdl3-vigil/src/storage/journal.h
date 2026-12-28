// What happened and when, for the owner: alarms, connections, logins and failed ones. It is encrypted like the rest.
#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "storage/sealed_file.h"

namespace vigil::storage {

enum class Topic : uint8_t { System, Alarm, Device, Security };
constexpr int kTopics = 4;

struct JournalEntry {
    int64_t time = 0;  // seconds since 1970
    Topic topic = Topic::System;
    std::string text;
};

class Journal {
public:
    explicit Journal(SealedFile file);

    // From any thread.
    void add(Topic topic, const std::string& text);
    std::vector<JournalEntry> latest(size_t count) const;  // the newest first

private:
    static constexpr size_t kMostEntries = 400;

    mutable std::mutex mutex_;
    SealedFile file_;
    std::deque<JournalEntry> entries_;
};

}  // namespace vigil::storage
