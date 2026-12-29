#include "engine/player.h"

#include <algorithm>
#include <cstdlib>

namespace claquete::engine {
namespace {

constexpr size_t kBlock = 1024;                          // pairs mixed at once
constexpr size_t kRing = media::kSampleRate / 4 * 2;     // a quarter of a second: edits are heard soon, and slow phones keep up
constexpr Micros kTolerance = kSecond / 25;              // the clock is moved only when it is this wrong

}  // namespace

Player::Player(media::MediaLibrary& library, AudioOutput& output) : output_(output), mixer_(library), ring_(kRing) {}

Player::~Player() { pause(); }

void Player::setProject(std::shared_ptr<const timeline::Project> project) {
    const std::lock_guard lock(mutex_);
    project_ = std::move(project);
}

void Player::play(Micros from) {
    pause();
    {
        const std::lock_guard lock(mutex_);
        readAt_ = filled_ = 0;
        mixedTo_ = heardTo_ = clockTime_ = from;
        clockRuns_ = false;
        playing_ = true;
    }
    thread_ = std::thread([this] { mixAhead(); });
    if (output_.start([this](float* samples, size_t frames) { take(samples, frames); })) return;
    // Without a loudspeaker the time goes on by itself.
    const std::lock_guard lock(mutex_);
    clockStart_ = Clock::now();
    clockRuns_ = true;
}

void Player::pause() {
    if (!playing_) return;
    const Micros stoppedAt = position();
    output_.stop();
    {
        const std::lock_guard lock(mutex_);
        playing_ = false;
        clockRuns_ = false;
        clockTime_ = stoppedAt;
    }
    room_.notify_all();
    if (thread_.joinable()) thread_.join();
}

Micros Player::position() const {
    const std::lock_guard lock(mutex_);
    if (!clockRuns_) return clockTime_;
    return clockTime_ + std::max<Micros>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - clockStart_).count(), 0);
}

void Player::mixAhead() {
    std::vector<float> block(kBlock * 2);
    std::unique_lock lock(mutex_);
    while (playing_) {
        room_.wait(lock, [&] { return !playing_ || ring_.size() - filled_ >= block.size(); });
        if (!playing_) return;
        const std::shared_ptr<const timeline::Project> project = project_;
        const Micros time = mixedTo_;
        lock.unlock();
        mixer_.mix(*project, time, block.data(), kBlock);
        lock.lock();
        const size_t end = (readAt_ + filled_) % ring_.size(), first = std::min(block.size(), ring_.size() - end);
        std::copy_n(block.begin(), first, ring_.begin() + static_cast<std::ptrdiff_t>(end));
        std::copy(block.begin() + static_cast<std::ptrdiff_t>(first), block.end(), ring_.begin());
        filled_ += block.size();
        mixedTo_ += media::samplesToTime(kBlock);
    }
}

void Player::take(float* samples, size_t frames) {
    {
        const std::lock_guard lock(mutex_);
        // What is not mixed yet is silence, and time does not go on in it: the picture waits as well.
        const size_t count = std::min(frames * 2, filled_), first = std::min(count, ring_.size() - readAt_);
        std::copy_n(ring_.begin() + static_cast<std::ptrdiff_t>(readAt_), first, samples);
        std::copy_n(ring_.begin(), count - first, samples + first);
        std::fill(samples + count, samples + frames * 2, 0.0f);
        readAt_ = (readAt_ + count) % ring_.size();
        filled_ -= count;
        if (count > 0) correctClock(heardTo_ - output_.latency());
        heardTo_ += media::samplesToTime(static_cast<int64_t>(count / 2));
    }
    room_.notify_one();
}

void Player::correctClock(Micros heard) {
    const Clock::time_point now = Clock::now();
    const Micros shown = clockRuns_ ? clockTime_ + std::chrono::duration_cast<std::chrono::microseconds>(now - clockStart_).count() : clockTime_;
    if (!clockRuns_) {
        // Starts a latency late, as the sound does.
        clockStart_ = now + std::chrono::microseconds(output_.latency());
        clockRuns_ = true;
    } else if (std::llabs(shown - heard) > kTolerance) {
        clockTime_ = heard;
        clockStart_ = now;
    }
}

}  // namespace claquete::engine
