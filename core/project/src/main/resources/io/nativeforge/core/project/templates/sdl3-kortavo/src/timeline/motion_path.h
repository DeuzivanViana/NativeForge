#pragma once

#include <memory>
#include <vector>

#include "base/time.h"

namespace kortavo::timeline {

// How far what a video shows has moved since the first point: by the hand that held the camera, mostly. In heights of the
// picture, and radians around its middle.
struct Shift {
    float x = 0, y = 0, turn = 0;

    bool operator==(const Shift&) const = default;
};

struct MotionPath {
    Micros from = 0, step = kSecond / 30;  // of the points, in the file
    std::vector<Shift> points;

    Micros end() const { return from + step * static_cast<Micros>(points.empty() ? 0 : points.size() - 1); }
    bool operator==(const MotionPath&) const = default;
};

// Never changed once it is there, so all copies of a project share it.
struct SharedPath {
    std::shared_ptr<const MotionPath> path;

    explicit operator bool() const { return path != nullptr; }
    const MotionPath& operator*() const { return *path; }
    const MotionPath* operator->() const { return path.get(); }
    bool operator==(const SharedPath& other) const { return path == other.path || (path && other.path && *path == *other.path); }
};

}  // namespace kortavo::timeline
