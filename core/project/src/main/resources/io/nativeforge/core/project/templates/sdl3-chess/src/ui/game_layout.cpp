#include "ui/game_layout.h"

#include <algorithm>
#include <cmath>

namespace nightfile::ui {
namespace {

constexpr float kHeaderHeight = 50;
constexpr float kMovesHeight = 38;
constexpr float kPanelHeight = 58;
constexpr float kToolbarHeight = 62;
constexpr float kPanelMargin = 12;

/// Whole pixels per square, so every square is the same size and sharp.
float boardSizeFor(float available) {
    constexpr float kSquares = 8;
    return std::floor(available / kSquares) * kSquares;
}

Rect withSideMargins(Rect rect, float margin) { return {rect.x + margin, rect.y, rect.width - 2 * margin, rect.height}; }

GameLayout upright(const Viewport& viewport) {
    const float unit = viewport.unit;
    const float panelHeight = kPanelHeight * unit;
    Rect rest = viewport.area;
    GameLayout layout;
    layout.header = rest.takeTop(kHeaderHeight * unit);
    layout.moves = rest.takeTop(kMovesHeight * unit);
    layout.toolbar = rest.takeBottom(kToolbarHeight * unit);

    const float side = boardSizeFor(std::min(rest.width, rest.height - 2 * panelHeight));
    const float left = std::round(rest.center().x - side / 2);
    const float top = std::round(rest.center().y - side / 2);
    layout.board = {left, top, side, side};
    const float margin = kPanelMargin * unit;
    layout.opponent = withSideMargins({left, top - panelHeight, side, panelHeight}, margin);
    layout.player = withSideMargins({left, top + side, side, panelHeight}, margin);
    return layout;
}

GameLayout onItsSide(const Viewport& viewport) {
    const float unit = viewport.unit;
    Rect rest = viewport.area;
    const float side = boardSizeFor(std::min(rest.height, rest.width * 0.6F));
    GameLayout layout;
    const Rect boardColumn = rest.takeLeft(side);
    layout.board = {std::round(boardColumn.x), std::round(boardColumn.center().y - side / 2), side, side};
    rest = withSideMargins(rest, kPanelMargin * unit);
    layout.header = rest.takeTop(kHeaderHeight * unit);
    layout.moves = rest.takeTop(kMovesHeight * unit);
    layout.toolbar = rest.takeBottom(kToolbarHeight * unit);
    const float panelHeight = std::min(kPanelHeight * unit, rest.height / 2);
    layout.opponent = rest.takeTop(panelHeight);
    layout.player = rest.takeBottom(panelHeight);
    return layout;
}

}  // namespace

GameLayout layOutGame(const Viewport& viewport) {
    return viewport.area.width > viewport.area.height ? onItsSide(viewport) : upright(viewport);
}

}  // namespace nightfile::ui
