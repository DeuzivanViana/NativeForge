#include "edit/drawing.h"

#include <algorithm>
#include <cmath>

#include "edit/operations.h"

namespace kortavo::edit {
namespace {

using timeline::Point;

constexpr size_t kMostPoints = 40;  // the outline still has room to round the corners between them
constexpr float kFirstTolerance = 0.0015f, kSmallest = 0.01f;

float distanceTo(Point p, Point a, Point b) {
    const float dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
    const float t = length <= 0 ? 0 : std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0f, 1.0f);
    return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

}  // namespace

std::vector<Point> simplified(const std::vector<Point>& points, float tolerance) {
    if (points.size() < 3) return points;
    std::vector<char> kept(points.size(), 0);
    kept.front() = kept.back() = 1;
    std::vector<std::pair<size_t, size_t>> parts{{0, points.size() - 1}};
    while (!parts.empty()) {
        const auto [first, last] = parts.back();
        parts.pop_back();
        size_t farthest = first;
        float most = tolerance;
        for (size_t i = first + 1; i < last; i++) {
            if (const float d = distanceTo(points[i], points[first], points[last]); d > most) {
                most = d;
                farthest = i;
            }
        }
        if (farthest == first) continue;
        kept[farthest] = 1;
        parts.emplace_back(first, farthest);
        parts.emplace_back(farthest, last);
    }
    std::vector<Point> result;
    for (size_t i = 0; i < points.size(); i++) {
        if (kept[i] != 0) result.push_back(points[i]);
    }
    return result;
}

ClipId addDrawing(Project& project, const std::vector<Point>& points, const Pen& pen, Micros at, Micros duration) {
    if (points.size() < 2) return ClipId::None;
    float left = points[0].x, right = left, top = points[0].y, bottom = top;
    for (const Point& p : points) {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
    }
    if (std::max(right - left, bottom - top) < kSmallest) return ClipId::None;
    std::vector<Point> line = points;
    for (float tolerance = kFirstTolerance; line.size() > kMostPoints || tolerance == kFirstTolerance; tolerance *= 1.5f) line = simplified(points, tolerance);

    timeline::ShapeContent shape;
    shape.outline = "drawing";
    // A straight line has no height to measure its points by.
    const float width = std::max(right - left, kSmallest), height = std::max(bottom - top, kSmallest);
    const Point middle{(left + right) / 2, (top + bottom) / 2};
    for (const Point& p : line) shape.drawn.push_back({(p.x - middle.x) / width * 2, (p.y - middle.y) / height * 2});
    shape.width = width;
    shape.height = height;
    shape.corner = 1;
    shape.fill = timeline::Fill::None;
    shape.color = shape.strokeColor = pen.color;
    shape.stroke = pen.width / std::min(width, height);
    if (pen.drawsItself) {
        shape.trimTo.addKey({0, 0, {}});
        shape.trimTo.addKey({std::min(duration / 2, kSecond), 1, {}});
    }
    const ClipId id = addClip(project, std::move(shape), at, duration);
    timeline::Transform& transform = project.clip(id)->look.transform;
    transform.x = middle.x;
    transform.y = middle.y;
    return id;
}

}  // namespace kortavo::edit
