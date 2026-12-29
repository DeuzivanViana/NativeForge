#include "engine/motion_finder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "engine/exact_frames.h"
#include "engine/solo.h"

namespace kortavo::engine {
namespace {

constexpr int kSide = 160;           // of the longer side of the pictures that are compared
constexpr int kSmallest = 24;        // of the shorter side, for the coarsest of their copies
constexpr int kTurns = 12;           // of the search on each copy, at most
constexpr float kEnough = 0.002f;    // pixels: closer is not looked for
constexpr float kOdd = 12;           // a difference in light from which on a pixel is not believed
constexpr float kFarthest = 0.2f, kMostTurn = 0.2f, kMostZoom = 0.1f;  // between two frames; more is a cut
constexpr size_t kUnknowns = 4;

// x, y in pixels, and turn and zoom around the middle.
using Move = std::array<double, kUnknowns>;

GrayPicture halved(const GrayPicture& picture) {
    GrayPicture half{picture.width / 2, picture.height / 2, {}};
    half.light.reserve(static_cast<size_t>(half.width) * static_cast<size_t>(half.height));
    for (int y = 0; y < half.height; y++) {
        for (int x = 0; x < half.width; x++) half.light.push_back((picture.at(2 * x, 2 * y) + picture.at(2 * x + 1, 2 * y) + picture.at(2 * x, 2 * y + 1) + picture.at(2 * x + 1, 2 * y + 1)) / 4);
    }
    return half;
}

std::vector<GrayPicture> copiesOf(const GrayPicture& picture) {
    std::vector<GrayPicture> copies{picture};
    while (std::min(copies.back().width, copies.back().height) >= 2 * kSmallest) copies.push_back(halved(copies.back()));
    return copies;
}

// Solves the four equations; false when they do not say enough, as in front of a wall.
bool solve(std::array<std::array<double, kUnknowns + 1>, kUnknowns>& rows, Move& result) {
    for (size_t i = 0; i < kUnknowns; i++) {
        size_t best = i;
        for (size_t j = i + 1; j < kUnknowns; j++) {
            if (std::abs(rows[j][i]) > std::abs(rows[best][i])) best = j;
        }
        if (std::abs(rows[best][i]) < 1e-6) return false;
        std::swap(rows[i], rows[best]);
        for (size_t j = 0; j < kUnknowns; j++) {
            if (j == i) continue;
            const double times = rows[j][i] / rows[i][i];
            for (size_t k = i; k <= kUnknowns; k++) rows[j][k] -= times * rows[i][k];
        }
    }
    for (size_t i = 0; i < kUnknowns; i++) result[i] = rows[i][kUnknowns] / rows[i][i];
    return true;
}

struct Weighed {
    double sum = 0, weight = 0;
    double mean() const { return weight > 0 ? sum / weight : 1e9; }
};

// Brings `move` closer to what happened between two pictures of the same size, by Lucas and Kanade's method with doubt
// about pixels that do not fit. Returns how much light still differs.
double refine(const GrayPicture& before, const GrayPicture& after, Move& move) {
    const double middleX = (before.width - 1) / 2.0, middleY = (before.height - 1) / 2.0, radius = std::max(middleX, middleY);
    double left = 1e9;
    for (int turn = 0; turn < kTurns; turn++) {
        std::array<std::array<double, kUnknowns + 1>, kUnknowns> rows{};
        Weighed difference;
        for (int y = 1; y + 1 < before.height; y++) {
            for (int x = 1; x + 1 < before.width; x++) {
                const double px = (x - middleX) / radius, py = (y - middleY) / radius;
                const double toX = x + move[0] - move[2] * py + move[3] * px, toY = y + move[1] + move[2] * px + move[3] * py;
                const int ix = static_cast<int>(std::floor(toX)), iy = static_cast<int>(std::floor(toY));
                if (ix < 0 || iy < 0 || ix + 1 >= after.width || iy + 1 >= after.height) continue;
                const auto fx = static_cast<float>(toX - ix), fy = static_cast<float>(toY - iy);
                const float now = (after.at(ix, iy) * (1 - fx) + after.at(ix + 1, iy) * fx) * (1 - fy) + (after.at(ix, iy + 1) * (1 - fx) + after.at(ix + 1, iy + 1) * fx) * fy;
                const double odd = now - before.at(x, y), weight = 1 / (1 + odd * odd / (kOdd * kOdd));
                difference.sum += std::abs(odd) * weight;
                difference.weight += weight;
                const double slopeX = (before.at(x + 1, y) - before.at(x - 1, y)) / 2, slopeY = (before.at(x, y + 1) - before.at(x, y - 1)) / 2;
                const Move slope{slopeX, slopeY, slopeY * px - slopeX * py, slopeX * px + slopeY * py};
                for (size_t i = 0; i < kUnknowns; i++) {
                    for (size_t j = 0; j < kUnknowns; j++) rows[i][j] += weight * slope[i] * slope[j];
                    rows[i][kUnknowns] -= weight * slope[i] * odd;
                }
            }
        }
        left = difference.mean();
        Move step;
        if (!solve(rows, step)) break;
        double largest = 0;
        for (size_t i = 0; i < kUnknowns; i++) {
            move[i] += step[i];
            largest = std::max(largest, std::abs(step[i]));
        }
        if (largest < kEnough) break;
    }
    return left;
}

timeline::Shift movementBetween(const std::vector<GrayPicture>& before, const std::vector<GrayPicture>& after) {
    if (before.empty() || before.size() != after.size() || before.front().width != after.front().width || before.front().height != after.front().height) return {};
    Move move{};
    for (size_t i = before.size(); i-- > 0;) {
        for (double& part : move) part *= 2;
        refine(before[i], after[i], move);
    }
    const GrayPicture& picture = before.front();
    const double radius = std::max(picture.width - 1, picture.height - 1) / 2.0;
    const timeline::Shift shift{static_cast<float>(move[0] / picture.height), static_cast<float>(move[1] / picture.height), static_cast<float>(move[2] / radius)};
    const bool believable = std::hypot(shift.x, shift.y) < kFarthest && std::abs(shift.turn) < kMostTurn && std::abs(move[3] / radius) < kMostZoom;
    return believable ? shift : timeline::Shift{};
}

}  // namespace

GrayPicture grayOf(const Pixels& pixels) {
    GrayPicture gray{pixels.width, pixels.height, {}};
    gray.light.reserve(pixels.rgba.size() / 4);
    for (size_t i = 0; i + 3 < pixels.rgba.size(); i += 4) gray.light.push_back(0.299f * pixels.rgba[i] + 0.587f * pixels.rgba[i + 1] + 0.114f * pixels.rgba[i + 2]);
    return gray;
}

timeline::Shift movementBetween(const GrayPicture& before, const GrayPicture& after) { return movementBetween(copiesOf(before), copiesOf(after)); }

Status findMotion(const timeline::Asset& asset, Micros from, Micros to, media::MediaLibrary& library, Graphics& graphics, Progress& progress, timeline::MotionPath& path) {
    const std::unique_ptr<OffscreenPainter> painter = graphics.makeOffscreen();
    if (!painter) return Status::failure("The graphics chip gives no room for this");
    const timeline::Project solo = soloProject(asset, 0, asset.duration);
    ExactFrames frames(library, solo);
    const double scale = static_cast<double>(kSide) / std::max({asset.width, asset.height, 1});
    const auto side = [scale](int length) { return std::max(16, static_cast<int>(std::lround(length * scale / 2)) * 2); };
    path = {.from = from, .points = {{}}};
    const int64_t count = std::max<int64_t>((to - from) / path.step, 1);
    std::vector<GrayPicture> before;
    for (int64_t i = 0; i <= count; i++) {
        if (progress.cancelled()) return Status::cancelled();
        const Pixels pixels = painter->paint(render::planFrame(solo, std::min(from + i * path.step, asset.duration - 1)), frames, side(asset.width), side(asset.height));
        if (frames.missedOne()) return Status::failure("The video cannot be read");
        std::vector<GrayPicture> now = copiesOf(grayOf(pixels));
        if (i > 0) {
            const timeline::Shift moved = movementBetween(before, now);
            const timeline::Shift& last = path.points.back();
            path.points.push_back({last.x + moved.x, last.y + moved.y, last.turn + moved.turn});
        }
        before = std::move(now);
        progress.report(static_cast<double>(i) / static_cast<double>(count));
    }
    return Status::success();
}

}  // namespace kortavo::engine
