#include "storage/journal.h"

#include <algorithm>

#include "base/clock.h"
#include "link/bytes.h"

namespace vigil::storage {

Journal::Journal(SealedFile file) : file_(std::move(file)) {
    const auto saved = file_.read();
    if (!saved) return;
    link::ByteReader reader(*saved);
    while (reader.ok() && !reader.finished()) {
        JournalEntry entry;
        entry.time = reader.number<int64_t>();
        entry.topic = static_cast<Topic>(std::min<uint8_t>(reader.number<uint8_t>(), kTopics - 1));
        entry.text = reader.text();
        if (reader.ok()) entries_.push_back(std::move(entry));
    }
}

void Journal::add(Topic topic, const std::string& text) {
    const std::lock_guard lock(mutex_);
    entries_.push_back({wallSeconds(), topic, text});
    if (entries_.size() > kMostEntries) entries_.pop_front();
    link::ByteWriter writer;
    for (const JournalEntry& entry : entries_) writer.number(entry.time).number(static_cast<uint8_t>(entry.topic)).text(entry.text);
    file_.write(writer.take());
}

std::vector<JournalEntry> Journal::latest(size_t count) const {
    const std::lock_guard lock(mutex_);
    return {entries_.rbegin(), entries_.rbegin() + static_cast<long>(std::min(count, entries_.size()))};
}

}  // namespace vigil::storage
