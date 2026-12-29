// What one frame of the movie is made of, worked out without drawing anything: which layers, where, from which moment
// of which file, and in which order. The compositor only carries it out.
#pragma once

#include <array>
#include <string>
#include <variant>
#include <vector>

#include "render/catalog.h"
#include "render/shape_source.h"
#include "render/steady.h"
#include "timeline/project.h"

namespace kortavo::render {

// ---------------------------------------------------------------- where the picture of a layer comes from
struct MediaSource {
    timeline::AssetId asset = timeline::AssetId::None;
    Micros time = 0;

    bool operator==(const MediaSource&) const = default;
};

constexpr float kTextRoom = 0.9f;  // of the canvas width, where lines of a text break

struct TextSource {
    enum class Part { All, Letters, Box };  // Letters and Box: without the other, when only the letters move

    std::string text;
    timeline::TextStyle style;
    timeline::Karaoke karaoke = timeline::Karaoke::None;
    int spokenWord = -1;                    // the one being said, counted from 0
    size_t characters = std::string::npos;  // how many are written already
    float maxWidth = 1;                     // in canvas heights, where lines break
    int detail = 1;                         // how much larger than needed at scale 1, to stay sharp
    Part part = Part::All;

    bool operator==(const TextSource&) const = default;
};

struct PatternSource {
    std::string pattern;
    Color first, second;
    float seconds = 0;
};

using Source = std::variant<MediaSource, TextSource, ShapeSource, PatternSource>;

// ---------------------------------------------------------------- what is done with it
// An effect of the stack in this moment.
struct EffectNow {
    std::string id;
    float amount = 1;
    std::array<float, 3> dials{};
    Color color;
    float seconds = 0, left = 0;  // since it began, and until it ends
};

struct Layer {
    timeline::ClipId clip = timeline::ClipId::None;
    Source source;
    // The size at scale 1 in canvas heights; 0 for text, which is as large as it gets.
    float width = 0, height = 0;
    float x = 0, y = 0, scale = 1, rotation = 0, opacity = 1;
    bool flipX = false, flipY = false;
    float tiltX = 0, tiltY = 0;
    float blur = 0, shown = 1;
    // Of a text whose words or letters move on their own: where each is. Empty: they stay.
    std::vector<Pose> words, letters;
    timeline::Crop crop;
    Hold hold;            // against the trembling of the camera
    float aspect = 1;     // of the whole picture, before the crop
    timeline::Adjustments adjust;
    timeline::Styled filter;
    std::vector<EffectNow> effects;
    timeline::Mask mask;
    timeline::ChromaKey chroma;
    timeline::Blend blend = timeline::Blend::Normal;
    float seconds = 0;    // since the clip began, for effects that move
    float backdrop = 0;   // over 0: the same picture, this blurred, fills the canvas behind it
};

struct DrawLayer {
    Layer layer;
};
struct DrawTransition {
    Layer from, to;
    std::string id;
    float progress = 0;
};
// Changes everything drawn so far.
struct ApplyEffect {
    std::vector<EffectNow> effects;
    timeline::Styled filter;
    timeline::Adjustments adjust;
    float opacity = 1, seconds = 0;  // since the clip began
};

using Step = std::variant<DrawLayer, DrawTransition, ApplyEffect>;

struct FramePlan {
    Color background;
    std::vector<Step> steps;
};

FramePlan planFrame(const timeline::Project& project, Micros time);

// The files a frame needs, with the times in them: to ask the decoders before drawing.
struct NeededFrame {
    timeline::ClipId clip;
    MediaSource source;
};
std::vector<NeededFrame> neededFrames(const FramePlan& plan);

}  // namespace kortavo::render
