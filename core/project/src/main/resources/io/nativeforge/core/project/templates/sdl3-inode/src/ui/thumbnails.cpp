#include "ui/thumbnails.h"

#include <algorithm>
#include <optional>

#include <unistd.h>

#include "files/operations.h"
#include "files/path.h"

namespace inode::ui {
namespace {

constexpr size_t kKept = 300;                    // more than any screen shows at once
constexpr size_t kMostOrders = 60;               // what was scrolled past long ago is not worth making
constexpr uint64_t kLargestImage = 16u << 20;    // bytes; decoding needs many times as much memory

}  // namespace

Thumbnails::Thumbnails(PictureLoader& pictures, const browser::Services& services, std::function<void()> wake)
    : pictures_(pictures), services_(services), wake_(std::move(wake)), thread_([this] { work(); }) {}

Thumbnails::~Thumbnails() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_one();
    thread_.join();
}

const Picture* Thumbnails::of(const browser::Place& place, const browser::Row& row, int side, float radius) {
    const bool isImage = row.kind == files::Kind::Image && row.size <= kLargestImage;
    if (row.directory || row.broken || (!isImage && row.kind != files::Kind::Package)) return nullptr;
    const std::string path = place.realPath(row);
    if (path.empty()) return nullptr;  // inside an archive

    std::string key = path + '\n' + std::to_string(row.modified);
    const auto [found, isNew] = entries_.try_emplace(key);
    found->second.lastAsked = ++asked_;
    if (isNew) {
        const bool isApp = place.kind() == browser::Place::Kind::Apps;
        const Source source = isImage ? Source::Image : isApp ? Source::InstalledApp : Source::PackageFile;
        {
            const std::lock_guard lock(mutex_);
            if (orders_.size() == kMostOrders) {
                entries_.erase(orders_.front().key);  // asked for again if it comes back to the screen
                orders_.erase(orders_.begin());
            }
            orders_.push_back({std::move(key), isApp ? row.id : path, source, side, radius});
        }
        changed_.notify_one();
        return nullptr;
    }
    return found->second.picture.get();
}

void Thumbnails::update() {
    std::vector<Made> made;
    {
        const std::lock_guard lock(mutex_);
        made.swap(made_);
    }
    for (const Made& one : made) {
        const auto entry = entries_.find(one.key);
        if (entry != entries_.end() && !one.pixels.rgba.empty()) entry->second.picture = pictures_.upload(one.pixels);
    }
    while (entries_.size() > kKept) forgetOldest();
}

void Thumbnails::forgetOldest() {
    entries_.erase(std::min_element(entries_.begin(), entries_.end(),
                                    [](const auto& a, const auto& b) { return a.second.lastAsked < b.second.lastAsked; }));
}

void Thumbnails::forgetAll() {
    entries_.clear();
    const std::lock_guard lock(mutex_);
    orders_.clear();
    made_.clear();
}

// ---------------------------------------------------------------- on the thread

void Thumbnails::work() {
    for (;;) {
        std::optional<Order> order;
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [this] { return stopping_ || !orders_.empty(); });
            if (stopping_) return;
            order = std::move(orders_.back());
            orders_.pop_back();
        }
        Pixels pixels = make(*order);
        if (pixels.rgba.empty()) continue;
        {
            const std::lock_guard lock(mutex_);
            made_.push_back({std::move(order->key), std::move(pixels)});
        }
        if (wake_) wake_();
    }
}

Pixels Thumbnails::make(const Order& order) const {
    if (order.source == Source::Image) return pictures_.decodeSquare(order.subject, order.side, order.radius);
    // Android hands icons over as files.
    const std::string folder = services_.storage.scratchFolder(), icon = files::join(folder, ".thumbnail.png");
    if (!files::makeFolders(folder).ok()) return {};
    const Status drawn = order.source == Source::InstalledApp ? services_.packages.saveInstalledIcon(order.subject, icon, order.side)
                                                              : services_.packages.saveIcon(order.subject, icon, order.side);
    if (!drawn.ok()) return {};
    Pixels pixels = pictures_.decodeSquare(icon, order.side, order.radius);
    ::unlink(icon.c_str());
    return pixels;
}

}  // namespace inode::ui
