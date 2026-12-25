#pragma once

#include <functional>
#include <optional>

#include "chess/move.h"
#include "ui/board_geometry.h"
#include "ui/pointer_event.h"

namespace nightfile::ui {

/// Turns taps and drags into moves: tap a piece and then a square, or drag the piece there.
class BoardInput {
public:
    /// Says whether the player may pick up the piece on a square.
    using CanPick = std::function<bool(chess::Square)>;

    struct Intent {
        chess::Square from;
        chess::Square to;
        bool wasDragged = false;
    };

    explicit BoardInput(CanPick canPick) : canPick_(std::move(canPick)) {}

    /// The move this event asks for, if it completes one. It may be illegal.
    std::optional<Intent> onPointer(const PointerEvent& event, const BoardGeometry& geometry);
    void clear();

    std::optional<chess::Square> selected() const { return selected_; }
    bool isDragging() const { return isDragging_; }
    Point dragPosition() const { return pointer_; }

private:
    std::optional<Intent> press(std::optional<chess::Square> square);
    std::optional<Intent> release(std::optional<chess::Square> square);

    CanPick canPick_;
    std::optional<chess::Square> selected_;
    Point pressedAt_;
    Point pointer_;
    bool isPressed_ = false;
    bool isDragging_ = false;
    bool wasSelectedBefore_ = false;  // a second tap on the same piece deselects it
};

}  // namespace nightfile::ui
