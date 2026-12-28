#pragma once

#include "ui/geometry.h"

namespace inode::ui {

enum class Key { Back, Enter, Backspace, Up, Down, Left, Right, PageUp, PageDown, Home, End, Tab, Refresh, Delete, SelectAll };

enum class PointerAction { Down, Move, Up, Cancel };

// Two fingers, or a mouse wheel: scale around a point that may move too.
struct Zoom {
    Point from, to;
    float scale = 1;
};

// The screen: its size in pixels, the part without status bar and camera cutouts, and how many pixels a layout
// unit has. Phones are 360 units wide.
struct Viewport {
    Rect screen, safe;
    float unit = 1;
};

}  // namespace inode::ui
