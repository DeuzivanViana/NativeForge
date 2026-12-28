#include "tracker.h"

#include <algorithm>
#include <cmath>

namespace vigil::vision {
namespace {

constexpr int kMostMissed = 5;
constexpr float kFarthestJump = 6;  // cells between frames, beyond half of its size

// A person who stands is taller than wide. Close to the camera only the upper part fits: wide, but from the bottom edge up.
bool looksUpright(const Blob& blob, const GridSize& size) {
    const auto width = static_cast<float>(blob.box.width()), height = static_cast<float>(blob.box.height());
    const float fill = static_cast<float>(blob.cells) / (width * height);
    const float share = height / static_cast<float>(size.height);
    if (fill < 0.3f) return false;
    if (share > 0.2f && height > 1.4f * width && height < 5 * width) return true;
    return share > 0.45f && blob.box.bottom >= size.height - 1 && height > 0.75f * width;
}

float distance(const CellBox& a, const CellBox& b) { return std::hypot(a.centerX() - b.centerX(), a.centerY() - b.centerY()); }

}  // namespace

bool Track::hasTravelled() const {
    return travelled > std::max(2.0f, 0.2f * static_cast<float>(std::min(box.width(), box.height())));
}

Track* Tracker::closest(const CellBox& box, const std::array<bool, kMostTracks>& taken) {
    Track* best = nullptr;
    float bestDistance = 0;
    for (size_t i = 0; i < tracks_.size(); i++) {
        Track& track = tracks_[i];
        if (!track.active || taken[i]) continue;
        const float reach = kFarthestJump + 0.25f * static_cast<float>(track.box.width() + track.box.height() + box.width() + box.height());
        const float away = distance(track.box, box);
        if (away > reach || (best != nullptr && away >= bestDistance)) continue;
        best = &track;
        bestDistance = away;
    }
    return best;
}

Track* Tracker::freeSlot() {
    const auto free = std::find_if(tracks_.begin(), tracks_.end(), [](const Track& track) { return !track.active; });
    return free != tracks_.end() ? &*free : nullptr;
}

void Tracker::update(const std::vector<Blob>& blobs, const Scene& scene, uint32_t now) {
    std::array<bool, kMostTracks> taken{};
    for (const Blob& blob : blobs) {
        Track* track = closest(blob.box, taken);
        if (track == nullptr) {
            track = freeSlot();
            if (track == nullptr) break;
            *track = Track{};
            track->active = true;
            track->firstSeen = now;
            track->startX = blob.box.centerX();
            track->startY = blob.box.centerY();
        }
        taken[static_cast<size_t>(track - tracks_.data())] = true;

        const Appearance appearance = examine(scene, blob.box);
        track->box = blob.box;
        track->lastSeen = now;
        track->sightings++;
        track->missed = 0;
        track->asThing += appearance.cause == Appearance::Cause::Thing;
        track->asLight += appearance.cause == Appearance::Cause::Light;
        track->upright += looksUpright(blob, scene.size);
        track->moving += (appearance.moving - track->moving) * 0.3f;
        track->travelled = std::max(track->travelled, std::hypot(blob.box.centerX() - track->startX, blob.box.centerY() - track->startY));
    }
    for (size_t i = 0; i < tracks_.size(); i++) {
        if (tracks_[i].active && !taken[i] && ++tracks_[i].missed > kMostMissed) tracks_[i].active = false;
    }
}

}  // namespace vigil::vision
