#pragma once

#include <optional>
#include <string>
#include <vector>

#include "chess/game_record.h"
#include "ui/canvas.h"
#include "ui/pointer_event.h"
#include "ui/scroll_area.h"

namespace nightfile::ui {

/// The moves of the game in one scrolling line. Tapping a move shows the position after it.
class MoveStrip {
public:
    void place(const Rect& bounds, float unit) {
        bounds_ = bounds;
        unit_ = unit;
    }

    /// Takes the moves of [game] and marks the one that led to [viewedPly].
    void show(const chess::GameRecord& game, int viewedPly);
    void draw(Canvas& canvas);
    /// The ply to look at, when this event is a tap on a move.
    std::optional<int> onPointer(const PointerEvent& event);

private:
    struct Entry {
        chess::Move move;
        std::string text;
        Rect bounds;  // in the strip's content, before scrolling
    };

    void layOut(Canvas& canvas);
    int entryCount() const { return static_cast<int>(entries_.size()); }

    std::vector<Entry> entries_;
    int viewedPly_ = 0;
    int revealedPly_ = -1;
    Rect bounds_;
    float unit_ = 1;
    ScrollArea scroll_;
};

}  // namespace nightfile::ui
