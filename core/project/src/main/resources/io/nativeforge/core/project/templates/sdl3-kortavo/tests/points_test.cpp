// The points of a path: found in pictures, fitted with curves, and changed one by one.
#include <algorithm>
#include <cmath>
#include <numbers>

#include "check.h"
#include "edit/curves.h"
#include "edit/operations.h"
#include "edit/points.h"
#include "edit/tracing.h"
#include "render/shape_source.h"

using namespace kortavo;
using namespace kortavo::edit;
using timeline::Contour;
using timeline::Node;

namespace {

constexpr Point kSquare{0.5f, 0.5f};

float length(Point a) { return std::hypot(a.x, a.y); }

Run circle(int points, float radius) {
    Run run;
    for (int i = 0; i < points; i++) {
        const float angle = static_cast<float>(i) * 2 * std::numbers::pi_v<float> / static_cast<float>(points);
        run.points.push_back({radius * std::cos(angle), radius * std::sin(angle)});
    }
    return run;
}

// Light where `isLight`, with edges as soft as one pixel.
template <typename Distance>
Pixels painted(int side, Distance distance) {
    Pixels picture = Pixels::blank(side, side);
    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            const float light = std::clamp(0.5f - distance(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f), 0.0f, 1.0f);
            for (int c = 0; c < 3; c++) picture.at(x, y)[c] = static_cast<uint8_t>(std::lround(light * 255));
        }
    }
    return picture;
}

ShapeContent square() {
    ShapeContent shape;
    shape.outline = "path";
    Contour contour;
    for (const Point at : {Point{-1, -1}, Point{1, -1}, Point{1, 1}, Point{-1, 1}}) {
        Node node;
        node.x = at.x;
        node.y = at.y;
        contour.nodes.push_back(node);
    }
    shape.path = {contour};
    return shape;
}

}  // namespace

TEST(a_circle_takes_a_few_nodes) {
    const Contour contour = fitted(circle(200, 100), 0.5f);
    CHECK(contour.closed && contour.nodes.size() >= 2 && contour.nodes.size() <= 8);
    for (const Node& node : contour.nodes) CHECK(node.smooth);
    // Every point of the curves is as far from the middle as it was.
    for (const auto& point : render::wayOf(contour, 0, 2, 2).points) CHECK(std::fabs(length({point.x, point.y}) - 100) < 1);
}

TEST(corners_stay_sharp) {
    Run run;
    for (int side = 0; side < 4; side++) {
        for (int i = 0; i < 25; i++) {
            const float along = static_cast<float>(i) * 4;
            run.points.push_back(side == 0 ? Point{along, 0} : side == 1 ? Point{100, along} : side == 2 ? Point{100 - along, 100} : Point{0, 100 - along});
        }
    }
    findCorners(run, 7, 38);
    const Contour contour = fitted(run, 0.5f);
    CHECK_EQ(size_t{4}, contour.nodes.size());
    for (const Node& node : contour.nodes) CHECK(!node.smooth && length({node.outX.base(), node.outY.base()}) < 0.01f);
}

TEST(a_ring_in_a_picture_has_two_edges) {
    const timeline::Path path = traced(painted(200, [](float x, float y) { return std::fabs(std::hypot(x - 100, y - 100) - 60) - 15; }));
    CHECK_EQ(size_t{2}, path.size());
    for (const Contour& contour : path) {
        const Node& first = contour.nodes.front();
        const float radius = std::hypot(first.x.base() - 100, first.y.base() - 100);
        CHECK(std::fabs(radius - 75) < 1.5f || std::fabs(radius - 45) < 1.5f);
        CHECK(contour.nodes.size() <= 10);
    }
    CHECK(traced(Pixels::blank(50, 50)).empty());
}

TEST(a_node_on_the_way_leaves_the_form_as_it_is) {
    ShapeContent shape;
    shape.outline = "path";
    shape.path = {fitted(circle(100, 1), 0.01f)};
    const size_t before = nodeCount(shape);
    const auto added = insertNode(shape, {0, before - 1}, 0.3f);
    CHECK(added.has_value());
    CHECK_EQ(before + 1, nodeCount(shape));
    for (const auto& point : render::wayOf(shape.path[0], 0, 2, 2).points) CHECK(std::fabs(length({point.x, point.y}) - 1) < 0.02f);
    CHECK(!insertNode(shape, {3, 0}, 0.5f));
}

