#pragma once

#include <vector>

#include "base/time.h"
#include "timeline/easing.h"

namespace kortavo::timeline {

struct Keyframe {
    Micros at = 0;  // from the start of the clip
    float value = 0;
    Easing easing;  // of the way to the next one

    bool operator==(const Keyframe&) const = default;
};

// A property of a clip, such as its opacity: one value, or keyframes it moves through.
class Animated {
public:
    Animated(float value = 0) : base_(value) {}  // NOLINT: a plain number is an Animated that stands still

    float at(Micros time) const;
    bool isAnimated() const { return !keys_.empty(); }
    float base() const { return base_; }
    const std::vector<Keyframe>& keys() const { return keys_; }

    // What the user does when moving a slider: changes the value, or the keyframe at `time` when there are any.
    void set(Micros time, float value);
    void addKey(Keyframe key);
    // The keyframe near `time`; gone with the last one, the value stays where it was.
    void removeKey(Micros time);
    const Keyframe* keyAt(Micros time) const;
    void clearKeys(Micros time);
    // To another time, but not over its neighbours. Returns where it is then.
    Micros moveKey(Micros from, Micros to);
    // The keyframe whose way to the next one goes on at `time`; null when nothing moves there.
    const Keyframe* segmentAt(Micros time) const;
    void setEasing(Micros time, const Easing& easing);  // of that way
    // The nearest keyframe before or after `time`, not the one at `time`.
    const Keyframe* before(Micros time) const;
    const Keyframe* after(Micros time) const;

    // For cuts: the part from `time` on, and the part before it. The value at the cut stays the same on both sides.
    Animated from(Micros time) const;
    Animated until(Micros time) const;
    // For speed changes: the keyframes at `factor` times their distance.
    void stretch(double factor);

    bool operator==(const Animated&) const = default;

private:
    float base_;
    std::vector<Keyframe> keys_;  // by time
};

// Two keyframes closer than this are the same one to a finger.
constexpr Micros kKeyframeReach = kSecond / 20;

}  // namespace kortavo::timeline
