// Every number of a clip that keyframes can move, in one table. The panels, the diamonds on the timeline, cutting and
// changing the speed all go through it, so a new animated number is one line in properties.cpp.
#pragma once

#include <span>
#include <string_view>

#include "timeline/clip.h"

namespace freecut::timeline {

// How a value is shown, and how a slider goes through its range.
enum class Unit { Percent, Signed, Degrees, Factor, Count };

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

template <typename Change>
void forEachAnimated(Clip& clip, Change change) {
    for (const Property& property : properties()) {
        if (Animated* value = property.of(clip)) change(*value);
    }
}

}  // namespace freecut::timeline
