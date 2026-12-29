#include "ui/touch_map.h"

#include <algorithm>

namespace claquete::ui {
namespace {

template <typename Areas, typename Accepts>
auto frontMost(const Areas& areas, Point at, Accepts accepts) -> decltype(&areas[0]) {
    const auto hit = std::find_if(areas.rbegin(), areas.rend(), [&](const auto& area) { return area.rect.contains(at) && accepts(area); });
    return hit == areas.rend() ? nullptr : &*hit;
}

constexpr auto kAny = [](const auto&) { return true; };

}  // namespace

void TouchMap::onTap(const Rect& rect, Action tap) {
    drawing_.taps.push_back({rect, [tap = std::move(tap)](Point) {
        if (tap) tap();
    }});
}
void TouchMap::onTouch(const Rect& rect, std::function<void(Point)> touch) { drawing_.taps.push_back({rect, std::move(touch)}); }
void TouchMap::onDrag(const Rect& rect, Drag drag, Axis axis) { drawing_.drags.push_back({rect, std::move(drag), axis}); }
void TouchMap::onHold(const Rect& rect, Drag drag) { drawing_.holds.push_back({rect, std::move(drag)}); }
void TouchMap::onPinch(const Rect& rect, PinchAction pinch) { drawing_.pinches.push_back({rect, std::move(pinch)}); }

std::function<void(Point)> TouchMap::tapAt(Point at) const {
    const auto* area = frontMost(shown_.taps, at, kAny);
    return area == nullptr ? nullptr : area->what;
}

Drag TouchMap::dragAt(Point at, Axis axis) const {
    const auto* area = frontMost(shown_.drags, at, [axis](const DragArea& a) { return a.axis == Axis::Any || a.axis == axis; });
    return area == nullptr ? Drag{} : area->drag;
}

Drag TouchMap::holdAt(Point at) const {
    const auto* area = frontMost(shown_.holds, at, kAny);
    return area == nullptr ? Drag{} : area->what;
}

PinchAction TouchMap::pinchAt(Point at) const {
    const auto* area = frontMost(shown_.pinches, at, kAny);
    return area == nullptr ? PinchAction{} : area->what;
}

}  // namespace claquete::ui
