#pragma once

namespace nightfile::ui {

enum class Sound { Move, Capture, Castle, Check, GameEnd };

class SoundPlayer {
public:
    virtual ~SoundPlayer() = default;

    virtual void play(Sound sound) = 0;
    virtual void setMuted(bool muted) = 0;
    virtual bool isMuted() const = 0;
};

}  // namespace nightfile::ui
