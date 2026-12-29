#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "engine/light_copies.h"
#include "engine/preview_frames.h"
#include "studio/tools.h"

namespace kortavo::studio {

// The picture of the project at one moment, for the preview.
class Stage {
public:
    // `folder`: for light copies of large videos.
    Stage(const Tools& tools, std::string folder);

    // Paints with what the decoders have so far, asking them for the rest, and returns the texture.
    unsigned paint(const timeline::Project& project, Micros time, int width, int height);
    // The last picture, made small.
    Pixels copy(int width, int height) { return painter_ ? painter_->copy(width, height) : Pixels{}; }
    // The last picture as a texture; 0 when there is none.
    unsigned texture() const { return painter_ ? painter_->texture() : 0; }
    // Where the layers of the last picture are.
    const std::vector<render::Outline>& outlines() const;
    // False while pictures are still on their way.
    bool settled() const { return frames_.settled(); }

    // Lets go of all decoders, which an export needs more.
    void rest();
    // While the movie plays, everything else waits.
    void setPlaying(bool playing) {
        copies_.hold(playing);
        frames_.setPlaying(playing);
    }
    // How far a light copy is that is being made.
    std::optional<float> copying() const { return copies_.progress(); }
    // The graphics chip has lost everything: the next picture begins from nothing.
    void onGraphicsLost() { painter_.reset(); }

private:
    engine::Graphics& graphics_;
    const storage::PreferencesFile& preferences_;
    engine::LightCopies copies_;
    engine::PreviewFrames frames_;
    std::unique_ptr<render::FramePainter> painter_;
};

}  // namespace kortavo::studio
