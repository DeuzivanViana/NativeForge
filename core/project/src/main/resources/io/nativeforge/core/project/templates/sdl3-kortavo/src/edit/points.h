// Changes of a path, point by point. Places are as in timeline::Node; `size` is half the size of the shape, without
// which nobody knows what a right angle is.
#pragma once

#include <optional>
#include <vector>

#include "timeline/clip.h"

namespace kortavo::edit {

using timeline::Point;
using timeline::ShapeContent;

struct NodePlace {
    size_t contour = 0, node = 0;

    auto operator<=>(const NodePlace&) const = default;
};
enum class Handle { In, Out };

bool exists(const ShapeContent& shape, NodePlace place);
size_t nodeCount(const ShapeContent& shape);

// A point on the way after `after`, at `part` of it (0 to 1). The shape stays as it is, at all times. None when there
// is no way, or there are too many points.
std::optional<NodePlace> insertNode(ShapeContent& shape, NodePlace after, float part);
// A new point after `after`, where it was not before.
std::optional<NodePlace> addNode(ShapeContent& shape, NodePlace after, Point at);
// Contours with less than two points go with their last ones.
void removeNodes(ShapeContent& shape, std::vector<NodePlace> places);

void moveNodes(ShapeContent& shape, const std::vector<NodePlace>& places, Micros time, Point by);
void moveHandle(ShapeContent& shape, NodePlace place, Handle handle, Micros time, Point to, Point size);
void setRound(ShapeContent& shape, const std::vector<NodePlace>& places, Micros time, float round);
// Curved, with handles in one line; or a corner, straight on both sides.
void setSmooth(ShapeContent& shape, const std::vector<NodePlace>& places, bool smooth, Point size);

// A small square beside the middle, for the user to form. None when there are too many points.
std::optional<size_t> addContour(ShapeContent& shape, Point size);
std::optional<size_t> duplicateContour(ShapeContent& shape, size_t contour);
void removeContour(ShapeContent& shape, size_t contour);

// ---------------------------------------------------------------- keyframes, of all points together
bool isMoving(const ShapeContent& shape);
bool hasKey(const ShapeContent& shape, Micros time);
std::vector<Micros> keyTimes(const ShapeContent& shape);
void setKey(ShapeContent& shape, Micros time, bool on);
void setEasing(ShapeContent& shape, Micros time, const timeline::Easing& easing);

}  // namespace kortavo::edit
