#include "watch/local_analyzer.h"

#include <utility>

#include "base/clock.h"

namespace vigil::watch {

LocalAnalyzer::LocalAnalyzer(Listener listener) : listener_(std::move(listener)), thread_([this] { work(); }) {}

LocalAnalyzer::~LocalAnalyzer() {
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

bool LocalAnalyzer::isReady() const {
    const std::lock_guard lock(mutex_);
    return !waiting_ && !busy_;
}

void LocalAnalyzer::submit(std::shared_ptr<const media::GrayPicture> picture, uint32_t time) {
    {
        const std::lock_guard lock(mutex_);
        waiting_ = std::move(picture);
        time_ = time;
    }
    wake_.notify_all();
}

void LocalAnalyzer::configure(const vision::DetectionSettings& settings) {
    const std::lock_guard lock(mutex_);
    settings_ = settings;
}

void LocalAnalyzer::work() {
    vision::Watcher watcher;
    std::unique_lock lock(mutex_);
    for (uint32_t number = 0;; number++) {
        wake_.wait(lock, [this] { return stopping_ || waiting_; });
        if (stopping_) return;
        AnalyzedFrame result;
        result.picture = std::exchange(waiting_, nullptr);
        const uint32_t time = time_;
        watcher.configure(settings_);
        busy_ = true;
        lock.unlock();

        const int64_t start = steadyMs();
        const media::GrayPicture& picture = *result.picture;
        result.report.frame = number;
        result.report.verdict = watcher.look({picture.pixels.data(), picture.size.width, picture.size.height}, time);
        result.roundTrip = static_cast<uint32_t>(steadyMs() - start);
        result.report.health.analysisTime = static_cast<uint16_t>(result.roundTrip);
        listener_(result);

        lock.lock();
        busy_ = false;
    }
}

}  // namespace vigil::watch
