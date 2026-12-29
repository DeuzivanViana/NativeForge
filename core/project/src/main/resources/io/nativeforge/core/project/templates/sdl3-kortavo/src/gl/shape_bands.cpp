#include "gl/shape_bands.h"

#include <algorithm>

namespace kortavo::gl {
namespace {

constexpr size_t kFew = 48;  // lines that are not worth sorting
constexpr size_t kBands = 24;

}  // namespace

ShapeBands::ShapeBands(const render::ShapeSource& source, float density) {
    const auto& area = source.area;
    for (size_t i = 0, first = 0; i < area.size(); i++) {
        if (area[i].begins) first = i;
        const auto& next = i + 1 < area.size() && !area[i + 1].begins ? area[i + 1] : area[first];
        edges.push_back({area[i].x, area[i].y, next.x, next.y, 0, 0});
    }
    for (size_t i = 1; i < source.line.size(); i++) {
        const auto &a = source.line[i - 1], &b = source.line[i];
        if (!b.begins) line.push_back({a.x, a.y, b.x, b.y, a.along, b.along});
    }
    // Beyond this, a line makes no difference to a pixel but for what is inside.
    const float reach = source.stroke / 2 + source.glow * render::kGlowReach + 3 / density;
    const size_t count = edges.size() + line.size() <= kFew ? 1 : kBands;
    for (size_t i = 0; i < count; i++) {
        const float top = source.height * (static_cast<float>(i) / static_cast<float>(count) - 0.5f) - reach, bottom = top + source.height / static_cast<float>(count) + 2 * reach;
        const auto matters = [&](const Edge& edge) { return count == 1 || (std::max(edge.ay, edge.by) >= top && std::min(edge.ay, edge.by) <= bottom); };
        const auto texels = [this] { return static_cast<int>(numbers.size() / 4); };
        Band band{texels(), 0, 0, 0};
        for (const Edge& edge : edges) {
            if (!matters(edge)) continue;
            numbers.insert(numbers.end(), {edge.ax, edge.ay, edge.bx, edge.by});
            band.areaCount++;
        }
        band.lineFrom = texels();
        for (const Edge& edge : line) {
            if (!matters(edge)) continue;
            numbers.insert(numbers.end(), {edge.ax, edge.ay, edge.bx, edge.by, edge.from, edge.to, 0, 0});
            band.lineCount++;
        }
        all.push_back(band);
    }
}

}  // namespace kortavo::gl
