#include "ui/tool_bar.h"

#include <span>

#include "edit/operations.h"
#include "studio/beats.h"
#include "studio/importer.h"
#include "studio/leveling.h"
#include "studio/reversal.h"
#include "ui/panels.h"

namespace kortavo::ui {
namespace {

using studio::ImportAs;
using studio::PickKind;
using studio::Session;
using timeline::Clip;
using timeline::Project;
using timeline::TrackKind;

constexpr float kButton = 60;
constexpr Micros kNewClip = 3 * kSecond, kFreeze = 2 * kSecond;

// The selected clip, as the conditions below see it.
struct Selected {
    const Project& project;
    const Clip& clip;
    TrackKind track;

    const timeline::Asset* asset() const {
        const auto* media = clip.as<timeline::MediaContent>();
        return media == nullptr ? nullptr : project.asset(media->asset);
    }
    bool isMedia() const { return clip.as<timeline::MediaContent>() != nullptr; }
    bool isVideo() const { return asset() != nullptr && asset()->kind == timeline::AssetKind::Video && track != TrackKind::Audio; }
    bool isMoving() const { return asset() != nullptr && asset()->kind != timeline::AssetKind::Image && !clip.as<timeline::MediaContent>()->frozen; }
    bool isText() const { return clip.as<timeline::TextContent>() != nullptr; }
    bool isEffect() const { return clip.as<timeline::EffectContent>() != nullptr; }
    bool isPicture() const { return track != TrackKind::Audio && !isEffect(); }
};

struct Tool {
    Icon icon;
    std::string_view label;
    bool (*fits)(const Selected&);  // null: always
    void (*run)(Desk&);
};

// ---------------------------------------------------------------- what the buttons do

void pickInto(Desk& desk, PickKind kind, ImportAs as) {
    Session& session = desk.session();
    session.pause();
    session.tools().phone.pick(kind, as != ImportAs::Replacement, [&session, &worker = desk.host().worker(), as, life = session.life()](std::vector<studio::PickedFile> files) {
        if (!life.expired()) studio::importFiles(session, worker, std::move(files), as);
    });
}

// Adds a clip at the playhead, selects it and opens the panel for it.
void add(Desk& desk, timeline::Content content, const std::function<void(Clip&)>& prepare, panels::PanelPtr (*panel)(Desk&)) {
    Session& session = desk.session();
    timeline::ClipId added = timeline::ClipId::None;
    session.pause();
    session.change([&](Project& project) {
        added = edit::addClip(project, std::move(content), session.playhead(), kNewClip);
        if (prepare) prepare(*project.clip(added));
    });
    session.select(added);
    desk.open(panel(desk));
}

template <panels::PanelPtr (*make)(Desk&)>
void openPanel(Desk& desk) {
    desk.open(make(desk));
}

void selectUnderPlayhead(Desk& desk) {
    Session& session = desk.session();
    const Project& project = session.project();
    const Clip* clip = project.clipAt(project.main(), std::min(session.playhead(), std::max<Micros>(project.duration() - 1, 0)));
    if (clip != nullptr) session.select(clip->id);
}

void split(Desk& desk) {
    Session& session = desk.session();
    timeline::ClipId right = timeline::ClipId::None;
    if (session.change(edit::Editor::Change([&](Project& project) { return edit::split(project, session.selection(), session.playhead(), &right); }))) session.select(right);
}

void freeze(Desk& desk) {
    Session& session = desk.session();
    timeline::ClipId still = timeline::ClipId::None;
    if (session.change(edit::Editor::Change([&](Project& project) { return edit::freezeFrame(project, session.selection(), session.playhead(), kFreeze, &still); }))) session.select(still);
}

void detach(Desk& desk) {
    Session& session = desk.session();
    timeline::ClipId sound = timeline::ClipId::None;
    if (session.change(edit::Editor::Change([&](Project& project) { return edit::detachAudio(project, session.selection(), &sound); }))) session.select(sound);
}

template <Status (*operation)(Project&, timeline::ClipId)>
void apply(Desk& desk) {
    Session& session = desk.session();
    session.change(edit::Editor::Change([&](Project& project) { return operation(project, session.selection()); }));
}

void duplicate(Desk& desk) {
    Session& session = desk.session();
    timeline::ClipId copy = timeline::ClipId::None;
    session.change([&](Project& project) { copy = edit::duplicate(project, session.selection()); });
    session.select(copy);
}

void remove(Desk& desk) {
    Session& session = desk.session();
    session.change([&](Project& project) { edit::remove(project, session.selection()); });
}

// The whole track of the clip, out of sight or silent.
void toggleTrack(Desk& desk) {
    Session& session = desk.session();
    session.change([&](Project& project) {
        timeline::Track* track = project.trackOf(session.selection());
        if (track == nullptr) return;
        if (track->kind == TrackKind::Audio) track->muted = !track->muted;
        else track->hidden = !track->hidden;
    });
}

void toggleLink(Desk& desk) {
    Session& session = desk.session();
    session.change([](Project& project) { project.linked = !project.linked; });
    session.say(session.project().linked ? "What lies over a main clip moves with it" : "Main clips now move alone");
}

panels::PanelPtr writeText(Desk& desk) { return panels::text(desk, true); }
panels::PanelPtr styleText(Desk& desk) { return panels::text(desk, false); }

// ---------------------------------------------------------------- the tables

constexpr Tool kProjectTools[] = {
    {Icon::Edit, "Edit", nullptr, selectUnderPlayhead},
    {Icon::Ratio, "Format", nullptr, openPanel<panels::canvas>},
    {Icon::Media, "Media", nullptr, addMedia},
    {Icon::Overlay, "Overlay", nullptr, [](Desk& desk) { pickInto(desk, PickKind::Visuals, ImportAs::Overlay); }},
    {Icon::Music, "Audio", nullptr, [](Desk& desk) { pickInto(desk, PickKind::Sounds, ImportAs::Sound); }},
    {Icon::Text, "Text", nullptr, [](Desk& desk) { add(desk, timeline::TextContent{.text = panels::kNewText, .style = {.shadow = 0.05f}, .karaoke = {}, .words = {}}, nullptr, writeText); }},
    {Icon::Caption, "Captions", nullptr, openPanel<panels::captions>},
    {Icon::Voice, "Voice", nullptr, openPanel<panels::voice>},
    {Icon::Sticker, "Shapes", nullptr, openPanel<panels::shapes>},
    {Icon::Effect, "Effects", nullptr, [](Desk& desk) { add(desk, timeline::EffectContent{}, [](Clip& clip) { clip.look.effects = {render::makeEffect("glitch")}; }, panels::effect); }},
    {Icon::Filter, "Filters", nullptr, [](Desk& desk) { add(desk, timeline::EffectContent{}, [](Clip& clip) { clip.look.filter = {"warm", 1}; }, panels::filter); }},
    {Icon::Adjust, "Adjust", nullptr, [](Desk& desk) { add(desk, timeline::EffectContent{}, nullptr, panels::adjust); }},
    {Icon::Background, "Backdrops", nullptr, openPanel<panels::backdrops>},
    {Icon::Link, "Link", nullptr, toggleLink},
    {Icon::Settings, "Utilities", nullptr, openPanel<panels::utilities>},
};

// Delete is not here: it always stands at the right, wherever the others are scrolled to.
constexpr Tool kClipTools[] = {
    {Icon::Split, "Split", nullptr, split},
    {Icon::Edit, "Write", [](const Selected& s) { return s.isText(); }, openPanel<writeText>},
    {Icon::Style, "Style", [](const Selected& s) { return s.isText(); }, openPanel<styleText>},
    {Icon::Speed, "Speed", [](const Selected& s) { return s.isMedia() && s.asset() != nullptr && s.asset()->kind != timeline::AssetKind::Image; }, openPanel<panels::speed>},
    {Icon::Reverse, "Reverse", [](const Selected& s) { return s.isMoving(); }, [](Desk& desk) { studio::reverseClip(desk.session(), desk.host().worker()); }},
    {Icon::Steady, "Stabilize", [](const Selected& s) { return s.isMoving() && s.isVideo(); }, openPanel<panels::steady>},
    {Icon::Volume, "Volume", [](const Selected& s) { return timeline::makesSound(s.project, s.clip) || (s.isMedia() && s.asset() != nullptr && s.asset()->hasAudio); }, openPanel<panels::volume>},
    {Icon::Level, "Level", [](const Selected& s) { return s.isMedia() && s.asset() != nullptr && s.asset()->hasAudio; }, [](Desk& desk) { studio::levelVolume(desk.session(), desk.host().worker()); }},
    {Icon::Beat, "Beats", [](const Selected& s) { return s.track == TrackKind::Audio; }, [](Desk& desk) { studio::markBeats(desk.session(), desk.host().worker()); }},
    {Icon::Sticker, "Shape", [](const Selected& s) { return s.clip.as<timeline::ShapeContent>() != nullptr; }, openPanel<panels::shape>},
    {Icon::Points, "Points", [](const Selected& s) { return s.isText() || s.clip.as<timeline::ShapeContent>() != nullptr; }, panels::editPoints},
    {Icon::Keyframe, "Keyframes", nullptr, openPanel<panels::keyframes>},
    {Icon::Animation, "Animation", [](const Selected& s) { return s.isPicture(); }, openPanel<panels::animation>},
    {Icon::Style, "Color", [](const Selected& s) { return s.clip.as<timeline::BackdropContent>() != nullptr; }, openPanel<panels::backdropColor>},
    {Icon::Effect, "Effects", [](const Selected& s) { return s.track != TrackKind::Audio; }, openPanel<panels::effect>},
    {Icon::Filter, "Filters", [](const Selected& s) { return s.track != TrackKind::Audio && !s.isText(); }, openPanel<panels::filter>},
    {Icon::Adjust, "Adjust", [](const Selected& s) { return s.track != TrackKind::Audio && !s.isText(); }, openPanel<panels::adjust>},
    {Icon::Transform, "Transform", [](const Selected& s) { return s.isPicture(); }, openPanel<panels::transform>},
    {Icon::Crop, "Crop", [](const Selected& s) { return s.isMedia() && s.isPicture(); }, openPanel<panels::crop>},
    {Icon::Mask, "Mask", [](const Selected& s) { return s.isPicture() && !s.isText(); }, openPanel<panels::mask>},
    {Icon::Key, "Green screen", [](const Selected& s) { return s.isMedia() && s.isPicture(); }, openPanel<panels::chromaKey>},
    {Icon::Blend, "Blend", [](const Selected& s) { return s.isPicture(); }, openPanel<panels::blend>},
    {Icon::Replace, "Replace", [](const Selected& s) { return s.isMedia() && s.isPicture(); }, [](Desk& desk) { pickInto(desk, PickKind::Visuals, ImportAs::Replacement); }},
    {Icon::Freeze, "Freeze", [](const Selected& s) { return s.isVideo(); }, freeze},
    {Icon::Detach, "Take sound", [](const Selected& s) { return s.isVideo() && timeline::makesSound(s.project, s.clip); }, detach},
    {Icon::Lift, "To overlay", [](const Selected& s) { return s.track == TrackKind::Main && s.isPicture(); }, apply<edit::liftToOverlay>},
    {Icon::Drop, "To main", [](const Selected& s) { return s.track == TrackKind::Overlay && s.isPicture(); }, apply<edit::dropToMain>},
    {Icon::Duplicate, "Duplicate", nullptr, duplicate},
    {Icon::EyeOff, "Track", [](const Selected& s) { return s.track != TrackKind::Main; }, toggleTrack},
};

}  // namespace

void addMedia(Desk& desk) { pickInto(desk, PickKind::Visuals, ImportAs::Main); }

void ToolBar::draw(Painter& p, const Rect& rect) {
    const Session& session = desk_.session();
    const Clip* clip = session.selected();
    if (shownFor_ != session.selection()) scroll_ = {};
    shownFor_ = session.selection();
    p.canvas.fill(rect, color::background, 0);

    std::vector<const Tool*> tools;
    if (clip == nullptr) {
        for (const Tool& tool : kProjectTools) tools.push_back(&tool);
    } else {
        const Selected selected{session.project(), *clip, session.project().trackOf(clip->id)->kind};
        for (const Tool& tool : kClipTools) {
            if (tool.fits == nullptr || tool.fits(selected)) tools.push_back(&tool);
        }
    }

    Rect rest = rect;
    if (clip != nullptr) {
        const Rect back = rest.cutLeft(p.u(38));
        p.canvas.fill(back.inset(p.u(5), p.u(9)), color::raised, p.u(radius::small));
        p.iconButton(back, Icon::Back, [this] { desk_.session().select(timeline::ClipId::None); });
        drawTool(p, rest.cutRight(p.u(kButton)), Icon::Delete, "Delete", color::danger, [this] { remove(desk_); });
        p.canvas.fill({rest.right(), rest.y + p.u(12), p.u(1), rest.h - p.u(24)}, color::line, 0);
    }
    const Painter::Clipped clipped = p.clip(rest);
    p.scroll(rest, scroll_, p.u(kButton) * static_cast<float>(tools.size()), Axis::Across);
    float x = rest.x - scroll_.at;
    for (const Tool* tool : tools) {
        const Rect place{x, rest.y, p.u(kButton), rest.h};
        x += place.w;
        if (!p.visible(place)) continue;
        const bool unlinked = tool->icon == Icon::Link && !session.project().linked;
        drawTool(p, place, unlinked ? Icon::Unlink : tool->icon, tool->label, color::text, [this, tool] { tool->run(desk_); });
    }
}

void ToolBar::drawTool(Painter& p, const Rect& place, Icon icon, std::string_view label, Color ink, Painter::Action action) {
    Rect inner = place.inset(p.u(1), p.u(6));
    p.icon(inner.cutTop(p.u(24)), icon, ink);
    p.label(inner, label, Font::Small, color::muted, Side::Center);
    p.onTap(place, std::move(action));
}

}  // namespace kortavo::ui