TEST(points_become_curves_and_corners_again) {
    ShapeContent shape = square();
    setSmooth(shape, {{0, 1}}, true, kSquare);
    const Node curved = shape.path[0].nodes[1];
    CHECK(curved.smooth && length({curved.inX.base(), curved.inY.base()}) > 0.05f);
    moveHandle(shape, {0, 1}, Handle::Out, 0, {0, 0.5f}, kSquare);
    // The other one turns with it.
    CHECK(std::fabs(shape.path[0].nodes[1].inX.base()) < 0.001f && shape.path[0].nodes[1].inY.base() < 0);
    setSmooth(shape, {{0, 1}}, false, kSquare);
    CHECK(!shape.path[0].nodes[1].smooth && length({shape.path[0].nodes[1].outX.base(), shape.path[0].nodes[1].outY.base()}) < 0.001f);
}

TEST(a_form_changes_from_one_keyframe_to_the_next) {
    ShapeContent shape = square();
    setKey(shape, 0, true);
    setKey(shape, kSecond, true);
    moveNodes(shape, {{0, 0}}, kSecond, {-0.5f, 0});
    CHECK(isMoving(shape) && hasKey(shape, kSecond) && !hasKey(shape, kSecond / 2));
    CHECK_EQ(size_t{2}, keyTimes(shape).size());
    CHECK_EQ(-1.0f, shape.path[0].nodes[0].x.at(0));
    CHECK_EQ(-1.5f, shape.path[0].nodes[0].x.at(kSecond));
    const float between = shape.path[0].nodes[0].x.at(kSecond / 2);
    CHECK(between < -1 && between > -1.5f);
    setKey(shape, kSecond, false);
    setKey(shape, 0, false);
    CHECK(!isMoving(shape));
}

TEST(contours_come_and_go) {
    ShapeContent shape = square();
    const auto second = addContour(shape, kSquare);
    CHECK(second && shape.path.size() == 2);
    CHECK(duplicateContour(shape, 0).has_value());
    CHECK_EQ(size_t{3}, shape.path.size());
    removeContour(shape, 1);
    removeNodes(shape, {{0, 0}, {0, 1}, {0, 2}});  // the one that is left goes too
    CHECK_EQ(size_t{1}, shape.path.size());
    ShapeContent crowded = square();
    while (nodeCount(crowded) < timeline::kMostNodes && addNode(crowded, {0, 0}, {0, 0})) {
    }
    CHECK_EQ(timeline::kMostNodes, nodeCount(crowded));
    CHECK(!addContour(crowded, kSquare));
}

TEST(rounded_corners_and_holes_are_drawn) {
    ShapeContent shape = square();
    const size_t sharp = render::shapeAt(shape, 0).area.size();
    CHECK(sharp >= 4);
    setRound(shape, {{0, 0}, {0, 2}}, 0, 0.3f);
    CHECK(render::shapeAt(shape, 0).area.size() > sharp + 8);
    addContour(shape, kSquare);
    const render::ShapeSource two = render::shapeAt(shape, 0);
    CHECK_EQ(std::ptrdiff_t{2}, std::count_if(two.area.begin(), two.area.end(), [](const auto& point) { return point.begins; }));
}

TEST(a_text_on_its_track_becomes_a_shape_on_another) {
    timeline::Project project;
    const timeline::ClipId text = addClip(project, timeline::TextContent{}, 0, kSecond);
    const timeline::ClipId other = addClip(project, timeline::TextContent{}, 2 * kSecond, kSecond);
    reform(project, text, [](timeline::Clip& clip) { clip.content = square(); });
    CHECK(project.clip(text) != nullptr && project.clip(text)->as<ShapeContent>() != nullptr);
    CHECK_EQ(Micros{0}, project.clip(text)->start);
    CHECK(project.trackOf(text) != project.trackOf(other));
}
