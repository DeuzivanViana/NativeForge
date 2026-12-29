// How a clip looks: everything the panels change about the picture. Plain values, so a clip can be copied, compared,
// saved and undone without special care.
#pragma once

#include <algorithm>
#include <string>

#include "base/color.h"
#include "timeline/animated.h"

namespace claquete::timeline {

// Where the picture is. 1 is the height of the canvas for lengths, so a project keeps its look when its shape changes.
struct Transform {
    Animated x = 0, y = 0;  // of the middle, from the middle of the canvas
    Animated scale = 1;
    Animated rotation = 0;  // degrees, clockwise
    Animated opacity = 1;
    bool flipX = false, flipY = false;

    bool operator==(const Transform&) const = default;
};

// What is cut off each side, as a part of the picture.
struct Crop {
    float left = 0, top = 0, right = 0, bottom = 0;

    bool operator==(const Crop&) const = default;
};

// Every one from -1 to 1 (0 changes nothing), but vignette, grain and sharpness, which go from 0.
struct Adjustments {
    float exposure = 0, contrast = 0, saturation = 0, temperature = 0, tint = 0;
    float highlights = 0, shadows = 0, fade = 0, vignette = 0, sharpness = 0, grain = 0;

    bool operator==(const Adjustments&) const = default;
};

// An entry of one of the lists in render/catalog.h, and how strong it is.
struct Styled {
    std::string id;  // empty: none
    float amount = 1;

    bool operator==(const Styled&) const = default;
};

enum class MaskShape { None, Linear, Mirror, Circle, Rectangle, Heart, Star };

struct Mask {
    MaskShape shape = MaskShape::None;
    float x = 0, y = 0;  // of the middle, in halves of the picture
    float size = 0.6f, rotation = 0, feather = 0.02f;
    bool inverted = false;

    bool operator==(const Mask&) const = default;
};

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
    Adjustments adjust;
    Styled filter, effect;
    Mask mask;
    ChromaKey chroma;
    Blend blend = Blend::Normal;
    Motion motion;

    bool operator==(const Look&) const = default;
};

}  // namespace claquete::timeline
