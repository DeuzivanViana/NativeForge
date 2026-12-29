#include "ui/editor_screen.h"

#include <algorithm>

#include "edit/cuts.h"
#include "edit/operations.h"
#include "studio/cover.h"
#include "ui/panels.h"

namespace kortavo::ui {
namespace {

constexpr float kTransport = 40, kTimeline = 208, kPanelBar = 38;

// What a keyframe of the picture holds.
constexpr timeline::Animated timeline::Transform::* kKeyed[] = {&timeline::Transform::x, &timeline::Transform::y, &timeline::Transform::scale, &timeline::Transform::rotation,
                                                                 &timeline::Transform::opacity};

bool isSoundOnly(const timeline::Project& project, const timeline::Clip& clip) { return project.trackOf(clip.id)->kind == timeline::TrackKind::Audio; }

bool hasKeyAt(const timeline::Project& project, const timeline::Clip& clip, Micros local) {
    if (isSoundOnly(project, clip)) return clip.sound.volume.keyAt(local) != nullptr;
    return std::any_of(std::begin(kKeyed), std::end(kKeyed), [&](auto member) { return (clip.look.transform.*member).keyAt(local) != nullptr; });
}

}  // namespace

EditorScreen::EditorScreen(Host& host, std::string id, timeline::Project project)
    : host_(host), session_(host.tools(), std::move(id), std::move(project)), preview_(session_, [this] { open(panels::text(*this, true)); }),
      timeline_(session_, {.addMedia = [this] { addMedia(*this); },
                           .openTransition = [this](timeline::ClipId clip) { openTransition(clip); },
                           .openClip =
                               [this] {
                                   const timeline::Clip* clip = session_.selected();
                                   if (clip != nullptr && clip->as<timeline::TextContent>() != nullptr) open(panels::text(*this, true));
                               }}),
      tools_(*this) {}

// ---------------------------------------------------------------- life

void EditorScreen::update() {
    session_.update();
    if (export_) export_->update();
    if (panel_ && !panel_->stillFits()) closePanel();
    if (std::string message = session_.takeMessage(); !message.empty()) host_.say(std::move(message));
}

void EditorScreen::onPause() {
    session_.pause();
    session_.save();
    // Android may end a program that is out of sight, and the list of projects comes next.
    studio::makeCover(host_.tools(), host_.background(), session_.id(), session_.project());
}

void EditorScreen::onGraphicsLost() {
    session_.stage().onGraphicsLost();
    preview_.onGraphicsLost();
}

void EditorScreen::leave() {
    closePanel();
    session_.pause();
    session_.save();
    studio::makeCover(host_.tools(), host_.background(), session_.id(), session_.project());
    host_.goHome();
}

void EditorScreen::open(std::unique_ptr<Panel> panel) {
    closePanel();
    panel_ = std::move(panel);
}

void EditorScreen::closePanel() {
    session_.release();
    if (panel_) oldPanels_.push_back(std::move(panel_));
}

// ---------------------------------------------------------------- keys

bool EditorScreen::wantsKeyboard() const { return !export_ && panel_ && panel_->wantsKeyboard(); }

void EditorScreen::onText(std::string_view text) {
    if (panel_ && !export_) panel_->onText(text);
}

bool EditorScreen::onKey(Key key) {
    if (export_) {
        if (key == Key::Back && export_->onBack()) oldExport_ = std::move(export_);
        return true;
    }
    if (settings_) {
        if (key == Key::Back) closeSettings();
        return true;
    }
    if (panel_ && panel_->onKey(key)) return true;
    switch (key) {
        case Key::Back:
            if (panel_) closePanel();
            else if (wide_) wide_ = false;
            else if (session_.selected() != nullptr) session_.select(timeline::ClipId::None);
            else leave();
            break;
        case Key::Space:
            if (!wantsKeyboard()) togglePlay();
            break;
        case Key::Undo: session_.undo(); break;
        case Key::Redo: session_.redo(); break;
        case Key::Delete:
        case Key::Backspace: session_.change([this](timeline::Project& project) { edit::remove(project, session_.selection()); }); break;
        case Key::Left: session_.seek(session_.playhead() - kSecond / 30); break;
        case Key::Right: session_.seek(session_.playhead() + kSecond / 30); break;
        case Key::Home: session_.seek(0); break;
        case Key::End: session_.seek(session_.project().duration()); break;
        case Key::Split:
            if (session_.selected() != nullptr) {
                session_.change(edit::Editor::Change([this](timeline::Project& project) { return edit::split(project, session_.selection(), session_.playhead()); }));
            }
            break;
        case Key::Enter: break;
    }
    return true;
}

// ---------------------------------------------------------------- actions

void EditorScreen::togglePlay() {
    if (session_.playing()) session_.pause();
    else session_.play();
}

void EditorScreen::toggleKeyframe() {
    const timeline::Clip* clip = session_.selected();
    if (clip == nullptr) return;
    const Micros local = session_.localTime(*clip);
    const bool on = !hasKeyAt(session_.project(), *clip, local), sound = isSoundOnly(session_.project(), *clip);
    session_.change([&](timeline::Project& project) {
        timeline::Clip& changed = *project.clip(clip->id);
        if (sound) switchKey(changed.sound.volume, local, on);
        else for (const auto member : kKeyed) switchKey(changed.look.transform.*member, local, on);
    });
}

void EditorScreen::openTransition(timeline::ClipId clip) {
    session_.pause();
    session_.select(clip);
    open(panels::transition(*this));
}

void EditorScreen::showSettings() {
    closePanel();
    settings_ = std::make_unique<SettingsView>(host_);
}

// ---------------------------------------------------------------- drawing

void EditorScreen::draw(Painter& p, const Rect& safe) {
    // The touch map still has handlers of the last frame, but none is called before this one is complete.
    if (!host_.isTouched()) {
        oldPanels_.clear();
        oldExport_.reset();
        oldSettings_.reset();
    }
    // Filters and effects are shown on the first picture of the movie.
    if (!sampled_) {
        for (const timeline::Clip& clip : session_.project().main().clips) {
            const auto* media = clip.as<timeline::MediaContent>();
            const timeline::Asset* asset = media == nullptr ? nullptr : session_.project().asset(media->asset);
            if (asset == nullptr) continue;
            sampled_ = session_.previews().thumbnail(*asset, media->sourceStart);
            host_.samples().setBase(sampled_);
            break;
        }
    }
    if (export_) {
        export_->draw(p, safe);
        return;
    }
    if (settings_) {
        drawSettings(p, safe);
        return;
    }
    if (wide_) {
        Rect rest = p.view.screen;
        const Rect transport = safe.inset(0, (safe.h - p.u(kTransport)) / 2).movedBy(0, (safe.h - p.u(kTransport)) / 2);
        preview_.draw(p, rest, PreviewView::Use::Watch);
        drawTransport(p, transport);
        return;
    }

    Rect rest = safe;
    const bool landscape = safe.w > safe.h * 1.1f;
    const bool typing = wantsKeyboard();
    if (!typing || safe.h > p.u(420)) drawBar(p, rest.cutTop(p.u(size::bar)));
    const float below = panel_ ? std::max(p.u(panel_->height()), typing ? 0.0f : p.u(kTimeline + size::toolbar)) : p.u(kTimeline + size::toolbar);
    Rect work = landscape ? rest.cutRight(rest.w * 0.5f) : rest.cutBottom(std::min(below, rest.h * 0.62f));
    drawTransport(p, rest.cutBottom(p.u(kTransport)));
    preview_.draw(p, rest, panel_ && panel_->looksClosely() ? PreviewView::Use::CloseUp : PreviewView::Use::Arrange);
    if (panel_ && !session_.playing()) {
        const Painter::Clipped clipped = p.clip(rest);
        panel_->drawOver(p, preview_.movie());
    }
    if (panel_) {
        drawPanel(p, work);
    } else {
        tools_.draw(p, work.cutBottom(p.u(size::toolbar)));
        timeline_.draw(p, work);
    }
    if (session_.playing()) p.keepMoving();
}

void EditorScreen::drawBar(Painter& p, Rect rect) {
    p.iconButton(rect.cutLeft(p.u(size::bar)), Icon::Back, [this] { leave(); });
    rect.cutRight(p.u(8));
    p.button(rect.cutRight(p.u(66)).inset(0, p.u(8)), "Export", [this] {
        if (session_.project().duration() == 0) {
            session_.say("Add a video or a photo first");
            return;
        }
        closePanel();
        session_.pause();
        export_ = std::make_unique<ExportSheet>(host_, session_, [this] { oldExport_ = std::move(export_); });
    }, ButtonStyle::Accent);
    p.iconButton(rect.cutRight(p.u(38)), Icon::More, [this] { open(panels::utilities(*this)); });
    const timeline::Canvas& canvas = session_.project().canvas;
    const std::string ratio = std::to_string(canvas.ratioWidth) + ":" + std::to_string(canvas.ratioHeight);
    p.button(rect.cutRight(p.u(56)).inset(0, p.u(8)), ratio, [this] { open(panels::canvas(*this)); }, ButtonStyle::Plain);
    rect.cutRight(p.u(6));
    p.label(rect, session_.project().name);
}

void EditorScreen::closeSettings() { oldSettings_ = std::move(settings_); }

void EditorScreen::drawSettings(Painter& p, Rect rect) {
    p.canvas.fill(p.view.screen, color::background, 0);
    Rect bar = rect.cutTop(p.u(size::bar));
    p.iconButton(bar.cutLeft(p.u(size::bar)), Icon::Back, [this] { closeSettings(); });
    p.label(bar, "Settings", Font::Title);
    settings_->draw(p, rect.inset(p.u(size::gutter), 0));
}

void EditorScreen::drawTransport(Painter& p, Rect rect) {
    const Rect middle = rect;
    rect = rect.inset(p.u(size::gutter), 0);
    const float button = p.u(32);
    const auto right = [&](Icon icon, Painter::Action action, bool enabled = true, Color color = color::text) { p.iconButton(rect.cutRight(button), icon, std::move(action), color, enabled); };
    right(wide_ ? Icon::Shrink : Icon::Expand, [this] { wide_ = !wide_; });
    if (!wide_) {
        right(Icon::Redo, [this] { session_.redo(); }, session_.canRedo());
        right(Icon::Undo, [this] { session_.undo(); }, session_.canUndo());
        if (const timeline::Clip* clip = session_.selected(); clip != nullptr && clip->as<timeline::EffectContent>() == nullptr) {
            const bool on = clip->covers(session_.playhead()) && hasKeyAt(session_.project(), *clip, session_.localTime(*clip));
            right(on ? Icon::KeyframeOn : Icon::Keyframe, [this] { toggleKeyframe(); }, clip->covers(session_.playhead()), on ? color::accent : color::text);
        }
    }
    p.label(rect, preciseClockText(session_.playhead()) + " / " + clockText(session_.project().duration()), Font::Small, color::muted);
    p.onTap(rect.cutLeft(p.u(120)), [this] { panels::goToTime(*this); });

    Rect centre = middle.centered(p.u(44));
    centre = {centre.x - p.u(38), middle.y, centre.w + p.u(76), middle.h};
    jumpButton(p, centre.cutLeft(p.u(38)), Icon::Previous, -1);
    jumpButton(p, centre.cutRight(p.u(38)), Icon::Next, 1);
    p.iconButton(centre, session_.playing() ? Icon::Pause : Icon::Play, [this] { togglePlay(); }, color::bright);
}

// To the edge of the clip on that side, then to the next cuts; held, to the end of the project on that side.
void EditorScreen::jumpButton(Painter& p, const Rect& rect, Icon icon, int direction) {
    const timeline::Project& project = session_.project();
    const auto cut = edit::nextCut(project, session_.selection(), session_.playhead(), direction);
    p.iconButton(rect, icon, [this, cut] {
        session_.pause();
        session_.seek(*cut);
    }, color::text, cut.has_value());
    p.onHold(rect, {.begin = [this, to = direction < 0 ? 0 : project.duration()](Point) {
                        session_.pause();
                        session_.tools().tick();
                        session_.seek(to);
                    }, .move = {}, .end = {}});
}

void EditorScreen::drawPanel(Painter& p, Rect rect) {
    p.canvas.fill({rect.x, rect.y, rect.w, p.view.screen.bottom() - rect.y}, color::surface, 0);
    p.onTap(rect, {});
    rect = rect.inset(p.u(size::gutter), 0);
    Rect bar = rect.cutTop(p.u(kPanelBar));
    const Rect done = bar.cutRight(p.u(34));
    p.iconButton(done, Icon::Check, [this] { closePanel(); }, color::accent);
    if (auto forAll = panel_->forAll()) p.button(bar.cutRight(p.u(58)).inset(0, p.u(5)), "To all", std::move(forAll));
    p.label(bar, panel_->title(), Font::Body, color::text);
    rect.cutBottom(p.u(6));
    panel_->draw(p, rect);
}

}  // namespace kortavo::ui
