#include <cmath>

#include "check.h"
#include "edit/cuts.h"
#include "edit/drawing.h"
#include "edit/editor.h"
#include "edit/markers.h"
#include "edit/reversal.h"
#include "edit/snapping.h"
#include "samples.h"

using namespace kortavo;
using namespace kortavo::edit;
using timeline::MediaContent;
using timeline::TextContent;

namespace {

std::vector<Micros> starts(const Project& project) {
    std::vector<Micros> all;
    for (const Clip& clip : project.main().clips) all.push_back(clip.start / kSecond);
    return all;
}

TextContent words(const std::string& text) {
    TextContent content;
    content.text = text;
    return content;
}

// Nothing overlaps on any track, and the main one has no gaps.
bool isSound(const Project& project) {
    for (const Track& track : project.tracks) {
        Micros end = 0;
        for (const Clip& clip : track.clips) {
            if (clip.start < end || clip.duration <= 0) return false;
            if (track.kind == TrackKind::Main && clip.start != end) return false;
            end = clip.end();
        }
    }
    return true;
}

}  // namespace

TEST(the_main_track_never_has_gaps) {
    samples::ThreeClips s;
    CHECK(starts(s.project) == (std::vector<Micros>{0, 10, 20}));
    remove(s.project, s.a);
    CHECK(starts(s.project) == (std::vector<Micros>{0, 10}));
    trimEnd(s.project, s.b, 4 * kSecond);
    CHECK(starts(s.project) == (std::vector<Micros>{0, 4}));
    CHECK(isSound(s.project));
}

TEST(a_split_continues_where_the_left_half_ends) {
    samples::ThreeClips s;
    ClipId right{};
    CHECK(split(s.project, s.b, 13 * kSecond, &right).ok());
    CHECK_EQ(3 * kSecond, s.project.clip(s.b)->duration);
    CHECK_EQ(7 * kSecond, s.project.clip(right)->duration);
    CHECK_EQ(3 * kSecond, s.project.clip(right)->as<MediaContent>()->sourceStart);
    CHECK(isSound(s.project));
    CHECK(!split(s.project, s.a, 1000).ok());  // too close to the edge
}

TEST(a_split_of_a_fast_clip_counts_with_its_speed) {
    samples::ThreeClips s;
    setSpeed(s.project, s.a, 2);
    CHECK_EQ(5 * kSecond, s.project.clip(s.a)->duration);
    ClipId right{};
    CHECK(split(s.project, s.a, 2 * kSecond, &right).ok());
    CHECK_EQ(4 * kSecond, s.project.clip(right)->as<MediaContent>()->sourceStart);
}

TEST(a_split_shares_the_words_of_a_caption) {
    Project project;
    TextContent text = words("one two three four");
    text.words = {{"one", 0, kSecond}, {"two", kSecond, 2 * kSecond}, {"three", 2 * kSecond, 3 * kSecond}, {"four", 3 * kSecond, 4 * kSecond}};
    const ClipId id = addClip(project, text, 0, 4 * kSecond);
    ClipId right{};
    CHECK(split(project, id, 2 * kSecond, &right).ok());
    CHECK_EQ(std::string("one two"), project.clip(id)->as<TextContent>()->text);
    CHECK_EQ(std::string("three four"), project.clip(right)->as<TextContent>()->text);
    CHECK_EQ(Micros{0}, project.clip(right)->as<TextContent>()->words[0].start);
}

TEST(a_clip_cannot_be_longer_than_its_file) {
    samples::ThreeClips s;
    trimEnd(s.project, s.a, 99 * kSecond);
    CHECK_EQ(10 * kSecond, s.project.clip(s.a)->duration);
    trimStart(s.project, s.a, 4 * kSecond);
    CHECK_EQ(6 * kSecond, s.project.clip(s.a)->duration);
    trimStart(s.project, s.a, -99 * kSecond);
    CHECK_EQ(10 * kSecond, s.project.clip(s.a)->duration);
    CHECK_EQ(Micros{0}, s.project.clip(s.a)->as<MediaContent>()->sourceStart);
}

