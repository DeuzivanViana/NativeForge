#include "ui/promotion_picker.h"

namespace nightfile::ui {

void PromotionPicker::draw(Canvas& canvas, const BoardGeometry& geometry) const {
    canvas.fill(geometry.bounds(), theme::kScrim);
    for (int index = 0; index < static_cast<int>(kChoices.size()); ++index) {
        const Rect cell = choiceBounds(index, geometry);
        canvas.fill(cell, theme::kLightClock);
        canvas.piece({kChoices[static_cast<std::size_t>(index)], color_}, cell);
    }
}

std::optional<chess::Move> PromotionPicker::choiceAt(Point point, const BoardGeometry& geometry) const {
    for (int index = 0; index < static_cast<int>(kChoices.size()); ++index) {
        if (choiceBounds(index, geometry).contains(point)) {
            return chess::Move{move_.from, move_.to, kChoices[static_cast<std::size_t>(index)]};
        }
    }
    return std::nullopt;
}

}  // namespace nightfile::ui
