#include "ui/choice_row.h"

#include <utility>

namespace nightfile::ui {
namespace {

constexpr float kCornerRadius = 12;
constexpr float kInnerMargin = 3;

}  // namespace

bool ChoiceRow::onPointer(const PointerEvent& event) {
    const std::optional<int> option = optionAt(event.at);
    if (event.kind == PointerEvent::Kind::Down) pressed_ = option;
    if (event.kind == PointerEvent::Kind::Cancel) pressed_.reset();
    if (event.kind != PointerEvent::Kind::Up) return false;
    const std::optional<int> released = std::exchange(pressed_, std::nullopt);
    if (!option || option != released || *option == selected_) return false;
    selected_ = *option;
    return true;
}

void ChoiceRow::draw(Canvas& canvas) const {
    canvas.fill(bounds_, theme::kSurface, kCornerRadius * unit_);
    for (int index = 0; index < static_cast<int>(options_.size()); ++index) {
        const Rect option = optionBounds(index);
        const bool isSelected = index == selected_;
        if (isSelected) {
            canvas.fill(option.inset(kInnerMargin * unit_), theme::kAccent, (kCornerRadius - kInnerMargin) * unit_);
        }
        canvas.text(options_[static_cast<std::size_t>(index)], option, isSelected ? TextStyle::Strong : TextStyle::Body,
                    isSelected ? theme::kOnAccent : theme::kTextMuted, Align::Center);
    }
}

Rect ChoiceRow::optionBounds(int index) const {
    const float width = bounds_.width / static_cast<float>(options_.size());
    return {bounds_.x + width * static_cast<float>(index), bounds_.y, width, bounds_.height};
}

std::optional<int> ChoiceRow::optionAt(Point point) const {
    for (int index = 0; index < static_cast<int>(options_.size()); ++index) {
        if (optionBounds(index).contains(point)) return index;
    }
    return std::nullopt;
}

}  // namespace nightfile::ui
