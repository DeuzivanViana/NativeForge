#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ui/canvas.h"
#include "ui/pointer_event.h"

namespace nightfile::ui {

/// A row of options of which one is chosen.
class ChoiceRow {
public:
    ChoiceRow(std::vector<std::string> options, int selected) : options_(std::move(options)), selected_(selected) {}

    void place(const Rect& bounds, float unit) {
        bounds_ = bounds;
        unit_ = unit;
    }
    int selected() const { return selected_; }

    /// True when the choice changed.
    bool onPointer(const PointerEvent& event);
    void draw(Canvas& canvas) const;

private:
    Rect optionBounds(int index) const;
    std::optional<int> optionAt(Point point) const;

    std::vector<std::string> options_;
    int selected_;
    std::optional<int> pressed_;
    Rect bounds_;
    float unit_ = 1;
};

}  // namespace nightfile::ui
