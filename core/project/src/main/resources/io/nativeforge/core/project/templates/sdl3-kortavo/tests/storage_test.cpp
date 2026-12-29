#include <filesystem>

#include "captions/caption_track.h"
#include "check.h"
#include "samples.h"
#include "storage/preferences.h"
#include "storage/project_json.h"
#include "storage/project_store.h"

using namespace kortavo;
using namespace kortavo::storage;

namespace {

// One of everything.
timeline::Project fullProject() {
    samples::ThreeClips s;
    timeline::Project project = s.project;
    project.name = "Férias \"2026\"";
    project.canvas = {16, 9, {1, 2, 3}, 0.4f};
    project.markers = {kSecond, 3 * kSecond};
    edit::setTransition(project, s.a, "dissolve", kSecond);
    edit::setSpeed(project, s.b, 1.3);
    timeline::Look& look = project.clip(s.b)->look;
    look.transform.x.addKey({0, 0.1f, timeline::easingNamed("hold")});
    look.transform.x.addKey({kSecond, 0.7f});
    project.clip(s.b)->as<timeline::MediaContent>()->steady = 0.4f;
    project.assets.front().motion.path = std::make_shared<const timeline::MotionPath>(timeline::MotionPath{.from = kSecond, .points = {{}, {0.125f, -0.25f, 0.5f}}});
    look.mask.shape = timeline::MaskShape::Heart;
    look.chroma.on = true;
    look.blend = timeline::Blend::Screen;
    look.filter = {"noir", 0.4f};
    timeline::EffectUse glow;
    glow.id = "glow";
    glow.dials[0] = 0.25f;
    glow.dials[1].addKey({0, 0.1f, timeline::easingNamed("bounce")});
    glow.dials[1].addKey({kSecond, 0.9f});
    glow.color = {5, 6, 7};
    glow.from = kSecond;
    glow.to = 2 * kSecond;
    timeline::EffectUse off = glow;
    off.id = "mirror";
    off.on = false;
    look.effects = {glow, off};
    edit::addMedia(project, edit::addAsset(project, samples::music()), kSecond);
    timeline::ShapeContent star;
    star.outline = "star";
    star.color = {9, 8, 7, 6};
    star.dials[0].addKey({0, 5, timeline::easingNamed("bounce")});
    star.drawn = {{0.5f, -0.25f}};
    edit::addClip(project, star, 0, kSecond);
    timeline::ShapeContent own;
    own.outline = "path";
    timeline::Node corner, curved;
    corner.x = 0.5f;
    corner.round = 0.25f;
    curved.y = -0.5f;
    curved.inX = -0.25f;
    curved.outX.addKey({0, 0.25f});
    curved.outX.addKey({kSecond, 0.75f});
    curved.smooth = true;
    own.path = {{{corner, curved, corner}, true}, {{curved, corner}, false}};
    edit::addClip(project, own, 0, kSecond);
    edit::addClip(project, timeline::EffectContent{}, 0, kSecond);
    edit::insertContentIntoMain(project, timeline::BackdropContent{"silk", {1, 1, 1}, {2, 2, 2}}, 0, kSecond);
    captions::addToProject(project, {{0, kSecond, "olá mundo", {{"olá", 0, 500'000}, {"mundo", 500'000, kSecond}}}}, true);
    return project;
}

struct TempFolder {
    std::filesystem::path path = std::filesystem::temp_directory_path() / "kortavo-tests";
    TempFolder() { std::filesystem::remove_all(path); }
    ~TempFolder() { std::filesystem::remove_all(path); }
};

}  // namespace

TEST(a_saved_project_comes_back_the_same) {
    const timeline::Project project = fullProject();
    timeline::Project read;
    CHECK(fromJson(toJson(project), read).ok());
    CHECK(read == project);
}

TEST(damaged_files_are_refused) {
    timeline::Project project;
    CHECK(!fromJson("", project).ok());
    CHECK(!fromJson("[1, 2]", project).ok());
    CHECK(!fromJson(toJson(fullProject()).substr(0, 900), project).ok());
}

