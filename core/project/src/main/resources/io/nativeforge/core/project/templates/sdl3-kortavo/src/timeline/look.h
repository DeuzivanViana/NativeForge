// How a clip looks: everything the panels change about the picture. Plain values, so a clip can be copied, compared,
// saved and undone without special care.
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "base/color.h"
#include "timeline/animated.h"

namespace kortavo::timeline {

// Where the picture is. 1 is the height of the canvas for lengths, so a project keeps its look when its shape changes.
struct Transform {
    Animated x = 0, y = 0;  // of the middle, from the middle of the canvas
    Animated scale = 1;
    Animated rotation = 0;  // degrees, clockwise
    Animated opacity = 1;
    Animated tiltX = 0, tiltY = 0;  // degrees into the depth, around the lying and the standing axis
    Animated blur = 0;
    bool flipX = false, flipY = false;

    bool operator==(const Transform&) const = default;
};

// What is cut off each side, as a part of the picture.
struct Crop {
    float left = 0, top = 0, right = 0, bottom = 0;

    bool operator==(const Crop&) const = default;
};

// Some groups of numbers exist twice: with `Animated` in a clip, and with `float` for one moment of it, which is what
// gets drawn. at() goes from one to the other.

// Every one from -1 to 1 (0 changes nothing), but vignette, grain and sharpness, which go from 0.
template <typename Number>
struct AdjustmentsOf {
    Number exposure = 0, contrast = 0, saturation = 0, temperature = 0, tint = 0;
    Number highlights = 0, shadows = 0, fade = 0, vignette = 0, sharpness = 0, grain = 0;

    bool operator==(const AdjustmentsOf&) const = default;
};
using Adjustments = AdjustmentsOf<float>;

inline Adjustments at(const AdjustmentsOf<Animated>& a, Micros time) {
    return {a.exposure.at(time), a.contrast.at(time), a.saturation.at(time), a.temperature.at(time), a.tint.at(time), a.highlights.at(time),
            a.shadows.at(time), a.fade.at(time), a.vignette.at(time), a.sharpness.at(time), a.grain.at(time)};
}

// An entry of one of the lists in render/catalog.h, and how strong it is.
template <typename Number>
struct StyledOf {
    std::string id;  // empty: none
    Number amount = 1;

    bool operator==(const StyledOf&) const = default;
};
using Styled = StyledOf<float>;

inline Styled at(const StyledOf<Animated>& styled, Micros time) { return {styled.id, styled.amount.at(time)}; }

// One of the effects lying one over the other: an entry of the same lists with everything that can be set about it.
constexpr float kNotSet = -1000;
struct EffectUse {
    std::string id;
    bool on = true;
    Animated amount = 0.7f;
    std::array<Animated, 3> dials{kNotSet, kNotSet, kNotSet};  // what they are is in its entry
    Color color{255, 255, 255};
    Micros from = 0, to = 0;  // the stretch of the clip that has it; with `to` 0, until the end

    bool covers(Micros local) const { return local >= from && (to == 0 || local < to); }
    bool operator==(const EffectUse&) const = default;
};
constexpr size_t kMostEffects = 8;

enum class MaskShape { None, Linear, Mirror, Circle, Rectangle, Heart, Star };

template <typename Number>
struct MaskOf {
    MaskShape shape = MaskShape::None;
    Number x = 0, y = 0;  // of the middle, in halves of the picture
    Number size = 0.6f, rotation = 0, feather = 0.02f;
    bool inverted = false;

    bool operator==(const MaskOf&) const = default;
};
using Mask = MaskOf<float>;

inline Mask at(const MaskOf<Animated>& m, Micros time) {
    return {m.shape, m.x.at(time), m.y.at(time), m.size.at(time), m.rotation.at(time), m.feather.at(time), m.inverted};
}

// Makes a color see-through: a green screen.
struct ChromaKey {
    bool on = false;
    Color color{0, 200, 60};
    float reach = 0.35f, softness = 0.1f;

    bool operator==(const ChromaKey&) const = default;
};

enum class Blend { Normal, Screen, Multiply, Add, Darken, Lighten };

// How a clip comes, goes, and moves in between.
struct Motion {
    std::string in, out, loop;  // ids of render/catalog.h
    Micros inTime = kSecond / 2, outTime = kSecond / 2;

    bool operator==(const Motion&) const = default;
};

struct Look {
    Transform transform;
    Crop crop;
    AdjustmentsOf<Animated> adjust;
    StyledOf<Animated> filter;
    std::vector<EffectUse> effects;  // the first one works on the picture, each other on what the one before made
    MaskOf<Animated> mask;
    ChromaKey chroma;
    Blend blend = Blend::Normal;
    Motion motion;

    bool operator==(const Look&) const = default;
};

}  // namespace kortavo::timeline
