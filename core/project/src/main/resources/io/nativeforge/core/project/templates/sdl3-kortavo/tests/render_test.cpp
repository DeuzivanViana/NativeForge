#include <algorithm>
#include <cmath>
#include <set>

#include "check.h"
#include "render/scopes.h"
#include "render/frame_plan.h"
#include "samples.h"

using namespace kortavo;
using namespace kortavo::render;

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
        entrance.pose(0, 3, pose);
        CHECK(std::fabs(pose.x) + std::fabs(pose.y) + std::fabs(pose.scale - 1) + std::fabs(pose.rotation) + std::fabs(pose.opacity - 1) < 0.001f);
        CHECK(pose.tiltX == 0 && pose.tiltY == 0 && pose.blur == 0 && pose.shown == 1 && pose.letters == 1);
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

TEST(every_ready_shape_can_be_drawn_all_the_time) {
    for (const ShapeEntry& entry : shapes()) {
        const timeline::ShapeContent shape = makeShape(entry.id, {200, 100, 50});
        for (const Micros time : {Micros{0}, kSecond / 3, 2 * kSecond, 20 * kSecond}) {
            const ShapeSource source = shapeAt(shape, time);
            CHECK(!source.area.empty() || !source.line.empty() || time == 0);
            CHECK(!source.copies.empty());
            for (const auto& point : source.line) CHECK(std::isfinite(point.x) && std::isfinite(point.y));
        }
    }
}

TEST(a_line_can_be_drawn_little_by_little) {
    timeline::ShapeContent shape;
    shape.stroke = 0.1f;
    const auto lengthAt = [&](float to) {
        shape.trimTo = to;
        const ShapeSource source = shapeAt(shape, 0);
        float length = 0;
        for (size_t i = 1; i < source.line.size(); i++) {
            if (!source.line[i].begins) length += std::hypot(source.line[i].x - source.line[i - 1].x, source.line[i].y - source.line[i - 1].y);
        }
        return length;
    };
    const float whole = lengthAt(1);
    CHECK(whole > 0);
    CHECK(std::fabs(lengthAt(0.5f) - whole / 2) < whole * 0.02f);
    CHECK_EQ(0.0f, lengthAt(0));
}

TEST(copies_of_a_shape_follow_each_other) {
    timeline::ShapeContent shape;
    CHECK(shapeAt(shape, 0).isSingle());
    shape.copies = 4;
    shape.stepX = 0.1f;
    shape.stepOpacity = 0.5f;
    const ShapeSource source = shapeAt(shape, 0);
    CHECK_EQ(size_t{4}, source.copies.size());
    CHECK(std::fabs(source.copies[1].x - source.copies[0].x - 0.1f) < 0.001f);
    CHECK(source.copies[3].opacity < source.copies[2].opacity);
}

TEST(words_and_letters_move_on_their_own) {
    timeline::Project project;
    const auto id = edit::addClip(project, timeline::TextContent{"one two", {}, {}, {}}, 0, 4 * kSecond);
    timeline::Motion& motion = project.clip(id)->look.motion;
    motion.inTime = kSecond;
    for (const EntranceEntry& entrance : entrances()) {
        motion.in = entrance.id;
        const Layer coming = layerAt(planFrame(project, kSecond / 4), 0), there = layerAt(planFrame(project, 2 * kSecond), 0);
        CHECK_EQ(entrance.unit == Unit::Words ? size_t{2} : size_t{0}, coming.words.size());
        CHECK_EQ(entrance.unit == Unit::Letters, !coming.letters.empty());
        CHECK(there.words.empty() && there.letters.empty());
    }
}

TEST(ready_texts_name_what_there_is) {
    CHECK(idsAreUnique(textPresets()));
    const auto isKnown = [](const auto& entries, const std::string& id) {
        return id.empty() || std::any_of(entries.begin(), entries.end(), [&](const auto& entry) { return entry.id == id; });
    };
    for (const TextPresetEntry& preset : textPresets()) {
        timeline::Clip clip;
        clip.content = timeline::TextContent{"abc", {}, {}, {}};
        preset.apply(*clip.as<timeline::TextContent>(), clip.look.motion);
        CHECK(isKnown(fonts(), clip.as<timeline::TextContent>()->style.font));
        CHECK(isKnown(entrances(), clip.look.motion.in) && isKnown(entrances(), clip.look.motion.out) && isKnown(loops(), clip.look.motion.loop));
    }
}

TEST(scopes_show_light_and_colors) {
    Pixels red = Pixels::blank(20, 10);
    for (size_t i = 0; i < red.rgba.size(); i += 4) red.rgba[i] = 200;
    const Pixels scopes = render::scopesOf(red);
    // Not very light: its line is in the lower part of the left picture.
    const int line = scopes.height - 1 - static_cast<int>(200 * 0.2126 / 255 * (scopes.height - 1));
    CHECK(scopes.at(60, line)[0] > 200);
    CHECK(scopes.at(60, 20)[0] == 0);
    CHECK(render::scopesOf({}).width == scopes.width);
}

TEST(effects_have_settings_that_make_sense) {
    for (const EffectEntry& entry : effects()) {
        CHECK(static_cast<size_t>(entry.group) < effectGroups().size());
        const timeline::EffectUse use = makeEffect(entry.id);
        for (size_t i = 0; i < entry.dials.size(); i++) {
            const Dial& dial = entry.dials[i];
            if (dial.label.empty()) continue;
            CHECK(dial.from < dial.to && dial.start >= dial.from && dial.start <= dial.to);
            CHECK_EQ(dial.start, use.dials[i].at(0));
        }
    }
}

TEST(effects_lie_one_over_the_other_for_their_stretch) {
    samples::ThreeClips s;
    timeline::EffectUse first = makeEffect("bloom"), second = makeEffect("mirror"), off = makeEffect("glitch");
    second.from = kSecond;
    second.to = 2 * kSecond;
    off.on = false;
    s.project.clip(s.a)->look.effects = {first, second, off};
    CHECK_EQ(size_t{1}, layerAt(planFrame(s.project, 0), 0).effects.size());
    CHECK_EQ(size_t{2}, layerAt(planFrame(s.project, 3 * kSecond / 2), 0).effects.size());
    CHECK_EQ(size_t{1}, layerAt(planFrame(s.project, 3 * kSecond), 0).effects.size());
}
