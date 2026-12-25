#pragma once

#include "ui/geometry.h"

namespace nightfile::ui {

/// A finger or the mouse. Cancel means the system took the gesture away: nothing must happen.
struct PointerEvent {
    enum class Kind { Down, Move, Up, Cancel };

    Kind kind;
    Point at;
};

}  // namespace nightfile::ui
