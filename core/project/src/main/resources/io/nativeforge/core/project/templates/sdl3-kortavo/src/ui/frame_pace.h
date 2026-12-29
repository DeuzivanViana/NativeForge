#pragma once

#include <algorithm>

namespace kortavo::ui {

// Keeps the preview fluent on every phone: how sharp the picture is while it plays follows how fast the last frames
// came. It gets coarser soon and finer slowly, so that it does not swing between the two.
class FramePace {
public:
    static constexpr float kCoarsest = 0.4f;

    // `elapsed`: seconds since the frame before.
    void note(float elapsed) {
        if (elapsed <= 0 || elapsed > 0.5f) return;  // it did not play in between
        average_ += (elapsed - average_) * 0.1f;
        wait_ = std::max(wait_ - elapsed, 0.0f);
        if (wait_ > 0) return;
        if (average_ > kSlow && detail_ > kCoarsest) change(detail_ * 0.8f, 0.5f);
        else if (average_ < kFast && detail_ < 1) change(detail_ * 1.15f, 3);
    }
    float detail() const { return detail_; }  // a part of the full number of rows

private:
    static constexpr float kSlow = 1.0f / 26, kFast = 1.0f / 40;

    void change(float detail, float wait) {
        detail_ = std::clamp(detail, kCoarsest, 1.0f);
        wait_ = wait;
        average_ = 1.0f / 30;
    }

    float average_ = 1.0f / 30, detail_ = 1, wait_ = 0.5f;
};

}  // namespace kortavo::ui
