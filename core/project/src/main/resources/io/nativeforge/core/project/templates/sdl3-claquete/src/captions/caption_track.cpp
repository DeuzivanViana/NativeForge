#include "captions/caption_track.h"

#include <algorithm>

#include "edit/placement.h"

namespace claquete::captions {
namespace {

using timeline::Clip;
using timeline::TextContent;
using timeline::Track;
using timeline::TrackKind;

constexpr float kSizeOfWidth = 0.06f, kLargest = 0.055f;

const Track* captionTrack(const timeline::Project& project) {
    const auto found = std::find_if(project.tracks.begin(), project.tracks.end(), [](const Track& track) { return track.kind == TrackKind::Caption; });
    return found == project.tracks.end() ? nullptr : &*found;
}

}  // namespace

Clip defaultCaption(const timeline::Canvas& canvas) {
    Clip clip;
    TextContent text;
    text.style.size = std::min(kSizeOfWidth * canvas.aspect(), kLargest);
    text.style.outline = 0.09f;
    clip.look.transform.y = 0.3f;
    clip.content = text;
    return clip;
}

void addToProject(timeline::Project& project, const std::vector<Cue>& cues, bool replace) {
    const Track* track = captionTrack(project);
    const Clip like = track != nullptr && !track->clips.empty() ? track->clips.front() : defaultCaption(project.canvas);
    if (replace) {
        std::erase_if(project.tracks, [](const Track& t) { return t.kind == TrackKind::Caption; });
    }
    for (size_t i = 0; i < cues.size(); i++) {
        const Cue& cue = cues[i];
        Clip clip = like;
        clip.id = project.newId<timeline::ClipId>();
        clip.start = cue.start;
        const Micros end = i + 1 < cues.size() ? std::min(cue.end, cues[i + 1].start) : cue.end;
        clip.duration = std::max(end - cue.start, timeline::kShortestClip);
        auto* text = clip.as<TextContent>();
        text->text = cue.text;
        text->words = cue.words;
        edit::place(project, std::move(clip), TrackKind::Caption);
    }
}

std::vector<Cue> fromProject(const timeline::Project& project) {
    std::vector<Cue> cues;
    for (const Track& track : project.tracks) {
        if (track.kind != TrackKind::Caption) continue;
        for (const Clip& clip : track.clips) cues.push_back({clip.start, clip.end(), clip.as<TextContent>()->text, clip.as<TextContent>()->words});
    }
    std::stable_sort(cues.begin(), cues.end(), [](const Cue& a, const Cue& b) { return a.start < b.start; });
    return cues;
}

void styleAll(timeline::Project& project, const Clip& like) {
    const Clip source = like;  // it may be one of those that change
    const auto* model = source.as<TextContent>();
    for (Track& track : project.tracks) {
        if (track.kind != TrackKind::Caption) continue;
        for (Clip& clip : track.clips) {
            auto* text = clip.as<TextContent>();
            text->style = model->style;
            text->karaoke = model->karaoke;
            clip.look = source.look;
        }
    }
}

}  // namespace claquete::captions
