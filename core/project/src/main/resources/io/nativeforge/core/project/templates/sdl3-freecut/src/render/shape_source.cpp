#include "render/shape_source.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "render/catalog.h"

namespace freecut::render {
namespace {

using timeline::Point;
using timeline::ShapeContent;

constexpr float kRadians = std::numbers::pi_v<float> / 180;
constexpr float kEdge = 0.004f;            // room for smooth edges
constexpr float kFarthest = 3;             // more than this is not on any canvas
constexpr float kSamePoint = 1e-5f;

float distance(Point a, Point b) { return std::hypot(b.x - a.x, b.y - a.y); }
Point between(Point a, Point b, float part) { return {a.x + (b.x - a.x) * part, a.y + (b.y - a.y) * part}; }

std::vector<OutlinePoint> outlineOf(const ShapeContent& shape, const OutlineEntry& entry, Micros time) {
    std::vector<OutlinePoint> points;
    if (entry.draw == nullptr) {
        for (const Point& point : shape.drawn) points.push_back({point.x, point.y, true});
    } else {
        std::array<float, 3> dials{};
        for (size_t i = 0; i < dials.size(); i++) {
            const Dial& dial = entry.dials[i];
            if (!dial.label.empty()) dials[i] = std::clamp(shape.dials[i].at(time), dial.from, dial.to);
        }
        entry.draw(dials, points);
    }
    return points;
}

// Every corner becomes a curve that leaves its two edges `radius` before it, or at their middles.
std::vector<Point> rounded(const std::vector<OutlinePoint>& points, bool isClosed, float radius) {
    const size_t count = points.size();
    const auto corners = static_cast<size_t>(std::count_if(points.begin(), points.end(), [](const OutlinePoint& p) { return p.isCorner; }));
    const size_t steps = corners == 0 ? 0 : std::clamp<size_t>((kMostPoints - (count - corners)) / corners, 1, 12);
    std::vector<Point> result;
    for (size_t i = 0; i < count; i++) {
        const Point here{points[i].x, points[i].y};
        const bool isEnd = !isClosed && (i == 0 || i + 1 == count);
        if (!points[i].isCorner || isEnd || radius <= 0 || steps < 2) {
            result.push_back(here);
            continue;
        }
        const OutlinePoint &a = points[(i + count - 1) % count], &b = points[(i + 1) % count];
        const Point before{a.x, a.y}, after{b.x, b.y};
        const float toBefore = distance(here, before), toAfter = distance(here, after);
        const float reach = std::min({radius, toBefore / 2, toAfter / 2});
        if (reach < kSamePoint) {
            result.push_back(here);
            continue;
        }
        const Point from = between(here, before, reach / toBefore), to = between(here, after, reach / toAfter);
        for (size_t s = 0; s < steps; s++) {
            const float t = static_cast<float>(s) / static_cast<float>(steps - 1);
            result.push_back(between(between(from, here, t), between(here, to, t), t));
        }
    }
    return result;
}

// Fewer points on the same way.
std::vector<Point> thinned(const std::vector<Point>& points, size_t most) {
    if (points.size() <= most) return points;
    std::vector<Point> result;
    for (size_t i = 0; i < most; i++) {
        const float at = static_cast<float>(i) * static_cast<float>(points.size() - 1) / static_cast<float>(most - 1);
        const auto low = std::min(static_cast<size_t>(at), points.size() - 2);
        result.push_back(between(points[low], points[low + 1], at - static_cast<float>(low)));
    }
    return result;
}

// The part of the way from `from` to `to`, where 0 is its beginning and 1 its end; a closed one goes on after that.
std::vector<ShapeSource::LinePoint> trimmed(std::vector<Point> points, bool isClosed, float from, float to) {
    if (isClosed && !points.empty()) points.push_back(points.front());
    std::vector<float> along{0};
    for (size_t i = 1; i < points.size(); i++) along.push_back(along.back() + distance(points[i - 1], points[i]));
    const float length = along.back();
    std::vector<ShapeSource::LinePoint> line;
    if (points.size() < 2 || length <= 0) return line;
    if (from > to) std::swap(from, to);
    if (to - from < 1e-4f) return line;
    if (to - from >= 1) {
        from = 0;
        to = 1;
    }
    for (float round = std::floor(from); round < to; round++) {
        const float begin = std::max(from - round, 0.0f) * length, end = std::min(to - round, 1.0f) * length;
        if (end <= begin) continue;
        bool begins = line.empty() || !isClosed;
        const auto add = [&](Point p, float at) {
            line.push_back({p.x, p.y, at, std::exchange(begins, false)});
        };
        for (size_t i = 1; i < points.size(); i++) {
            const float a = along[i - 1], b = along[i];
            if (b <= begin || a >= end || b <= a) continue;
            if (a <= begin) add(between(points[i - 1], points[i], (begin - a) / (b - a)), begin);
            if (b >= end) add(between(points[i - 1], points[i], (end - a) / (b - a)), end);
            else add(points[i], b);
        }
    }
    return line;
}

std::vector<ShapeSource::Copy> copiesOf(const ShapeContent& shape, Micros time) {
    const float count = std::clamp(shape.copies.at(time), 1.0f, 64.0f), around = shape.around.at(time) / 2;
    const float turn = shape.stepTurn.at(time), scale = shape.stepScale.at(time), opacity = shape.stepOpacity.at(time);
    if (count <= 1) return {{0, 0, 0, 1, 1}};
    std::vector<ShapeSource::Copy> copies;
    for (int i = 0; static_cast<float>(i) < count; i++) {
        const auto n = static_cast<float>(i);
        // The last one fades in while the number grows.
        const float shown = std::min(count - n, 1.0f);
        ShapeSource::Copy copy{shape.stepX.at(time) * n, shape.stepY.at(time) * n, turn * n, std::pow(std::max(scale, 0.0f), n), std::pow(std::max(opacity, 0.0f), n) * shown};
        if (around > 0) {
            const float angle = 360 * n / count;
            copy.x += std::sin(angle * kRadians) * around;
            copy.y -= std::cos(angle * kRadians) * around;
            copy.turn += angle;
        }
        copies.push_back(copy);
    }
    return copies;
}

}  // namespace

ShapeSource shapeAt(const ShapeContent& shape, Micros time) {
    ShapeSource source;
    const OutlineEntry* entry = findOutline(shape.outline);
    source.copies = copiesOf(shape, time);
    if (entry == nullptr) return source;
    const float width = std::max(shape.width.at(time), 0.002f), height = std::max(shape.height.at(time), 0.002f), smaller = std::min(width, height);
    std::vector<OutlinePoint> outline = outlineOf(shape, *entry, time);
    for (OutlinePoint& point : outline) {
        point.x *= width / 2;
        point.y *= height / 2;
    }
    std::vector<Point> points = thinned(rounded(outline, entry->isClosed, std::clamp(shape.corner.at(time), 0.0f, 1.0f) * smaller), kMostPoints);
    points.erase(std::unique(points.begin(), points.end(), [](Point a, Point b) { return distance(a, b) < kSamePoint; }), points.end());

    source.fill = shape.fill;
    source.color = shape.color;
    source.second = shape.second;
    source.strokeColor = shape.strokeColor;
    source.gradient = shape.gradient.at(time);
    source.stroke = std::max(shape.stroke.at(time), 0.0f) * smaller;
    source.dash = std::max(shape.dash.at(time), 0.0f) * smaller;
    source.glow = std::clamp(shape.glow.at(time), 0.0f, 1.0f);
    if (shape.fill != timeline::Fill::None && points.size() > 2) source.area = points;
    if (source.stroke > 0) {
        const float shift = shape.trimShift.at(time);
        source.line = trimmed(points, entry->isClosed, std::clamp(shape.trimFrom.at(time), 0.0f, 1.0f) + shift, std::clamp(shape.trimTo.at(time), 0.0f, 1.0f) + shift);
    }

    float halfWidth = 0, halfHeight = 0;
    for (const Point& point : points) {
        halfWidth = std::max(halfWidth, std::fabs(point.x));
        halfHeight = std::max(halfHeight, std::fabs(point.y));
    }
    const float margin = source.stroke / 2 + source.glow * kGlowReach + kEdge;
    halfWidth += margin;
    halfHeight += margin;
    source.width = 2 * halfWidth;
    source.height = 2 * halfHeight;
    for (const ShapeSource::Copy& copy : source.copies) {
        const float c = std::fabs(std::cos(copy.turn * kRadians)) * copy.scale, s = std::fabs(std::sin(copy.turn * kRadians)) * copy.scale;
        source.allWidth = std::max(source.allWidth, 2 * (std::fabs(copy.x) + halfWidth * c + halfHeight * s));
        source.allHeight = std::max(source.allHeight, 2 * (std::fabs(copy.y) + halfWidth * s + halfHeight * c));
    }
    source.allWidth = std::min(source.allWidth, kFarthest);
    source.allHeight = std::min(source.allHeight, kFarthest);
    return source;
}

}  // namespace freecut::render
