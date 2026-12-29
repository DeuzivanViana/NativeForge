#include <algorithm>

#include "check.h"
#include "fakes.h"
#include "ui/app.h"
#include "ui/frame_pace.h"
#include "ui/theme.h"

using namespace kortavo;
using namespace kortavo::ui;

namespace {

// Writes down the texts instead of drawing them. Every letter is as wide as it is half high.
class WrittenCanvas final : public Canvas {
public:
    struct Text {
        std::string text;
        Point at;
    };
    std::vector<Text> texts;

    void fill(const Rect&, Color, float) override {}
    void outline(const Rect&, Color, float, float) override {}
    void line(Point, Point, Color, float) override {}
    void icon(Icon, const Rect&, Color) override {}
    void text(Font font, std::string_view text, Point topLeft, Color) override {
        texts.push_back({std::string(text), {topLeft.x + textWidth(font, text) / 2, topLeft.y + textHeight(font) / 2}});
    }
    float textWidth(Font font, std::string_view text) override { return static_cast<float>(text.size()) * textHeight(font) / 2; }
    float textHeight(Font font) const override { return font == Font::Small ? 11.0f : font == Font::Body ? 14.0f : 18.0f; }
    size_t fitLength(Font font, std::string_view text, float width) override { return std::min(text.size(), static_cast<size_t>(width / textHeight(font) * 2)); }
    void picture(const std::shared_ptr<const Pixels>&, const Rect&, float) override {}
    void movie(unsigned, const Rect&) override {}
    void setClip(const std::optional<Rect>&) override {}
};

// Uses the program the way a person does: by what is written on it.
class User {
public:
    fakes::Device device;
    App app{device.tools()};

    User() {
        app.resize({{0, 0, 392, 830}, {0, 0, 392, 830}, 1});
        look();
    }
    void look() {
        now_ += 16;
        app.update(now_);
        canvas_.texts.clear();
        app.draw(canvas_, now_);
    }
    bool sees(const std::string& text) const { return find(text) != nullptr; }
    // Whether there is one of `text` in time, for what work brings.
    bool waitsFor(const std::string& text) {
        for (int i = 0; i < 3000 && !sees(text); i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            look();
        }
        return sees(text);
    }
    void tap(const std::string& text) {
        // The bar at the bottom goes on to the right.
        for (int i = 0; i < 8 && !sees(text); i++) swipe({300, 800}, {120, 800});
        const WrittenCanvas::Text* found = find(text);
        if (found == nullptr) {
            check::fail(__FILE__, __LINE__, "\"" + text + "\" is not on the screen");
            return;
        }
        tap(found->at);
    }
    void tap(Point at) {
        app.onPointer(PointerAction::Down, at, now_);
        look();
        app.onPointer(PointerAction::Up, at, now_);
        look();
    }
    // The + in the middle of the bar at the bottom.
    void beginProject() { tap(Point{196, 805}); }
    void swipe(Point from, Point to) {
        app.onPointer(PointerAction::Down, from, now_);
        for (int i = 1; i <= 8; i++) {
            app.onPointer(PointerAction::Move, {from.x + (to.x - from.x) * static_cast<float>(i) / 8, from.y + (to.y - from.y) * static_cast<float>(i) / 8}, now_);
            look();
        }
        for (int i = 0; i < 20; i++) {  // stop first, so that it does not go on
            app.onPointer(PointerAction::Move, to, now_);
            look();
        }
        app.onPointer(PointerAction::Up, to, now_);
        look();
    }

private:
    const WrittenCanvas::Text* find(const std::string& text) const {
        const auto found = std::find_if(canvas_.texts.rbegin(), canvas_.texts.rend(), [&](const auto& drawn) { return drawn.text == text && drawn.at.x > 0 && drawn.at.x < 392; });
        return found == canvas_.texts.rend() ? nullptr : &*found;
    }

    WrittenCanvas canvas_;
    uint64_t now_ = 1000;
};

struct Touched {
    TouchMap map;
    Gestures gestures{map};
    int taps = 0, begins = 0, moves = 0, ends = 0;
    Drag drag() {
        return {[this](Point) { begins++; }, [this](Point, Point) { moves++; }, [this](Point) { ends++; }};
    }
};

}  // namespace

