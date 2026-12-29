// The look, in one place: neutral greys, warm by a hair, and one soft color, a sage green, for what to press and what is
// on. The clips on the timeline have muted colors of their own. Lengths are in layout
// units (see Viewport).
#pragma once

#include "base/color.h"
#include "timeline/project.h"

namespace kortavo::ui {

struct Palette {
    Color background, surface, raised, line, faint, muted, text;
    Color bright;    // the strongest there is, on the interface
    Color accent;    // what to press, what is on
    Color onAccent;  // on top of it
    Color stage;     // around the movie
    Color danger;
};

constexpr Palette kDark{
    .background = Color::fromHex(0x111111),
    .surface = Color::fromHex(0x1A1A1A),
    .raised = Color::fromHex(0x272726),
    .line = Color::fromHex(0x3A3A38),
    .faint = Color::fromHex(0x6B6A67),
    .muted = Color::fromHex(0x9C9A96),
    .text = Color::fromHex(0xE9E7E3),
    .bright = Color::fromHex(0xFFFFFF),
    .accent = Color::fromHex(0xA6CDBD),
    .onAccent = Color::fromHex(0x10201A),
    .stage = Color::fromHex(0x080808),
    .danger = Color::fromHex(0xE5786F),
};

constexpr Palette kLight{
    .background = Color::fromHex(0xF7F6F4),
    .surface = Color::fromHex(0xFFFFFF),
    .raised = Color::fromHex(0xECEAE6),
    .line = Color::fromHex(0xD6D3CD),
    .faint = Color::fromHex(0x9B9892),
    .muted = Color::fromHex(0x6E6B66),
    .text = Color::fromHex(0x242321),
    .bright = Color::fromHex(0x0C0C0B),
    .accent = Color::fromHex(0x3B7564),
    .onAccent = Color::fromHex(0xF8FBF9),
    .stage = Color::fromHex(0xDFDCD7),
    .danger = Color::fromHex(0xC0463C),
};

namespace theme {
// The palette everything is drawn with. Only the thread of the screen draws, and changes it between two frames.
inline Palette now = kDark;
inline bool isLight() { return now.background == kLight.background; }
}  // namespace theme

namespace color {
inline const Color& background = theme::now.background;
inline const Color& surface = theme::now.surface;
inline const Color& raised = theme::now.raised;
inline const Color& line = theme::now.line;
inline const Color& faint = theme::now.faint;
inline const Color& muted = theme::now.muted;
inline const Color& text = theme::now.text;
inline const Color& bright = theme::now.bright;
inline const Color& accent = theme::now.accent;
inline const Color& onAccent = theme::now.onAccent;
inline const Color& stage = theme::now.stage;
inline const Color& danger = theme::now.danger;
// The same in both: they lie over pictures and clips.
constexpr Color onPicture = Color::fromHex(0xFFFFFF);
constexpr Color dim{0, 0, 0, 150};
constexpr Color key = Color::fromHex(0xE8C98A);  // keyframes and beats
constexpr Color marker = Color::fromHex(0xF0564E);
}  // namespace color

constexpr Color colorOf(timeline::TrackKind kind) {
    switch (kind) {
        case timeline::TrackKind::Main: return Color::fromHex(0x4A4A48);
        case timeline::TrackKind::Overlay: return Color::fromHex(0x625D7C);
        case timeline::TrackKind::Effect: return Color::fromHex(0x7D586B);
        case timeline::TrackKind::Text: return Color::fromHex(0x7F6F52);
        case timeline::TrackKind::Caption: return Color::fromHex(0x506B85);
        case timeline::TrackKind::Audio: return Color::fromHex(0x4A7068);
    }
    return Color::fromHex(0x4A4A48);
}

namespace radius {
constexpr float small = 6, medium = 9, large = 14;
}  // namespace radius

namespace size {
constexpr float bar = 44;
constexpr float icon = 20;
constexpr float gutter = 12;
constexpr float button = 36;
constexpr float toolbar = 54;
}  // namespace size

}  // namespace kortavo::ui
