#include <array>

#include "base/files.h"
#include "edit/operations.h"
#include "render/catalog.h"
#include "studio/importer.h"
#include "ui/formats.h"
#include "ui/panels.h"

namespace freecut::ui::panels {
namespace {

using timeline::ClipId;

constexpr Micros kNewClip = 3 * kSecond;

// ---------------------------------------------------------------- backdrops

// Entries of a catalog that become a clip at the playhead.
class AddPanel final : public Panel {
public:
    using Make = std::function<ClipId(timeline::Project&, const std::string& id, Micros at)>;

    AddPanel(Desk& desk, std::string_view title, engine::SampleKind kind, std::vector<Tile> tiles, Make make)
        : Panel(desk), title_(title), kind_(kind), tiles_(std::move(tiles)), make_(std::move(make)) {}

    std::string_view title() const override { return title_; }
    float height() const override { return 272; }

    void draw(Painter& p, Rect rect) override {
        drawTiles(p, rect, host().samples(), kind_, tiles_, "-", false, scroll_, [this](const std::string& id) {
            ClipId added = ClipId::None;
            session().change([&](timeline::Project& project) { added = make_(project, id, session().playhead()); });
            session().select(added);
            desk_.open(backdropColor(desk_));
        });
    }

private:
    std::string_view title_;
    engine::SampleKind kind_;
    std::vector<Tile> tiles_;
    Make make_;
    Scroll scroll_;
};

// ---------------------------------------------------------------- the canvas

class CanvasPanel final : public Panel {
public:
    using Panel::Panel;

    std::string_view title() const override { return "Format"; }
    float height() const override { return 318; }

    void draw(Painter& p, Rect rect) override {
        drawFormats(p, rect.cutTop(p.u(104)));
        rect.cutTop(p.u(8));
        const timeline::Canvas& canvas = session().project().canvas;
        static constexpr std::array<std::string_view, 2> kFits{"Whole picture", "Fill the screen"};
        p.chips(rect.cutTop(p.u(34)), kFits, canvas.fill ? 1 : 0, fits_, [this](int i) { session().change([i](timeline::Project& project) { project.canvas.fill = i == 1; }); });
        rect.cutTop(p.u(6));
        if (canvas.fill) {
            p.paragraph(rect, "The sides that do not fit are cut off. Drag the picture in the preview to choose what stays.", Font::Small, color::muted);
            return;
        }
        studio::Session& session = this->session();
        p.slider(rect.cutTop(p.u(44)), "Blurred", canvas.blur, {0, 1, 0}, percent(canvas.blur),
                 [&session](float to) { session.tweakProject("canvas blur", [to](timeline::Project& project) { project.canvas.blur = to; }); }, [&session] { session.release(); });
        drawColors(p, rect.cutTop(p.u(44)), canvas.background, colors_, [this](Color to) {
            this->session().change([to](timeline::Project& project) {
                project.canvas.background = to;
                project.canvas.blur = 0;
            });
        });
    }

private:
    void drawFormats(Painter& p, const Rect& rect) {
        const timeline::Canvas& canvas = session().project().canvas;
        const float width = p.u(84), gap = p.u(8);
        const Painter::Clipped clipped = p.clip(rect);
        p.scroll(rect, formats_, (width + gap) * static_cast<float>(kFormats.size()) - gap, Axis::Across);
        float x = rect.x - formats_.at;
        for (const Format& format : kFormats) {
            const Rect place{x, rect.y, width, rect.h};
            x += width + gap;
            if (!p.visible(place)) continue;
            const bool on = canvas.ratioWidth == format.width && canvas.ratioHeight == format.height;
            p.canvas.fill(place, on ? color::accent : color::raised, p.u(radius::medium));
            const Color ink = on ? color::onAccent : color::text;
            Rect inner = place.inset(p.u(3), p.u(8));
            const Rect box = inner.cutTop(p.u(44));
            const float most = p.u(40), ratio = static_cast<float>(format.width) / static_cast<float>(format.height);
            const float w = ratio > 1 ? most : most * ratio, h = ratio > 1 ? most / ratio : most;
            p.canvas.outline({box.center().x - w / 2, box.center().y - h / 2, w, h}, ink, p.u(4), p.u(1.8f));
            p.label(inner.cutTop(p.u(24)), format.ratio, Font::Body, ink, Side::Center);
            p.label(inner, format.places, Font::Small, on ? color::onAccent : color::muted, Side::Center);
            p.onTap(place, [this, &format] {
                session().change([&format](timeline::Project& project) {
                    project.canvas.ratioWidth = format.width;
                    project.canvas.ratioHeight = format.height;
                });
            });
        }
    }

