#pragma once

#include <array>
#include <optional>

#include "chess/move.h"
#include "ui/board_geometry.h"
#include "ui/canvas.h"
#include "ui/pointer_event.h"

namespace nightfile::ui {

/// Asks which piece a pawn becomes, in a column that starts at its last square.
class PromotionPicker {
public:
    PromotionPicker(chess::Move move, chess::Color color) : move_(move), color_(color) {}

    void draw(Canvas& canvas, const BoardGeometry& geometry) const;

    /// Call on a tap: the complete move, or nothing when the tap was outside, which cancels the move.
    std::optional<chess::Move> choiceAt(Point point, const BoardGeometry& geometry) const;

private:
    static constexpr std::array<chess::PieceKind, 4> kChoices{
        chess::PieceKind::Queen, chess::PieceKind::Knight, chess::PieceKind::Rook, chess::PieceKind::Bishop};

    /// The column goes from the last rank towards the middle, so it is on the board from both sides.
    Rect choiceBounds(int index, const BoardGeometry& geometry) const {
        const int rank = move_.to.rank() - index * chess::forwardStep(color_);
        return geometry.rectOf({move_.to.file(), rank});
    }

    chess::Move move_;
    chess::Color color_;
};

}  // namespace nightfile::ui
