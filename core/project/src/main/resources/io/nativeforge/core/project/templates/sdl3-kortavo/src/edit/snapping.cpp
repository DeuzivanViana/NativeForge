#include "edit/snapping.h"

#include <algorithm>
#include <cstdlib>

namespace kortavo::edit {

std::vector<Micros> snapTargets(const Project& project, ClipId moving, Micros playhead) {
    std::vector<Micros> targets{0, playhead};
    targets.insert(targets.end(), project.markers.begin(), project.markers.end());
    for (const Track& track : project.tracks) {
        for (const Clip& clip : track.clips) {
            if (clip.id == moving) continue;
            targets.push_back(clip.start);
            targets.push_back(clip.end());
            const auto* media = clip.as<timeline::MediaContent>();
            if (media == nullptr) continue;
            for (const Micros beat : clip.sound.beats) {
                const Micros time = clip.start + static_cast<Micros>(static_cast<double>(beat - media->sourceStart) / media->speed);
                if (clip.covers(time)) targets.push_back(time);
            }
        }
    }
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    return targets;
}

Snap snap(const std::vector<Micros>& targets, Micros time, Micros reach) {
    const auto next = std::lower_bound(targets.begin(), targets.end(), time);
    std::optional<Micros> best;
    if (next != targets.end()) best = *next;
    if (next != targets.begin() && (!best || time - *(next - 1) < *best - time)) best = *(next - 1);
    if (!best || std::llabs(*best - time) > reach) return {time, std::nullopt};
    return {*best, best};
}

Snap snapClip(const std::vector<Micros>& targets, Micros start, Micros duration, Micros reach) {
    const Snap left = snap(targets, start, reach), right = snap(targets, start + duration, reach);
    const Micros byLeft = std::llabs(left.time - start), byRight = std::llabs(right.time - start - duration);
    if (right.target && (!left.target || byRight < byLeft)) return {right.time - duration, right.target};
    return left;
}

}  // namespace kortavo::edit
