#pragma once

#include "ui/screen.h"

namespace nightfile::ui {

/// Where the parts of the game screen go.
struct GameLayout {
    Rect header;
    Rect moves;
    Rect opponent;
    Rect board;
    Rect player;
    Rect toolbar;
};

/// Everything in a column on a phone held upright; the board beside the rest when it lies on its side.
GameLayout layOutGame(const Viewport& viewport);

}  // namespace nightfile::ui
