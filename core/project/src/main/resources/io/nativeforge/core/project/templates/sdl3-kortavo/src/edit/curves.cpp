#include "edit/curves.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace kortavo::edit {
namespace {

using timeline::Contour;
using timeline::Node;
using timeline::Point;

constexpr float kTiny = 1e-7f;
constexpr int kRounds = 5;  // of improving the places of the points on a curve

Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
Point operator*(Point a, float k) { return {a.x * k, a.y * k}; }
float dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
float length(Point a) { return std::hypot(a.x, a.y); }
Point unit(Point a) {
    const float l = length(a);
    return l < kTiny ? Point{} : a * (1 / l);
}

using Curve = std::array<Point, 4>;

Point at(const Curve& c, float t) {
    const float s = 1 - t;
    return c[0] * (s * s * s) + c[1] * (3 * s * s * t) + c[2] * (3 * s * t * t) + c[3] * (t * t * t);
}

// Fits curves to the points between two corners, as Philip Schneider described it in Graphics Gems.
class Fitter {
public:
    Fitter(const std::vector<Point>& points, float tolerance) : points_(points), tolerance_(tolerance) {}

    void fit(size_t first, size_t last, Point leaving, Point arriving, std::vector<Curve>& curves) const {
        const Point a = points_[first], b = points_[last];
        const float chord = length(b - a);
        if (isStraight(first, last)) {
            curves.push_back({a, a, b, b});
            return;
        }
        if (last - first == 1) {
            curves.push_back({a, a + leaving * (chord / 3), b + arriving * (chord / 3), b});
            return;
        }
        std::vector<float> places = alongTheWay(first, last);
        size_t worst = first;
        for (int round = 0; round <= kRounds; round++) {
            const Curve curve = nearest(first, last, places, leaving, arriving);
            const float error = errorOf(curve, first, last, places, worst);
            if (error <= tolerance_) {
                curves.push_back(curve);
                return;
            }
            if (error > tolerance_ * 5) break;
            for (size_t i = 0; i < places.size(); i++) places[i] = improved(curve, points_[first + i], places[i]);
        }
        const Point through = tangentAt(worst, first, last);
        fit(first, worst, leaving, through * -1, curves);
        fit(worst, last, through, arriving, curves);
    }

    // The way it leaves `first` towards `last`, which may be before it, measured over a few points.
    Point tangentFrom(size_t first, size_t last) const {
        const auto step = first < last ? 1 : -1;
        const auto count = std::min<std::ptrdiff_t>(3, std::abs(static_cast<std::ptrdiff_t>(last) - static_cast<std::ptrdiff_t>(first)));
        return unit(points_[static_cast<size_t>(static_cast<std::ptrdiff_t>(first) + step * count)] - points_[first]);
    }

private:
    bool isStraight(size_t first, size_t last) const {
        const Point a = points_[first], way = points_[last] - a, normal = unit({-way.y, way.x});
        if (length(way) < kTiny) return false;
        for (size_t i = first + 1; i < last; i++) {
            if (std::fabs(dot(points_[i] - a, normal)) > tolerance_ * 0.7f) return false;
        }
        return true;
    }

    std::vector<float> alongTheWay(size_t first, size_t last) const {
        std::vector<float> places{0};
        for (size_t i = first + 1; i <= last; i++) places.push_back(places.back() + length(points_[i] - points_[i - 1]));
        const float all = std::max(places.back(), kTiny);
        for (float& place : places) place /= all;
        return places;
    }

    // The curve with these tangents that comes nearest to the points at their places.
    Curve nearest(size_t first, size_t last, const std::vector<float>& places, Point leaving, Point arriving) const {
        const Point a = points_[first], b = points_[last];
        float c00 = 0, c01 = 0, c11 = 0, x0 = 0, x1 = 0;
        for (size_t i = 0; i < places.size(); i++) {
            const float t = places[i], s = 1 - t;
            const Point one = leaving * (3 * s * s * t), two = arriving * (3 * s * t * t);
            const Point rest = points_[first + i] - (a * (s * s * s + 3 * s * s * t) + b * (3 * s * t * t + t * t * t));
            c00 += dot(one, one);
            c01 += dot(one, two);
            c11 += dot(two, two);
            x0 += dot(one, rest);
            x1 += dot(two, rest);
        }
        const float determinant = c00 * c11 - c01 * c01, chord = length(b - a);
        float out = std::fabs(determinant) < kTiny * kTiny ? 0 : (x0 * c11 - x1 * c01) / determinant;
        float in = std::fabs(determinant) < kTiny * kTiny ? 0 : (c00 * x1 - c01 * x0) / determinant;
        const float least = chord * 1e-3f, most = chord * 3;
        if (out < least || in < least || out > most || in > most) out = in = chord / 3;
        return {a, a + leaving * out, b + arriving * in, b};
    }

    float errorOf(const Curve& curve, size_t first, size_t last, const std::vector<float>& places, size_t& worst) const {
        float most = 0;
        worst = (first + last) / 2;
        for (size_t i = first + 1; i < last; i++) {
            const float error = length(at(curve, places[i - first]) - points_[i]);
            if (error > most) {
                most = error;
                worst = i;
            }
        }
        return most;
    }

