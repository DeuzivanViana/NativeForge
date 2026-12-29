#include <cmath>
#include <set>

#include "check.h"
#include "render/frame_plan.h"
#include "samples.h"

using namespace claquete;
using namespace claquete::render;

namespace {

const Layer& layerAt(const FramePlan& plan, size_t step) { return std::get<DrawLayer>(plan.steps.at(step)).layer; }

template <typename Entries>
bool idsAreUnique(const Entries& entries) {
    std::set<std::string_view> ids;
    for (const auto& entry : entries) {
        if (entry.id.empty() || entry.label.empty() || !ids.insert(entry.id).second) return false;
    }
    return !ids.empty();
}

}  // namespace

TEST(a_wide_video_fits_a_tall_canvas) {
    samples::ThreeClips s;
    const Layer layer = layerAt(planFrame(s.project, 12 * kSecond), 0);
    CHECK(layer.clip == s.b);
    CHECK_EQ(2 * kSecond, std::get<MediaSource>(layer.source).time);
    CHECK(std::fabs(layer.width - 9.0f / 16) < 0.001f);
    CHECK(std::fabs(layer.height - layer.width * 9 / 16) < 0.001f);
}

TEST(a_cropped_picture_fills_the_canvas_again) {
    samples::ThreeClips s;
    s.project.canvas = {16, 9, {}, 0};
    s.project.clip(s.a)->look.crop = {0.25f, 0.25f, 0.25f, 0.25f};
    const Layer layer = layerAt(planFrame(s.project, 0), 0);
    CHECK(std::fabs(layer.height - 1) < 0.001f);
}

TEST(both_clips_are_drawn_around_a_cut_with_a_transition) {
    samples::ThreeClips s;
    edit::setTransition(s.project, s.a, "dissolve", kSecond);
    const FramePlan plan = planFrame(s.project, 10 * kSecond);
    const auto& transition = std::get<DrawTransition>(plan.steps.at(0));
    CHECK_EQ(0.5f, transition.progress);
    CHECK(transition.from.clip == s.a && transition.to.clip == s.b);
    // Before its start a clip shows its first frame, as its file begins there.
    const FramePlan early = planFrame(s.project, 10 * kSecond - 400'000);
    CHECK_EQ(Micros{0}, std::get<MediaSource>(std::get<DrawTransition>(early.steps.at(0)).to.source).time);
    CHECK(std::holds_alternative<DrawLayer>(planFrame(s.project, 11 * kSecond).steps.at(0)));
    CHECK_EQ(size_t{2}, neededFrames(plan).size());
}

TEST(layers_are_drawn_in_the_order_of_their_tracks) {
    samples::ThreeClips s;
    edit::addClip(s.project, timeline::TextContent{"title", {}, {}, {}}, 0, kSecond);
    edit::addClip(s.project, timeline::EffectContent{}, 0, kSecond);
    edit::addMedia(s.project, s.project.assets[0].id, 0);
    const FramePlan plan = planFrame(s.project, kSecond / 2);
    CHECK_EQ(size_t{4}, plan.steps.size());
    CHECK(std::holds_alternative<MediaSource>(layerAt(plan, 1).source));
    CHECK(std::holds_alternative<ApplyEffect>(plan.steps[2]));
    CHECK(std::holds_alternative<TextSource>(layerAt(plan, 3).source));
    s.project.tracks[1].hidden = true;
    CHECK_EQ(size_t{3}, planFrame(s.project, kSecond / 2).steps.size());
}

TEST(clips_come_and_go_with_their_movements) {
    timeline::Project project;
    const auto id = edit::addClip(project, timeline::TextContent{"abcd", {}, {}, {}}, 0, 4 * kSecond);
    timeline::Motion& motion = project.clip(id)->look.motion;
    motion.in = "fade";
    motion.out = "type";
    motion.inTime = motion.outTime = kSecond;
    CHECK_EQ(0.5f, layerAt(planFrame(project, kSecond / 2), 0).opacity);
    CHECK_EQ(1.0f, layerAt(planFrame(project, 2 * kSecond), 0).opacity);
    CHECK_EQ(size_t{2}, std::get<TextSource>(layerAt(planFrame(project, 3 * kSecond + kSecond / 2), 0).source).characters);
}

TEST(every_entrance_ends_where_the_clip_is) {
    for (const EntranceEntry& entrance : entrances()) {
        Pose pose;
        entrance.pose(0, pose);
        CHECK(std::fabs(pose.x) + std::fabs(pose.y) + std::fabs(pose.scale - 1) + std::fabs(pose.rotation) + std::fabs(pose.opacity - 1) < 0.001f);
        CHECK(pose.blur == 0 && pose.shown == 1 && pose.letters == 1);
    }
}

TEST(captions_know_the_word_being_said) {
    timeline::Project project;
    timeline::TextContent text{"one two three", {}, timeline::Karaoke::Color, {}};
    text.words = {{"one", 0, kSecond}, {"two", kSecond, 2 * kSecond}, {"three", 2 * kSecond, 3 * kSecond}};
    edit::addClip(project, text, 0, 3 * kSecond);
    CHECK_EQ(1, std::get<TextSource>(layerAt(planFrame(project, kSecond + 1), 0).source).spokenWord);
}

TEST(names_of_the_catalog_are_unique) {
    CHECK(idsAreUnique(effects()) && idsAreUnique(transitions()) && idsAreUnique(filters()));
    CHECK(idsAreUnique(entrances()) && idsAreUnique(loops()) && idsAreUnique(shapes()) && idsAreUnique(patterns()) && idsAreUnique(fonts()));
    CHECK(findEffect("no such effect") == nullptr);
}
