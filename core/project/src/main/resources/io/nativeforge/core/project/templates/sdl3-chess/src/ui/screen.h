#pragma once

#include <chrono>

#include "ui/canvas.h"
#include "ui/pointer_event.h"

namespace nightfile::ui {

/// The part of the window that is safe to use, and how many pixels a layout unit (dp) has.
struct Viewport {
    Rect area;
    float unit = 1;
};

inline constexpr std::chrono::milliseconds kDrawNow{0};
inline constexpr std::chrono::milliseconds kDrawSoon{50};
inline constexpr std::chrono::milliseconds kNothingToDraw{1000};

class Screen {
public:
    virtual ~Screen() = default;

    virtual void resize(const Viewport& viewport) = 0;
    virtual void update(std::chrono::milliseconds elapsed) = 0;
    virtual void draw(Canvas& canvas) = 0;
    virtual void onPointer(const PointerEvent& event) = 0;
    /// The Back key.
    virtual void onBack() = 0;
    /// How long the program may sleep before the next frame, which saves battery.
    virtual std::chrono::milliseconds untilNextFrame() const = 0;
};

}  // namespace nightfile::ui
