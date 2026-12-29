#include "ui/home_screen.h"

#include <array>
#include <cmath>
#include <ctime>

namespace freecut::ui {
namespace {

constexpr float kCard = 122, kCardGap = 10, kName = 36, kBar = 50, kTabs = 50;
constexpr float kLatest = 168, kHeading = 34;  // the project to go on with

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
    std::string id;
    const storage::Preferences& preferences = host_.tools().preferences.get();
    timeline::Project project;
    project.name = "Project " + std::to_string(projects_.size() + 1);
    project.canvas.ratioWidth = preferences.ratioWidth;
    project.canvas.ratioHeight = preferences.ratioHeight;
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
    drawTabs(p, rest.cutBottom(p.u(kTabs)));
    rest = rest.inset(p.u(size::gutter), 0);
    Rect bar = rest.cutTop(p.u(kBar));
    const Rect mark = bar.cutLeft(p.u(26)).centered(p.u(26));
    p.canvas.fill(mark, color::accent, p.u(7));
    p.icon(mark, Icon::Film, color::onAccent, 17);
    bar.cutLeft(p.u(9));
    p.label(bar, tab_ == Tab::Projects ? "FreeCut" : "Settings", Font::Title);
    if (tab_ == Tab::Projects) drawProjects(p, rest);
    else settings_.draw(p, rest);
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
    const Rect button = create.inset((create.w - p.u(54)) / 2, p.u(8));
    p.canvas.fill(button, color::accent, button.h / 2);
    p.icon(button, Icon::Add, color::onAccent, 24);
    p.onTap(create, [this] { this->create(); });
    draw(Tab::Settings, Icon::Settings, "Settings");
}

void HomeScreen::drawProjects(Painter& p, const Rect& rest) {
    if (projects_.empty()) {
        const Rect box{rest.x, rest.y + rest.h * 0.32f, rest.w, p.u(110)};
        p.icon({box.x, box.y, box.w, p.u(50)}, Icon::Film, color::faint, 40);
        p.label({box.x, box.y + p.u(56), box.w, p.u(22)}, "Nothing here yet", Font::Body, color::muted, Side::Center);
        p.label({box.x, box.y + p.u(78), box.w, p.u(20)}, "Tap + to begin a movie", Font::Small, color::faint, Side::Center);
        return;
    }

    const float gap = p.u(kCardGap);
    const size_t others = projects_.size() - 1;
    const auto columns = static_cast<size_t>(std::max(3, static_cast<int>(rest.w / p.u(kCard))));
    const float width = (rest.w - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns), height = width + p.u(kName);
    const auto rows = static_cast<float>((others + columns - 1) / columns);
    const float top = p.u(kHeading + kLatest + kHeading);

    const Painter::Clipped clipped = p.clip(rest);
    p.scroll(rest, scroll_, top + rows * (height + gap), Axis::Down);
    Rect head{rest.x, rest.y - scroll_.at, rest.w, top};
    p.label(head.cutTop(p.u(kHeading)), "Continue", Font::Small, color::muted);
    drawLatest(p, head.cutTop(p.u(kLatest)), projects_.front());
    p.label(head, "Your projects", Font::Small, color::muted);
    if (others == 0) p.label({head.x, head.bottom(), head.w, p.u(40)}, "The next ones come here", Font::Small, color::faint);
    for (size_t i = 0; i < others; i++) {
        const auto column = static_cast<float>(i % columns), row = static_cast<float>(i / columns);
        const Rect card{rest.x + column * (width + gap), head.bottom() + row * (height + gap), width, height};
        if (p.visible(card)) drawCard(p, card, projects_[i + 1]);
    }
}

void HomeScreen::drawLatest(Painter& p, const Rect& rect, const storage::ProjectSummary& project) {
    if (!p.visible(rect)) return;
    p.canvas.fill(rect, color::surface, p.u(radius::large));
    if (const auto cover = coverOf(project)) p.canvas.picture(cover, rect, p.u(radius::large));
    else p.icon(rect, Icon::Film, color::faint, 34);
    Rect line = rect.inset(p.u(8), p.u(8));
    line = line.cutBottom(p.u(40));
    p.canvas.fill(line, color::dim, p.u(radius::medium));
    p.onTap(rect, [this, id = project.id] { host_.openProject(id); });
    p.iconButton(line.cutRight(p.u(36)), Icon::More, [this, project] { showMenu(project); }, color::onPicture);
    line = line.inset(p.u(10), p.u(4));
    p.label(line.cutTop(line.h * 0.54f), project.name, Font::Body, color::onPicture);
    p.label(line, clockText(project.duration) + "  ·  " + dateOf(project.changed), Font::Small, color::onPicture.withAlpha(0.75f));
}

void HomeScreen::drawCard(Painter& p, const Rect& rect, const storage::ProjectSummary& project) {
    Rect below = rect;
    const Rect picture = below.cutTop(rect.h - p.u(kName));
    p.canvas.fill(picture, color::surface, p.u(radius::medium));
    if (const auto cover = coverOf(project)) p.canvas.picture(cover, picture, p.u(radius::medium));
    else p.icon(picture, Icon::Film, color::faint, 30);

    const std::string length = clockText(project.duration);
    const float tagWidth = p.canvas.textWidth(Font::Small, length) + p.u(9);
    const Rect tag{picture.x + p.u(5), picture.bottom() - p.u(21), tagWidth, p.u(16)};
    p.canvas.fill(tag, color::dim, p.u(5));
    p.label(tag, length, Font::Small, color::onPicture, Side::Center);

    p.onTap(rect, [this, id = project.id] { host_.openProject(id); });
    const Rect more = below.cutRight(p.u(24));
    p.iconButton(more, Icon::More, [this, project] { showMenu(project); }, color::muted);
    below.cutTop(p.u(3));
    p.label(below.cutTop(p.u(17)), project.name);
    p.label(below.cutTop(p.u(14)), dateOf(project.changed), Font::Small, color::faint);
}

}  // namespace freecut::ui
