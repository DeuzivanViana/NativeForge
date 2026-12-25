#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "chess/piece.h"
#include "ui/canvas.h"

namespace nightfile::ui {

/// What the bar above or below the board says about one player.
struct PlayerPanel {
    Icon avatar = Icon::Person;
    std::string name;
    chess::Color color = chess::Color::White;
    std::vector<chess::PieceKind> captured;
    int materialLead = 0;
    std::optional<std::chrono::milliseconds> clock;  ///< Nothing without time control.
    bool isActive = false;                           ///< It is this player's turn.

    void draw(Canvas& canvas, const Rect& bounds, float unit) const;

private:
    void drawCaptured(Canvas& canvas, Rect row, float unit) const;
    float capturedWidth() const;  ///< In layout units.
    void drawClock(Canvas& canvas, const Rect& bounds, float unit) const;
};

/// "4:59", with tenths in the last seconds: "0:09.3".
std::string formatClock(std::chrono::milliseconds time);

}  // namespace nightfile::ui
