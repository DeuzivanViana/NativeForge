#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "audio/mixer.h"
#include "engine/devices.h"

namespace claquete::engine {

// Plays the sound of a project and is the clock of the preview: pictures follow what is heard, because an ear notices
// a gap that an eye does not.
class Player {
public:
    Player(media::MediaLibrary& library, AudioOutput& output);
    ~Player();

    // May change while it plays.
    void setProject(std::shared_ptr<const timeline::Project> project);
    void play(Micros from);
    void pause();
    bool playing() const { return playing_; }
    // The time that is heard now.
    Micros position() const;

private:
    using Clock = std::chrono::steady_clock;

    void mixAhead();                              // the mixing thread
    void take(float* samples, size_t frames);     // the thread of the loudspeaker
    void correctClock(Micros heard);

    AudioOutput& output_;
    audio::Mixer mixer_;  // used by the mixing thread only
    std::atomic<bool> playing_{false};

    mutable std::mutex mutex_;  // of everything below
    std::condition_variable room_;
    std::shared_ptr<const timeline::Project> project_;
    std::vector<float> ring_;
    size_t readAt_ = 0, filled_ = 0;  // in samples
    Micros mixedTo_ = 0, heardTo_ = 0;
    Micros clockTime_ = 0;  // the position at clockStart_
    Clock::time_point clockStart_;
    bool clockRuns_ = false;
    std::thread thread_;
};

}  // namespace claquete::engine
