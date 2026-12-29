#include "render/frame_plan.h"

#include <algorithm>
#include <cmath>

#include "base/text.h"
#include "captions/cue_layout.h"

namespace claquete::render {
namespace {

using timeline::Asset;
using timeline::AssetKind;
using timeline::Clip;
using timeline::Project;
using timeline::Track;
using timeline::TrackKind;

constexpr float kShapeSize = 0.3f;  // of the canvas height
constexpr Micros kLastFrame = kSecond / 30;
constexpr int kMostDetail = 4;
constexpr float kTextRoom = 0.9f;   // of the canvas width

float part(Micros time, Micros of) { return of <= 0 ? 1.0f : static_cast<float>(std::clamp(toSeconds(time) / toSeconds(of), 0.0, 1.0)); }

Pose poseOf(const Clip& clip, Micros local) {
    Pose pose;
    const timeline::Motion& motion = clip.look.motion;
    // Both have room, even in a clip shorter than the two.
    const Micros in = std::min(motion.inTime, clip.duration / 2), out = std::min(motion.outTime, clip.duration / 2);
    if (const EntranceEntry* entrance = findEntrance(motion.in); entrance != nullptr && local < in) entrance->pose(1 - part(local, in), pose);
    if (const EntranceEntry* exit = findEntrance(motion.out); exit != nullptr && clip.duration - local < out) exit->pose(1 - part(clip.duration - local, out), pose);
    if (const LoopEntry* loop = findLoop(motion.loop)) loop->pose(static_cast<float>(toSeconds(std::max<Micros>(local, 0))), pose);
    return pose;
}

// The largest size of these proportions inside the canvas, in canvas heights.
void fitInside(Layer& layer, float aspect, float canvasAspect) {
    layer.height = std::min(1.0f, canvasAspect / aspect);
    layer.width = layer.height * aspect;
}

int spokenWord(const timeline::TextContent& text, const Clip& clip, Micros local) {
    const std::vector<timeline::TimedWord> words = text.words.empty() ? captions::spreadWords(text.text, clip.duration) : text.words;
    int spoken = -1;
    for (size_t i = 0; i < words.size() && words[i].start <= local; i++) spoken = static_cast<int>(i);
    return spoken;
}

TextSource textOf(const timeline::TextContent& text, const Clip& clip, Micros local, float letters, float scale, float maxWidth) {
    TextSource source{text.text, text.style, text.karaoke, -1, std::string::npos, maxWidth, 1};
    if (text.karaoke != timeline::Karaoke::None) source.spokenWord = spokenWord(text, clip, local);
    if (letters < 1) source.characters = static_cast<size_t>(letters * static_cast<float>(characterCount(text.text)));
    while (source.detail < kMostDetail && static_cast<float>(source.detail) < scale * 0.8f) source.detail *= 2;
    return source;
}

// `local` may lie a little outside of the clip in a transition.
Layer layerOf(const Project& project, const Clip& clip, Micros local, bool isMain) {
    const timeline::Look& look = clip.look;
    const timeline::Transform& transform = look.transform;
    const Micros inside = std::clamp<Micros>(local, 0, clip.duration);
    const Pose pose = poseOf(clip, inside);
    Layer layer;
    layer.clip = clip.id;
    layer.x = transform.x.at(inside) + pose.x;
    layer.y = transform.y.at(inside) + pose.y;
    layer.scale = transform.scale.at(inside) * pose.scale;
    layer.rotation = transform.rotation.at(inside) + pose.rotation;
    layer.opacity = std::clamp(transform.opacity.at(inside) * pose.opacity, 0.0f, 1.0f);
    layer.flipX = transform.flipX;
    layer.flipY = transform.flipY;
    layer.blur = pose.blur;
    layer.shown = pose.shown;
    layer.crop = look.crop;
    layer.adjust = look.adjust;
    layer.filter = look.filter;
    layer.effect = look.effect;
    layer.mask = look.mask;
    layer.chroma = look.chroma;
    layer.blend = look.blend;
    layer.seconds = static_cast<float>(toSeconds(inside));

    const float canvas = project.canvas.aspect();
    if (const auto* media = clip.as<timeline::MediaContent>()) {
        const Asset* asset = project.asset(media->asset);
        const Micros last = asset == nullptr || asset->kind == AssetKind::Image ? 0 : std::max<Micros>(asset->duration - kLastFrame, 0);
        layer.source = MediaSource{media->asset, std::clamp<Micros>(timeline::sourceTimeAt(*media, local), 0, last)};
        const float seenWidth = 1 - look.crop.left - look.crop.right, seenHeight = 1 - look.crop.top - look.crop.bottom;
        const float width = asset == nullptr ? 1.0f : static_cast<float>(std::max(asset->width, 1)) * seenWidth;
        const float height = asset == nullptr ? 1.0f : static_cast<float>(std::max(asset->height, 1)) * seenHeight;
        fitInside(layer, width / height, canvas);
        if (isMain) layer.backdrop = project.canvas.blur;
    } else if (const auto* text = clip.as<timeline::TextContent>()) {
        layer.source = textOf(*text, clip, inside, pose.letters, transform.scale.at(inside), canvas * kTextRoom);
    } else if (const auto* shape = clip.as<timeline::ShapeContent>()) {
        layer.source = ShapeSource{shape->shape, shape->color};
        layer.width = layer.height = kShapeSize;
    } else if (const auto* backdrop = clip.as<timeline::BackdropContent>()) {
        layer.source = PatternSource{backdrop->pattern, backdrop->first, backdrop->second, layer.seconds};
        layer.height = 1;
        layer.width = canvas;
    }
    return layer;
}

// The transition that is going on at `time`, if any: the clip before the cut has it.
const Clip* transitionAt(const Track& main, Micros time) {
    for (size_t i = 0; i + 1 < main.clips.size(); i++) {
        const Clip& clip = main.clips[i];
        const Micros half = clip.transitionTime / 2;
        if (findTransition(clip.transition.id) != nullptr && time >= clip.end() - half && time < clip.end() + half) return &clip;
    }
    return nullptr;
}

void planMain(const Project& project, Micros time, FramePlan& plan) {
    const Track& main = project.main();
    if (const Clip* from = transitionAt(main, time)) {
        const Clip& to = *(from + 1);
        const float progress = part(time - (from->end() - from->transitionTime / 2), from->transitionTime);
        plan.steps.push_back(DrawTransition{layerOf(project, *from, time - from->start, true), layerOf(project, to, time - to.start, true), from->transition.id, progress});
    } else if (const Clip* clip = project.clipAt(main, time)) {
        plan.steps.push_back(DrawLayer{layerOf(project, *clip, time - clip->start, true)});
    }
}

ApplyEffect effectOf(const Clip& clip, Micros local) {
    return {clip.look.effect, clip.look.filter, clip.look.adjust, clip.look.transform.opacity.at(local), static_cast<float>(toSeconds(local))};
}

}  // namespace

FramePlan planFrame(const Project& project, Micros time) {
    FramePlan plan;
    plan.background = project.canvas.background;
    for (const Track& track : project.tracks) {
        if (track.hidden || track.kind == TrackKind::Audio) continue;
        if (track.kind == TrackKind::Main) {
            planMain(project, time, plan);
        } else if (const Clip* clip = project.clipAt(track, time)) {
            if (track.kind == TrackKind::Effect) plan.steps.push_back(effectOf(*clip, time - clip->start));
            else plan.steps.push_back(DrawLayer{layerOf(project, *clip, time - clip->start, false)});
        }
    }
    return plan;
}

std::vector<NeededFrame> neededFrames(const FramePlan& plan) {
    std::vector<NeededFrame> needed;
    const auto add = [&needed](const Layer& layer) {
        if (const auto* media = std::get_if<MediaSource>(&layer.source)) needed.push_back({layer.clip, *media});
    };
    for (const Step& step : plan.steps) {
        if (const auto* draw = std::get_if<DrawLayer>(&step)) add(draw->layer);
        if (const auto* transition = std::get_if<DrawTransition>(&step)) {
            add(transition->from);
            add(transition->to);
        }
    }
    return needed;
}

}  // namespace claquete::render
