// The look, in one place: black with a single accent, the amber of old monochrome terminals, and rounded shapes.
// Lengths are in layout units (see Viewport).
#pragma once

#include "ui/geometry.h"

namespace inode::ui {

namespace color {
constexpr Color background{0, 0, 0};
constexpr Color surface{14, 14, 14};     // bars and cards
constexpr Color raised{24, 24, 24};      // dialogs, icon tiles, buttons
constexpr Color line{42, 42, 42};        // outlines and dividers
constexpr Color faint{78, 78, 78};       // disabled
constexpr Color muted{128, 128, 128};    // details
constexpr Color text{226, 226, 226};
constexpr Color bright{255, 255, 255};
constexpr Color accent{255, 176, 0, 255};  // #FFB000
constexpr Color accentDark{52, 36, 0};     // selected
constexpr Color danger{255, 82, 82};       // only on what cannot be undone
constexpr Color dim{0, 0, 0, 168};         // over what a dialog covers
}  // namespace color

namespace radius {
constexpr float small = 8, medium = 12, large = 18, sheet = 24;
}  // namespace radius

namespace size {
constexpr float bar = 52;        // top bars
constexpr float touch = 44;      // the smallest thing to tap
constexpr float icon = 21;
constexpr float gutter = 12;     // from the edge of the screen
constexpr float button = 42;
constexpr float bottomBar = 58;  // the floating bar, without its margins
}  // namespace size

}  // namespace inode::ui
