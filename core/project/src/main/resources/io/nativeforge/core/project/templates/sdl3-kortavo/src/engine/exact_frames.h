#pragma once

#include <map>
#include <memory>
#include <utility>

#include "media/frame_provider.h"
#include "media/media_library.h"
#include "render/frame_plan.h"

namespace kortavo::engine {

// Every picture at exactly its time, waiting for the decoder: for exports and thumbnails.
class ExactFrames final : public media::FrameProvider {
public:
    ExactFrames(media::MediaLibrary& library, const timeline::Project& project) : library_(library), project_(project) {}

    media::FramePtr frame(timeline::ClipId clip, timeline::AssetId asset, Micros time) override;
    // Pictures from about the time, which come much faster: see VideoReader::frameNear().
    void beNear(bool near) { near_ = near; }
    // Whether a picture could not be had since the last call.
    bool missedOne() { return std::exchange(missed_, false); }
    // Closes the files that `plan` has no use for: phones decode only a few videos at once.
    void keepOnly(const render::FramePlan& plan);

private:
    media::MediaLibrary& library_;
    const timeline::Project& project_;
    std::map<timeline::ClipId, std::unique_ptr<media::VideoReader>> readers_;
    std::map<timeline::AssetId, media::FramePtr> images_;
    bool near_ = false, missed_ = false;
};

}  // namespace kortavo::engine