TEST(a_movie_is_made_from_the_first_tap_to_the_file) {
    User user;
    CHECK(user.sees("Nothing here yet"));
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:10"));
    user.tap("Export");
    CHECK(user.sees("Resolution"));
    user.tap("Export");
    CHECK(user.waitsFor("Your movie is ready"));
    CHECK(user.device.writers.written.finished);
    CHECK(user.sees("Saved in Gallery"));
    user.tap("Share");
    CHECK_EQ(std::string("Project 1.mp4"), files::nameOf(user.device.phone.shared));
    user.tap("Back to the editor");
    user.app.onKey(Key::Back);
    user.look();
    CHECK(user.sees("Your projects"));
    CHECK(user.app.isRunning());
}

TEST(text_goes_to_the_timeline) {
    User user;
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:10"));
    user.tap("Text");
    CHECK(user.app.wantsKeyboard());
    user.app.onText("Ol\u00E1 mundo");
    user.look();
    CHECK(user.sees("Ol\u00E1 mundo"));
    user.app.onKey(Key::Back);
    user.look();
    CHECK(!user.app.wantsKeyboard());
}

TEST(the_look_is_chosen_in_the_settings) {
    User user;
    CHECK(theme::now.background == kDark.background);
    user.tap("Settings");
    user.tap("Light");
    CHECK(theme::now.background == kLight.background);
    CHECK(user.device.preferences.get().look == storage::Preferences::Look::Light);
    user.tap("Dark");
    CHECK(theme::now.background == kDark.background);
}

TEST(the_utilities_are_at_hand_in_the_editor) {
    User user;
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:10"));
    user.tap("Utilities");
    user.tap("Thirds");
    CHECK(user.device.preferences.get().thirds);
    user.tap("Settings");
    CHECK(user.sees("Dark"));
    user.app.onKey(Key::Back);
    user.look();
    CHECK(user.sees("0:00.0 / 0:10"));
}

TEST(the_preview_gets_coarser_on_a_slow_phone_and_finer_again) {
    FramePace pace;
    for (int i = 0; i < 100; i++) pace.note(0.06f);
    CHECK_EQ(FramePace::kCoarsest, pace.detail());
    for (int i = 0; i < 3000; i++) pace.note(0.016f);
    CHECK_EQ(1.0f, pace.detail());
    pace.note(9);  // it was paused
    CHECK_EQ(1.0f, pace.detail());
}

TEST(a_project_is_safe_when_the_program_goes_out_of_sight) {
    User user;
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:10"));
    user.app.onPause();
    fakes::finish(user.app.background());
    const auto projects = user.device.store.list();
    CHECK_EQ(size_t{1}, projects.size());
    CHECK_EQ(10 * kSecond, projects.front().duration);
    CHECK(files::read(projects.front().cover).has_value());
}

TEST(the_buttons_beside_play_go_from_cut_to_cut) {
    User user;
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}, {"content://2", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:20"));
    const Point before{155, 548}, after{237, 548};
    user.tap(after);
    CHECK(user.sees("0:10.0 / 0:20"));
    user.tap(after);
    CHECK(user.sees("0:20.0 / 0:20"));
    user.tap(before);
    CHECK(user.sees("0:10.0 / 0:20"));
}

TEST(a_tap_on_the_head_of_the_playhead_marks_the_moment) {
    User user;
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:10"));
    user.swipe({300, 650}, {188, 650});
    user.tap(Point{196, 578});
    user.app.onPause();
    fakes::finish(user.app.background());
    timeline::Project saved;
    CHECK(user.device.store.load(user.device.store.list().front().id, saved).ok());
    CHECK_EQ(size_t{1}, saved.markers.size());
    CHECK(!saved.markers.empty() && saved.markers.front() > kSecond);
}

TEST(delete_is_always_in_reach) {
    User user;
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:10"));
    user.tap("Edit");
    CHECK(user.sees("Split"));
    CHECK(user.sees("Delete"));
    user.tap("Delete");
    CHECK(user.sees("0:00.0 / 0:00"));
}

