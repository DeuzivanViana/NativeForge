// Everything the user can choose from by name. The panels list these tables and the compositor compiles them, so a new
// effect, transition, filter or movement is one entry here and nothing else.
#pragma once

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "timeline/clip.h"

namespace kortavo::render {

// ---------------------------------------------------------------- effects and transitions: GLSL ES 3.00

// A number that forms a shape or an effect, such as how many points a star has. Without a label: not used.
enum class DialKind { Part, Count, Angle, Number, Seconds };
struct Dial {
    std::string_view label;
    float from = 0, to = 1, start = 0;
    DialKind kind = DialKind::Part;
};

enum class EffectGroup { Light, Edge, Blur, Warp, Pattern, Depth, Move, Repeat, Key, Opacity };

// `code` defines `vec4 effect(vec2 uv)`. uv goes from 0 to 1, y down. Colors are multiplied by their alpha. It has:
//   `vec4 at(vec2 uv)`, the picture, and `vec4 seen(vec2 uv)`, which is empty beyond its edges
//   `amount`, 0 to 1; `dial1` to `dial3`, as `dials` says; `ink`, a color of the user's
//   `time` and `left`: seconds since the effect began and until it ends
//   `middle` and `extent`: where the clip is and half its size, in uv; `size` in pixels; `aspect`
//   `noise(vec2)` and `cloud(vec2)`, 0 to 1; `lumaOf(vec3)`; `towards(degrees)`, one canvas height that way, in uv
//   `turned(uv, radians)` around the middle; `turnedAround(uv, radians, point)`; `inSpace(uv, back, aside)`, at() of the
//   picture leaning into the depth
struct EffectEntry {
    std::string_view id, label;
    EffectGroup group;
    std::array<Dial, 3> dials;
    std::optional<Color> ink;  // what it is at first; none: it has no use for one
    std::string_view code;
};
std::span<const EffectEntry> effects();
const EffectEntry* findEffect(std::string_view id);
std::span<const std::string_view> effectGroups();  // their names
timeline::EffectUse makeEffect(std::string_view id);
// Gives dials that are timeline::kNotSet the start of their entry.
void setStarts(timeline::EffectUse& use);

// `code` defines `vec4 transition(vec2 uv)`. It has: `vec4 from(vec2 uv)` and `vec4 to(vec2 uv)`, the two pictures;
// `progress`, 0 to 1; and `size`, `aspect` and `noise` as above.
struct TransitionEntry {
    std::string_view id, label, code;
};
std::span<const TransitionEntry> transitions();
const TransitionEntry* findTransition(std::string_view id);

// ---------------------------------------------------------------- filters: numbers for one color formula

struct Rgb {
    float r, g, b;
};

// color' = (color * gain + lift) ^ (1 / gamma), then contrast around the middle, then saturation.
struct Grade {
    Rgb lift{0, 0, 0}, gamma{1, 1, 1}, gain{1, 1, 1};
    float contrast = 1, saturation = 1;
};
struct FilterEntry {
    std::string_view id, label;
    Grade grade;
};
std::span<const FilterEntry> filters();
const FilterEntry* findFilter(std::string_view id);

// ---------------------------------------------------------------- movements

// What a movement does to a clip in one moment.
struct Pose {
    float x = 0, y = 0;  // in canvas heights
    float scale = 1, rotation = 0, opacity = 1;
    float blur = 0;      // 0 to 1
    float shown = 1;     // the part that is seen, from the left
    float letters = 1;   // the part of a text that is written already
    float tiltX = 0, tiltY = 0;  // degrees into the depth

    bool operator==(const Pose&) const = default;
};

// What a movement moves: the clip, or the words or letters of a text one after another. For those, x and y are in
// heights of the text instead.
enum class Unit { Whole, Words, Letters };

// Coming and going: `away` is 1 when it is not there yet and 0 when it has arrived. `number` is that of the word or
// letter.
struct EntranceEntry {
    std::string_view id, label;
    void (*pose)(float away, int number, Pose& pose);
    Unit unit = Unit::Whole;
    bool textOnly = false;
};
std::span<const EntranceEntry> entrances();
const EntranceEntry* findEntrance(std::string_view id);

// Going on all the time.
struct LoopEntry {
    std::string_view id, label;
    void (*pose)(float seconds, int number, Pose& pose);
    Unit unit = Unit::Whole;
};
std::span<const LoopEntry> loops();
const LoopEntry* findLoop(std::string_view id);

// ---------------------------------------------------------------- shapes: outlines.cpp and shape_presets.cpp

// A point of an outline, from -1 to 1, y down. Corners can be rounded by the user; the points of a curve cannot.
struct OutlinePoint {
    float x, y;
    bool isCorner = false;
};
struct OutlineEntry {
    std::string_view id, label;
    std::array<Dial, 3> dials;
    bool isClosed;
    void (*draw)(const std::array<float, 3>& dials, std::vector<OutlinePoint>& points);  // null: the user made it
};
std::span<const OutlineEntry> outlines();
const OutlineEntry* findOutline(std::string_view id);

// A shape ready to use: an outline with its numbers set, maybe moving already.
struct ShapeEntry {
    std::string_view id, label;
    void (*make)(timeline::ShapeContent& shape);
};
std::span<const ShapeEntry> shapes();
timeline::ShapeContent makeShape(std::string_view id, Color color);

// ---------------------------------------------------------------- looks of texts and captions: text_presets.cpp

// Style, movement, and how the word being said is shown, all at once.
struct TextPresetEntry {
    std::string_view id, label;
    void (*apply)(timeline::TextContent& text, timeline::Motion& motion);
};
std::span<const TextPresetEntry> textPresets();
const TextPresetEntry* findTextPreset(std::string_view id);

// ---------------------------------------------------------------- names only; who draws them knows the rest

struct NamedEntry {
    std::string_view id, label;
};
// `code` defines `vec3 pattern(vec2 uv)` from `first`, `second`, `time`, `aspect` and `noise`.
struct PatternEntry {
    std::string_view id, label, code;
};
std::span<const PatternEntry> patterns();
const PatternEntry* findPattern(std::string_view id);

std::span<const NamedEntry> fonts();  // platform/font_book.cpp has their files

}  // namespace kortavo::render
