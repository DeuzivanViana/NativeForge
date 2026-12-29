#include <cmath>

#include "check.h"
#include "engine/motion_finder.h"
#include "render/steady.h"

using namespace kortavo;
using engine::GrayPicture;
using timeline::MotionPath;
using timeline::Shift;

namespace {

// Something to look at that has a value everywhere, seen by a camera that is moved and turned.
GrayPicture scene(double x, double y, double turn, double lampAt = -1) {
    constexpr int kWidth = 160, kHeight = 90;
    GrayPicture picture{kWidth, kHeight, {}};
    for (int row = 0; row < kHeight; row++) {
        for (int column = 0; column < kWidth; column++) {
            const double dx = column - (kWidth - 1) / 2.0 - x, dy = row - (kHeight - 1) / 2.0 - y;
            const double px = dx * std::cos(turn) + dy * std::sin(turn), py = -dx * std::sin(turn) + dy * std::cos(turn);
            double light = 120 + 40 * std::sin(px / 7) * std::cos(py / 9) + 30 * std::sin(px / 17 + py / 13) + 25 * std::cos(px / 4.5 - py / 6);
            if (std::hypot(column - lampAt, row - 45) < 14) light = 250;
            picture.light.push_back(static_cast<float>(light));
        }
    }
    return picture;
}

float farthest(const Shift& a, const Shift& b) { return std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.turn - b.turn)}); }

}  // namespace

TEST(movements_between_two_pictures_are_found) {
    const GrayPicture still = scene(0, 0, 0);
    CHECK(farthest(engine::movementBetween(still, still), {}) < 1e-4f);
    CHECK(farthest(engine::movementBetween(still, scene(6.3, -2.7, 0)), {6.3f / 90, -2.7f / 90, 0}) < 0.002f);
    CHECK(farthest(engine::movementBetween(still, scene(1.5, 3, 0.04)), {1.5f / 90, 3.0f / 90, 0.04f}) < 0.003f);
}

TEST(what_moves_in_front_does_not_count_as_the_camera) {
    CHECK(farthest(engine::movementBetween(scene(0, 0, 0, 60), scene(2, 1, 0, 72)), {2.0f / 90, 1.0f / 90, 0}) < 0.004f);
}

TEST(another_scene_is_no_movement) {
    GrayPicture other = scene(0, 0, 0);
    for (size_t i = 0; i < other.light.size(); i++) other.light[i] = static_cast<float>(i * 7919 % 251);
    CHECK(farthest(engine::movementBetween(scene(0, 0, 0), other), {}) < 0.2f);
}

TEST(trembling_goes_and_a_slow_pan_stays) {
    MotionPath path;
    for (int i = 0; i < 300; i++) {
        const auto t = static_cast<float>(i) / 30;
        path.points.push_back({0.02f * t + 0.01f * std::sin(t * 40), 0.008f * std::cos(t * 31), 0.004f * std::sin(t * 25)});
    }
    // What is left of the movement when the picture is held, from frame to frame.
    float before = 0, after = 0, drift = 0;
    Shift last{};
    for (int i = 0; i < 300; i++) {
        const Shift& p = path.points[static_cast<size_t>(i)];
        const render::Hold hold = render::steadyAt(path, i * path.step, 0.5f, 16.0f / 9);
        const Shift left{p.x - hold.x, p.y - hold.y, p.turn - hold.turn};
        if (i > 0) {
            const Shift& q = path.points[static_cast<size_t>(i - 1)];
            before += std::hypot(p.x - q.x, p.y - q.y);
            after += std::hypot(left.x - last.x, left.y - last.y);
        }
        drift = std::max(drift, std::abs(left.x - 0.02f * static_cast<float>(i) / 30));
        last = left;
    }
    CHECK(after < before * 0.15f);
    CHECK(drift < 0.004f);
}

TEST(no_edge_of_a_held_picture_gets_into_sight) {
    for (const float aspect : {16.0f / 9, 9.0f / 16, 1.0f}) {
        MotionPath path;
        for (int i = 0; i < 200; i++) path.points.push_back({i % 7 * 0.1f, i % 5 * -0.1f, i % 3 * 0.1f});
        for (int i = 0; i < 200; i++) {
            for (const float amount : {0.05f, 0.5f, 1.0f}) {
                const render::Hold hold = render::steadyAt(path, i * path.step, amount, aspect);
                for (const float x : {-aspect / 2, aspect / 2}) {
                    for (const float y : {-0.5f, 0.5f}) {
                        const float atX = (x * std::cos(hold.turn) - y * std::sin(hold.turn)) / hold.zoom + hold.x, atY = (x * std::sin(hold.turn) + y * std::cos(hold.turn)) / hold.zoom + hold.y;
                        CHECK(std::abs(atX) <= aspect / 2 + 1e-4f);
                        CHECK(std::abs(atY) <= 0.5f + 1e-4f);
                    }
                }
            }
        }
    }
}
