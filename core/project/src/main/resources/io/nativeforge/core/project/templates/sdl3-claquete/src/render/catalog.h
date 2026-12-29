// Everything the user can choose from by name. The panels list these tables and the compositor compiles them, so a new
// effect, transition, filter or movement is one entry here and nothing else.
#pragma once

#include <span>
#include <string>
#include <string_view>

namespace claquete::render {

// ---------------------------------------------------------------- effects and transitions: GLSL ES 3.00

// `code` defines `vec4 effect(vec2 uv)`. It has: `vec4 at(vec2 uv)`, the picture; `amount`, 0 to 1; `time` in seconds;
// `size` in pixels; `aspect`; `noise(vec2)`, 0 to 1; `lumaOf(vec3)`. uv goes from 0 to 1, y down. Colors are
// multiplied by their alpha.
struct EffectEntry {
    std::string_view id, label, code;
};
std::span<const EffectEntry> effects();
const EffectEntry* findEffect(std::string_view id);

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
};

// Coming and going: `away` is 1 when the clip is not there yet and 0 when it has arrived.
struct EntranceEntry {
    std::string_view id, label;
    void (*pose)(float away, Pose& pose);
    bool textOnly = false;
};
std::span<const EntranceEntry> entrances();
const EntranceEntry* findEntrance(std::string_view id);

// Going on all the time.
struct LoopEntry {
    std::string_view id, label;
    void (*pose)(float seconds, Pose& pose);
};
std::span<const LoopEntry> loops();
const LoopEntry* findLoop(std::string_view id);

// ---------------------------------------------------------------- names only; who draws them knows the rest

struct NamedEntry {
    std::string_view id, label;
};
// `code` defines `float shape(vec2 p)`, the distance to the edge, negative inside; p goes from -1 to 1, y down.
struct ShapeEntry {
    std::string_view id, label, code;
};
std::span<const ShapeEntry> shapes();
const ShapeEntry* findShape(std::string_view id);

// `code` defines `vec3 pattern(vec2 uv)` from `first`, `second`, `time`, `aspect` and `noise`.
struct PatternEntry {
    std::string_view id, label, code;
};
std::span<const PatternEntry> patterns();
const PatternEntry* findPattern(std::string_view id);

std::span<const NamedEntry> fonts();  // platform/font_book.cpp has their files

}  // namespace claquete::render
