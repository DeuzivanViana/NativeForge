#include <array>
#include <cmath>
#include <cstdio>

#include "edit/operations.h"
#include "render/catalog.h"
#include "ui/panels.h"

namespace claquete::ui::panels {
namespace {

using timeline::Clip;

std::string secondsText(Micros time) {
    char text[16];
    std::snprintf(text, sizeof text, "%.1fs", toSeconds(time));
    return text;
}

// ---------------------------------------------------------------- speed

class SpeedPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Speed"; }
    float height() const override { return 208; }
    bool stillFits() const override { return ClipPanel::stillFits() && clip().as<timeline::MediaContent>() != nullptr; }

    void draw(Painter& p, Rect rect) override {
        const auto& media = *clip().as<timeline::MediaContent>();
        static constexpr std::array<std::string_view, 8> kNames{"0.25x", "0.5x", "0.75x", "1x", "1.5x", "2x", "3x", "4x"};
        static constexpr std::array<double, 8> kSpeeds{0.25, 0.5, 0.75, 1, 1.5, 2, 3, 4};
        const auto known = std::find(kSpeeds.begin(), kSpeeds.end(), media.speed);
        p.chips(rect.cutTop(p.u(34)), kNames, known == kSpeeds.end() ? -1 : static_cast<int>(known - kSpeeds.begin()), chips_, [this](int i) { set(kSpeeds[static_cast<size_t>(i)]); });
        rect.cutTop(p.u(8));
        // Each doubling is the same way on the line.
        char shown[16];
        std::snprintf(shown, sizeof shown, "%.2fx", media.speed);
        studio::Session& session = this->session();
        p.slider(rect.cutTop(p.u(Column::kRow)), "Speed", static_cast<float>(std::log2(media.speed)), {-3, 3, 0}, shown,
                 [&session](float to) {
                     const double speed = std::round(std::exp2(to) * 20) / 20;
                     session.tweakProject("speed", [&](timeline::Project& project) { edit::setSpeed(project, session.selection(), std::max(speed, 0.1)); });
                 },
                 [&session] { session.release(); });
        toggle(p, rect.cutTop(p.u(Column::kRow)), "Keep the pitch of voices", media.keepPitch, [](Clip& c) {
            auto& m = *c.as<timeline::MediaContent>();
            m.keepPitch = !m.keepPitch;
        });
    }

private:
    void set(double speed) const {
        session().change([&](timeline::Project& project) { edit::setSpeed(project, session().selection(), speed); });
    }

    Scroll chips_;
};

// ---------------------------------------------------------------- volume

class VolumePanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Volume"; }
    float height() const override { return 208; }

    void draw(Painter& p, Rect rect) override {
        const timeline::Sound& sound = clip().sound;
        const float half = static_cast<float>(toSeconds(clip().duration)) / 2, longest = std::min(half, 10.0f);
        const float volume = sound.volume.at(local());
        tune(p, rect.cutTop(p.u(Column::kRow)), "Volume", volume, {0, 2, 1}, percent(volume), [](Clip& c, Micros at, float to) { c.sound.volume.set(at, to); });
        tune(p, rect.cutTop(p.u(Column::kRow)), "Fade in", static_cast<float>(toSeconds(sound.fadeIn)), {0, longest, 0}, secondsText(sound.fadeIn),
             [](Clip& c, Micros, float to) { c.sound.fadeIn = fromSeconds(to); });
        tune(p, rect.cutTop(p.u(Column::kRow)), "Fade out", static_cast<float>(toSeconds(sound.fadeOut)), {0, longest, 0}, secondsText(sound.fadeOut),
             [](Clip& c, Micros, float to) { c.sound.fadeOut = fromSeconds(to); });
        toggle(p, rect.cutTop(p.u(Column::kRow)), "Mute", sound.muted, [](Clip& c) { c.sound.muted = !c.sound.muted; });
    }
};

// ---------------------------------------------------------------- animation

class AnimationPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Animation"; }
    float height() const override { return 262; }

    void draw(Painter& p, Rect rect) override {
        static constexpr std::array<std::string_view, 3> kTabs{"In", "Out", "All the time"};
        p.chips(rect.cutTop(p.u(32)), kTabs, tab_, tabs_, [this](int i) { tab_ = i; });
        rect.cutTop(p.u(8));
        const timeline::Motion& motion = clip().look.motion;
        if (tab_ < 2) {
            const bool in = tab_ == 0;
            const Micros time = in ? motion.inTime : motion.outTime;
            const float most = std::max(static_cast<float>(toSeconds(clip().duration)) / 2, 0.2f);
            tune(p, rect.cutBottom(p.u(Column::kRow)), "Length", static_cast<float>(toSeconds(time)), {0.1f, std::min(most, 5.0f), 0.1f}, secondsText(time),
                 [in](Clip& c, Micros, float to) { (in ? c.look.motion.inTime : c.look.motion.outTime) = fromSeconds(to); });
        }
        drawEntries(p, rect, motion);
    }

