// The look, in one place: the greys of a cutting room and one accent, the red of a record light. Each kind of clip has a
// color of its own on the timeline. Lengths are in layout units (see Viewport).
#pragma once

#include "base/color.h"
#include "timeline/project.h"

namespace claquete::ui {

namespace color {
constexpr Color background = Color::fromHex(0x0E0F11);
constexpr Color surface = Color::fromHex(0x17191C);
constexpr Color raised = Color::fromHex(0x222529);
constexpr Color line = Color::fromHex(0x33373D);
constexpr Color faint = Color::fromHex(0x5A6069);
constexpr Color muted = Color::fromHex(0x8E959F);
constexpr Color text = Color::fromHex(0xE8EAED);
constexpr Color bright = Color::fromHex(0xFFFFFF);
constexpr Color accent = Color::fromHex(0xFF5238);
constexpr Color danger = Color::fromHex(0xFF6B6B);
constexpr Color stage = Color::fromHex(0x060708);  // around the movie
constexpr Color dim{0, 0, 0, 150};
}  // namespace color

constexpr Color colorOf(timeline::TrackKind kind) {
    switch (kind) {
        case timeline::TrackKind::Main: return Color::fromHex(0x3A4048);
        case timeline::TrackKind::Overlay: return Color::fromHex(0x6C5CC9);
        case timeline::TrackKind::Effect: return Color::fromHex(0xB8478E);
        case timeline::TrackKind::Text: return Color::fromHex(0xC77D22);
        case timeline::TrackKind::Caption: return Color::fromHex(0x3F7FC4);
        case timeline::TrackKind::Audio: return Color::fromHex(0x1E8F7E);
    }
    return color::raised;
}

namespace radius {
constexpr float small = 6, medium = 10, large = 16;
}  // namespace radius

namespace size {
constexpr float bar = 50;
constexpr float icon = 21;
constexpr float gutter = 14;
constexpr float button = 40;
constexpr float toolbar = 62;
}  // namespace size

}  // namespace claquete::ui
