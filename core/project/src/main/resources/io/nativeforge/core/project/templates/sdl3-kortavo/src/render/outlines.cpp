#include <algorithm>
#include <cmath>
#include <numbers>

#include "render/catalog.h"
#include "render/find_entry.h"

namespace kortavo::render {
namespace {

using Dials = std::array<float, 3>;
using Points = std::vector<OutlinePoint>;

constexpr float kTurn = 2 * std::numbers::pi_v<float>;
constexpr int kRound = 72;  // points of a whole circle

// Angles begin at the top and go clockwise.
OutlinePoint onCircle(float turn, float radius, bool isCorner = false) { return {std::sin(turn * kTurn) * radius, -std::cos(turn * kTurn) * radius, isCorner}; }

int countOf(float dial) { return static_cast<int>(std::lround(dial)); }

void corners(Points& points, std::initializer_list<std::pair<float, float>> places) {
    for (const auto& [x, y] : places) points.push_back({x, y, true});
}

void curve(Points& points, OutlinePoint a, OutlinePoint b, OutlinePoint c, OutlinePoint d, int steps) {
    for (int i = 0; i < steps; i++) {
        const float t = static_cast<float>(i) / static_cast<float>(steps), u = 1 - t;
        const float wa = u * u * u, wb = 3 * u * u * t, wc = 3 * u * t * t, wd = t * t * t;
        points.push_back({a.x * wa + b.x * wb + c.x * wc + d.x * wd, a.y * wa + b.y * wb + c.y * wc + d.y * wd});
    }
}

void ellipse(const Dials& dials, Points& points) {
    const float part = std::clamp(dials[0], 0.0f, 1.0f);
    const bool isWhole = part >= 1;
    const int steps = std::max(2, static_cast<int>(kRound * part));
    if (!isWhole) points.push_back({0, 0, true});
    for (int i = 0; i < steps + (isWhole ? 0 : 1); i++) points.push_back(onCircle(part * static_cast<float>(i) / static_cast<float>(steps), 1));
}

void star(const Dials& dials, Points& points) {
    const int tips = std::max(3, countOf(dials[0]));
    for (int i = 0; i < tips; i++) {
        const float at = static_cast<float>(i) / static_cast<float>(tips), half = 0.5f / static_cast<float>(tips);
        points.push_back(onCircle(at, 1, true));
        points.push_back(onCircle(at + half + dials[2] * half * 2, 1 - dials[1], true));
    }
}

void flower(const Dials& dials, Points& points) {
    for (int i = 0; i < kRound; i++) {
        const float at = static_cast<float>(i) / kRound;
        points.push_back(onCircle(at, 1 - dials[1] * (0.5f - 0.5f * std::cos(at * kTurn * std::round(dials[0])))));
    }
}

void gear(const Dials& dials, Points& points) {
    const int teeth = std::max(4, countOf(dials[0]));
    for (int i = 0; i < teeth; i++) {
        const auto at = [&](float part) { return (static_cast<float>(i) + part) / static_cast<float>(teeth); };
        for (const auto& [part, radius] : {std::pair{-0.22f, 1.0f}, {0.22f, 1.0f}, {0.32f, 1 - dials[1]}, {0.68f, 1 - dials[1]}}) points.push_back(onCircle(at(part), radius, true));
    }
}

void heart(const Dials&, Points& points) {
    curve(points, {0, -0.55f}, {0.18f, -1.12f}, {1, -1.08f}, {1, -0.38f}, 16);
    curve(points, {1, -0.38f}, {1, 0.2f}, {0.35f, 0.62f}, {0, 0.98f}, 16);
    curve(points, {0, 0.98f}, {-0.35f, 0.62f}, {-1, 0.2f}, {-1, -0.38f}, 16);
    curve(points, {-1, -0.38f}, {-1, -1.08f}, {-0.18f, -1.12f}, {0, -0.55f}, 16);
}

void drop(const Dials&, Points& points) {
    curve(points, {0, -1}, {0.1f, -0.7f}, {0.72f, -0.2f}, {0.72f, 0.3f}, 16);
    for (int i = 0; i < 24; i++) {
        const float turn = kTurn / 2 * static_cast<float>(i) / 24;
        points.push_back({0.72f * std::cos(turn), 0.3f + 0.7f * std::sin(turn)});
    }
    curve(points, {-0.72f, 0.3f}, {-0.72f, -0.2f}, {-0.1f, -0.7f}, {0, -1}, 16);
}

void moon(const Dials& dials, Points& points) {
    const float bite = 1 - 2 * std::clamp(dials[0], 0.05f, 1.0f);
    for (int i = 0; i <= 36; i++) points.push_back(onCircle(static_cast<float>(i) / 72, 1));
    for (int i = 1; i < 36; i++) points.push_back({std::sin(kTurn / 2 * static_cast<float>(i) / 36) * bite, std::cos(kTurn / 2 * static_cast<float>(i) / 36)});
    for (OutlinePoint& point : points) point.x -= (1 + bite) / 2;  // into the middle
}

void bubble(const Dials& dials, Points& points) {
    const float tail = dials[0] * 1.3f, low = 0.55f;
    corners(points, {{-1, -1}, {1, -1}, {1, low}, {std::min(tail + 0.24f, 0.98f), low}, {tail - 0.1f, 1}, {std::max(tail - 0.12f, -0.98f), low}, {-1, low}});
}

void wave(const Dials& dials, Points& points) {
    for (int i = 0; i <= kRound; i++) {
        const float at = static_cast<float>(i) / kRound;
        points.push_back({at * 2 - 1, std::sin((at * dials[0] + dials[2]) * kTurn) * dials[1]});
    }
}

void spiral(const Dials& dials, Points& points) {
    for (int i = 0; i <= kRound; i++) {
        const float at = static_cast<float>(i) / kRound;
        points.push_back(onCircle(at * dials[0], dials[1] + (1 - dials[1]) * at));
    }
}

constexpr OutlineEntry kOutlines[] = {
    {"rectangle", "Rectangle", {{{"Slant", -1, 1, 0}, {"Taper", 0, 1, 0}, {}}}, true,
     [](const Dials& d, Points& p) {
         const float slant = d[0] * 0.5f, top = 1 - d[1];
         corners(p, {{-top + slant, -1}, {top + slant, -1}, {1 - slant, 1}, {-1 - slant, 1}});
     }},
    {"ellipse", "Ellipse", {{{"Slice", 0.02f, 1, 1}, {}, {}}}, true, ellipse},
    {"polygon", "Polygon", {{{"Sides", 3, 12, 6, DialKind::Count}, {}, {}}}, true,
     [](const Dials& d, Points& p) {
         const int sides = std::max(3, countOf(d[0]));
         for (int i = 0; i < sides; i++) p.push_back(onCircle(static_cast<float>(i) / static_cast<float>(sides), 1, true));
     }},
    {"star", "Star", {{{"Points", 3, 32, 5, DialKind::Count}, {"Depth", 0, 0.95f, 0.55f}, {"Twist", -1, 1, 0}}}, true, star},
    {"flower", "Flower", {{{"Petals", 2, 16, 6, DialKind::Count}, {"Depth", 0, 0.9f, 0.3f}, {}}}, true, flower},
    {"gear", "Gear", {{{"Teeth", 5, 18, 9, DialKind::Count}, {"Depth", 0.05f, 0.7f, 0.22f}, {}}}, true, gear},
    {"heart", "Heart", {}, true, heart},
    {"drop", "Drop", {}, true, drop},
    {"moon", "Moon", {{{"Fullness", 0.05f, 1, 0.3f}, {}, {}}}, true, moon},
    {"arrow", "Arrow", {{{"Head", 0.1f, 1.8f, 0.8f}, {"Shaft", 0.05f, 1, 0.36f}, {}}}, true,
     [](const Dials& d, Points& p) {
         const float neck = 1 - d[0], half = d[1];
         corners(p, {{-1, -half}, {neck, -half}, {neck, -1}, {1, 0}, {neck, 1}, {neck, half}, {-1, half}});
     }},
    {"cross", "Cross", {{{"Width", 0.05f, 0.95f, 0.34f}, {}, {}}}, true,
     [](const Dials& d, Points& p) {
         const float w = d[0];
         corners(p, {{-w, -1}, {w, -1}, {w, -w}, {1, -w}, {1, w}, {w, w}, {w, 1}, {-w, 1}, {-w, w}, {-1, w}, {-1, -w}, {-w, -w}});
     }},
    {"bubble", "Bubble", {{{"Tail", -0.6f, 0.6f, -0.35f}, {}, {}}}, true, bubble},
    {"bolt", "Bolt", {}, true, [](const Dials&, Points& p) { corners(p, {{0.28f, -1}, {-0.62f, 0.16f}, {-0.04f, 0.16f}, {-0.28f, 1}, {0.62f, -0.18f}, {0.04f, -0.18f}}); }},
    {"line", "Line", {}, false, [](const Dials&, Points& p) { p = {{-1, 0}, {1, 0}}; }},
    {"arc", "Arc", {{{"Length", 0.02f, 1, 0.75f}, {}, {}}}, false,
     [](const Dials& d, Points& p) {
         for (int i = 0; i <= kRound; i++) p.push_back(onCircle(d[0] * static_cast<float>(i) / kRound, 1));
     }},
    {"check", "Check", {}, false, [](const Dials&, Points& p) { corners(p, {{-1, 0.1f}, {-0.35f, 0.75f}, {1, -0.75f}}); }},
    {"wave", "Wave", {{{"Waves", 0.5f, 10, 3}, {"Height", 0, 1, 0.5f}, {"Shift", -3, 3, 0}}}, false, wave},
    {"spiral", "Spiral", {{{"Turns", 0.5f, 6, 3}, {"Hole", 0, 0.95f, 0}, {}}}, false, spiral},
    {"drawing", "Drawing", {}, false, nullptr},
    {"path", "Outline", {}, true, nullptr},
};

}  // namespace

std::span<const OutlineEntry> outlines() { return kOutlines; }
const OutlineEntry* findOutline(std::string_view id) { return findEntry(outlines(), id); }

}  // namespace kortavo::render
