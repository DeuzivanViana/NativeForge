#include "ui/watch_screen.h"

#include <algorithm>
#include <array>

#include "base/clock.h"
#include "ui/theme.h"
#include "ui/words.h"

namespace vigil::ui {
namespace {

constexpr std::array<std::string_view, 2> kViews = {"Camera", "What is analysed"};

// The largest rectangle of the picture's shape in the middle of `area`.
Rect fitted(media::Size size, const Rect& area) {
    const float scale = std::min(area.w / static_cast<float>(size.width), area.h / static_cast<float>(size.height));
    const float width = static_cast<float>(size.width) * scale, height = static_cast<float>(size.height) * scale;
    return {area.x + (area.w - width) / 2, area.y + (area.h - height) / 2, width, height};
}

std::string stateText(const watch::GuardStatus& status) {
    if (!status.cameraWorks) return "The camera is off";
    if (status.recording) return "Recording";
    if (status.verdict.analysis.learning) return "Learning the scene";
    return status.settings.armed ? "Armed" : "Disarmed: nothing is recorded";
}

}  // namespace

void WatchScreen::draw(Gui& gui, const Rect& area) {
    const watch::GuardStatus status = context_.station.guard().status();
    Rect rest = area;
    const bool wide = area.w > area.h;
    // The camera's picture stands or lies as the phone does.
    const media::Size size = status.analysedSize;
    const float shape = size.width > 0 ? static_cast<float>(size.height) / static_cast<float>(size.width) : 0.75f;
    const Rect stage = wide ? rest.cutLeft(area.w * 0.56f) : rest.cutTop(std::min(area.w * shape, area.h * 0.58f));
    drawPicture(gui, stage, status);
    gui.beginColumn("watch", rest);
    drawControls(gui, status);
    gui.endColumn();
}

void WatchScreen::drawPicture(Gui& gui, const Rect& area, const watch::GuardStatus& status) {
    Canvas& canvas = gui.canvas();
    canvas.fill(area, color::black, 0);
    PictureView view;
    const auto live = sensorView_ ? nullptr : context_.station.guard().livePicture(&view.number);
    const auto gray = sensorView_ ? context_.station.guard().analysedPicture(&view.number) : nullptr;
    if (live) {
        view.size = live->size;
        view.pixels = live->pixels.data();
    } else if (gray) {
        view.size = gray->size;
        view.pixels = gray->pixels.data();
        view.channels = 1;
    } else {
        gui.textIn(area, status.cameraWorks ? "Waiting for a picture" : "No camera, or no permission to use it", Font::Body, color::muted, 0.5f);
        return;
    }
    const Rect picture = fitted(view.size, area);
    canvas.picture(view, picture);
    drawDetections(gui, picture, status);
}

void WatchScreen::drawDetections(Gui& gui, const Rect& picture, const watch::GuardStatus& status) {
    constexpr float kTagHeight = 20;
    Canvas& canvas = gui.canvas();
    const vision::Analysis& analysis = status.verdict.analysis;
    for (int i = 0; i < analysis.count; i++) {
        const vision::Detection& found = analysis.detections[static_cast<size_t>(i)];
        const auto part = [](int thousandths, float length) { return static_cast<float>(thousandths) / 1000 * length; };
        const Rect box{picture.x + part(found.area.x, picture.w), picture.y + part(found.area.y, picture.h), part(found.area.width, picture.w),
                       part(found.area.height, picture.h)};
        canvas.outline(box, colorOf(found.kind), gui.px(6), gui.px(2));
        const std::string label = std::string(nameOf(found.kind)) + " " + std::to_string(found.confidence) + "%";
        const float width = canvas.textWidth(Font::Small, label) + gui.px(22);
        const Rect tag{std::min(box.x, picture.right() - width), std::max(box.y - gui.px(kTagHeight + 3), picture.y), width, gui.px(kTagHeight)};
        canvas.fill(tag, color::black.withAlpha(0.72f), gui.px(6));
        canvas.fill(Rect{tag.x + gui.px(6), tag.y, gui.px(8), tag.h}.centered(gui.px(8)), colorOf(found.kind), gui.px(2));
        gui.textIn({tag.x + gui.px(18), tag.y, tag.w, tag.h}, label, Font::Small, color::text);
    }
}

void WatchScreen::drawControls(Gui& gui, const watch::GuardStatus& status) {
    gui.gap();
    if (const auto view = gui.choice(kViews, sensorView_ ? 1 : 0)) sensorView_ = *view == 1;

    Rect row = gui.next(40);
    const Rect dot = row.cutLeft(gui.px(20)).centered(gui.px(10));
    const vision::Alarm& alarm = status.verdict.alarm;
    const Color light = alarm.active ? colorOf(alarm.kind) : status.settings.armed && status.cameraWorks ? color::good : color::faint;
    gui.canvas().fill({row.x - gui.px(20), dot.y, dot.w, dot.h}, light, dot.h / 2);
    gui.textIn(row, stateText(status), Font::Title, color::text);
    gui.fact("Event", alarm.active ? std::string(nameOf(alarm.kind)) + ", " + std::to_string(alarm.confidence) + "%" : "Quiet");
    const bool paired = context_.station.pairing().isPaired();
    gui.fact("Analysis by", status.byDevice ? status.device.name : paired ? "this phone, ESP32 not connected" : "this phone");
    std::string rate = std::to_string(status.analysedSize.width) + " × " + std::to_string(status.analysedSize.height) + ", ";
    rate += std::to_string(static_cast<int>(status.framesPerSecond + 0.5f)) + " per second";
    gui.fact("Pictures", rate);
    gui.fact("Answer after", std::to_string(status.roundTrip) + " ms");
    gui.gap();

    const bool armed = status.settings.armed;
    if (gui.button(armed ? "Disarm" : "Arm", armed ? Gui::Style::Normal : Gui::Style::Primary)) {
        // Anybody may arm it; stopping it is for the owner.
        if (armed) context_.owner.open("Disarm the camera", [this] { arm(false); });
        else arm(true);
    }
    if (gui.button("Dark screen")) darken_();
    gui.gap();
}

void WatchScreen::arm(bool armed) {
    storage::Settings settings = context_.station.guard().settings();
    settings.armed = armed;
    context_.station.guard().change(settings, "on the phone");
}

}  // namespace vigil::ui
