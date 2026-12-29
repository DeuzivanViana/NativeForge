#include "edit/operations.h"

#include <algorithm>
#include <cmath>

#include "timeline/properties.h"

namespace kortavo::edit {
namespace {

using timeline::Asset;
using timeline::AssetId;
using timeline::AssetKind;
using timeline::kShortestClip;
using timeline::MediaContent;
using timeline::TextContent;
using timeline::TimedWord;

constexpr Micros kPictureTime = 3 * kSecond, kLongestPicture = 3600 * kSecond;
constexpr double kSlowest = 0.1, kFastest = 10;

bool isMain(const Project& project, ClipId id) { return project.trackOf(id)->kind == TrackKind::Main; }

Clip clipOf(Project& project, timeline::Content content, Micros start, Micros duration) {
    Clip clip;
    clip.id = project.newId<ClipId>();
    clip.start = std::max<Micros>(start, 0);
    clip.duration = duration;
    clip.content = std::move(content);
    return clip;
}

Clip clipOf(Project& project, AssetId id, Micros start) {
    const Asset* asset = project.asset(id);
    const Micros length = asset->kind == AssetKind::Image ? kPictureTime : std::max(asset->duration, kShortestClip);
    MediaContent media;
    media.asset = id;
    return clipOf(project, media, start, length);
}

// The place in the main track of the cut nearest to `at`.
std::vector<Clip>::iterator nearestCut(Track& main, Micros at) {
    return std::find_if(main.clips.begin(), main.clips.end(), [at](const Clip& clip) { return at < clip.start + clip.duration / 2; });
}

ClipId insert(Project& project, Clip clip) {
    const ClipId id = clip.id;
    changeMain(project, [&](Track& main) { main.clips.insert(nearestCut(main, clip.start), std::move(clip)); });
    return id;
}

// The words of a caption after a cut at `local`. A word belongs to the side its middle is on.
void cutWords(TextContent& left, TextContent& right, Micros local) {
    if (left.words.empty()) return;
    const std::vector<TimedWord> words = std::move(left.words);
    left.words.clear();
    right.words.clear();
    left.text.clear();
    right.text.clear();
    for (TimedWord word : words) {
        const bool isLeft = (word.start + word.end) / 2 < local;
        TextContent& side = isLeft ? left : right;
        if (!side.text.empty()) side.text += ' ';
        side.text += word.text;
        const Micros origin = isLeft ? 0 : local;
        word.start = std::max<Micros>(word.start - origin, 0);
        word.end = isLeft ? std::min(word.end, local) : word.end - origin;
        side.words.push_back(std::move(word));
    }
}

// The stretches of its effects after `local` was cut off the start (which may be under 0), or everything after `local`.
void dropEffectsBefore(Clip& clip, Micros local) {
    std::erase_if(clip.look.effects, [local](const timeline::EffectUse& use) { return use.to != 0 && use.to <= local; });
    for (timeline::EffectUse& use : clip.look.effects) {
        if (use.from > 0) use.from = std::max<Micros>(use.from - local, 0);
        if (use.to != 0) use.to -= local;
    }
}
void dropEffectsAfter(Clip& clip, Micros local) {
    std::erase_if(clip.look.effects, [local](const timeline::EffectUse& use) { return use.from >= local; });
    for (timeline::EffectUse& use : clip.look.effects) {
        if (use.to >= local) use.to = 0;
    }
}

// Cuts `local` off the start of a clip, which stays where it is.
void dropStart(Clip& clip, Micros local) {
    if (auto* media = clip.as<MediaContent>()) media->sourceStart = std::max<Micros>(0, timeline::sourceTimeAt(*media, local));
    timeline::forEachAnimated(clip, [local](timeline::Animated& property) { property = property.from(local); });
    dropEffectsBefore(clip, local);
    if (auto* text = clip.as<TextContent>()) {
        for (TimedWord& word : text->words) {
            word.start = std::max<Micros>(word.start - local, 0);
            word.end = std::max<Micros>(word.end - local, 0);
        }
    }
    clip.duration -= local;
}

// How far the start of a clip can go back, as a (negative) time in the clip: to where its file begins.
Micros earliestStart(const Project& project, const Clip& clip) {
    if (!timeline::longestFor(project, clip)) return clip.duration - kLongestPicture;  // no file, hardly a limit
    const auto* media = clip.as<MediaContent>();
    return -static_cast<Micros>(static_cast<double>(media->sourceStart) / media->speed);
}

void fitFades(Clip& clip) {
    clip.sound.fadeIn = std::min(clip.sound.fadeIn, clip.duration);
    clip.sound.fadeOut = std::min(clip.sound.fadeOut, clip.duration - clip.sound.fadeIn);
}

void fitTransitions(Project& project) {
    for (Clip& clip : project.main().clips) clip.transitionTime = std::min(clip.transitionTime, std::max(longestTransition(project, clip.id), kShortestClip));
}

}  // namespace

// ---------------------------------------------------------------- adding

AssetId addAsset(Project& project, Asset asset) {
    const auto same = std::find_if(project.assets.begin(), project.assets.end(), [&](const Asset& a) { return a.path == asset.path; });
    if (same != project.assets.end()) return same->id;
    asset.id = project.newId<AssetId>();
    project.assets.push_back(std::move(asset));
    return project.assets.back().id;
}

ClipId insertIntoMain(Project& project, AssetId asset, Micros at) { return insert(project, clipOf(project, asset, at)); }

ClipId insertContentIntoMain(Project& project, timeline::Content content, Micros at, Micros duration) {
    return insert(project, clipOf(project, std::move(content), at, duration));
}

ClipId addMedia(Project& project, AssetId asset, Micros at) {
    Clip clip = clipOf(project, asset, at);
    const ClipId id = clip.id;
    const TrackKind kind = naturalTrack(project, clip);
    if (kind == TrackKind::Overlay) clip.look.transform.scale = 0.5f;  // so the main picture stays in sight
    place(project, std::move(clip), kind);
    return id;
}

ClipId addClip(Project& project, timeline::Content content, Micros at, Micros duration) {
    Clip clip = clipOf(project, std::move(content), at, duration);
    const ClipId id = clip.id;
    const TrackKind kind = naturalTrack(project, clip);
    place(project, std::move(clip), kind);
    return id;
}

// ---------------------------------------------------------------- cutting

Status split(Project& project, ClipId id, Micros at, ClipId* right) {
    Clip* clip = project.clip(id);
    if (clip == nullptr) return Status::failure("Select a clip to split");
    const Micros local = at - clip->start;
    if (local < kShortestClip || local > clip->duration - kShortestClip) return Status::failure("Move the playhead further into the clip to split it");

    Clip second = *clip;
    second.id = project.newId<ClipId>();
    second.start = at;
    dropStart(second, local);
    second.look.motion.in.clear();
    second.sound.fadeIn = 0;

    clip->duration = local;
    timeline::forEachAnimated(*clip, [local](timeline::Animated& property) { property = property.until(local); });
    dropEffectsAfter(*clip, local);
    clip->look.motion.out.clear();
    clip->sound.fadeOut = 0;
    clip->transition = {};
    if (auto* text = clip->as<TextContent>()) {
        // Again from the whole list: dropStart() only moved the times.
        cutWords(*text, *second.as<TextContent>(), local);
    }
    fitFades(*clip);
    fitFades(second);
    if (right != nullptr) *right = second.id;
    std::vector<Clip>& clips = project.trackOf(id)->clips;
    const auto after = std::find_if(clips.begin(), clips.end(), [id](const Clip& c) { return c.id == id; }) + 1;
    clips.insert(after, std::move(second));
    fitTransitions(project);
    return Status::success();
}

void remove(Project& project, ClipId id) {
    if (project.clip(id) == nullptr) return;
    if (isMain(project, id)) {
        changeMain(project, [id](Track& main) { std::erase_if(main.clips, [id](const Clip& clip) { return clip.id == id; }); });
        fitTransitions(project);
    } else {
        take(project, id);
        removeEmptyTracks(project);
    }
}

ClipId duplicate(Project& project, ClipId id) {
    Clip copy = *project.clip(id);
    copy.id = project.newId<ClipId>();
    const ClipId copyId = copy.id;
    if (isMain(project, id)) {
        changeMain(project, [&](Track& main) {
            const auto original = std::find_if(main.clips.begin(), main.clips.end(), [id](const Clip& clip) { return clip.id == id; });
            original->transition = {};
            main.clips.insert(original + 1, std::move(copy));
        });
    } else {
        copy.start = copy.end();
        const Track* track = project.trackOf(id);
        place(project, std::move(copy), track->kind, track->id);
    }
    return copyId;
}

void trimStart(Project& project, ClipId id, Micros at) {
    Clip* clip = project.clip(id);
    const Micros local = std::min(at - clip->start, clip->duration - kShortestClip);
    Micros cut = std::max(local, earliestStart(project, *clip));
    if (isMain(project, id)) {
        changeMain(project, [&](Track& main) {
            for (Clip& c : main.clips) {
                if (c.id != id) continue;
                dropStart(c, cut);
                fitFades(c);
            }
        });
        fitTransitions(project);
        return;
    }
    cut = std::max(cut, -clip->start);
    for (const Clip& other : project.trackOf(id)->clips) {
        if (other.id != id && other.end() <= clip->start) cut = std::max(cut, other.end() - clip->start);
    }
    dropStart(*clip, cut);
    clip->start += cut;
    fitFades(*clip);
}

void trimEnd(Project& project, ClipId id, Micros at) {
    Clip* clip = project.clip(id);
    Micros duration = std::max(at - clip->start, kShortestClip);
    if (const auto longest = timeline::longestFor(project, *clip)) duration = std::min(duration, std::max(*longest, kShortestClip));
    const auto apply = [&duration](Clip& c) {
        c.duration = duration;
        fitFades(c);
    };
    if (isMain(project, id)) {
        changeMain(project, [&](Track& main) {
            for (Clip& c : main.clips) {
                if (c.id == id) apply(c);
            }
        });
        fitTransitions(project);
        return;
    }
    for (const Clip& other : project.trackOf(id)->clips) {
        if (other.id != id && other.start >= clip->end()) duration = std::min(duration, other.start - clip->start);
    }
    apply(*clip);
}

void cutOut(Project& project, const std::vector<Span>& spans) {
    // From the last to the first, so that the times of the others stay right.
    for (auto span = spans.rbegin(); span != spans.rend(); ++span) {
        for (const Micros at : {span->to, span->from}) {
            if (const Clip* clip = project.clipAt(project.main(), at)) (void)split(project, clip->id, at);
        }
        std::vector<ClipId> inside;
        for (const Clip& clip : project.main().clips) {
            const Micros middle = clip.start + clip.duration / 2;
            if (middle > span->from && middle < span->to && clip.start >= span->from - kShortestClip && clip.end() <= span->to + kShortestClip) inside.push_back(clip.id);
        }
        for (const ClipId id : inside) remove(project, id);
    }
}

// ---------------------------------------------------------------- moving

void moveTo(Project& project, ClipId id, Micros start, int lanes) {
    std::vector<timeline::TrackId> tracks;  // of the same kind
    const TrackKind kind = project.trackOf(id)->kind;
    int from = 0;
    for (const Track& track : project.tracks) {
        if (track.kind != kind) continue;
        if (track.id == project.trackOf(id)->id) from = static_cast<int>(tracks.size());
        tracks.push_back(track.id);
    }
    Clip clip = take(project, id);
    clip.start = std::max<Micros>(start, 0);
    const int to = from + lanes;
    if (to >= static_cast<int>(tracks.size()) || to < 0) {
        // Past the last one: a track of its own.
        const auto place = std::find_if(project.tracks.begin(), project.tracks.end(), [&](const Track& t) { return to < 0 ? t.kind == kind : t.kind > kind; });
        project.tracks.insert(place, Track{.id = project.newId<timeline::TrackId>(), .kind = kind, .clips = {std::move(clip)}});
    } else {
        place(project, std::move(clip), kind, tracks[static_cast<size_t>(to)]);
    }
    removeEmptyTracks(project);
}

void reorder(Project& project, ClipId id, Micros at) {
    changeMain(project, [&](Track& main) {
        const auto found = std::find_if(main.clips.begin(), main.clips.end(), [id](const Clip& clip) { return clip.id == id; });
        Clip clip = std::move(*found);
        main.clips.erase(found);
        // The others are still where they were, with a hole where this one was.
        main.clips.insert(nearestCut(main, at), std::move(clip));
    });
    fitTransitions(project);
}

Status liftToOverlay(Project& project, ClipId id) {
    if (!isMain(project, id)) return Status::failure("This clip is an overlay already");
    if (project.main().clips.size() == 1) return Status::failure("The main track needs a clip: add another one first");
    Clip clip = *project.clip(id);
    remove(project, id);
    clip.transition = {};
    clip.look.transform.scale = 0.5f;
    place(project, std::move(clip), TrackKind::Overlay);
    return Status::success();
}

void reform(Project& project, ClipId id, const std::function<void(Clip&)>& change) {
    const timeline::TrackId home = project.trackOf(id)->id;
    Clip clip = take(project, id);
    change(clip);
    const TrackKind kind = naturalTrack(project, clip);
    place(project, std::move(clip), kind, home);
    removeEmptyTracks(project);
}

Status dropToMain(Project& project, ClipId id) {
    if (project.trackOf(id)->kind != TrackKind::Overlay) return Status::failure("Only pictures and videos go to the main track");
    Clip clip = take(project, id);
    clip.look.transform = {};
    removeEmptyTracks(project);
    insert(project, std::move(clip));
    return Status::success();
}

// ---------------------------------------------------------------- media

int setPictureTimes(Project& project, Micros duration) {
    int count = 0;
    changeMain(project, [&](Track& main) {
        for (Clip& clip : main.clips) {
            const auto* media = clip.as<MediaContent>();
            const Asset* asset = media == nullptr ? nullptr : project.asset(media->asset);
            if (asset == nullptr || asset->kind != AssetKind::Image) continue;
            clip.duration = std::max(duration, kShortestClip);
            count++;
        }
    });
    return count;
}

void setSpeed(Project& project, ClipId id, double speed) {
    speed = std::clamp(speed, kSlowest, kFastest);
    const auto apply = [speed](Clip& clip) {
        auto* media = clip.as<MediaContent>();
        if (media == nullptr || media->frozen) return;
        const double factor = media->speed / speed;
        media->speed = speed;
        clip.duration = std::max(kShortestClip, static_cast<Micros>(std::llround(static_cast<double>(clip.duration) * factor)));
        timeline::forEachAnimated(clip, [factor](timeline::Animated& property) { property.stretch(factor); });
        for (timeline::EffectUse& use : clip.look.effects) {
            use.from = static_cast<Micros>(static_cast<double>(use.from) * factor);
            if (use.to != 0) use.to = std::max<Micros>(static_cast<Micros>(static_cast<double>(use.to) * factor), use.from + 1);
        }
        fitFades(clip);
    };
    if (isMain(project, id)) {
        changeMain(project, [&](Track& main) {
            for (Clip& clip : main.clips) {
                if (clip.id == id) apply(clip);
            }
        });
        fitTransitions(project);
        return;
    }
    const Track* track = project.trackOf(id);
    const TrackKind kind = track->kind;
    const timeline::TrackId home = track->id;
    Clip clip = take(project, id);
    apply(clip);
    place(project, std::move(clip), kind, home);  // a slower clip may no longer fit where it was
    removeEmptyTracks(project);
}

Status freezeFrame(Project& project, ClipId id, Micros at, Micros duration, ClipId* still) {
    const Clip* clip = project.clip(id);
    const auto* media = clip == nullptr ? nullptr : clip->as<MediaContent>();
    const Asset* asset = media == nullptr ? nullptr : project.asset(media->asset);
    if (asset == nullptr || asset->kind != AssetKind::Video || media->frozen) return Status::failure("Only a video can be frozen");
    if (!isMain(project, id)) return Status::failure("Only clips of the main track can be frozen");

    Clip frozen = *clip;
    frozen.id = project.newId<ClipId>();
    auto* content = frozen.as<MediaContent>();
    content->sourceStart = timeline::sourceTimeAt(*content, at - frozen.start);
    content->frozen = true;
    timeline::forEachAnimated(frozen, [local = at - frozen.start](timeline::Animated& property) { property = property.at(local); });
    std::erase_if(frozen.look.effects, [local = at - frozen.start](const timeline::EffectUse& use) { return !use.covers(local); });
    for (timeline::EffectUse& use : frozen.look.effects) use.from = use.to = 0;
    frozen.look.motion = {};
    frozen.sound = {};
    frozen.transition = {};
    frozen.duration = duration;
    if (still != nullptr) *still = frozen.id;

    if (Status status = split(project, id, at); !status.ok()) return status;
    changeMain(project, [&](Track& main) {
        const auto left = std::find_if(main.clips.begin(), main.clips.end(), [id](const Clip& c) { return c.id == id; });
        main.clips.insert(left + 1, std::move(frozen));
    });
    return Status::success();
}

Status detachAudio(Project& project, ClipId id, ClipId* sound) {
    Clip* clip = project.clip(id);
    if (clip == nullptr || !timeline::makesSound(project, *clip) || project.trackOf(id)->kind == TrackKind::Audio) {
        return Status::failure("This clip has no sound to detach");
    }
    Clip detached = *clip;
    detached.id = project.newId<ClipId>();
    detached.look = {};
    detached.transition = {};
    if (sound != nullptr) *sound = detached.id;
    clip->sound.muted = true;
    place(project, std::move(detached), TrackKind::Audio);
    return Status::success();
}

Status replaceMedia(Project& project, ClipId id, AssetId asset) {
    Clip* clip = project.clip(id);
    auto* media = clip == nullptr ? nullptr : clip->as<MediaContent>();
    const Asset* next = project.asset(asset);
    if (media == nullptr || next == nullptr) return Status::failure("This clip shows no file to replace");
    if ((next->kind == AssetKind::Audio) != (project.trackOf(id)->kind == TrackKind::Audio)) return Status::failure("Sound and pictures cannot replace each other");
    media->asset = asset;
    media->sourceStart = 0;
    media->frozen = false;
    clip->sound.beats.clear();
    trimEnd(project, id, clip->end());  // the new file may be shorter
    return Status::success();
}

// ---------------------------------------------------------------- transitions

Micros longestTransition(const Project& project, ClipId id) {
    const std::vector<Clip>& clips = project.main().clips;
    const auto clip = std::find_if(clips.begin(), clips.end(), [id](const Clip& c) { return c.id == id; });
    if (clip == clips.end() || clip + 1 == clips.end()) return 0;
    // Half of it lies in each clip, and each clip may have one on both sides.
    return std::min({clip->duration, (clip + 1)->duration, 3 * kSecond});
}

void setTransition(Project& project, ClipId id, const std::string& transition, Micros duration) {
    const Micros longest = longestTransition(project, id);
    if (longest == 0) return;
    Clip* clip = project.clip(id);
    clip->transition.id = transition;
    clip->transitionTime = std::clamp(duration, std::min(kShortestClip, longest), longest);
}

void setAllTransitions(Project& project, const std::string& transition, Micros duration) {
    for (size_t i = 0; i + 1 < project.main().clips.size(); i++) setTransition(project, project.main().clips[i].id, transition, duration);
}

}  // namespace kortavo::edit
