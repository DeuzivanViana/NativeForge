#include "ui/property_view.h"

#include <cmath>

#include "render/catalog.h"

namespace freecut::ui {

using timeline::Unit;

PropertyView::PropertyView(const timeline::Property& property, const timeline::Clip& clip)
    : label(property.label), from_(property.from), to_(property.to), neutral_(property.neutral), unit_(property.unit) {
    if (!property.id.starts_with("dial-")) return;
    const auto* shape = clip.as<timeline::ShapeContent>();
    const render::OutlineEntry* outline = shape == nullptr ? nullptr : render::findOutline(shape->outline);
    const render::Dial dial = outline == nullptr ? render::Dial{} : outline->dials[static_cast<size_t>(property.id.back() - '1')];
    label = dial.label;
    from_ = dial.from;
    to_ = dial.to;
    neutral_ = dial.start;
    unit_ = dial.isCount ? Unit::Count : Unit::Percent;
}

SliderRange PropertyView::slider() const { return {toSlider(from_), toSlider(to_), toSlider(neutral_)}; }
float PropertyView::toSlider(float value) const { return unit_ == Unit::Factor ? std::log2(std::max(value, 0.001f)) : value; }
float PropertyView::fromSlider(float place) const { return unit_ == Unit::Factor ? std::exp2(place) : unit_ == Unit::Count ? std::round(place) : place; }

std::string PropertyView::text(float value) const {
    switch (unit_) {
        case Unit::Signed: return percent(value, true);
        case Unit::Degrees: return std::to_string(std::lround(value)) + "°";
        case Unit::Count: return std::to_string(std::lround(value));
        case Unit::Percent:
        case Unit::Factor: break;
    }
    return percent(value);
}

}  // namespace freecut::ui
