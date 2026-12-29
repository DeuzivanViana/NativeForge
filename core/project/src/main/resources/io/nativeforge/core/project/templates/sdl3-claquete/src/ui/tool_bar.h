#pragma once

#include "ui/desk.h"
#include "ui/painter.h"

namespace claquete::ui {

// The buttons at the bottom: those of the selected clip, or those that add something. A new tool is one entry of the
// table in tool_bar.cpp.
class ToolBar {
public:
    explicit ToolBar(Desk& desk) : desk_(desk) {}

    void draw(Painter& p, const Rect& rect);

private:
    Desk& desk_;
    Scroll scroll_;
    timeline::ClipId shownFor_ = timeline::ClipId::None;
};

// Chooses files and puts them on the main track.
void addMedia(Desk& desk);

}  // namespace claquete::ui
