#include "ui/board_input.h"

#include <cmath>

namespace nightfile::ui {
namespace {

/// How far the finger moves, in squares, before a press becomes a drag.
constexpr float kDragThreshold = 0.2F;

}  // namespace

std::optional<BoardInput::Intent> BoardInput::onPointer(const PointerEvent& event, const BoardGeometry& geometry) {
    pointer_ = event.at;
    switch (event.kind) {
        case PointerEvent::Kind::Down: return press(geometry.squareAt(event.at));
        case PointerEvent::Kind::Move: {
            const float distance = std::hypot(event.at.x - pressedAt_.x, event.at.y - pressedAt_.y);
            if (isPressed_ && distance > kDragThreshold * geometry.squareSize()) isDragging_ = true;
            return std::nullopt;
        }
        case PointerEvent::Kind::Up: return release(geometry.squareAt(event.at));
        case PointerEvent::Kind::Cancel: clear(); break;
    }
    return std::nullopt;
}

void BoardInput::clear() {
    selected_.reset();
    isPressed_ = isDragging_ = wasSelectedBefore_ = false;
}

std::optional<BoardInput::Intent> BoardInput::press(std::optional<chess::Square> square) {
    if (!square) return std::nullopt;
    if (canPick_(*square)) {
        wasSelectedBefore_ = selected_ == square;
        selected_ = square;
        pressedAt_ = pointer_;
        isPressed_ = true;
        return std::nullopt;
    }
    if (!selected_) return std::nullopt;
    const Intent intent{*selected_, *square};
    clear();
    return intent;
}

std::optional<BoardInput::Intent> BoardInput::release(std::optional<chess::Square> square) {
    if (!isPressed_) return std::nullopt;
    const bool wasDragged = isDragging_;
    isPressed_ = isDragging_ = false;
    if (square == selected_) {
        if (!wasDragged && wasSelectedBefore_) selected_.reset();
        return std::nullopt;
    }
    if (!wasDragged || !square) return std::nullopt;
    const Intent intent{*selected_, *square, true};
    clear();
    return intent;
}

}  // namespace nightfile::ui
