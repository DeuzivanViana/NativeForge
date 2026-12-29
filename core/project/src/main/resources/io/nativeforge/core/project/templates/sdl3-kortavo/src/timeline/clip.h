#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "timeline/look.h"
#include "timeline/path.h"

namespace kortavo::timeline {

enum class ClipId : uint32_t { None = 0 };
enum class AssetId : uint32_t { None = 0 };
enum class TrackId : uint32_t { None = 0 };

// ---------------------------------------------------------------- what a clip shows or plays

struct Point {
    float x = 0, y = 0;

    bool operator==(const Point&) const = default;
};

// Part of an imported file.
struct MediaContent {
    AssetId asset = AssetId::None;
    Micros sourceStart = 0;  // where in the file the clip begins
    double speed = 1;
    bool keepPitch = true;
    bool frozen = false;  // shows the picture at sourceStart all the time
    float steady = 0;     // how much of the trembling is taken out, to 1; needs the motion of the asset

    bool operator==(const MediaContent&) const = default;
};

enum class Align { Left, Center, Right };

struct TextStyle {
    std::string font = "sans";  // an id of render/catalog.h
    float size = 0.06f;         // of a line, as a part of the canvas height
    bool bold = true, italic = false, uppercase = false;
    Color color{255, 255, 255};
    float outline = 0;  // width as a part of the size
    Color outlineColor{0, 0, 0};
    float shadow = 0;  // distance as a part of the size
    Color box{0, 0, 0, 0};
    Color highlight{255, 210, 40};  // of the word being said, in captions
    Align align = Align::Center;
    float lineSpacing = 1.15f;

    bool operator==(const TextStyle&) const = default;
};

// How captions show which word is being said. They need word times; without them the time is shared by length.
enum class Karaoke { None, Color, Box, OneByOne, Grow };

struct TimedWord {
    std::string text;
    Micros start = 0, end = 0;  // from the start of the clip

    bool operator==(const TimedWord&) const = default;
};

struct TextContent {
    std::string text;
    TextStyle style;
    Karaoke karaoke = Karaoke::None;
    std::vector<TimedWord> words;  // may be empty

    bool operator==(const TextContent&) const = default;
};

enum class Fill { None, Plain, Linear, Radial };

// A shape made of lines, sharp at any size, like in a drawing program: an outline from render/catalog.h, filled, drawn
// along its edge, or both. Nearly every number can move, so shapes can draw themselves, breathe, and turn into rows
// and circles of copies.
struct ShapeContent {
    std::string outline = "rectangle";
    // What the outline makes of them is in its entry: corners, points, how deep.
    std::array<Animated, 3> dials;
    std::vector<Point> drawn;  // of a drawing: from -1 to 1
    Path path;                 // of the outline "path", which the user forms point by point
    Animated width = 0.3f, height = 0.3f;  // in canvas heights
    Animated corner = 0;                   // how round corners are

    Fill fill = Fill::Plain;
    Color color{255, 255, 255}, second{120, 120, 120};
    Animated gradient = 0;  // the direction, in degrees

    Animated stroke = 0;  // width of the line, as a part of the smaller side
    Color strokeColor{255, 255, 255};
    Animated trimFrom = 0, trimTo = 1, trimShift = 0;  // the part of the line that is seen
    Animated dash = 0;                                  // length of a dash, as a part of the smaller side; 0: no dashes

    Animated glow = 0;

    Animated copies = 1;
    Animated stepX = 0, stepY = 0, stepTurn = 0, stepScale = 1, stepOpacity = 1;  // from each copy to the next
    Animated around = 0;  // over 0: the copies stand on a circle this large instead

    bool operator==(const ShapeContent&) const = default;
};

// A picture made of two colors: a plain card, a gradient, moving patterns.
struct BackdropContent {
    std::string pattern;
    Color first, second;

    bool operator==(const BackdropContent&) const = default;
};

// Changes everything drawn below it while it lasts, with the effect, filter and adjustments of its Look.
struct EffectContent {
    bool operator==(const EffectContent&) const = default;
};

using Content = std::variant<MediaContent, TextContent, ShapeContent, BackdropContent, EffectContent>;

// ---------------------------------------------------------------- the clip

struct Sound {
    Animated volume = 1;  // 0 to 2
    Micros fadeIn = 0, fadeOut = 0;
    bool muted = false;
    std::vector<Micros> beats;  // from the start of the file, for clips to snap to

    bool operator==(const Sound&) const = default;
};

struct Clip {
    ClipId id = ClipId::None;
    Micros start = 0, duration = 0;
    Content content;
    Look look;
    Sound sound;
    // Into the clip that follows, on the main track. Lies around the cut, half on each side.
    Styled transition;
    Micros transitionTime = kSecond / 2;

    Micros end() const { return start + duration; }
    bool covers(Micros time) const { return time >= start && time < end(); }

    template <typename Kind>
    const Kind* as() const { return std::get_if<Kind>(&content); }
    template <typename Kind>
    Kind* as() { return std::get_if<Kind>(&content); }

    bool operator==(const Clip&) const = default;
};

// The time in the file for a time from the start of the clip, which may lie outside of it in a transition.
Micros sourceTimeAt(const MediaContent& media, Micros local);
// How long `duration` of the clip is in the file.
Micros sourceLength(const MediaContent& media, Micros duration);

}  // namespace kortavo::timeline
