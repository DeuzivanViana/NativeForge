#include "engine/light_copies.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "base/files.h"
#include "base/threads.h"
#include "engine/solo.h"

namespace kortavo::engine {
namespace {

constexpr int kShortSide = 540;      // of a copy
constexpr int kLarge = 720;          // videos over this are worth one
constexpr int kFramesPerSecond = 30;
constexpr double kBitsPerPixel = 0.3;
constexpr Micros kLongest = 20 * 60 * kSecond;  // a longer one would take too much room
constexpr const char* kExtension = ".light.mp4";

}  // namespace

LightCopies::LightCopies(const ExportTools& tools, std::string folder, std::function<void()> ready)
    : tools_(tools), folder_(std::move(folder)), ready_(std::move(ready)), thread_([this] { work(); }) {}

LightCopies::~LightCopies() {
    {
        const std::lock_guard lock(mutex_);
        ends_ = true;
        if (current_) current_->cancel();
    }
    changed_.notify_all();
    thread_.join();
}

void LightCopies::want(Wanted wanted) {
    const std::lock_guard lock(mutex_);
    if (wanted == wanted_) return;
    wanted_ = wanted;
    if (wanted != Wanted::None) return;
    wishes_.clear();
    for (auto& [original, copy] : copies_) copy.isWished = false;
    if (current_) current_->cancel();
}

bool LightCopies::isWorthIt(const timeline::Asset& asset) const {
    if (folder_.empty() || wanted_ == Wanted::None || asset.kind != timeline::AssetKind::Video || asset.duration > kLongest) return false;
    return std::min(asset.width, asset.height) > (wanted_ == Wanted::ForAll ? kShortSide : kLarge);
}

std::string LightCopies::fileOf(const timeline::Asset& asset) {
    const std::lock_guard lock(mutex_);
    if (!isWorthIt(asset)) return asset.path;
    const auto [place, isNew] = copies_.try_emplace(asset.path);
    Copy& copy = place->second;
    if (isNew) {
        // With its size: another file may come under the name of one that was deleted.
        std::error_code error;
        const auto size = std::filesystem::file_size(asset.path, error);
        copy.path = files::join(folder_, files::nameOf(asset.path) + '.' + std::to_string(error ? 0 : size) + kExtension);
        copy.isReady = files::exists(copy.path);
    }
    if (copy.isReady) return copy.path;
    if (!copy.isWished && !copy.hasFailed) {
        copy.isWished = true;
        wishes_.push_back(asset);
        changed_.notify_all();
    }
    return asset.path;
}

void LightCopies::hold(bool held) {
    const std::lock_guard lock(mutex_);
    if (held == held_) return;
    held_ = held;
    if (current_) current_->hold(held);
    changed_.notify_all();
}

void LightCopies::stop() {
    std::unique_lock lock(mutex_);
    wishes_.clear();
    if (current_) current_->cancel();
    changed_.wait(lock, [this] { return !current_; });
    for (auto& [original, copy] : copies_) copy.isWished = false;
}

std::optional<float> LightCopies::progress() const {
    const std::lock_guard lock(mutex_);
    return current_ ? std::optional(current_->fraction()) : std::nullopt;
}

Status LightCopies::make(const timeline::Asset& asset, const std::string& path, Progress& progress) const {
    const double scale = static_cast<double>(kShortSide) / std::min(asset.width, asset.height);
    const auto even = [scale](int length) { return std::max(2, static_cast<int>(std::lround(length * scale / 2)) * 2); };
    media::MovieFormat format;
    format.width = even(asset.width);
    format.height = even(asset.height);
    format.framesPerSecond = kFramesPerSecond;
    format.videoBitRate = static_cast<int>(kBitsPerPixel * format.width * format.height * kFramesPerSecond);
    format.everyFrameWhole = true;
    // Its sound is that of the original: the mixer reads it there.
    timeline::Project project = soloProject(asset, 0, asset.duration);
    project.main().clips.front().sound.muted = true;
    const std::string between = path + ".part.mp4";  // the end tells some writers what to write
    Status status = exportMovie(project, format, between, tools_, progress);
    std::error_code error;
    if (status.ok()) std::filesystem::rename(between, path, error);
    if (error) status = Status::failure("The storage is full");
    return status;
}

void LightCopies::work() {
    stepBack();
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock, [this] { return ends_ || (!wishes_.empty() && !held_); });
        if (ends_) return;
        const timeline::Asset asset = std::move(wishes_.front());
        wishes_.pop_front();
        const std::string path = copies_[asset.path].path;
        const std::shared_ptr<Progress> progress = current_ = std::make_shared<Progress>();
        lock.unlock();
        std::error_code error;
        std::filesystem::create_directories(folder_, error);
        const Status status = make(asset, path, *progress);
        lock.lock();
        current_.reset();
        Copy& copy = copies_[asset.path];
        copy.isWished = false;
        copy.isReady = status.ok();
        copy.hasFailed = !status.ok() && !status.wasCancelled();
        changed_.notify_all();
        lock.unlock();
        if (status.ok() && ready_) ready_();
        lock.lock();
    }
}

}  // namespace kortavo::engine
