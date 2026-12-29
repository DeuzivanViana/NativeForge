#include "render/frame_plan.h"

#include <algorithm>
#include <cmath>

#include "base/text.h"
#include "captions/cue_layout.h"

namespace kortavo::render {
namespace {

using timeline::Asset;
using timeline::AssetKind;
using timeline::Clip;
using timeline::Project;
using timeline::Track;
using timeline::TrackKind;

constexpr Micros kLastFrame = kSecond / 30;
constexpr int kMostDetail = 4;
constexpr float kSwell = 0.2f;      // how much larger the word being said gets, at most
constexpr Micros kSwellTime = kSecond / 10, kArrival = kSecond / 4;

float part(Micros time, Micros of) { return of <= 0 ? 1.0f : static_cast<float>(std::clamp(toSeconds(time) / toSeconds(of), 0.0, 1.0)); }

// How far away a clip is while it comes or goes, 0 in between. Both have room, even in a clip shorter than the two.
struct Coming {
    const EntranceEntry* entry = nullptr;
    Micros passed = 0, time = 0;
    bool leaves = false;

    float away(int number, int of) const {
        // One after another, each with time of its own.
        const Micros each = of <= 1 ? time : time * 2 / 5, begin = of <= 1 ? 0 : (time - each) * number / (of - 1);
        const float done = part(passed - begin, each);
        return leaves ? done : 1 - done;
    }
};

std::vector<Coming> comingsOf(const Clip& clip, Micros local) {
    const timeline::Motion& motion = clip.look.motion;
    const Micros in = std::min(motion.inTime, clip.duration / 2), out = std::min(motion.outTime, clip.duration / 2);
    std::vector<Coming> comings;
    if (const EntranceEntry* entry = findEntrance(motion.in); entry != nullptr && local < in) comings.push_back({entry, local, in, false});
    if (const EntranceEntry* entry = findEntrance(motion.out); entry != nullptr && clip.duration - local < out) comings.push_back({entry, local - (clip.duration - out), out, true});
    return comings;
}

void poseUnit(const Clip& clip, const std::vector<Coming>& comings, Micros local, Unit unit, int number, int of, Pose& pose) {
    for (const Coming& coming : comings) {
        if (coming.entry->unit == unit) coming.entry->pose(coming.away(number, of), number, pose);
    }
    const LoopEntry* loop = findLoop(clip.look.motion.loop);
    if (loop != nullptr && loop->unit == unit) loop->pose(static_cast<float>(toSeconds(std::max<Micros>(local, 0))), number, pose);
}

bool movesUnits(const Clip& clip, const std::vector<Coming>& comings, Unit unit) {
    const LoopEntry* loop = findLoop(clip.look.motion.loop);
    return (loop != nullptr && loop->unit == unit) || std::any_of(comings.begin(), comings.end(), [unit](const Coming& coming) { return coming.entry->unit == unit; });
}

// The largest size of these proportions inside the canvas, in canvas heights.
void fitInside(Layer& layer, float aspect, float canvasAspect) {
    layer.height = std::min(1.0f, canvasAspect / aspect);
    layer.width = layer.height * aspect;
}

std::vector<timeline::TimedWord> timesOf(const timeline::TextContent& text, const Clip& clip) {
    return text.words.empty() ? captions::spreadWords(text.text, clip.duration) : text.words;
}

int spokenWord(const std::vector<timeline::TimedWord>& words, Micros local) {
    int spoken = -1;
    for (size_t i = 0; i < words.size() && words[i].start <= local; i++) spoken = static_cast<int>(i);
    return spoken;
}

// The word being said swells, and shrinks when the next one comes.
float swelling(const timeline::TimedWord& word, Micros local) {
    if (local < word.start) return 0;
    const float in = part(local - word.start, kSwellTime), out = part(local - std::max(word.end, word.start + kSwellTime), kSwellTime);
    return in * (2 - in) * (1 - out);
}

// Words and letters that move on their own.
void moveUnits(const timeline::TextContent& text, const Clip& clip, const std::vector<Coming>& comings, Micros local, Layer& layer) {
    std::vector<std::string> words;
    for (const std::string& line : linesOf(text.text)) {
        for (std::string& word : wordsOf(line)) words.push_back(std::move(word));
    }
    const bool swells = text.karaoke == timeline::Karaoke::Grow, oneByOne = text.karaoke == timeline::Karaoke::OneByOne;
    if (swells || movesUnits(clip, comings, Unit::Words) || (oneByOne && findEntrance(clip.look.motion.in) != nullptr && findEntrance(clip.look.motion.in)->unit == Unit::Words)) {
        const std::vector<timeline::TimedWord> times = timesOf(text, clip);
        const EntranceEntry* entrance = findEntrance(clip.look.motion.in);
        std::vector<Coming> others = comings;
        // Words that come when they are said do not come one after another at the beginning too.
        if (oneByOne) std::erase_if(others, [](const Coming& coming) { return !coming.leaves && coming.entry->unit == Unit::Words; });
        layer.words.resize(words.size());
        for (size_t i = 0; i < words.size(); i++) {
            const auto number = static_cast<int>(i);
            poseUnit(clip, others, local, Unit::Words, number, static_cast<int>(words.size()), layer.words[i]);
            if (i >= times.size()) continue;
            // Only into the spaces beside it: a long word has less room for each letter.
            const float room = std::min(kSwell, 0.3f / static_cast<float>(std::max<size_t>(characterCount(words[i]), 1)));
            if (swells) layer.words[i].scale *= 1 + room * swelling(times[i], local);
            if (oneByOne && entrance != nullptr && entrance->unit == Unit::Words) entrance->pose(1 - part(local - times[i].start, kArrival), number, layer.words[i]);
        }
    }
    if (movesUnits(clip, comings, Unit::Letters)) {
        size_t count = 0;
        for (const std::string& word : words) count += characterCount(word);
        layer.letters.resize(count);
        for (size_t i = 0; i < count; i++) poseUnit(clip, comings, local, Unit::Letters, static_cast<int>(i), static_cast<int>(count), layer.letters[i]);
    }
}

TextSource textOf(const timeline::TextContent& text, const Clip& clip, Micros local, float letters, float scale, float maxWidth) {
    TextSource source{text.text, text.style, text.karaoke, -1, std::string::npos, maxWidth, 1, TextSource::Part::All};
    if (text.karaoke != timeline::Karaoke::None) source.spokenWord = spokenWord(timesOf(text, clip), local);
    if (letters < 1) source.characters = static_cast<size_t>(letters * static_cast<float>(characterCount(text.text)));
    while (source.detail < kMostDetail && static_cast<float>(source.detail) < scale * 0.8f) source.detail *= 2;
    return source;
}

std::vector<EffectNow> effectsAt(const Clip& clip, Micros local) {
    std::vector<EffectNow> now;
    for (const timeline::EffectUse& use : clip.look.effects) {
        if (!use.on || !use.covers(local) || findEffect(use.id) == nullptr) continue;
        const Micros end = use.to == 0 ? clip.duration : use.to;
        now.push_back({use.id, use.amount.at(local), {use.dials[0].at(local), use.dials[1].at(local), use.dials[2].at(local)}, use.color,
                       static_cast<float>(toSeconds(local - use.from)), static_cast<float>(toSeconds(end - local))});
    }
    return now;
}

// `local` may lie a little outside of the clip in a transition.
Layer layerOf(const Project& project, const Clip& clip, Micros local, bool isMain) {
    const timeline::Look& look = clip.look;
    const timeline::Transform& transform = look.transform;
    const Micros inside = std::clamp<Micros>(local, 0, clip.duration);
    const std::vector<Coming> comings = comingsOf(clip, inside);
    Pose pose;
    poseUnit(clip, comings, inside, Unit::Whole, 0, 1, pose);
    Layer layer;
    layer.clip = clip.id;
    layer.x = transform.x.at(inside) + pose.x;
    layer.y = transform.y.at(inside) + pose.y;
    layer.scale = std::max(transform.scale.at(inside), 0.0f) * pose.scale;
    layer.rotation = transform.rotation.at(inside) + pose.rotation;
    layer.opacity = std::clamp(transform.opacity.at(inside) * pose.opacity, 0.0f, 1.0f);
    layer.flipX = transform.flipX;
    layer.flipY = transform.flipY;
    layer.tiltX = transform.tiltX.at(inside) + pose.tiltX;
    layer.tiltY = transform.tiltY.at(inside) + pose.tiltY;
    layer.blur = std::clamp(transform.blur.at(inside) + pose.blur, 0.0f, 1.0f);
    layer.shown = pose.shown;
    layer.crop = look.crop;
    layer.adjust = at(look.adjust, inside);
    layer.filter = at(look.filter, inside);
    layer.effects = effectsAt(clip, inside);
    layer.mask = at(look.mask, inside);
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
        if (asset != nullptr && asset->motion && media->steady > 0) {
            layer.aspect = static_cast<float>(std::max(asset->width, 1)) / static_cast<float>(std::max(asset->height, 1));
            layer.hold = steadyAt(*asset->motion, std::get<MediaSource>(layer.source).time, media->steady, layer.aspect);
        }
        if (isMain && project.canvas.fill) {
            const float larger = std::max(canvas / layer.width, 1 / layer.height);
            layer.width *= larger;
            layer.height *= larger;
        }
        if (isMain) layer.backdrop = project.canvas.blur;
    } else if (const auto* text = clip.as<timeline::TextContent>()) {
        layer.source = textOf(*text, clip, inside, pose.letters, transform.scale.at(inside), canvas * kTextRoom);
        moveUnits(*text, clip, comings, inside, layer);
    } else if (const auto* shape = clip.as<timeline::ShapeContent>()) {
        layer.source = shapeAt(*shape, inside);
        layer.width = std::get<ShapeSource>(layer.source).allWidth;
        layer.height = std::get<ShapeSource>(layer.source).allHeight;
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
    return {effectsAt(clip, local), at(clip.look.filter, local), at(clip.look.adjust, local), clip.look.transform.opacity.at(local), static_cast<float>(toSeconds(local))};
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

}  // namespace kortavo::render