TEST(what_makes_no_sense_is_repaired) {
    timeline::Project project;
    CHECK(fromJson(R"({"tracks": [
        {"id": 5, "kind": 3, "clips": [
            {"id": 7, "start": 5, "duration": 1000000, "content": {"kind": "text", "text": "a"}},
            {"id": 7, "start": 6, "duration": 1000000, "content": {"kind": "text", "text": "b"}},
            {"id": 8, "start": -5, "duration": 10, "content": {"kind": "text"}},
            {"id": 9, "start": 0, "duration": 10, "content": {"kind": "media", "asset": 77}}]},
        {"id": 5, "kind": 99, "clips": "none"}], "nextId": 1, "canvas": {"ratioWidth": 0}})", project).ok());
    CHECK(project.main().kind == timeline::TrackKind::Main);
    const timeline::Track& text = project.tracks.back();
    CHECK_EQ(size_t{2}, text.clips.size());
    CHECK(text.clips[0].id != text.clips[1].id);
    CHECK(text.clips[1].start >= text.clips[0].end());
    CHECK(project.canvas.ratioWidth > 0);
    CHECK(project.nextId > 9);
}

TEST(projects_live_in_folders_that_can_move) {
    TempFolder temp;
    ProjectStore store((temp.path / "a").string());
    std::string id;
    timeline::Project trip;
    trip.name = "Trip";
    CHECK(store.create(trip, id).ok());
    timeline::Project project;
    CHECK(store.load(id, project).ok());
    edit::insertIntoMain(project, edit::addAsset(project, samples::video(store.mediaFolder(id) + "/v.mp4")), 0);
    CHECK(store.save(id, project).ok());
    CHECK(store.duplicate(id).ok());
    CHECK_EQ(size_t{2}, store.list().size());

    std::filesystem::rename(temp.path / "a", temp.path / "b");
    ProjectStore moved((temp.path / "b").string());
    CHECK(moved.load(id, project).ok());
    CHECK_EQ(moved.mediaFolder(id) + "/v.mp4", project.assets[0].path);
    CHECK(moved.remove(id).ok());
    CHECK_EQ(size_t{1}, moved.list().size());
    CHECK_EQ(std::string("Trip copy"), moved.list()[0].name);
}

TEST(projects_of_the_first_version_still_open) {
    timeline::Project project;
    CHECK(fromJson(R"({"version": 1, "tracks": [{"id": 1, "kind": 0, "clips": []}, {"id": 2, "kind": 1, "clips": [
        {"id": 3, "start": 0, "duration": 2000000, "content": {"kind": "shape", "shape": "star", "color": "#FF0000FF"},
         "look": {"transform": {"x": {"keys": [[0, 0.1, 0], [1000000, 0.5, 0]]}}}}]}], "nextId": 4})", project).ok());
    const timeline::Clip* clip = project.clip(timeline::ClipId{3});
    CHECK(clip != nullptr && clip->as<timeline::ShapeContent>() != nullptr);
}

TEST(preferences_stay_and_damaged_ones_do_not_matter) {
    TempFolder temp;
    std::filesystem::create_directories(temp.path);
    const std::string path = (temp.path / "preferences.json").string();
    PreferencesFile(path).change([](Preferences& p) {
        p.look = Preferences::Look::Light;
        p.thirds = true;
        p.speechLanguage = "pt";
    });
    const Preferences read = PreferencesFile(path).get();
    CHECK(read.look == Preferences::Look::Light && read.thirds);
    CHECK_EQ(std::string("pt"), read.speechLanguage);
    CHECK(files::write(path, "{\"look\": 77").ok());
    CHECK(PreferencesFile(path).get() == Preferences{});
    CHECK(files::write(path, R"({"look": 77, "ratioWidth": -4, "framesPerSecond": 0})").ok());
    const Preferences repaired = PreferencesFile(path).get();
    CHECK(repaired.ratioWidth > 0 && repaired.framesPerSecond > 0);
    CHECK(repaired.look == Preferences::Look::System);
}

TEST(the_one_effect_of_older_projects_begins_the_stack) {
    timeline::Project project;
    CHECK(fromJson(R"({"version": 1, "tracks": [{"id": 1, "kind": 0, "clips": []}, {"id": 2, "kind": 1, "clips": [
        {"id": 3, "start": 0, "duration": 2000000, "content": {"kind": "shape", "shape": "star"}, "look": {"effect": {"id": "glitch", "amount": 0.25}}}]}], "nextId": 4})", project).ok());
    const auto& effects = project.clip(timeline::ClipId{3})->look.effects;
    CHECK(effects.size() == 1 && effects[0].id == "glitch" && effects[0].on && effects[0].amount.at(0) == 0.25f);
}
