#include "ui/touch_map.h"

#include <algorithm>

namespace inode::ui {
namespace {

template <typename Area>
const Area* frontMost(const std::vector<Area>& areas, Point at) {
    const auto hit = std::find_if(areas.rbegin(), areas.rend(), [at](const Area& area) { return area.rect.contains(at); });
    return hit == areas.rend() ? nullptr : &*hit;
}

}  // namespace

void TouchMap::beginFrame() { drawing_ = {}; }
void TouchMap::endFrame() { shown_ = std::move(drawing_); }

void TouchMap::onTap(const Rect& rect, Action tap, Action longPress) {
    drawing_.targets.push_back({rect, std::move(tap), std::move(longPress)});
}

void TouchMap::onSwipe(const Rect& rect, Swipe swipe) { drawing_.swipes.push_back({rect, std::move(swipe)}); }

void TouchMap::onScroll(const Rect& rect, float* offset, float max) {
    max = std::max(0.0f, max);
    *offset = std::clamp(*offset, 0.0f, max);
    drawing_.scrolls.push_back({rect, {offset, max}});
}

void TouchMap::cover() { drawing_ = {}; }

// Actions run as copies: what they do may replace the frame they are in.

bool TouchMap::tap(Point at) const {
    const Target* target = frontMost(shown_.targets, at);
    if (target == nullptr || !target->tap) return false;
    const Action action = target->tap;
    action();
    return true;
}

bool TouchMap::longPress(Point at) const {
    const Target* target = frontMost(shown_.targets, at);
    if (target == nullptr || !target->longPress) return false;
    const Action action = target->longPress;
    action();
    return true;
}

bool TouchMap::swipe(Point at, int direction) const {
    const SwipeArea* area = frontMost(shown_.swipes, at);
    if (area == nullptr) return false;
    const Swipe action = area->swipe;
    action(direction);
    return true;
}

TouchMap::Scroll TouchMap::scrollAt(Point at) const {
    const ScrollArea* area = frontMost(shown_.scrolls, at);
    return area == nullptr ? Scroll{} : area->scroll;
}

}  // namespace inode::ui