TEST(the_bars_of_the_phone_stay) {
    User user;
    CHECK(user.device.phone.bars);
    user.beginProject();
    CHECK(user.device.phone.bars);
}

TEST(an_empty_project_is_not_exported) {
    User user;
    user.beginProject();
    user.tap("Export");
    CHECK(!user.sees("Resolution"));
    CHECK(user.sees("Add a video or a photo first"));
}

TEST(gestures_are_told_apart) {
    Touched touched;
    const Rect area{0, 0, 100, 100};
    touched.map.beginFrame();
    touched.map.onTap(area, [&] { touched.taps++; });
    touched.map.onDrag(area, touched.drag(), Axis::Across);
    touched.map.endFrame();

    Gestures& gestures = touched.gestures;
    gestures.onPointer(PointerAction::Down, {50, 50}, 0);
    gestures.onPointer(PointerAction::Move, {53, 50}, 10);  // a finger trembles
    gestures.onPointer(PointerAction::Up, {53, 50}, 20);
    CHECK_EQ(1, touched.taps);
    CHECK_EQ(0, touched.begins);

    gestures.onPointer(PointerAction::Down, {50, 50}, 100);
    gestures.onPointer(PointerAction::Move, {80, 50}, 110);
    CHECK(gestures.isActive());
    gestures.onPointer(PointerAction::Up, {80, 50}, 120);
    CHECK_EQ(1, touched.taps);
    CHECK_EQ(1, touched.begins);
    CHECK_EQ(1, touched.ends);
    CHECK(!gestures.isActive());

    gestures.onPointer(PointerAction::Down, {50, 50}, 200);
    gestures.onPointer(PointerAction::Move, {50, 80}, 210);  // the wrong way
    gestures.onPointer(PointerAction::Up, {50, 80}, 220);
    CHECK_EQ(1, touched.taps);
    CHECK_EQ(1, touched.begins);
}

TEST(holding_still_begins_another_drag) {
    Touched touched;
    touched.map.beginFrame();
    touched.map.onTap({0, 0, 100, 100}, [&] { touched.taps++; });
    touched.map.onHold({0, 0, 100, 100}, touched.drag());
    touched.map.endFrame();
    touched.gestures.onPointer(PointerAction::Down, {50, 50}, 0);
    touched.gestures.update(100);
    CHECK_EQ(0, touched.begins);
    touched.gestures.update(500);
    CHECK_EQ(1, touched.begins);
    touched.gestures.onPointer(PointerAction::Up, {50, 50}, 600);
    CHECK_EQ(0, touched.taps);
    CHECK_EQ(1, touched.ends);
}

TEST(effects_are_stacked_and_points_moved) {
    User user;
    user.beginProject();
    user.device.phone.choice = {{"content://1", "video.mp4"}};
    user.tap("Add media");
    CHECK(user.waitsFor("0:00.0 / 0:10"));
    user.tap("Shapes");
    user.tap("Star");
    user.app.onKey(Key::Back);
    user.look();
    user.tap("Points");
    CHECK(user.sees("Edit points"));
    user.app.onKey(Key::Back);
    user.look();
    user.tap("Effects");
    user.tap("Glitch");
    CHECK(user.sees("Whole clip") || user.sees("From here"));
    user.app.onKey(Key::Back);
    user.look();
    CHECK(user.sees("Add effect"));
    user.app.onKey(Key::Back);
    user.look();
    user.app.onPause();
    fakes::finish(user.app.background());
    timeline::Project saved;
    CHECK(user.device.store.load(user.device.store.list().front().id, saved).ok());
    const timeline::Clip* star = nullptr;
    for (const timeline::Track& track : saved.tracks) {
        for (const timeline::Clip& clip : track.clips) {
            if (clip.as<timeline::ShapeContent>() != nullptr) star = &clip;
        }
    }
    CHECK(star != nullptr && star->look.effects.size() == 1);
    CHECK(star != nullptr && star->as<timeline::ShapeContent>()->path.size() == 1 && star->as<timeline::ShapeContent>()->path[0].nodes.size() == 10);
}

TEST(a_format_on_the_first_page_begins_a_project) {
    User user;
    user.tap("1:1");
    CHECK(user.sees("Add media") && user.sees("1:1"));
}
