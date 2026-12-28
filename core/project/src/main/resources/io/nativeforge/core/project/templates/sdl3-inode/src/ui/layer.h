#pragma once

#include <string_view>

#include "ui/input.h"
#include "ui/painter.h"

namespace inode::ui {

// Something that takes the screen: a full screen, or a dialog, menu or drawer over the one below. They form a
// stack, and only the top one gets input. To add a screen, write a Layer and Workbench::show() it.
class Layer {
public:
    virtual ~Layer() = default;

    virtual void draw(Painter& painter) = 0;
    // True when the layer below still shows, so it has to be drawn first.
    virtual bool isOverlay() const { return false; }

    // Back: true when the layer used it itself, false to be closed.
    virtual bool onBack() { return false; }
    virtual void onKey(Key) {}
    virtual void onText(std::string_view) {}
    virtual bool wantsKeyboard() const { return false; }
    // Gestures nothing in the TouchMap asked for.
    virtual void onTap(Point) {}
    virtual void onPan(Point) {}
    virtual void onZoom(const Zoom&) {}
    virtual void onDoubleTap(Point) {}
    // Moves on its own: draw again without waiting for an event.
    virtual bool isAnimating() const { return false; }
};

}  // namespace inode::ui
