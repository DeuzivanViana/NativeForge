#include "edit/placement.h"

#include <algorithm>
#include <vector>

namespace claquete::edit {
namespace {

using timeline::AssetKind;

// Something that lies over a main clip, and how far from its start.
struct Anchor {
    ClipId clip, main;
    Micros offset;
};

std::vector<Anchor> anchorsOf(const Project& project) {
    std::vector<Anchor> anchors;
    for (const Track& track : project.tracks) {
        if (track.kind == TrackKind::Main || track.kind == TrackKind::Audio) continue;
        for (const Clip& clip : track.clips) {
            if (const Clip* under = project.clipAt(project.main(), clip.start)) anchors.push_back({clip.id, under->id, clip.start - under->start});
        }
    }
    return anchors;
}

void closeGaps(Track& main) {
    Micros at = 0;
    for (Clip& clip : main.clips) {
        clip.start = at;
        at = clip.end();
    }
}

void follow(Project& project, const std::vector<Anchor>& anchors) {
    std::vector<std::pair<Clip, timeline::TrackId>> moved;
    for (const Anchor& anchor : anchors) {
        const Clip *clip = project.clip(anchor.clip), *main = project.clip(anchor.main);
        if (clip == nullptr || main == nullptr) continue;
        // Over a part that was trimmed away, it stays at the edge that is left.
        const Micros start = main->start + std::clamp<Micros>(anchor.offset, 0, main->duration);
        if (start == clip->start) continue;
        const timeline::TrackId track = project.trackOf(anchor.clip)->id;
        moved.emplace_back(take(project, anchor.clip), track);
        moved.back().first.start = start;
    }
    // All are off their tracks before the first is placed, so they do not block each other.
    for (auto& [clip, track] : moved) {
        const auto home = std::find_if(project.tracks.begin(), project.tracks.end(), [id = track](const Track& t) { return t.id == id; });
        place(project, std::move(clip), home->kind, track);
    }
    removeEmptyTracks(project);
}

}  // namespace

TrackKind naturalTrack(const Project& project, const Clip& clip) {
    if (clip.as<timeline::TextContent>() != nullptr) return TrackKind::Text;
    if (clip.as<timeline::EffectContent>() != nullptr) return TrackKind::Effect;
    if (const auto* media = clip.as<timeline::MediaContent>()) {
        const timeline::Asset* asset = project.asset(media->asset);
        if (asset != nullptr && asset->kind == AssetKind::Audio) return TrackKind::Audio;
    }
    return TrackKind::Overlay;
}

bool hasRoom(const Track& track, Micros start, Micros end, ClipId except) {
    return std::none_of(track.clips.begin(), track.clips.end(),
                        [&](const Clip& clip) { return clip.id != except && clip.start < end && start < clip.end(); });
}

void place(Project& project, Clip clip, TrackKind kind, timeline::TrackId preferred) {
    const auto fits = [&](const Track& track) { return track.kind == kind && hasRoom(track, clip.start, clip.end()); };
    auto& tracks = project.tracks;
    auto track = std::find_if(tracks.begin(), tracks.end(), [&](const Track& t) { return t.id == preferred && fits(t); });
    if (track == tracks.end()) track = std::find_if(tracks.begin(), tracks.end(), fits);
    if (track == tracks.end()) {
        const auto after = std::find_if(tracks.begin(), tracks.end(), [kind](const Track& t) { return t.kind > kind; });
        track = tracks.insert(after, Track{project.newId<timeline::TrackId>(), kind, {}, false, false});
    }
    const auto before = std::find_if(track->clips.begin(), track->clips.end(), [&](const Clip& c) { return c.start > clip.start; });
    track->clips.insert(before, std::move(clip));
}

Clip take(Project& project, ClipId id) {
    std::vector<Clip>& clips = project.trackOf(id)->clips;
    const auto found = std::find_if(clips.begin(), clips.end(), [id](const Clip& clip) { return clip.id == id; });
    Clip clip = std::move(*found);
    clips.erase(found);
    return clip;
}

void removeEmptyTracks(Project& project) {
    std::erase_if(project.tracks, [](const Track& track) { return track.clips.empty() && track.kind != TrackKind::Main; });
}

void changeMain(Project& project, const std::function<void(Track& main)>& change) {
    const std::vector<Anchor> anchors = project.linked ? anchorsOf(project) : std::vector<Anchor>{};
    change(project.main());
    closeGaps(project.main());
    follow(project, anchors);
}

}  // namespace claquete::edit
