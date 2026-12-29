#pragma once

#include <memory>
#include <vector>

#include "engine/devices.h"
#include "engine/preview_frames.h"
#include "timeline/project.h"

namespace freecut::studio {

// The picture of the project at one moment, for the preview.
class Stage {
public:
    Stage(media::MediaLibrary& library, engine::Graphics& graphics, std::function<void()> wake) : graphics_(graphics), frames_(library, std::move(wake)) {}

    // Paints with what the decoders have so far, asking them for the rest, and returns the texture.
    unsigned paint(const timeline::Project& project, Micros time, int width, int height);
    // The last picture, made small.
    Pixels copy(int width, int height) { return painter_ ? painter_->copy(width, height) : Pixels{}; }
    // Where the layers of the last picture are.
    const std::vector<render::Outline>& outlines() const;
    // False while pictures are still on their way.
    bool settled() const { return frames_.settled(); }

    // Lets go of all decoders, which an export needs more.
    void rest() { frames_.forgetAll(); }
    // The graphics chip has lost everything: the next picture begins from nothing.
    void onGraphicsLost() { painter_.reset(); }

private:
    engine::Graphics& graphics_;
    engine::PreviewFrames frames_;
    std::unique_ptr<render::FramePainter> painter_;
};

}  // namespace freecut::studio