    // One step of Newton's method towards the place on the curve that is nearest to the point.
    static float improved(const Curve& c, Point point, float t) {
        const float s = 1 - t;
        const Point away = at(c, t) - point;
        const Point first = (c[1] - c[0]) * (3 * s * s) + (c[2] - c[1]) * (6 * s * t) + (c[3] - c[2]) * (3 * t * t);
        const Point second = (c[2] - c[1] * 2 + c[0]) * (6 * s) + (c[3] - c[2] * 2 + c[1]) * (6 * t);
        const float slope = dot(first, first) + dot(away, second);
        return std::fabs(slope) < kTiny ? t : std::clamp(t - dot(away, first) / slope, 0.0f, 1.0f);
    }

    Point tangentAt(size_t i, size_t first, size_t last) const {
        const size_t before = i >= first + 2 ? i - 2 : first, after = std::min(i + 2, last);
        const Point way = unit(points_[after] - points_[before]);
        return length(way) < 0.5f ? unit(points_[i] - points_[i - 1]) : way;
    }

    const std::vector<Point>& points_;
    const float tolerance_;
};

}  // namespace

void findCorners(Run& run, float reach, float degrees) {
    const std::vector<Point>& points = run.points;
    const size_t count = points.size();
    run.corners.assign(count, 0);
    if (count < 3) return;
    const auto look = [&](size_t from, std::ptrdiff_t step) {
        float gone = 0;
        size_t i = from;
        for (size_t n = 0; n < count && gone < reach; n++) {
            if (!run.closed && ((i == 0 && step < 0) || (i + 1 == count && step > 0))) break;
            const size_t next = (i + count + static_cast<size_t>(step + static_cast<std::ptrdiff_t>(count))) % count;
            gone += length(points[next] - points[i]);
            i = next;
        }
        return unit(points[i] - points[from]);
    };
    const float limit = std::cos((180 - degrees) * std::numbers::pi_v<float> / 180);
    std::vector<float> sharpness(count);
    for (size_t i = 0; i < count; i++) sharpness[i] = dot(look(i, -1), look(i, 1));
    // Only the sharpest of its neighbours is the corner.
    for (size_t i = 0; i < count; i++) {
        if (sharpness[i] <= limit) continue;
        bool isSharpest = true;
        for (const int step : {-1, 1}) {
            float gone = 0;
            size_t at = i;
            for (size_t n = 0; n + 1 < count && isSharpest; n++) {
                if (!run.closed && ((at == 0 && step < 0) || (at + 1 == count && step > 0))) break;
                const size_t next = (at + (step > 0 ? 1 : count - 1)) % count;
                gone += length(points[next] - points[at]);
                if (gone > reach) break;
                at = next;
                if (sharpness[at] > sharpness[i] || (sharpness[at] == sharpness[i] && at < i)) isSharpest = false;
            }
        }
        if (isSharpest) run.corners[i] = 1;
    }
}

Contour fitted(const Run& run, float tolerance) {
    Contour contour;
    contour.closed = run.closed;
    std::vector<Point> points = run.points;
    std::vector<char> corners = run.corners;
    corners.resize(points.size());
    if (points.size() < 2) return contour;
    // Begins at a corner; without one, at the highest point, which is where people put one.
    bool isSmoothLoop = false;
    if (run.closed) {
        auto first = std::find(corners.begin(), corners.end(), 1) - corners.begin();
        if (first == static_cast<std::ptrdiff_t>(corners.size())) {
            isSmoothLoop = true;
            first = std::min_element(points.begin(), points.end(), [](Point a, Point b) { return a.y < b.y; }) - points.begin();
        }
        std::rotate(points.begin(), points.begin() + first, points.end());
        std::rotate(corners.begin(), corners.begin() + first, corners.end());
        points.push_back(points.front());
        corners.push_back(1);
    }
    corners.front() = corners.back() = 1;

    const Fitter fitter(points, tolerance);
    std::vector<Curve> curves;
    std::vector<char> smooth;  // of the end of each curve
    for (size_t first = 0; first + 1 < points.size();) {
        size_t last = first + 1;
        while (corners[last] == 0) last++;
        Point leaving = fitter.tangentFrom(first, last), arriving = fitter.tangentFrom(last, first);
        if (isSmoothLoop) {
            leaving = unit(points[1] - points[points.size() - 2]);
            arriving = leaving * -1;
        }
        fitter.fit(first, last, leaving, arriving, curves);
        smooth.resize(curves.size(), 1);
        smooth.back() = isSmoothLoop ? 1 : 0;
        first = last;
    }

    const auto add = [&](Point place, Point in, Point out, bool isSmooth) {
        Node node;
        node.x = place.x;
        node.y = place.y;
        node.inX = in.x;
        node.inY = in.y;
        node.outX = out.x;
        node.outY = out.y;
        node.smooth = isSmooth && length(in) > kTiny && length(out) > kTiny;
        contour.nodes.push_back(node);
    };
    const size_t count = curves.size();
    for (size_t i = 0; i < count; i++) {
        const bool hasBefore = i > 0 || run.closed;
        const Curve& before = curves[(i + count - 1) % count];
        add(curves[i][0], hasBefore ? before[2] - before[3] : Point{}, curves[i][1] - curves[i][0], hasBefore && smooth[(i + count - 1) % count] != 0);
    }
    if (!run.closed) add(curves.back()[3], curves.back()[2] - curves.back()[3], {}, false);
    return contour;
}

}  // namespace kortavo::edit
