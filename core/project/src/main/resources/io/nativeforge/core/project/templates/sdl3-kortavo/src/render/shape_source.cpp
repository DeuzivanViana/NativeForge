#include "render/shape_source.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace kortavo::render {
namespace {

using timeline::Point;
using timeline::ShapeContent;

constexpr float kRadians = std::numbers::pi_v<float> / 180;
constexpr float kEdge = 0.004f;            // room for smooth edges
constexpr float kFarthest = 3;             // more than this is not on any canvas
constexpr float kSamePoint = 1e-5f;
constexpr size_t kMostPoints = 80;          // of a ready outline
constexpr float kFlatness = 0.0007f;       // how far a line may lie beside the curve it stands for, of the smaller side of the shape
constexpr int kMostSteps = 24, kCornerSteps = 9;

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

// ---------------------------------------------------------------- paths

namespace {

// From one node to the next, both included.
std::vector<Point> partOf(const timeline::Node& a, const timeline::Node& b, Micros time, float width, float height) {
    const auto place = [&](const timeline::Animated& x, const timeline::Animated& y) { return Point{x.at(time) * width / 2, y.at(time) * height / 2}; };
    const Point p0 = place(a.x, a.y), p3 = place(b.x, b.y), out = place(a.outX, a.outY), in = place(b.inX, b.inY);
    const float bends = std::hypot(out.x, out.y) + std::hypot(in.x, in.y);
    if (bends < kSamePoint) return {p0, p3};
    const Point p1{p0.x + out.x, p0.y + out.y}, p2{p3.x + in.x, p3.y + in.y};
    // How far the curve can be from its chord, for so many steps.
    const float flatness = std::clamp(std::min(width, height) * kFlatness, 0.00005f, 0.0005f);
    const float dx = std::max(std::fabs(p0.x - 2 * p1.x + p2.x), std::fabs(p1.x - 2 * p2.x + p3.x)), dy = std::max(std::fabs(p0.y - 2 * p1.y + p2.y), std::fabs(p1.y - 2 * p2.y + p3.y));
    const int steps = std::clamp(static_cast<int>(std::ceil(std::sqrt(0.75f * std::hypot(dx, dy) / flatness))), 1, kMostSteps);
    std::vector<Point> points{p0};
    for (int i = 1; i < steps; i++) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const Point q0 = between(p0, p1, t), q1 = between(p1, p2, t), q2 = between(p2, p3, t);
        points.push_back(between(between(q0, q1, t), between(q1, q2, t), t));
    }
    points.push_back(p3);
    return points;
}

float lengthOf(const std::vector<Point>& points) {
    float length = 0;
    for (size_t i = 1; i < points.size(); i++) length += distance(points[i - 1], points[i]);
    return length;
}

// What is left after `front` is cut off the beginning and `back` off the end.
std::vector<Point> shortened(const std::vector<Point>& points, float length, float front, float back) {
    std::vector<Point> rest;
    float gone = 0;
    for (size_t i = 1; i < points.size(); i++) {
        const float step = distance(points[i - 1], points[i]), end = length - back;
        if (step > 0 && gone + step >= front && gone <= end) {
            if (rest.empty()) rest.push_back(between(points[i - 1], points[i], std::clamp((front - gone) / step, 0.0f, 1.0f)));
            rest.push_back(between(points[i - 1], points[i], std::clamp((end - gone) / step, 0.0f, 1.0f)));
        }
        gone += step;
    }
    return rest;
}

// A contour as a row of points, its corners rounded by the more of `corner` and their own number.
std::vector<Point> flattened(const timeline::Contour& contour, Micros time, float width, float height, float corner) {
    const std::vector<timeline::Node>& nodes = contour.nodes;
    const size_t count = nodes.size(), parts = contour.closed ? count : count - 1;
    std::vector<std::vector<Point>> ways;
    std::vector<float> lengths;
    for (size_t i = 0; i < parts; i++) {
        ways.push_back(partOf(nodes[i], nodes[(i + 1) % count], time, width, height));
        lengths.push_back(lengthOf(ways.back()));
    }
    std::vector<float> cuts(count);
    const float smaller = std::min(width, height);
    for (size_t i = 0; i < count; i++) {
        const bool isEnd = !contour.closed && (i == 0 || i + 1 == count);
        if (isEnd || nodes[i].smooth) continue;
        const float radius = std::clamp(std::max(corner, nodes[i].round.at(time)), 0.0f, 1.0f) * smaller;
        cuts[i] = std::min({radius, lengths[(i + parts - 1) % parts] / 2, lengths[i % parts] / 2});
    }
    std::vector<Point> points;
    for (size_t i = 0; i < parts; i++) {
        const size_t next = (i + 1) % count;
        const std::vector<Point> way = shortened(ways[i], lengths[i], cuts[i], cuts[next]);
        points.insert(points.end(), way.begin(), way.end());
        if (cuts[next] <= kSamePoint || way.empty()) continue;
        const std::vector<Point> after = shortened(ways[next % parts], lengths[next % parts], cuts[next], 0);
        if (after.empty()) continue;
        const Point from = way.back(), here = ways[i].back(), to = after.front();
        for (int s = 1; s < kCornerSteps; s++) {
            const float t = static_cast<float>(s) / kCornerSteps;
            points.push_back(between(between(from, here, t), between(here, to, t), t));
        }
    }
    return points;
}

}  // namespace

