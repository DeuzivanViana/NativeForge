#include "timeline/project.h"

#include <algorithm>
#include <utility>

namespace claquete::timeline {

Micros sourceLength(const MediaContent& media, Micros duration) {
    return media.frozen ? 0 : static_cast<Micros>(static_cast<double>(duration) * media.speed);
}

Micros sourceTimeAt(const MediaContent& media, Micros local) { return media.sourceStart + sourceLength(media, local); }

Micros Project::duration() const {
    Micros end = 0;
    for (const Track& track : tracks) {
        if (!track.clips.empty()) end = std::max(end, track.clips.back().end());
    }
    return end;
}

const Asset* Project::asset(AssetId id) const {
    const auto found = std::find_if(assets.begin(), assets.end(), [id](const Asset& asset) { return asset.id == id; });
    return found == assets.end() ? nullptr : &*found;
}

const Clip* Project::clip(ClipId id) const {
    if (id == ClipId::None) return nullptr;
    for (const Track& track : tracks) {
        for (const Clip& clip : track.clips) {
            if (clip.id == id) return &clip;
        }
    }
    return nullptr;
}

Clip* Project::clip(ClipId id) { return const_cast<Clip*>(std::as_const(*this).clip(id)); }

const Track* Project::trackOf(ClipId id) const {
    for (const Track& track : tracks) {
        if (std::any_of(track.clips.begin(), track.clips.end(), [id](const Clip& clip) { return clip.id == id; })) return &track;
    }
    return nullptr;
}

Track* Project::trackOf(ClipId id) { return const_cast<Track*>(std::as_const(*this).trackOf(id)); }

const Clip* Project::clipAt(const Track& track, Micros time) const {
    const auto found = std::find_if(track.clips.begin(), track.clips.end(), [time](const Clip& clip) { return clip.covers(time); });
    return found == track.clips.end() ? nullptr : &*found;
}

std::optional<Micros> longestFor(const Project& project, const Clip& clip) {
    const auto* media = clip.as<MediaContent>();
    if (media == nullptr || media->frozen) return std::nullopt;
    const Asset* asset = project.asset(media->asset);
    if (asset == nullptr || asset->kind == AssetKind::Image) return std::nullopt;
    return static_cast<Micros>(static_cast<double>(asset->duration - media->sourceStart) / media->speed);
}

bool makesSound(const Project& project, const Clip& clip) {
    const auto* media = clip.as<MediaContent>();
    if (media == nullptr || media->frozen || clip.sound.muted) return false;
    const Asset* asset = project.asset(media->asset);
    return asset != nullptr && asset->hasAudio;
}

}  // namespace claquete::timeline
