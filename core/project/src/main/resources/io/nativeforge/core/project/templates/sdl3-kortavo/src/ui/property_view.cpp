#include "ui/property_view.h"

#include <cmath>
#include <cstdio>

#include "render/catalog.h"

namespace kortavo::ui {

using timeline::Unit;

namespace {

std::string decimal(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%.2f", static_cast<double>(value));
    return text;
}

}  // namespace

PropertyView::PropertyView(const timeline::Property& property, const timeline::Clip& clip)
    : label(property.label), from_(property.from), to_(property.to), neutral_(property.neutral), unit_(property.unit) {
    const auto numberAt = [&](size_t place) { return static_cast<size_t>(property.id[place] - '1'); };
    render::Dial dial;
    if (property.id.starts_with("dial-")) {
        const auto* shape = clip.as<timeline::ShapeContent>();
        if (const render::OutlineEntry* outline = shape == nullptr ? nullptr : render::findOutline(shape->outline)) dial = outline->dials[numberAt(5)];
    } else if (property.id.starts_with("effect-")) {
        const size_t place = numberAt(7);
        const render::EffectEntry* entry = place < clip.look.effects.size() ? render::findEffect(clip.look.effects[place].id) : nullptr;
        if (entry != nullptr) owner = entry->label;
        if (!property.id.ends_with("-dial-1") && !property.id.ends_with("-dial-2") && !property.id.ends_with("-dial-3")) return;
        if (entry != nullptr) dial = entry->dials[numberAt(property.id.size() - 1)];
    } else {
        return;
    }
    label = dial.label;
    from_ = dial.from;
    to_ = dial.to;
    neutral_ = dial.start;
    switch (dial.kind) {
        case render::DialKind::Part: unit_ = Unit::Percent; break;
        case render::DialKind::Count: unit_ = Unit::Count; break;
        case render::DialKind::Angle: unit_ = Unit::Degrees; break;
        case render::DialKind::Number: unit_ = Unit::Number; break;
        case render::DialKind::Seconds: unit_ = Unit::Seconds; break;
    }
}

SliderRange PropertyView::slider() const { return {toSlider(from_), toSlider(to_), toSlider(neutral_)}; }
float PropertyView::toSlider(float value) const { return unit_ == Unit::Factor ? std::log2(std::max(value, 0.001f)) : value; }
float PropertyView::fromSlider(float place) const { return unit_ == Unit::Factor ? std::exp2(place) : unit_ == Unit::Count ? std::round(place) : place; }

std::string PropertyView::text(float value) const {
    switch (unit_) {
        case Unit::Signed: return percent(value, true);
        case Unit::Degrees: return std::to_string(std::lround(value)) + "°";
        case Unit::Count: return std::to_string(std::lround(value));
        case Unit::Number: return decimal(value);
        case Unit::Seconds: return decimal(value) + " s";
        case Unit::Percent:
        case Unit::Factor: break;
    }
    return percent(value);
}

}  // namespace kortavo::ui
