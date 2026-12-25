#include "ui/board_painter.h"

#include <string>

namespace nightfile::ui {
namespace {

using chess::kBoardSize;
using chess::Square;

// Sizes relative to a square.
constexpr float kDotRadius = 0.16F;
constexpr float kCaptureRingRadius = 0.47F;
constexpr float kCaptureRingThickness = 0.08F;
constexpr float kHoverRingThickness = 0.05F;
constexpr float kDraggedPieceScale = 1.7F;
constexpr float kDraggedPieceLift = 0.45F;  // so the finger does not cover it
constexpr float kCoordinateMargin = 0.07F;
constexpr float kCoordinateHeight = 0.26F;

constexpr float kLeftBehindOpacity = 0.35F;

Rgba squareColor(Square square) { return square.isLight() ? theme::kLightSquare : theme::kDarkSquare; }
Rgba coordinateColor(Square square) { return square.isLight() ? theme::kDarkSquare : theme::kLightSquare; }

}  // namespace

void BoardPainter::paint(const BoardScene& scene) {
    paintSquares();
    paintHighlights(scene);
    paintCoordinates();
    paintPieces(scene);
    paintTargets(scene);
    paintSlidingPiece(scene);
    paintDraggedPiece(scene);
}

void BoardPainter::paintSquares() {
    for (int index = 0; index < chess::kSquareCount; ++index) {
        const Square square = Square::fromIndex(index);
        canvas_.fill(geometry_.rectOf(square), squareColor(square));
    }
}

void BoardPainter::paintCoordinates() {
    const float size = geometry_.squareSize();
    for (int cell = 0; cell < kBoardSize; ++cell) {
        const Square onLeft{geometry_.fileAt(0), geometry_.rankAt(cell)};
        const Rect left = geometry_.rectOf(onLeft);
        const Rect topLeft{left.x + kCoordinateMargin * size, left.y + kCoordinateMargin * size, size, kCoordinateHeight * size};
        canvas_.text(std::string{chess::rankDigit(onLeft.rank())}, topLeft, TextStyle::Caption, coordinateColor(onLeft));

        const Square onBottom{geometry_.fileAt(cell), geometry_.rankAt(kBoardSize - 1)};
        Rect bottom = geometry_.rectOf(onBottom).inset(kCoordinateMargin * size);
        canvas_.text(std::string{chess::fileLetter(onBottom.file())}, bottom.takeBottom(kCoordinateHeight * size),
                     TextStyle::Caption, coordinateColor(onBottom), Align::Right);
    }
}

void BoardPainter::paintHighlights(const BoardScene& scene) {
    if (scene.lastMove) highlight(*scene.lastMove, theme::kLastMove);
    if (scene.premove) highlight(*scene.premove, theme::kPremove);
    if (scene.hint) highlight(*scene.hint, theme::kHint);
    if (scene.selected) highlight(*scene.selected, theme::kSelected);
    if (scene.position.isInCheck()) {
        highlight(scene.position.board().kingSquare(scene.position.sideToMove()), theme::kCheck);
    }
}

void BoardPainter::paintTargets(const BoardScene& scene) {
    const float size = geometry_.squareSize();
    for (const Square target : scene.targets) {
        const Point center = geometry_.rectOf(target).center();
        if (scene.position.board().isEmpty(target)) canvas_.disc(center, kDotRadius * size, theme::kLegalTarget);
        else canvas_.ring(center, kCaptureRingRadius * size, kCaptureRingThickness * size, theme::kLegalTarget);
    }
}

void BoardPainter::paintPieces(const BoardScene& scene) {
    scene.position.board().forEachPiece([&](Square square, chess::Piece piece) {
        if (scene.slide != nullptr && scene.slide->move().to == square) return;
        const bool isDragged = scene.dragPosition && scene.selected == square;
        canvas_.piece(piece, geometry_.rectOf(square), isDragged ? kLeftBehindOpacity : 1);
    });
}

void BoardPainter::paintSlidingPiece(const BoardScene& scene) {
    if (scene.slide == nullptr) return;
    const chess::Move move = scene.slide->move();
    const Rect from = geometry_.rectOf(move.from);
    Rect place = geometry_.rectOf(move.to);
    const float remaining = 1 - scene.slide->progress();
    place.x += (from.x - place.x) * remaining;
    place.y += (from.y - place.y) * remaining;
    canvas_.piece(scene.position.board().at(move.to), place);
}

void BoardPainter::paintDraggedPiece(const BoardScene& scene) {
    if (!scene.dragPosition || !scene.selected) return;
    const float size = geometry_.squareSize();
    if (const auto hovered = geometry_.squareAt(*scene.dragPosition)) {
        const Rect square = geometry_.rectOf(*hovered);
        const float thickness = kHoverRingThickness * size;
        const Rgba color = theme::kText.withAlpha(200);
        canvas_.fill({square.x, square.y, size, thickness}, color);
        canvas_.fill({square.x, square.bottom() - thickness, size, thickness}, color);
        canvas_.fill({square.x, square.y, thickness, size}, color);
        canvas_.fill({square.right() - thickness, square.y, thickness, size}, color);
    }
    const Point lifted{scene.dragPosition->x, scene.dragPosition->y - kDraggedPieceLift * size};
    canvas_.piece(scene.position.board().at(*scene.selected), Rect::squareAround(lifted, kDraggedPieceScale * size));
}

}  // namespace nightfile::ui