TEST(trimming_an_overlay_stops_at_its_neighbours) {
    Project project;
    const ClipId first = addClip(project, words("a"), 0, 2 * kSecond), second = addClip(project, words("b"), 3 * kSecond, 2 * kSecond);
    trimEnd(project, first, 9 * kSecond);
    CHECK_EQ(3 * kSecond, project.clip(first)->end());
    trimStart(project, second, 0);
    CHECK_EQ(3 * kSecond, project.clip(second)->start);
    CHECK_EQ(5 * kSecond, project.clip(second)->end());
}

TEST(clips_that_would_overlap_get_a_track_each) {
    Project project;
    addClip(project, words("a"), 0, 2 * kSecond);
    addClip(project, words("b"), kSecond, 2 * kSecond);
    const ClipId third = addClip(project, words("c"), 2 * kSecond, kSecond);
    CHECK_EQ(size_t{3}, project.tracks.size());
    CHECK(project.trackOf(third) == &project.tracks[1]);  // there is room on the first
    moveTo(project, third, 2 * kSecond, 1);
    CHECK(isSound(project));
}

TEST(tracks_stay_in_drawing_order) {
    Project project;
    const auto song = addAsset(project, samples::music());
    addMedia(project, song, 0);
    addClip(project, words("a"), 0, kSecond);
    addClip(project, timeline::EffectContent{}, 0, kSecond);
    addClip(project, timeline::ShapeContent{}, 0, kSecond);
    for (size_t i = 1; i < project.tracks.size(); i++) CHECK(project.tracks[i - 1].kind < project.tracks[i].kind);
}

TEST(what_lies_over_a_clip_follows_it) {
    samples::ThreeClips s;
    const ClipId title = addClip(s.project, words("b"), 12 * kSecond, kSecond);
    const ClipId song = addMedia(s.project, addAsset(s.project, samples::music()), 12 * kSecond);
    remove(s.project, s.a);
    CHECK_EQ(2 * kSecond, s.project.clip(title)->start);
    CHECK_EQ(12 * kSecond, s.project.clip(song)->start);  // music stays
    reorder(s.project, s.b, 99 * kSecond);
    CHECK_EQ(12 * kSecond, s.project.clip(title)->start);

    s.project.linked = false;
    reorder(s.project, s.b, 0);
    CHECK_EQ(12 * kSecond, s.project.clip(title)->start);
    CHECK(isSound(s.project));
}

TEST(a_frozen_picture_goes_between_the_halves) {
    samples::ThreeClips s;
    ClipId still{};
    CHECK(freezeFrame(s.project, s.a, 4 * kSecond, 2 * kSecond, &still).ok());
    CHECK(starts(s.project) == (std::vector<Micros>{0, 4, 6, 12, 22}));
    CHECK(s.project.clip(still)->as<MediaContent>()->frozen);
    CHECK_EQ(4 * kSecond, s.project.clip(still)->as<MediaContent>()->sourceStart);
}

TEST(detached_sound_plays_once) {
    samples::ThreeClips s;
    ClipId sound{};
    CHECK(detachAudio(s.project, s.b, &sound).ok());
    CHECK(!timeline::makesSound(s.project, *s.project.clip(s.b)));
    CHECK(timeline::makesSound(s.project, *s.project.clip(sound)));
    CHECK_EQ(10 * kSecond, s.project.clip(sound)->start);
    CHECK(!detachAudio(s.project, s.b).ok());
}

TEST(clips_go_between_the_main_track_and_the_overlays) {
    samples::ThreeClips s;
    CHECK(liftToOverlay(s.project, s.b).ok());
    CHECK_EQ(size_t{2}, s.project.main().clips.size());
    CHECK(s.project.trackOf(s.b)->kind == TrackKind::Overlay);
    CHECK(dropToMain(s.project, s.b).ok());
    CHECK_EQ(size_t{3}, s.project.main().clips.size());
    CHECK_EQ(size_t{1}, s.project.tracks.size());
}