Way wayOf(const timeline::Contour& contour, Micros time, float width, float height) {
    Way way;
    const size_t count = contour.nodes.size(), parts = count < 2 ? 0 : contour.closed ? count : count - 1;
    for (size_t i = 0; i < parts; i++) {
        for (const Point& point : partOf(contour.nodes[i], contour.nodes[(i + 1) % count], time, width, height)) {
            way.points.push_back(point);
            way.from.push_back(i);
        }
    }
    return way;
}

std::vector<OutlinePoint> outlineAt(const ShapeContent& shape, Micros time) {
    const OutlineEntry* entry = findOutline(shape.outline);
    return entry == nullptr ? std::vector<OutlinePoint>() : outlineOf(shape, *entry, time);
}

ShapeSource shapeAt(const ShapeContent& shape, Micros time) {
    ShapeSource source;
    const OutlineEntry* entry = findOutline(shape.outline);
    source.copies = copiesOf(shape, time);
    if (entry == nullptr) return source;
    const float width = std::max(shape.width.at(time), 0.002f), height = std::max(shape.height.at(time), 0.002f), smaller = std::min(width, height);
    struct Loop {
        std::vector<Point> points;
        bool closed;
    };
    std::vector<Loop> loops;
    if (entry->id == "path") {
        for (const timeline::Contour& contour : shape.path) {
            if (contour.nodes.size() > 1) loops.push_back({flattened(contour, time, width, height, shape.corner.at(time)), contour.closed});
        }
    } else {
        std::vector<OutlinePoint> outline = outlineOf(shape, *entry, time);
        for (OutlinePoint& point : outline) {
            point.x *= width / 2;
            point.y *= height / 2;
        }
        loops.push_back({thinned(rounded(outline, entry->isClosed, std::clamp(shape.corner.at(time), 0.0f, 1.0f) * smaller), kMostPoints), entry->isClosed});
    }
    for (Loop& loop : loops) loop.points.erase(std::unique(loop.points.begin(), loop.points.end(), [](Point a, Point b) { return distance(a, b) < kSamePoint; }), loop.points.end());

    source.fill = shape.fill;
    source.color = shape.color;
    source.second = shape.second;
    source.strokeColor = shape.strokeColor;
    source.gradient = shape.gradient.at(time);
    source.stroke = std::max(shape.stroke.at(time), 0.0f) * smaller;
    source.dash = std::max(shape.dash.at(time), 0.0f) * smaller;
    source.glow = std::clamp(shape.glow.at(time), 0.0f, 1.0f);
    const float shift = shape.trimShift.at(time), from = std::clamp(shape.trimFrom.at(time), 0.0f, 1.0f) + shift, to = std::clamp(shape.trimTo.at(time), 0.0f, 1.0f) + shift;

    float halfWidth = 0, halfHeight = 0;
    for (const Loop& loop : loops) {
        if (shape.fill != timeline::Fill::None && loop.points.size() > 2) {
            for (const Point& point : loop.points) source.area.push_back({point.x, point.y, &point == loop.points.data()});
        }
        if (source.stroke > 0) {
            const std::vector<ShapeSource::LinePoint> line = trimmed(loop.points, loop.closed, from, to);
            source.line.insert(source.line.end(), line.begin(), line.end());
        }
        for (const Point& point : loop.points) {
            halfWidth = std::max(halfWidth, std::fabs(point.x));
            halfHeight = std::max(halfHeight, std::fabs(point.y));
        }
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

}  // namespace kortavo::render
