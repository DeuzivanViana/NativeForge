#include "render/steady.h"

#include <algorithm>
#include <cmath>

namespace kortavo::render {
namespace {

using timeline::MotionPath;
using timeline::Shift;

constexpr double kShortest = 0.12, kLongest = 1.1;    // seconds: movements quicker than this are taken out
constexpr float kLeastZoom = 1.05f, kMostZoom = 1.24f;
constexpr float kTurnShare = 0.4f;                    // of the room there is, the most that turning may take
constexpr double kReach = 2.5;                        // of the bell curve, on each side

Shift operator+(const Shift& a, const Shift& b) { return {a.x + b.x, a.y + b.y, a.turn + b.turn}; }
Shift operator-(const Shift& a, const Shift& b) { return {a.x - b.x, a.y - b.y, a.turn - b.turn}; }
Shift operator*(const Shift& a, float by) { return {a.x * by, a.y * by, a.turn * by}; }

// Beyond the ends the path goes on as its mirror image, turned over: then a movement that lasts is not slowed there.
Shift pointAt(const MotionPath& path, long i) {
    const long last = static_cast<long>(path.points.size()) - 1;
    const auto inside = [&](long at) { return path.points[static_cast<size_t>(std::clamp(at, 0L, last))]; };
    if (i < 0) return inside(0) * 2 - inside(-i);
    if (i > last) return inside(last) * 2 - inside(2 * last - i);
    return inside(i);
}

Shift between(const MotionPath& path, double at) {
    const auto i = static_cast<long>(std::floor(at));
    const auto part = static_cast<float>(at - static_cast<double>(i));
    return pointAt(path, i) * (1 - part) + pointAt(path, i + 1) * part;
}

Shift smoothed(const MotionPath& path, double at, double width) {
    Shift sum;
    float weights = 0;
    const auto from = static_cast<long>(std::ceil(at - width * kReach)), to = static_cast<long>(std::floor(at + width * kReach));
    for (long i = from; i <= to; i++) {
        const double away = (static_cast<double>(i) - at) / width;
        const auto weight = static_cast<float>(std::exp(-away * away / 2));
        sum = sum + pointAt(path, i) * weight;
        weights += weight;
    }
    return weights > 0 ? sum * (1 / weights) : between(path, at);
}

// Goes up to `most` and no further, without a jerk on the way.
float limited(float value, float most) {
    if (most <= 0) return 0;
    const float part = value / most;
    return value / std::pow(1 + part * part * part * part, 0.25f);
}

}  // namespace

Hold steadyAt(const MotionPath& path, Micros time, float amount, float aspect) {
    if (path.points.empty() || amount <= 0) return {};
    amount = std::min(amount, 1.0f);
    const double at = std::clamp(static_cast<double>(time - path.from) / static_cast<double>(path.step), 0.0, static_cast<double>(path.points.size() - 1));
    const double width = (kShortest + (kLongest - kShortest) * amount) * static_cast<double>(kSecond) / static_cast<double>(path.step);
    const Shift shaken = between(path, at) - smoothed(path, at, width);

    Hold hold;
    hold.zoom = kLeastZoom + (kMostZoom - kLeastZoom) * amount;
    const float roomX = aspect * (1 - 1 / hold.zoom) / 2, roomY = (1 - 1 / hold.zoom) / 2;
    // Turned, the corners of what is seen reach further out: along x by half its height, along y by half its width.
    const float halfWidth = aspect / hold.zoom / 2, halfHeight = 1 / hold.zoom / 2;
    hold.turn = limited(shaken.turn, kTurnShare * std::min(roomX / halfHeight, roomY / halfWidth));
    hold.x = limited(shaken.x, roomX - std::abs(hold.turn) * halfHeight);
    hold.y = limited(shaken.y, roomY - std::abs(hold.turn) * halfWidth);
    return hold;
}

}  // namespace kortavo::render
