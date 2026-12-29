#include "studio/stabilizing.h"

#include <algorithm>
#include <memory>

#include "engine/motion_finder.h"

namespace kortavo::studio {
namespace {

using timeline::MediaContent;
using timeline::MotionPath;

constexpr float kUsual = 0.5f;
constexpr Micros kSlack = kSecond / 5;

struct Part {
    Micros from, to;
};
Part partOf(const timeline::Clip& clip) {
    const auto& media = *clip.as<MediaContent>();
    return {media.sourceStart, media.sourceStart + timeline::sourceLength(media, clip.duration)};
}

void setSteady(Session& session, timeline::ClipId id, const timeline::SharedPath* found) {
    session.change([&](timeline::Project& project) {
        timeline::Clip* clip = project.clip(id);
        if (clip == nullptr) return;
        auto& media = *clip->as<MediaContent>();
        media.steady = kUsual;
        if (found == nullptr) return;
        for (timeline::Asset& asset : project.assets) {
            if (asset.id == media.asset) asset.motion = *found;
        }
    });
}

}  // namespace

bool motionKnown(const timeline::Project& project, const timeline::Clip& clip) {
    const auto* media = clip.as<MediaContent>();
    const timeline::Asset* asset = media == nullptr ? nullptr : project.asset(media->asset);
    if (asset == nullptr || !asset->motion) return false;
    const Part part = partOf(clip);
    return asset->motion->from <= part.from + kSlack && asset->motion->end() >= std::min(part.to, asset->duration) - kSlack;
}

void stabilize(Session& session, Worker& worker) {
    const timeline::Clip* clip = session.selected();
    const auto* media = clip == nullptr ? nullptr : clip->as<MediaContent>();
    const timeline::Asset* asset = media == nullptr ? nullptr : session.project().asset(media->asset);
    if (asset == nullptr) return;
    if (motionKnown(session.project(), *clip)) return setSteady(session, clip->id, nullptr);
    session.pause();
    // Together with what is known already: other clips of the file use it.
    Part part = partOf(*clip);
    if (asset->motion) part = {std::min(part.from, asset->motion->from), std::max(part.to, asset->motion->end())};
    part.to = std::min(part.to, asset->duration);
    auto path = std::make_shared<MotionPath>();
    Tools& tools = session.tools();
    worker.run(
        "Following the camera",
        [&tools, path, part, video = *asset](Progress& progress) { return engine::findMotion(video, part.from, part.to, tools.library, tools.graphics, progress, *path); },
        [&session, path, id = clip->id](const Status& status) {
            if (!status.ok()) return session.say(status);
            const timeline::SharedPath found{path};
            setSteady(session, id, &found);
        });
}

}  // namespace kortavo::studio
