#pragma once

#include "ui/geometry.h"

namespace claquete::ui {

enum class Key { Back, Enter, Backspace, Delete, Left, Right, Home, End, Space, Undo, Redo, Split };

enum class PointerAction { Down, Move, Up, Cancel };

// Two fingers since the last call: where their middle went, how much further apart they are and how far they turned.
struct Pinch {
    Point from, to;
    float scale = 1, turn = 0;  // degrees, clockwise
};

// The screen: its size in pixels, the part without status bar, camera cutouts and keyboard, and how many pixels a
// layout unit has. Phones are 360 units wide.
struct Viewport {
    Rect screen, safe;
    float unit = 1;
};

}  // namespace claquete::ui
