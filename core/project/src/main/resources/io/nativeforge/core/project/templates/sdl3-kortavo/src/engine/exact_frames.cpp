#include "engine/exact_frames.h"

#include <algorithm>

namespace kortavo::engine {

media::FramePtr ExactFrames::frame(timeline::ClipId clip, timeline::AssetId id, Micros time) {
    const timeline::Asset* asset = project_.asset(id);
    if (asset == nullptr) return nullptr;
    if (asset->kind == timeline::AssetKind::Image) {
        const auto [image, isNew] = images_.try_emplace(id);
        if (isNew) image->second = library_.loadImage(asset->path);
        return image->second;
    }
    std::unique_ptr<media::VideoReader>& reader = readers_[clip];
    // Once more with another decoder when one fails: a movie must not have a hole for that.
    for (int i = 0; i < 2; i++) {
        if (!reader) reader = library_.openVideo(asset->path);
        if (!reader) break;
        if (media::FramePtr frame = near_ ? reader->frameNear(time) : reader->frameAt(time)) return frame;
        reader.reset();
    }
    missed_ = true;
    return nullptr;
}

void ExactFrames::keepOnly(const render::FramePlan& plan) {
    const std::vector<render::NeededFrame> needed = render::neededFrames(plan);
    std::erase_if(readers_, [&](const auto& reader) {
        return std::none_of(needed.begin(), needed.end(), [&](const render::NeededFrame& frame) { return frame.clip == reader.first; });
    });
}

}  // namespace kortavo::engine