TEST(a_transition_is_never_longer_than_its_clips) {
    samples::ThreeClips s;
    trimEnd(s.project, s.b, 11 * kSecond);
    setTransition(s.project, s.a, "dissolve", 9 * kSecond);
    CHECK_EQ(kSecond, s.project.clip(s.a)->transitionTime);
    CHECK_EQ(Micros{0}, longestTransition(s.project, s.c));
    trimEnd(s.project, s.b, 10 * kSecond + kSecond / 2);
    CHECK_EQ(kSecond / 2, s.project.clip(s.a)->transitionTime);
}

TEST(undo_goes_back_and_redo_forward) {
    samples::ThreeClips s;
    Editor editor(s.project);
    CHECK(editor.change([&](Project& p) { remove(p, s.a); return Status::success(); }).ok());
    CHECK_EQ(size_t{2}, editor.project().main().clips.size());
    editor.undo();
    CHECK_EQ(size_t{3}, editor.project().main().clips.size());
    editor.redo();
    CHECK_EQ(size_t{2}, editor.project().main().clips.size());
    CHECK(!editor.canRedo());
}

TEST(a_failed_change_leaves_nothing_behind) {
    samples::ThreeClips s;
    Editor editor(s.project);
    CHECK(!editor.change([&](Project& p) { remove(p, s.a); return Status::failure("no"); }).ok());
    CHECK_EQ(size_t{3}, editor.project().main().clips.size());
    CHECK(!editor.canUndo());
}

TEST(a_drag_is_one_step_and_starts_from_where_it_began) {
    samples::ThreeClips s;
    Editor editor(s.project);
    for (int i = 9; i >= 3; i--) CHECK(editor.drag([&](Project& p) { trimEnd(p, s.a, i * kSecond); return Status::success(); }).ok());
    CHECK(editor.drag([&](Project& p) { trimEnd(p, s.a, 8 * kSecond); return Status::success(); }).ok());
    editor.release();
    CHECK_EQ(8 * kSecond, editor.project().clip(s.a)->duration);
    editor.undo();
    CHECK_EQ(10 * kSecond, editor.project().clip(s.a)->duration);
    CHECK(!editor.canUndo());
}

TEST(a_drag_that_changes_nothing_is_no_step) {
    samples::ThreeClips s;
    Editor editor(s.project);
    CHECK(editor.drag([](Project&) { return Status::success(); }).ok());
    editor.release();
    CHECK(!editor.canUndo());
}

TEST(a_slider_is_one_step_until_it_is_released) {
    samples::ThreeClips s;
    Editor editor(s.project);
    const auto slide = [&](float value) {
        CHECK(editor.adjust("volume", [&](Project& p) { p.clip(s.a)->sound.volume = value; return Status::success(); }).ok());
    };
    slide(0.9f);
    slide(0.8f);
    editor.release();
    slide(0.7f);
    editor.undo();
    CHECK_EQ(0.8f, editor.project().clip(s.a)->sound.volume.at(0));
    editor.undo();
    CHECK_EQ(1.0f, editor.project().clip(s.a)->sound.volume.at(0));
}