private:
    void drawEntries(Painter& p, const Rect& rect, const timeline::Motion& motion) {
        std::vector<Tile> entries{{"", "None"}};
        if (tab_ == 2) {
            for (const render::LoopEntry& entry : render::loops()) entries.push_back({entry.id, entry.label});
        } else {
            const bool isText = clip().as<timeline::TextContent>() != nullptr;
            for (const render::EntranceEntry& entry : render::entrances()) {
                if (!entry.textOnly || isText) entries.push_back({entry.id, entry.label});
            }
        }
        const std::string& current = tab_ == 0 ? motion.in : tab_ == 1 ? motion.out : motion.loop;
        constexpr int kColumns = 3;
        const float gap = p.u(7), width = (rect.w - gap * (kColumns - 1)) / kColumns, height = p.u(36);
        const Painter::Clipped clipped = p.clip(rect);
        p.scroll(rect, list_, static_cast<float>((entries.size() + kColumns - 1) / kColumns) * (height + gap), Axis::Down);
        for (size_t i = 0; i < entries.size(); i++) {
            const Rect place{rect.x + static_cast<float>(i % kColumns) * (width + gap), rect.y + static_cast<float>(i / kColumns) * (height + gap) - list_.at, width, height};
            if (!p.visible(place)) continue;
            const bool on = entries[i].id == current;
            p.canvas.fill(place, on ? color::text : color::raised, p.u(radius::medium));
            p.label(place.inset(p.u(6), 0), entries[i].label, Font::Body, on ? color::background : color::text, Side::Center);
            p.onTap(place, [this, id = std::string(entries[i].id)] { pick(id); });
        }
    }

    void pick(const std::string& id) {
        apply([&](Clip& c) { (tab_ == 0 ? c.look.motion.in : tab_ == 1 ? c.look.motion.out : c.look.motion.loop) = id; });
        // Shows it at once, from just before.
        const Clip& c = clip();
        session().seek(tab_ == 1 ? std::max(c.start, c.end() - c.look.motion.outTime - kSecond / 4) : c.start);
        if (!id.empty()) session().play();
    }

    int tab_ = 0;
    Scroll tabs_, list_;
};

// ---------------------------------------------------------------- place, size, turn

class TransformPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Transform"; }
    float height() const override { return 268; }

    void draw(Painter& p, Rect rect) override {
        const timeline::Transform& t = clip().look.transform;
        const Micros at = local();
        Rect buttons = rect.cutBottom(p.u(38));
        const float gap = p.u(8), width = (buttons.w - 2 * gap) / 3;
        p.button(buttons.cutLeft(width), "Mirror", [this] { apply([](Clip& c) { c.look.transform.flipX = !c.look.transform.flipX; }); }, ButtonStyle::Plain, Icon::Flip);
        buttons.cutLeft(gap);
        p.button(buttons.cutLeft(width), "Flip", [this] { apply([](Clip& c) { c.look.transform.flipY = !c.look.transform.flipY; }); });
        buttons.cutLeft(gap);
        p.button(buttons, "Reset", [this] { apply([](Clip& c) { c.look.transform = {}; }); });
        rect.cutBottom(p.u(6));

        Column rows(p, rect, scroll_, length_);
        const float scale = t.scale.at(at), rotation = t.rotation.at(at), x = t.x.at(at), y = t.y.at(at), opacity = t.opacity.at(at);
        // Twice as large and half as large are as far from the middle.
        tune(p, rows.row(), "Size", std::log2(scale), {-3, 3, 0}, percent(scale), [](Clip& c, Micros l, float to) { c.look.transform.scale.set(l, std::exp2(to)); });
        tune(p, rows.row(), "Turn", rotation, {-180, 180, 0}, std::to_string(std::lround(rotation)) + "°", [](Clip& c, Micros l, float to) { c.look.transform.rotation.set(l, to); });
        tune(p, rows.row(), "Across", x, {-1, 1, 0}, percent(x, true), [](Clip& c, Micros l, float to) { c.look.transform.x.set(l, to); });
        tune(p, rows.row(), "Down", y, {-1, 1, 0}, percent(y, true), [](Clip& c, Micros l, float to) { c.look.transform.y.set(l, to); });
        tune(p, rows.row(), "Opacity", opacity, {0, 1, 1}, percent(opacity), [](Clip& c, Micros l, float to) { c.look.transform.opacity.set(l, to); });
    }

private:
    Scroll scroll_;
    float length_ = 0;
};

// ---------------------------------------------------------------- how it mixes with what is below

class BlendPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Opacity and blend"; }
    float height() const override { return 146; }

    void draw(Painter& p, Rect rect) override {
        static constexpr std::array<std::string_view, 6> kNames{"Normal", "Screen", "Multiply", "Add", "Darken", "Lighten"};  // as timeline::Blend
        const float opacity = clip().look.transform.opacity.at(local());
        tune(p, rect.cutTop(p.u(Column::kRow)), "Opacity", opacity, {0, 1, 1}, percent(opacity), [](Clip& c, Micros l, float to) { c.look.transform.opacity.set(l, to); });
        rect.cutTop(p.u(8));
        p.chips(rect.cutTop(p.u(34)), kNames, static_cast<int>(clip().look.blend), chips_, [this](int i) { apply([i](Clip& c) { c.look.blend = static_cast<timeline::Blend>(i); }); });
    }

private:
    Scroll chips_;
};

}  // namespace

PanelPtr speed(Desk& desk) { return std::make_unique<SpeedPanel>(desk); }
PanelPtr volume(Desk& desk) { return std::make_unique<VolumePanel>(desk); }
PanelPtr animation(Desk& desk) { return std::make_unique<AnimationPanel>(desk); }
PanelPtr transform(Desk& desk) { return std::make_unique<TransformPanel>(desk); }
PanelPtr blend(Desk& desk) { return std::make_unique<BlendPanel>(desk); }

}  // namespace claquete::ui::panels
