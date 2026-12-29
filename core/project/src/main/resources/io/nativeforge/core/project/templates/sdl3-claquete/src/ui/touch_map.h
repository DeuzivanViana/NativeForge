#pragma once

#include <functional>
#include <vector>

#include "ui/input.h"

namespace claquete::ui {

enum class Axis { Any, Across, Down };

// What a finger that moves does. Any of them may be missing.
struct Drag {
    std::function<void(Point at)> begin;
    std::function<void(Point at, Point delta)> move;  // delta: since the finger came down
    std::function<void(Point velocity)> end;  // in pixels per second
};

// What two fingers do.
struct PinchAction {
    std::function<void(const Pinch& pinch)> move;
    std::function<void()> end;
};

// What can be touched, noted while a frame is drawn. A gesture is matched with the last whole frame, the front-most
// area first, and keeps the handlers it began with even when the next frames look different.
class TouchMap {
public:
    using Action = std::function<void()>;

    void beginFrame() { drawing_ = {}; }
    void endFrame() { shown_ = std::move(drawing_); }

    void onTap(const Rect& rect, Action tap);
    // Tap with the place that was touched.
    void onTouch(const Rect& rect, std::function<void(Point)> touch);
    void onDrag(const Rect& rect, Drag drag, Axis axis = Axis::Any);
    // A drag that begins by holding still.
    void onHold(const Rect& rect, Drag drag);
    void onPinch(const Rect& rect, PinchAction pinch);
    // Hides everything noted so far, for a dialog on top of it.
    void cover() { drawing_ = {}; }

    // Each is empty when nothing was there.
    std::function<void(Point)> tapAt(Point at) const;
    Drag dragAt(Point at, Axis axis) const;
    Drag holdAt(Point at) const;
    PinchAction pinchAt(Point at) const;

private:
    struct DragArea {
        Rect rect;
        Drag drag;
        Axis axis;
    };
    template <typename What>
    struct Area {
        Rect rect;
        What what;
    };
    struct Frame {
        std::vector<Area<std::function<void(Point)>>> taps;
        std::vector<DragArea> drags;
        std::vector<Area<Drag>> holds;
        std::vector<Area<PinchAction>> pinches;
    };

    Frame drawing_, shown_;
};

}  // namespace claquete::ui
