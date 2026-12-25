#pragma once

#include <optional>

#include "chess/square.h"
#include "ui/geometry.h"

namespace nightfile::ui {

/// Where each square is on the screen, seen from the side of [bottom].
class BoardGeometry {
public:
    BoardGeometry() = default;
    BoardGeometry(const Rect& bounds, chess::Color bottom) : bounds_(bounds), bottom_(bottom) {}

    const Rect& bounds() const { return bounds_; }
    chess::Color bottom() const { return bottom_; }
    float squareSize() const { return bounds_.width / chess::kBoardSize; }

    Rect rectOf(chess::Square square) const {
        const float size = squareSize();
        const Point cell = toCell(square);
        return {bounds_.x + cell.x * size, bounds_.y + cell.y * size, size, size};
    }

    std::optional<chess::Square> squareAt(Point point) const {
        if (!bounds_.contains(point)) return std::nullopt;
        const int column = static_cast<int>((point.x - bounds_.x) / squareSize());
        const int row = static_cast<int>((point.y - bounds_.y) / squareSize());
        return chess::Square(fileAt(column), rankAt(row));
    }

    int fileAt(int column) const { return isFlipped() ? chess::kBoardSize - 1 - column : column; }
    int rankAt(int row) const { return isFlipped() ? row : chess::kBoardSize - 1 - row; }

private:
    bool isFlipped() const { return bottom_ == chess::Color::Black; }
    // The mapping is its own inverse, so squares to cells uses the same two functions.
    Point toCell(chess::Square square) const {
        return {static_cast<float>(fileAt(square.file())), static_cast<float>(rankAt(square.rank()))};
    }

    Rect bounds_;
    chess::Color bottom_ = chess::Color::White;
};

}  // namespace nightfile::ui
