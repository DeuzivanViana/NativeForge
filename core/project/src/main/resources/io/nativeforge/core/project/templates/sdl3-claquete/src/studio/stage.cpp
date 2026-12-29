#include "studio/stage.h"

#include <algorithm>

namespace claquete::studio {
namespace {

constexpr Micros kAhead = kSecond * 8 / 10;  // a phone needs about half of that to open a video

// What the clips that begin soon show first, so that their decoders are ready.
std::vector<render::NeededFrame> comingUp(const timeline::Project& project, Micros time) {
    std::vector<render::NeededFrame> coming;
    for (const timeline::Track& track : project.tracks) {
        if (track.kind == timeline::TrackKind::Audio) continue;
        const timeline::Clip* before = nullptr;
        for (const timeline::Clip& clip : track.clips) {
            // A transition shows the clip half of its length early.
            const Micros early = before != nullptr && !before->transition.id.empty() ? before->transitionTime / 2 : 0;
            before = &clip;
            const Micros first = clip.start - early;
            if (clip.as<timeline::MediaContent>() == nullptr || first <= time || first > time + kAhead) continue;
            for (const render::NeededFrame& needed : render::neededFrames(render::planFrame(project, first))) {
                if (needed.clip == clip.id) coming.push_back(needed);
            }
        }
    }
    return coming;
}

}  // namespace

unsigned Stage::paint(const timeline::Project& project, Micros time, int width, int height) {
    if (!painter_) painter_ = graphics_.makePainter();
    const render::FramePlan plan = render::planFrame(project, time);
    frames_.request(project, plan, comingUp(project, time));
    painter_->paint(plan, frames_, width, height);
    return painter_->texture();
}

const std::vector<render::Outline>& Stage::outlines() const {
    static const std::vector<render::Outline> none;
    return painter_ ? painter_->outlines() : none;
}

}  // namespace claquete::studio
