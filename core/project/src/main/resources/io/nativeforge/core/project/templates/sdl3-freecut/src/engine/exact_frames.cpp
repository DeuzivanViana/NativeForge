#include "engine/exact_frames.h"

#include <algorithm>

namespace freecut::engine {

media::FramePtr ExactFrames::frame(timeline::ClipId clip, timeline::AssetId id, Micros time) {
    const timeline::Asset* asset = project_.asset(id);
    if (asset == nullptr) return nullptr;
    if (asset->kind == timeline::AssetKind::Image) {
        const auto [image, isNew] = images_.try_emplace(id);
        if (isNew) image->second = library_.loadImage(asset->path);
        return image->second;
    }
    const auto [reader, isNew] = readers_.try_emplace(clip);
    if (isNew) reader->second = library_.openVideo(asset->path);
    media::FramePtr frame = !reader->second ? nullptr : near_ ? reader->second->frameNear(time) : reader->second->frameAt(time);
    missed_ |= frame == nullptr;
    return frame;
}

void ExactFrames::keepOnly(const render::FramePlan& plan) {
    const std::vector<render::NeededFrame> needed = render::neededFrames(plan);
    std::erase_if(readers_, [&](const auto& reader) {
        return std::none_of(needed.begin(), needed.end(), [&](const render::NeededFrame& frame) { return frame.clip == reader.first; });
    });
}

}  // namespace freecut::engine
