#pragma once

#include <optional>
#include <vector>

#include "chess/position.h"
#include "ui/board_geometry.h"
#include "ui/canvas.h"
#include "ui/piece_slide.h"

namespace nightfile::ui {

/// Everything to show on the board in one frame.
struct BoardScene {
    const chess::Position& position;
    std::optional<chess::Move> lastMove;
    std::optional<chess::Move> premove;
    std::optional<chess::Move> hint;
    std::optional<chess::Square> selected;
    std::vector<chess::Square> targets;  ///< Where the selected piece may go.
    const PieceSlide* slide = nullptr;
    std::optional<Point> dragPosition;  ///< The finger, while it drags the selected piece.
};

class BoardPainter {
public:
    BoardPainter(Canvas& canvas, const BoardGeometry& geometry) : canvas_(canvas), geometry_(geometry) {}

    void paint(const BoardScene& scene);

private:
    void paintSquares();
    void paintCoordinates();
    void paintHighlights(const BoardScene& scene);
    void paintTargets(const BoardScene& scene);
    void paintPieces(const BoardScene& scene);
    void paintSlidingPiece(const BoardScene& scene);
    void paintDraggedPiece(const BoardScene& scene);
    void highlight(chess::Square square, Rgba color) { canvas_.fill(geometry_.rectOf(square), color); }
    void highlight(chess::Move move, Rgba color) {
        highlight(move.from, color);
        highlight(move.to, color);
    }

    Canvas& canvas_;
    const BoardGeometry& geometry_;
};

}  // namespace nightfile::ui
