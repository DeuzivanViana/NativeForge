#include "edit/tracing.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "edit/curves.h"

namespace kortavo::edit {
namespace {

using timeline::Path;
using timeline::Point;

constexpr float kHalf = 127.5f;
constexpr float kSmallestArea = 12;  // pixels; less is dust
constexpr float kCornerReach = 7, kCornerDegrees = 38;
constexpr float kTolerance = 1.5f;

// Walks along the border between light and dark, from one cell of four pixels to the next. Dark is always on the same
// side, so every place where the border crosses the line between two pixels leads to exactly one other.
class Border {
public:
    explicit Border(const Pixels& picture) : picture_(picture) {
        for (int y = 0; y + 1 < picture.height; y++) {
            for (int x = 0; x + 1 < picture.width; x++) link(x, y);
        }
    }

    std::vector<std::vector<Point>> loops() {
        std::vector<std::vector<Point>> all;
        while (!next_.empty()) {
            std::vector<Point> loop;
            for (auto at = next_.begin(); at != next_.end(); at = next_.find(follow(at, loop))) {
            }
            all.push_back(std::move(loop));
        }
        return all;
    }

private:
    using Links = std::unordered_map<uint32_t, uint32_t>;

    float light(int x, int y) const { return picture_.at(x, y)[0]; }
    // Between a pixel and its neighbour to the right, or the one below.
    uint32_t across(int x, int y) const { return static_cast<uint32_t>(y * picture_.width + x) * 2; }
    uint32_t down(int x, int y) const { return across(x, y) + 1; }

    void link(int x, int y) {
        const int kind = (light(x, y) > kHalf ? 1 : 0) | (light(x + 1, y) > kHalf ? 2 : 0) | (light(x + 1, y + 1) > kHalf ? 4 : 0) | (light(x, y + 1) > kHalf ? 8 : 0);
        if (kind == 0 || kind == 15) return;
        const uint32_t top = across(x, y), right = down(x + 1, y), bottom = across(x, y + 1), left = down(x, y);
        const auto add = [this](uint32_t from, uint32_t to) { next_[from] = to; };
        switch (kind) {
            case 1: add(left, top); break;
            case 2: add(top, right); break;
            case 3: add(left, right); break;
            case 4: add(right, bottom); break;
            case 5: add(left, top); add(right, bottom); break;
            case 6: add(top, bottom); break;
            case 7: add(left, bottom); break;
            case 8: add(bottom, left); break;
            case 9: add(bottom, top); break;
            case 10: add(top, right); add(bottom, left); break;
            case 11: add(bottom, right); break;
            case 12: add(right, left); break;
            case 13: add(right, top); break;
            default: add(top, left); break;
        }
    }

    uint32_t follow(Links::iterator at, std::vector<Point>& loop) {
        loop.push_back(placeOf(at->first));
        const uint32_t to = at->second;
        next_.erase(at);
        return to;
    }

    // Exactly where it gets half light: letters have soft edges.
    Point placeOf(uint32_t crossing) const {
        const auto cell = static_cast<int>(crossing / 2);
        const int x = cell % picture_.width, y = cell / picture_.width;
        const bool isDown = crossing % 2 == 1;
        const float a = light(x, y), b = isDown ? light(x, y + 1) : light(x + 1, y);
        const float part = std::fabs(b - a) < 1 ? 0.5f : (kHalf - a) / (b - a);
        return {static_cast<float>(x) + (isDown ? 0 : part) + 0.5f, static_cast<float>(y) + (isDown ? part : 0) + 0.5f};
    }

    const Pixels& picture_;
    Links next_;
};

float areaOf(const std::vector<Point>& loop) {
    float sum = 0;
    for (size_t i = 0; i < loop.size(); i++) {
        const Point a = loop[i], b = loop[(i + 1) % loop.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return std::fabs(sum) / 2;
}

}  // namespace

Path traced(const Pixels& picture) {
    if (picture.width < 2 || picture.height < 2) return {};
    std::vector<Run> runs;
    for (std::vector<Point>& loop : Border(picture).loops()) {
        if (areaOf(loop) < kSmallestArea) continue;
        Run run{std::move(loop), {}, true};
        findCorners(run, kCornerReach, kCornerDegrees);
        runs.push_back(std::move(run));
    }
    // From left to right, as they are read.
    const auto leftOf = [](const Run& run) { return std::min_element(run.points.begin(), run.points.end(), [](Point a, Point b) { return a.x < b.x; })->x; };
    std::stable_sort(runs.begin(), runs.end(), [&](const Run& a, const Run& b) { return leftOf(a) < leftOf(b); });
    Path path;
    for (float tolerance = kTolerance; tolerance < 100; tolerance *= 1.6f) {
        path.clear();
        size_t nodes = 0;
        for (const Run& run : runs) {
            path.push_back(fitted(run, tolerance));
            nodes += path.back().nodes.size();
        }
        if (nodes <= timeline::kMostNodes) return path;
    }
    return {};
}

}  // namespace kortavo::edit