TEST(edges_stick_to_other_clips_and_beats) {
    samples::ThreeClips s;
    const ClipId song = addMedia(s.project, addAsset(s.project, samples::music()), 0);
    s.project.clip(song)->sound.beats = {3 * kSecond};
    const std::vector<Micros> targets = snapTargets(s.project, s.c, 25 * kSecond);
    CHECK_EQ(3 * kSecond, snap(targets, 3 * kSecond + 40'000, kSecond / 10).time);
    CHECK(!snap(targets, 5 * kSecond, kSecond / 10).target);
    // The end of a clip of 2 s reaches the cut at 10 s.
    CHECK_EQ(8 * kSecond, snapClip(targets, 8 * kSecond - 50'000, 2 * kSecond, kSecond / 10).time);
}

// Thousands of random edits: whatever is done, the tracks stay in order.
TEST(a_marker_is_put_and_taken_away_by_the_same_tap) {
    samples::ThreeClips s;
    toggleMarker(s.project, 5 * kSecond, kSecond / 10);
    toggleMarker(s.project, 2 * kSecond, kSecond / 10);
    CHECK(s.project.markers == (std::vector<Micros>{2 * kSecond, 5 * kSecond}));
    CHECK_EQ(2 * kSecond, snap(snapTargets(s.project, ClipId::None, 0), 2 * kSecond + 1000, 2000).time);
    toggleMarker(s.project, 5 * kSecond + 1000, kSecond / 10);
    CHECK(s.project.markers == std::vector<Micros>{2 * kSecond});
}

TEST(jumps_go_to_the_edges_of_the_clip_and_then_to_the_next_cuts) {
    samples::ThreeClips s;
    CHECK_EQ(10 * kSecond, *nextCut(s.project, s.b, 13 * kSecond, -1));
    CHECK_EQ(20 * kSecond, *nextCut(s.project, s.b, 13 * kSecond, 1));
    CHECK_EQ(20 * kSecond, *nextCut(s.project, ClipId::None, 10 * kSecond, 1));
    CHECK(!nextCut(s.project, ClipId::None, 0, -1));
    CHECK(!nextCut(s.project, ClipId::None, s.project.duration(), 1));
}

TEST(a_reversed_clip_shows_the_same_part_and_comes_back) {
    samples::ThreeClips s;
    trimStart(s.project, s.a, 2 * kSecond);
    setSpeed(s.project, s.a, 2);  // 2 s to 10 s of the file, in 4 s
    CHECK(otherWayAround(s.project, *s.project.clip(s.a)) == nullptr);
    timeline::Asset reversed = samples::video("reversed.mp4", 8 * kSecond);
    reversed.reversedOf = s.project.assets.front().id;
    reversed.reversedStart = 2 * kSecond;
    const timeline::AssetId copy = addAsset(s.project, reversed);
    trimEnd(s.project, s.a, 3 * kSecond);  // 2 s to 8 s
    s.project.clip(s.a)->sound.beats = {3 * kSecond, 5 * kSecond};
    const timeline::Clip before = *s.project.clip(s.a);
    const timeline::Asset* other = otherWayAround(s.project, before);
    CHECK(other != nullptr && other->id == copy);
    CHECK(turnAround(s.project, s.a, copy).ok());
    const Clip& clip = *s.project.clip(s.a);
    CHECK_EQ(2 * kSecond, clip.as<MediaContent>()->sourceStart);
    CHECK_EQ(3 * kSecond, clip.duration);
    CHECK(clip.sound.beats == (std::vector<Micros>{5 * kSecond, 7 * kSecond}));
    CHECK(turnAround(s.project, s.a, otherWayAround(s.project, clip)->id).ok());
    CHECK(*s.project.clip(s.a) == before);
}

TEST(any_mix_of_edits_leaves_a_sound_project) {
    samples::ThreeClips s;
    Project project = s.project;
    const auto file = project.assets[0].id, song = addAsset(project, samples::music());
    uint32_t seed = 7;
    const auto random = [&seed](uint32_t limit) { return (seed = seed * 1664525u + 1013904223u) / 65536 % limit; };
    for (int i = 0; i < 4000; i++) {
        std::vector<ClipId> ids;
        for (const Track& track : project.tracks) {
            for (const Clip& clip : track.clips) ids.push_back(clip.id);
        }
        const Micros at = static_cast<Micros>(random(40'000)) * 1000;
        const uint32_t what = ids.size() > 25 ? 0 : random(14);
        if (ids.empty() || what == 1) insertIntoMain(project, file, at);
        else if (what == 2) addMedia(project, random(2) == 0 ? file : song, at);
        else if (what == 3) addClip(project, words("a b c"), at, 2 * kSecond);
        else {
            const ClipId id = ids[random(static_cast<uint32_t>(ids.size()))];
            const bool main = project.trackOf(id)->kind == TrackKind::Main;
            if (what == 0) remove(project, id);
            if (what == 4 || what == 5) (void)split(project, id, at);
            if (what == 6) trimStart(project, id, at);
            if (what == 7) trimEnd(project, id, at);
            if (what == 8) duplicate(project, id);
            if (what == 9) setSpeed(project, id, 0.25 * (1 + random(12)));
            if (what == 10 && main) reorder(project, id, at);
            if (what == 11 && !main) moveTo(project, id, at, static_cast<int>(random(5)) - 2);
            if (what == 12) (void)freezeFrame(project, id, at, kSecond);
            if (what == 13) (void)(main ? liftToOverlay(project, id) : dropToMain(project, id));
        }
        if (!isSound(project)) {
            CHECK(!"the tracks are in disorder");
            std::cout << "    after edit " << i << " of kind " << what << '\n';
            return;
        }
    }
}

TEST(parts_are_cut_out_of_the_main_track) {
    samples::ThreeClips s;
    cutOut(s.project, {{2 * kSecond, 4 * kSecond}, {9 * kSecond, 12 * kSecond}, {29 * kSecond, 30 * kSecond}});
    CHECK_EQ(24 * kSecond, s.project.duration());
    CHECK(isSound(s.project));
    CHECK_EQ(4 * kSecond, s.project.main().clips[1].as<MediaContent>()->sourceStart);
}

TEST(a_finger_draws_a_shape) {
    Project project;
    CHECK(addDrawing(project, {{0, 0}}, {}, 0, kSecond) == ClipId::None);
    std::vector<timeline::Point> line;
    for (int i = 0; i <= 100; i++) line.push_back({static_cast<float>(i) / 200, 0.25f});
    CHECK_EQ(size_t{2}, simplified(line, 0.002f).size());  // a straight line needs its ends only
    for (int i = 0; i <= 100; i++) line.push_back({0.5f, 0.25f + static_cast<float>(i) / 400});
    const ClipId id = addDrawing(project, line, {}, 0, kSecond);
    CHECK(id != ClipId::None);
    const auto& shape = *project.clip(id)->as<timeline::ShapeContent>();
    CHECK(std::fabs(shape.width.at(0) - 0.5f) < 0.001f && std::fabs(shape.height.at(0) - 0.25f) < 0.001f);
    CHECK(std::fabs(project.clip(id)->look.transform.x.at(0) - 0.25f) < 0.5f);
}

TEST(the_stretch_of_an_effect_stays_on_its_pictures) {
    samples::ThreeClips s;
    timeline::EffectUse use;
    use.id = "glow";
    use.from = 2 * kSecond;
    use.to = 6 * kSecond;
    s.project.clip(s.a)->look.effects = {use};
    ClipId right = ClipId::None;
    CHECK(split(s.project, s.a, 4 * kSecond, &right).ok());
    const auto& before = s.project.clip(s.a)->look.effects;
    const auto& after = s.project.clip(right)->look.effects;
    CHECK(before.size() == 1 && before[0].from == 2 * kSecond && !before[0].covers(kSecond) && before[0].covers(3 * kSecond));
    CHECK(after.size() == 1 && after[0].from == 0 && after[0].to == 2 * kSecond);
    setSpeed(s.project, right, 2);
    CHECK_EQ(kSecond, s.project.clip(right)->look.effects[0].to);
    // From the start it is counted anew.
    trimStart(s.project, s.a, 3 * kSecond);
    CHECK(s.project.clip(s.a)->look.effects.size() == 1 && s.project.clip(s.a)->look.effects[0].from == 0);
}
