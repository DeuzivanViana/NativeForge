#pragma once

#include <map>
#include <vector>

#include "platform/sdl_handles.h"
#include "ui/sound.h"

namespace nightfile::platform {

/// Plays short sounds that it makes itself: wood on wood, and a few notes. Without a sound card it is silent.
class SynthSoundPlayer final : public ui::SoundPlayer {
public:
    SynthSoundPlayer();

    void play(ui::Sound sound) override;
    void setMuted(bool muted) override { isMuted_ = muted; }
    bool isMuted() const override { return isMuted_; }

private:
    using Samples = std::vector<float>;

    static Samples synthesize(ui::Sound sound);

    AudioStreamHandle stream_;
    std::map<ui::Sound, Samples> sounds_;
    bool isMuted_ = false;
};

}  // namespace nightfile::platform
