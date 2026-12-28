#include "appearance.h"

#include <cmath>
#include <cstdlib>

namespace vigil::vision {
namespace {

constexpr int kGlaring = 238;       // a cell this bright is a lamp or its reflection
constexpr int kChanged = 7;         // gray levels between frames that count as movement
constexpr float kPlain = 6.0f;      // less energy than this per pair of cells is noise, not texture
constexpr float kSameTexture = 0.72f;
constexpr float kSoftEdge = 0.45f;  // light fades out; things end at once

// Compares the differences between neighbouring cells, now and in the empty scene.
class Texture {
public:
    void add(int now, int empty) {
        product_ += static_cast<float>(now * empty);
        now_ += static_cast<float>(now * now);
        empty_ += static_cast<float>(empty * empty);
        pairs_++;
    }
    bool isPlainNow() const { return now_ < kPlain * static_cast<float>(pairs_); }
    bool wasPlain() const { return empty_ < kPlain * static_cast<float>(pairs_); }
    float likeness() const { return product_ / std::sqrt(now_ * empty_ + 1); }

private:
    float product_ = 0, now_ = 0, empty_ = 0;
    int pairs_ = 0;
};

struct Counts {
    int cells = 0, brighter = 0, glaring = 0, changed = 0, edges = 0;
    float difference = 0, edgeStep = 0;
};

}  // namespace

Appearance examine(const Scene& scene, const CellBox& box) {
    const int width = scene.size.width;
    Texture texture;
    Counts counts;
    for (int y = box.top; y < box.bottom; y++) {
        for (int x = box.left; x < box.right; x++) {
            const int cell = y * width + x;
            if (!scene.marks[cell]) continue;
            const int now = scene.now[cell], empty = scene.empty.expected(cell), difference = now - empty;
            counts.cells++;
            counts.brighter += difference > 0;
            counts.glaring += now >= kGlaring;
            counts.changed += std::abs(now - scene.before[cell]) >= kChanged;
            counts.difference += static_cast<float>(std::abs(difference));
            const auto compareWith = [&](int neighbour) {
                const int otherNow = scene.now[neighbour], otherEmpty = scene.empty.expected(neighbour);
                if (scene.marks[neighbour]) {
                    texture.add(otherNow - now, otherEmpty - empty);
                } else {
                    counts.edges++;
                    counts.edgeStep += static_cast<float>(std::abs(difference - (otherNow - otherEmpty)));
                }
            };
            if (x + 1 < width) compareWith(cell + 1);
            if (y + 1 < scene.size.height) compareWith(cell + width);
        }
    }
    Appearance result;
    if (counts.cells == 0) return result;
    const auto cells = static_cast<float>(counts.cells);
    result.moving = static_cast<float>(counts.changed) / cells;

    const float brighter = static_cast<float>(counts.brighter) / cells;
    const bool sameTexture = !texture.wasPlain() && texture.likeness() > kSameTexture;
    const bool softEdge = counts.edges > 0 && counts.edgeStep / static_cast<float>(counts.edges) < kSoftEdge * counts.difference / cells;
    const bool softGlow = texture.wasPlain() && softEdge;
    const bool glare = static_cast<float>(counts.glaring) > 0.35f * cells;
    if (brighter > 0.9f && (sameTexture || softGlow || glare)) result.cause = Appearance::Cause::Light;
    // On a plain wall a shadow and someone in dark clothes look the same: that counts as a thing.
    if (brighter < 0.1f && (sameTexture || (softGlow && texture.isPlainNow()))) result.cause = Appearance::Cause::Shadow;
    return result;
}

float remainingTexture(const Scene& scene) {
    Texture texture;
    for (int y = 0; y + 1 < scene.size.height; y++) {
        for (int x = 0; x + 1 < scene.size.width; x++) {
            const int cell = y * scene.size.width + x;
            const int now = scene.now[cell], empty = scene.empty.expected(cell);
            texture.add(scene.now[cell + 1] - now, scene.empty.expected(cell + 1) - empty);
            texture.add(scene.now[cell + scene.size.width] - now, scene.empty.expected(cell + scene.size.width) - empty);
        }
    }
    if (texture.wasPlain()) return 1;
    const float likeness = texture.likeness();
    return likeness > 0 ? likeness : 0;
}

}  // namespace vigil::vision
