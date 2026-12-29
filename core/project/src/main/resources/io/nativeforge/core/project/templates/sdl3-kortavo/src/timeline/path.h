// An outline whose every point the user can move: Bézier curves between nodes, as in a drawing program.
#pragma once

#include <vector>

#include "timeline/animated.h"

namespace kortavo::timeline {

// Places go from -1 to 1 over the size of the shape, y down. Handles are measured from their node; one of length 0 makes
// its side of the node straight.
struct Node {
    Animated x = 0, y = 0;
    Animated inX = 0, inY = 0, outX = 0, outY = 0;
    Animated round = 0;   // of a corner, 0 to 1
    bool smooth = false;  // its handles stay in one line

    bool operator==(const Node&) const = default;
};

struct Contour {
    std::vector<Node> nodes;
    bool closed = true;

    bool operator==(const Contour&) const = default;
};
using Path = std::vector<Contour>;

// More would neither fit a finger nor a frame.
constexpr size_t kMostNodes = 900;

template <typename Change>
void forEachNumber(Node& node, Change change) {
    for (Animated* value : {&node.x, &node.y, &node.inX, &node.inY, &node.outX, &node.outY, &node.round}) change(*value);
}
template <typename Change>
void forEachNumber(Path& path, Change change) {
    for (Contour& contour : path) {
        for (Node& node : contour.nodes) forEachNumber(node, change);
    }
}

}  // namespace kortavo::timeline
