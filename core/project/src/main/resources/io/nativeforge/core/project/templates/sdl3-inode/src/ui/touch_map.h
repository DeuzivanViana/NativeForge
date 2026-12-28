#pragma once

#include <functional>
#include <vector>

#include "ui/geometry.h"

namespace inode::ui {

// What can be touched, noted while a frame is drawn. The next touch is matched against the last whole frame, the
// front-most area first.
class TouchMap {
public:
    using Action = std::function<void()>;
    using Swipe = std::function<void(int direction)>;  // -1: the finger went left, 1: right

    struct Scroll {
        float* offset = nullptr;
        float max = 0;
    };

    void beginFrame();
    void endFrame();

    void onTap(const Rect& rect, Action tap, Action longPress = nullptr);
    void onSwipe(const Rect& rect, Swipe swipe);
    // A vertical drag inside `rect` changes `offset` between 0 and `max`.
    void onScroll(const Rect& rect, float* offset, float max);
    // Hides everything noted so far, for a dialog on top of it.
    void cover();

    // Each is false when nothing was there. Actions may change what is on the screen.
    bool tap(Point at) const;
    bool longPress(Point at) const;
    bool swipe(Point at, int direction) const;
    Scroll scrollAt(Point at) const;

private:
    struct Target {
        Rect rect;
        Action tap, longPress;
    };
    struct SwipeArea {
        Rect rect;
        Swipe swipe;
    };
    struct ScrollArea {
        Rect rect;
        Scroll scroll;
    };
    struct Frame {
        std::vector<Target> targets;
        std::vector<SwipeArea> swipes;
        std::vector<ScrollArea> scrolls;
    };
    Frame drawing_, shown_;
};

}  // namespace inode::ui