    Scroll formats_, fits_, colors_;
};

// ---------------------------------------------------------------- a voice over the movie

class VoicePanel final : public Panel {
public:
    explicit VoicePanel(Desk& desk) : Panel(desk) {}
    ~VoicePanel() override {
        if (recording_) stop();
    }

    std::string_view title() const override { return "Voice over"; }
    float height() const override { return 212; }

    void draw(Painter& p, Rect rect) override {
        engine::SoundRecorder& recorder = session().tools().recorder;
        const Rect circle = rect.cutTop(p.u(92)).centered(p.u(72));
        if (recording_) {
            const float swell = p.u(4 + 16 * std::min(recorder.level() * 2, 1.0f));
            p.canvas.fill(circle.inset(-swell, -swell), color::accent.withAlpha(0.25f), circle.w / 2 + swell);
            p.keepMoving();
        }
        p.canvas.outline(circle, color::bright, circle.w / 2, p.u(3));
        const Rect dot = circle.inset(p.u(recording_ ? 23 : 8), p.u(recording_ ? 23 : 8));
        p.canvas.fill(dot, color::accent, recording_ ? p.u(5) : dot.w / 2);
        p.onTap(circle, [this] {
            if (recording_) stop();
            else start();
        });
        p.label(rect.cutTop(p.u(26)), recording_ ? preciseClockText(session().playhead() - from_) : "Tap and speak", Font::Body, color::text, Side::Center);
        p.label(rect.cutTop(p.u(20)), "With headphones, only your voice is recorded", Font::Small, color::faint, Side::Center);
    }

private:
    void start() {
        Panel::session().pause();
        studio::Tools& tools = session().tools();
        path_ = files::freePath(tools.store.mediaFolder(session().id()), "Voice.wav");
        tools.recorder.start(path_, [this, alive = std::weak_ptr<bool>(alive_)](const Status& status) {
            if (alive.expired()) return;
            if (!status.ok()) {
                session().say(status);
                return;
            }
            recording_ = true;
            from_ = session().playhead();
            session().play();
        });
    }

    void stop() {
        recording_ = false;
        session().pause();
        if (const Status status = session().tools().recorder.stop(); !status.ok()) session().say(status);
        else studio::addRecording(session(), path_, from_);
    }

    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);  // the answer about the permission may come late
    bool recording_ = false;
    std::string path_;
    Micros from_ = 0;
};

}  // namespace

PanelPtr backdrops(Desk& desk) {
    return std::make_unique<AddPanel>(desk, "Backdrops", engine::SampleKind::Backdrop, tilesOf(render::patterns()), [](timeline::Project& project, const std::string& id, Micros at) {
        return edit::insertContentIntoMain(project, timeline::BackdropContent{id, Color::fromHex(0x1D1F2B), Color::fromHex(0xC9B79C)}, at, kNewClip);
    });
}

PanelPtr canvas(Desk& desk) { return std::make_unique<CanvasPanel>(desk); }
PanelPtr voice(Desk& desk) { return std::make_unique<VoicePanel>(desk); }

}  // namespace freecut::ui::panels
