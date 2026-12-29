// Every number of a clip that keyframes can move, in one table. The panels, the diamonds on the timeline, cutting and
// changing the speed all go through it, so a new animated number is one line in properties.cpp.
#pragma once

#include <span>
#include <string_view>

#include "timeline/clip.h"

namespace kortavo::timeline {

// How a value is shown, and how a slider goes through its range.
enum class Unit { Percent, Signed, Degrees, Factor, Count, Number, Seconds };

struct Property {
    std::string_view id, label;
    float from, to, neutral;
    Unit unit;
    // Null when clips of this kind have none.
    Animated* (*find)(Clip& clip);
    // Whether it changes anything as the clip is now. Null: always.
    bool (*inUse)(const Clip& clip) = nullptr;

    Animated* of(Clip& clip) const { return find(clip); }
    const Animated* of(const Clip& clip) const { return find(const_cast<Clip&>(clip)); }
    bool fits(const Clip& clip) const { return of(clip) != nullptr && (inUse == nullptr || inUse(clip)); }
};

std::span<const Property> properties();
const Property& property(std::string_view id);
// Of an effect by its place in the stack: how strong it is, and its dials.
const Property& effectAmount(size_t place);
const Property& effectDial(size_t place, size_t dial);

// Those, and the points of a path.
template <typename Change>
void forEachAnimated(Clip& clip, Change change) {
    for (const Property& property : properties()) {
        if (Animated* value = property.of(clip)) change(*value);
    }
    if (auto* shape = clip.as<ShapeContent>()) forEachNumber(shape->path, change);
}

}  // namespace kortavo::timeline
