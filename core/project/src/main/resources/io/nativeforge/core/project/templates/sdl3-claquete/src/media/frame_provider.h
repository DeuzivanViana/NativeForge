#pragma once

#include "media/frame.h"
#include "timeline/clip.h"

namespace claquete::media {

// Gives whoever draws a frame the pictures it is made of. Each clip has its own place in its file, so it says which.
class FrameProvider {
public:
    virtual ~FrameProvider() = default;
    // Null when there is none, or none yet: the layer is then left out.
    virtual FramePtr frame(timeline::ClipId clip, timeline::AssetId asset, Micros time) = 0;
};

}  // namespace claquete::media
