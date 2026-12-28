#include "storage/clip_store.h"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <utility>

namespace vigil::storage {
namespace {

namespace fs = std::filesystem;

constexpr size_t kIdLength = 24;  // 20261231-235959-0123abcd

uint64_t sizeOf(const std::string& path) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    return error ? 0 : size;
}

std::string makeId(int64_t startedAt) {
    const auto time = static_cast<std::time_t>(startedAt);
    std::tm utc{};
    gmtime_r(&time, &utc);
    char date[24];
    std::strftime(date, sizeof date, "%Y%m%d-%H%M%S", &utc);
    return std::string(date) + "-" + security::toHex(security::randomArray<std::array<uint8_t, 4>>());
}

}  // namespace

bool isClipId(const std::string& id) {
    if (id.size() != kIdLength) return false;
    return std::all_of(id.begin(), id.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-'; });
}

ClipStore::ClipStore(std::string folder, const security::Key& master, uint64_t limit)
    : folder_(std::move(folder)), master_(master), limit_(limit) {
    fs::create_directories(folder_);
    fs::permissions(folder_, fs::perms::owner_all);
    scan();
    worker_ = std::thread([this] { work(); });
}

ClipStore::~ClipStore() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    worker_.join();
}

void ClipStore::scan() {
    std::error_code error;
    for (const fs::directory_entry& file : fs::directory_iterator(folder_, error)) {
        const std::string id = file.path().stem().string(), extension = file.path().extension().string();
        if (extension == ".new") fs::remove(file.path(), error);
        if (!isClipId(id)) continue;
        if (extension == ".part") tasks_.push_back({file.path().string(), true});
        if (extension != ".clip") continue;
        if (const auto reader = ClipReader::open(folder_, id, master_)) entries_.push_back({reader->info(), sizeOf(file.path().string())});
    }
    std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.info.id < b.info.id; });
}

std::unique_ptr<ClipRecorder> ClipStore::record(vision::Kind kind, uint8_t confidence, int64_t startedAt, const std::vector<uint8_t>& thumbnail) {
    ClipInfo info;
    info.id = makeId(startedAt);
    info.startedAt = startedAt;
    info.kind = kind;
    info.confidence = confidence;
    return ClipRecorder::begin(folder_, master_, info, thumbnail);
}

void ClipStore::finish(std::unique_ptr<ClipRecorder> recorder) {
    recorder->close();
    {
        const std::lock_guard lock(mutex_);
        tasks_.push_back({recorder->path(), false});
    }
    wake_.notify_all();
}

void ClipStore::work() {
    std::unique_lock lock(mutex_);
    while (true) {
        wake_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
        if (tasks_.empty()) return;  // stopping, and everything is finished
        const Task task = std::move(tasks_.front());
        tasks_.pop_front();
        lock.unlock();
        const auto info = finishClip(folder_, task.part, master_, task.interrupted);
        lock.lock();
        if (info) addToList(*info);
        deleteOldest();
    }
}

void ClipStore::addToList(const ClipInfo& info) {
    const auto before = [](const Entry& entry, const std::string& id) { return entry.info.id < id; };
    entries_.insert(std::lower_bound(entries_.begin(), entries_.end(), info.id, before), {info, sizeOf(pathOf(info.id))});
}

void ClipStore::deleteOldest() {
    uint64_t used = 0;
    for (const Entry& entry : entries_) used += entry.fileSize;
    while (used > limit_ && entries_.size() > 1) {
        used -= entries_.front().fileSize;
        std::remove(pathOf(entries_.front().info.id).c_str());
        entries_.erase(entries_.begin());
    }
}

void ClipStore::setLimit(uint64_t bytes) {
    const std::lock_guard lock(mutex_);
    limit_ = bytes;
    deleteOldest();
}

std::vector<ClipInfo> ClipStore::list() const {
    const std::lock_guard lock(mutex_);
    std::vector<ClipInfo> infos;
    for (auto entry = entries_.rbegin(); entry != entries_.rend(); ++entry) infos.push_back(entry->info);
    return infos;
}

uint64_t ClipStore::usedBytes() const {
    const std::lock_guard lock(mutex_);
    uint64_t used = 0;
    for (const Entry& entry : entries_) used += entry.fileSize;
    return used;
}

std::unique_ptr<ClipReader> ClipStore::open(const std::string& id) const {
    return isClipId(id) ? ClipReader::open(folder_, id, master_) : nullptr;
}

bool ClipStore::remove(const std::string& id) {
    const std::lock_guard lock(mutex_);
    const auto entry = std::find_if(entries_.begin(), entries_.end(), [&id](const Entry& each) { return each.info.id == id; });
    if (entry == entries_.end()) return false;
    std::remove(pathOf(id).c_str());
    entries_.erase(entry);
    return true;
}

void ClipStore::removeAll() {
    const std::lock_guard lock(mutex_);
    for (const Entry& entry : entries_) std::remove(pathOf(entry.info.id).c_str());
    entries_.clear();
}

}  // namespace vigil::storage
