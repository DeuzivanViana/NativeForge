#include "ui/home_screen.h"

#include <array>
#include <cmath>
#include <ctime>
#include <span>

#include "ui/formats.h"

namespace kortavo::ui {
namespace {

constexpr float kCard = 200, kCardGap = 12, kName = 42, kBar = 50, kTabs = 54;
constexpr float kPicture = 0.72f;                // the height of a cover, for its width
constexpr float kStart = 72, kHeading = 36;      // the row of formats to begin with
constexpr float kPlus = 60, kPlusAbove = 24;     // the round button, and how far it rises above the bar
constexpr size_t kStarts = 4;

std::string dateOf(std::time_t time) {
    std::array<char, 32> text{};
    std::tm local{};
    localtime_r(&time, &local);
    std::strftime(text.data(), text.size(), "%d/%m/%Y", &local);
    return text.data();
}

}  // namespace

HomeScreen::HomeScreen(Host& host) : host_(host), settings_(host) { reload(); }

void HomeScreen::reload() {
    projects_ = host_.tools().store.list();
    covers_.clear();
}

void HomeScreen::update() {
    // The cover of the project that was just left comes a moment later.
    const bool busy = host_.background().busy();
    if (coversWereBusy_ && !busy) covers_.clear();
    coversWereBusy_ = busy;
}

void HomeScreen::run(const Status& status) {
    if (!status.ok()) host_.say(status.message());
    reload();
}

void HomeScreen::create() {
    const storage::Preferences& preferences = host_.tools().preferences.get();
    create(preferences.ratioWidth, preferences.ratioHeight);
}

void HomeScreen::create(int ratioWidth, int ratioHeight) {
    std::string id;
    timeline::Project project;
    project.name = "Project " + std::to_string(projects_.size() + 1);
    project.canvas.ratioWidth = ratioWidth;
    project.canvas.ratioHeight = ratioHeight;
    const Status status = host_.tools().store.create(project, id);
    if (status.ok()) host_.openProject(id);
    else host_.say(status.message());
}

void HomeScreen::showMenu(const storage::ProjectSummary& project) {
    host_.ask(Dialog::menu(project.name,
                           {{"Rename", Icon::Edit, [this, project] {
                                 host_.ask(Dialog::prompt("Rename project", project.name, "Rename", [this, id = project.id](const std::string& name) { run(host_.tools().store.rename(id, name)); }));
                             }},
                            {"Duplicate", Icon::Duplicate, [this, id = project.id] { run(host_.tools().store.duplicate(id)); }},
                            {"Delete", Icon::Delete, [this, project] {
                                 host_.ask(Dialog::confirm("Delete \"" + project.name + "\"?", "The project and the files imported into it go for good. Your gallery keeps its own.", "Delete",
                                                           [this, id = project.id] { run(host_.tools().store.remove(id)); }));
                             }, true}}));
}

std::shared_ptr<const Pixels> HomeScreen::coverOf(const storage::ProjectSummary& project) {
    const auto [slot, isNew] = covers_.try_emplace(project.id);
    if (isNew) {
        const media::FramePtr frame = host_.tools().library.loadImage(project.cover);
        if (frame && frame->pixels() != nullptr) slot->second = std::shared_ptr<const Pixels>(frame, frame->pixels());
    }
    return slot->second;
}

void HomeScreen::draw(Painter& p, const Rect& safe) {
    Rect rest = safe;
    const Rect tabs = rest.cutBottom(p.u(kTabs));
    rest = rest.inset(p.u(size::gutter), 0);
    Rect bar = rest.cutTop(p.u(kBar));
    const Rect mark = bar.cutLeft(p.u(26)).centered(p.u(26));
    p.canvas.fill(mark, color::accent, p.u(7));
    p.icon(mark, Icon::Film, color::onAccent, 17);
    bar.cutLeft(p.u(9));
    p.label(bar, tab_ == Tab::Projects ? "Kortavo" : "Settings", Font::Title);
    if (tab_ == Tab::Projects) drawProjects(p, rest);
    else settings_.draw(p, rest);
    drawTabs(p, tabs);  // last: its button lies over the list
}

bool HomeScreen::onKey(Key key) {
    if (key != Key::Back || tab_ == Tab::Projects) return false;
    tab_ = Tab::Projects;
    return true;
}

void HomeScreen::drawTabs(Painter& p, Rect rect) {
    p.canvas.fill({rect.x, rect.y, rect.w, p.view.screen.bottom() - rect.y}, color::surface, 0);
    p.canvas.fill({rect.x, rect.y, rect.w, p.u(0.8f)}, color::line, 0);
    const float width = rect.w / 3;
    const auto draw = [&](Tab tab, Icon icon, std::string_view label) {
        const Rect place = rect.cutLeft(width);
        Rect inner = place.inset(0, p.u(6));
        const Color ink = tab == tab_ ? color::accent : color::faint;
        p.icon(inner.cutTop(p.u(22)), icon, ink);
        p.label(inner, label, Font::Small, ink, Side::Center);
        p.onTap(place, [this, tab] { tab_ = tab; });
    };
    draw(Tab::Projects, Icon::Film, "Projects");
    const Rect create = rect.cutLeft(width);
    draw(Tab::Settings, Icon::Settings, "Settings");
    drawPlus(p, create);
}

// A round button that is larger than the bar, with a soft light around it.
void HomeScreen::drawPlus(Painter& p, const Rect& place) {
    const float side = p.u(kPlus);
    const Rect button{place.center().x - side / 2, place.y - p.u(kPlusAbove), side, side};
    const auto ring = [&](float wider, Color ink) {
        const Rect around = button.inset(-p.u(wider), -p.u(wider));
        p.canvas.fill(around, ink, around.h / 2);
    };
    for (float wider = 20; wider > 5; wider -= 2.5f) ring(wider, color::accent.withAlpha(0.035f));
    ring(5, color::surface);
    ring(0, color::accent);
    p.icon(button, Icon::Add, color::onAccent, 30);
    const Painter::Action begin = [this] { create(); };
    p.onTap(place, begin);
    p.onTap(button, begin);
}

void HomeScreen::drawProjects(Painter& p, const Rect& rest) {
    const float gap = p.u(kCardGap);
    const auto columns = static_cast<size_t>(std::max(2, static_cast<int>(rest.w / p.u(kCard))));
    const float width = (rest.w - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns), height = width * kPicture + p.u(kName);
    const auto rows = static_cast<float>((projects_.size() + columns - 1) / columns);
    const float top = p.u(kHeading + kStart + kHeading);

    const Painter::Clipped clipped = p.clip(rest);
    p.scroll(rest, scroll_, top + rows * (height + gap) + p.u(kPlusAbove + 12), Axis::Down);
    Rect head{rest.x, rest.y - scroll_.at, rest.w, top};
    p.label(head.cutTop(p.u(kHeading)), "Start with a format", Font::Small, color::muted);
    drawStarts(p, head.cutTop(p.u(kStart)));
    if (projects_.empty()) return drawNothing(p, {rest.x, head.y, rest.w, rest.bottom() - head.y});
    p.label(head, "Your projects", Font::Small, color::muted);
    p.label(head, std::to_string(projects_.size()), Font::Small, color::faint, Side::Right);
    for (size_t i = 0; i < projects_.size(); i++) {
        const auto column = static_cast<float>(i % columns), row = static_cast<float>(i / columns);
        const Rect card{rest.x + column * (width + gap), head.bottom() + row * (height + gap), width, height};
        if (p.visible(card)) drawCard(p, card, projects_[i]);
    }
}

void HomeScreen::drawNothing(Painter& p, const Rect& rest) const {
    const Rect box{rest.x, rest.y + rest.h * 0.3f, rest.w, p.u(110)};
    p.icon({box.x, box.y, box.w, p.u(50)}, Icon::Film, color::faint, 40);
    p.label({box.x, box.y + p.u(56), box.w, p.u(22)}, "Nothing here yet", Font::Body, color::muted, Side::Center);
    p.label({box.x, box.y + p.u(78), box.w, p.u(20)}, "Tap + to begin a movie", Font::Small, color::faint, Side::Center);
}

void HomeScreen::drawStarts(Painter& p, Rect row) {
    const float gap = p.u(8), width = (row.w - gap * static_cast<float>(kStarts - 1)) / static_cast<float>(kStarts);
    for (const Format& format : std::span(kFormats).first(kStarts)) {
        const Rect place = row.cutLeft(width);
        row.cutLeft(gap);
        p.canvas.fill(place, color::surface, p.u(radius::large));
        Rect inner = place.inset(p.u(3), p.u(9));
        drawFormat(p, inner.cutTop(p.u(30)), format, p.u(26), color::accent);
        p.label(inner, format.ratio, Font::Small, color::text, Side::Center);
        p.onTap(place, [this, &format] { create(format.width, format.height); });
    }
}

void HomeScreen::drawCard(Painter& p, const Rect& rect, const storage::ProjectSummary& project) {
    Rect below = rect;
    const Rect picture = below.cutTop(rect.h - p.u(kName));
    p.canvas.fill(picture, color::surface, p.u(radius::large));
    if (const auto cover = coverOf(project)) p.canvas.picture(cover, picture, p.u(radius::large));
    else p.icon(picture, Icon::Film, color::faint, 30);

    const std::string length = clockText(project.duration);
    const float tagWidth = p.canvas.textWidth(Font::Small, length) + p.u(10);
    const Rect tag{picture.right() - tagWidth - p.u(7), picture.bottom() - p.u(24), tagWidth, p.u(17)};
    p.canvas.fill(tag, color::dim, p.u(5));
    p.label(tag, length, Font::Small, color::onPicture, Side::Center);

    p.onTap(rect, [this, id = project.id] { host_.openProject(id); });
    p.iconButton(below.cutRight(p.u(30)), Icon::More, [this, project] { showMenu(project); }, color::muted);
    below.cutLeft(p.u(2));
    below.cutTop(p.u(5));
    p.label(below.cutTop(p.u(18)), project.name);
    p.label(below.cutTop(p.u(15)), dateOf(project.changed), Font::Small, color::faint);
}

}  // namespace kortavo::ui
