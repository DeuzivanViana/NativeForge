#include "edit/reversal.h"

#include <algorithm>

namespace kortavo::edit {
namespace {

using timeline::Asset;
using timeline::MediaContent;

// Where a moment of either file lies in the other one. The two directions are the same sum.
Micros mirrored(const Asset& reversed, Micros time) { return reversed.reversedStart + reversed.duration - time; }

constexpr Micros kSlack = kSecond / 10;  // files are never exactly as long as they were meant to be

}  // namespace

const Asset* otherWayAround(const timeline::Project& project, const timeline::Clip& clip) {
    const auto* media = clip.as<MediaContent>();
    const Asset* asset = media == nullptr ? nullptr : project.asset(media->asset);
    if (asset == nullptr) return nullptr;
    if (const Asset* original = project.asset(asset->reversedOf)) return original;
    const Micros from = media->sourceStart, to = from + timeline::sourceLength(*media, clip.duration);
    const auto fits = std::find_if(project.assets.begin(), project.assets.end(), [&](const Asset& other) {
        return other.reversedOf == asset->id && other.kind == asset->kind && other.reversedStart <= from + kSlack && other.reversedStart + other.duration >= to - kSlack;
    });
    return fits == project.assets.end() ? nullptr : &*fits;
}

Status turnAround(timeline::Project& project, timeline::ClipId id, timeline::AssetId other) {
    timeline::Clip* clip = project.clip(id);
    auto* media = clip == nullptr ? nullptr : clip->as<MediaContent>();
    const Asset *from = media == nullptr ? nullptr : project.asset(media->asset), *to = project.asset(other);
    if (from == nullptr || to == nullptr || (from->reversedOf != to->id && to->reversedOf != from->id)) return Status::failure("This clip cannot be reversed");
    const Asset& reversed = to->reversedOf == from->id ? *to : *from;
    const Micros end = media->sourceStart + timeline::sourceLength(*media, clip->duration);
    media->asset = to->id;
    media->sourceStart = std::max<Micros>(mirrored(reversed, end), 0);
    media->steady = 0;  // it was measured in the other file
    for (Micros& beat : clip->sound.beats) beat = mirrored(reversed, beat);
    std::reverse(clip->sound.beats.begin(), clip->sound.beats.end());
    if (const auto longest = timeline::longestFor(project, *clip)) clip->duration = std::min(clip->duration, std::max(*longest, timeline::kShortestClip));
    return Status::success();
}

}  // namespace kortavo::edit
