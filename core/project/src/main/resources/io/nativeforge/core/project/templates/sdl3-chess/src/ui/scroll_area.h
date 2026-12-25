#pragma once

#include <algorithm>
#include <cmath>

namespace nightfile::ui {

/// One direction of finger scrolling. It also tells a drag from a tap, which a list needs to know.
class ScrollArea {
public:
    void setRange(float content, float visible) {
        limit_ = std::max(content - visible, 0.0F);
        offset_ = std::clamp(offset_, 0.0F, limit_);
    }
    void scrollToEnd() { offset_ = limit_; }
    /// Scrolls just enough to show the span from [start] to [end] of the content.
    void reveal(float start, float end, float visible) {
        if (start < offset_) offset_ = start;
        if (end > offset_ + visible) offset_ = end - visible;
        offset_ = std::clamp(offset_, 0.0F, limit_);
    }

    void press(float position) {
        pressedAt_ = lastAt_ = position;
        isPressed_ = true;
        isDragging_ = false;
    }
    void drag(float position, float slop) {
        if (!isPressed_) return;
        isDragging_ = isDragging_ || std::abs(position - pressedAt_) > slop;
        if (isDragging_) offset_ = std::clamp(offset_ + lastAt_ - position, 0.0F, limit_);
        lastAt_ = position;
    }
    /// Ends the gesture; true when it was a tap.
    bool release() {
        const bool wasTap = isPressed_ && !isDragging_;
        isPressed_ = isDragging_ = false;
        return wasTap;
    }
    void cancel() { isPressed_ = isDragging_ = false; }

    float offset() const { return offset_; }

private:
    float offset_ = 0;
    float limit_ = 0;
    float pressedAt_ = 0;
    float lastAt_ = 0;
    bool isPressed_ = false;
    bool isDragging_ = false;
};

}  // namespace nightfile::ui
