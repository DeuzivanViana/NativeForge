#pragma once

#include "game/level.h"
#include "ui/button.h"
#include "ui/canvas.h"
#include "ui/pointer_event.h"

namespace nightfile::ui {

/// Shows one difficulty level and a bar with all of them, to step through or to tap.
class LevelCard {
public:
    LevelCard(const game::LevelList& levels, int selected) : levels_(levels), selected_(selected) {}

    static constexpr float kHeight = 132;  ///< In layout units.

    void place(const Rect& bounds, float unit);
    int selected() const { return selected_; }

    /// True when the choice changed.
    bool onPointer(const PointerEvent& event);
    void draw(Canvas& canvas) const;

private:
    int lastLevel() const { return static_cast<int>(levels_.size()) - 1; }
    Rect stepBounds(int level) const;
    bool select(int level);

    const game::LevelList& levels_;
    int selected_;
    bool isBarPressed_ = false;
    Rect bounds_;
    Rect text_;
    Rect bar_;
    float unit_ = 1;
    Button easier_{Icon::Previous};
    Button harder_{Icon::Next};
};

}  // namespace nightfile::ui
