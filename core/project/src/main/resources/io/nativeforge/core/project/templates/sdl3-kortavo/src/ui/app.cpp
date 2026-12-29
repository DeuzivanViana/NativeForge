#include "ui/app.h"

#include <utility>

#include "ui/editor_screen.h"
#include "ui/home_screen.h"

namespace kortavo::ui {
namespace {

constexpr uint64_t kMessageMs = 3500;
constexpr float kProgressEvery = 0.08f;

}  // namespace

App::App(studio::Tools tools)
    : tools_(std::move(tools)), samples_(tools_.graphics, tools_.wake), background_(tools_.wake), worker_(tools_.wake) {
    screen_ = std::make_unique<HomeScreen>(*this);
}

App::~App() = default;

// ---------------------------------------------------------------- events

void App::resize(const Viewport& view) {
    view_ = view;
    gestures_.setUnit(view.unit);
}

void App::onKey(Key key) {
    if (worker_.busy()) {
        if (key == Key::Back) worker_.cancel();
        return;
    }
    if (dialog_) {
        if (key == Key::Back) closeDialog();
        else if (!(dialog_->field && dialog_->field->onKey(key)) && key == Key::Enter) acceptDialog(*dialog_, [this] { closeDialog(); });
        return;
    }
    if (!screen_->onKey(key) && key == Key::Back) running_ = false;
}

void App::onText(std::string_view text) {
    if (dialog_ && dialog_->field) dialog_->field->insert(text);
    else if (!dialog_) screen_->onText(text);
}

void App::onPause() { screen_->onPause(); }
void App::onGraphicsLost() { screen_->onGraphicsLost(); }

bool App::wantsKeyboard() const {
    if (worker_.busy()) return false;
    return dialog_ ? dialog_->field.has_value() : screen_->wantsKeyboard();
}

// ---------------------------------------------------------------- frames

void App::update(uint64_t now) {
    now_ = now;
    gestures_.update(now);
    worker_.update();
    background_.update();
    screen_->update();
}

void App::draw(Canvas& canvas, uint64_t now) {
    const float elapsed = std::min(static_cast<float>(now - std::exchange(lastDraw_, now)) / 1000.0f, 0.05f);
    touch_.beginFrame();
    Painter p(canvas, touch_, view_, static_cast<double>(now) / 1000.0, elapsed);
    using Look = storage::Preferences::Look;
    const Look look = tools_.preferences.get().look;
    theme::now = look == Look::Light || (look == Look::System && !tools_.phone.prefersDark()) ? kLight : kDark;
    updateSystemBars();
    canvas.fill(view_.screen, color::background, 0);
    screen_->draw(p, view_.safe);
    if (dialog_) drawDialog(p, *dialog_, view_.safe, [this] { closeDialog(); });
    if (worker_.busy()) drawProgress(p, view_.safe);
    drawMessage(p, view_.safe);
    touch_.endFrame();
    nextFrame_ = p.nextFrame();
    if (!isTouched()) {
        oldScreens_.clear();
        oldDialogs_.clear();
    }
}

void App::updateSystemBars() {
    const std::pair wanted{!screen_->wantsWholeScreen(), color::background};
    if (bars_ == wanted) return;
    bars_ = wanted;
    tools_.phone.showSystemBars(wanted.first, wanted.second);
}

void App::drawProgress(Painter& p, const Rect& safe) {
    p.touch.cover();
    p.canvas.fill(view_.screen, color::dim, 0);
    const Rect box = Rect{safe.x + (safe.w - p.u(252)) / 2, safe.center().y - p.u(54), p.u(252), p.u(108)};
    p.canvas.fill(box, color::surface, p.u(radius::large));
    Rect rest = box.inset(p.u(14), p.u(10));
    Job& job = *worker_.current();
    const float part = job.progress().fraction();
    Rect line = rest.cutTop(p.u(26));
    p.label(line.cutRight(p.u(48)), percent(part), Font::Body, color::muted, Side::Right);
    p.label(line, job.title(), Font::Body);
    const Rect bar = rest.cutTop(p.u(16)).inset(0, p.u(6));
    p.canvas.fill(bar, color::line, bar.h / 2);
    p.canvas.fill({bar.x, bar.y, std::max(bar.w * part, bar.h), bar.h}, color::accent, bar.h / 2);
    rest.cutTop(p.u(8));
    const bool stopping = job.progress().cancelled();
    p.button(rest.cutTop(p.u(size::button)), stopping ? "Stopping…" : "Cancel", [this] { worker_.cancel(); });
    p.lookAgainIn(kProgressEvery);
}

void App::drawMessage(Painter& p, const Rect& safe) {
    if (now_ >= messageUntil_) return;
    const float width = std::min(safe.w - p.u(32), p.u(320)), padding = p.u(12);
    const float height = p.paragraph({0, 0, width - 2 * padding, 0}, message_, Font::Body, color::text, false) + 2 * p.u(8);
    const Rect box{safe.x + (safe.w - width) / 2, safe.y + p.u(size::bar + 8), width, height};
    p.canvas.fill(box, color::raised, p.u(radius::medium));
    p.canvas.outline(box, color::line, p.u(radius::medium), p.u(1));
    p.paragraph(box.inset(padding, p.u(8)), message_, Font::Body, color::text);
    p.onTap(box, [this] { messageUntil_ = 0; });
}

// ---------------------------------------------------------------- Host

void App::show(std::unique_ptr<Screen> screen) {
    oldScreens_.push_back(std::exchange(screen_, std::move(screen)));
}

void App::openProject(const std::string& id) {
    timeline::Project project;
    if (const Status status = tools_.store.load(id, project); !status.ok()) {
        say(status.message());
        return;
    }
    show(std::make_unique<EditorScreen>(*this, id, std::move(project)));
}

void App::goHome() { show(std::make_unique<HomeScreen>(*this)); }

void App::ask(Dialog dialog) {
    closeDialog();
    dialog_ = std::make_unique<Dialog>(std::move(dialog));
}

void App::closeDialog() {
    if (dialog_) oldDialogs_.push_back(std::move(dialog_));
}

void App::say(std::string message) {
    message_ = std::move(message);
    messageUntil_ = now_ + kMessageMs;
}

}  // namespace kortavo::ui
