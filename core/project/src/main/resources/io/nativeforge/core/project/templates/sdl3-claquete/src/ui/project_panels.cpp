#include <array>

#include "base/files.h"
#include "captions/caption_track.h"
#include "edit/operations.h"
#include "render/catalog.h"
#include "studio/captioning.h"
#include "studio/importer.h"
#include "ui/panels.h"

namespace claquete::ui::panels {
namespace {

using timeline::ClipId;

constexpr Micros kNewClip = 3 * kSecond;

// ---------------------------------------------------------------- stickers and backdrops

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
            desk_.open(shapeColor(desk_));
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

    std::string_view title() const override { return "Canvas"; }
    float height() const override { return 232; }

    void draw(Painter& p, Rect rect) override {
        static constexpr std::array<std::string_view, 8> kNames{"9:16", "16:9", "1:1", "4:5", "4:3", "3:4", "2:1", "21:9"};
        static constexpr std::array<std::pair<int, int>, 8> kRatios{{{9, 16}, {16, 9}, {1, 1}, {4, 5}, {4, 3}, {3, 4}, {2, 1}, {21, 9}}};
        const timeline::Canvas& canvas = session().project().canvas;
        const auto now = std::find(kRatios.begin(), kRatios.end(), std::pair(canvas.ratioWidth, canvas.ratioHeight));
        p.chips(rect.cutTop(p.u(34)), kNames, now == kRatios.end() ? -1 : static_cast<int>(now - kRatios.begin()), ratios_, [this](int i) {
            session().change([i](timeline::Project& project) {
                project.canvas.ratioWidth = kRatios[static_cast<size_t>(i)].first;
                project.canvas.ratioHeight = kRatios[static_cast<size_t>(i)].second;
            });
        });
        p.label(rect.cutTop(p.u(34)), "What shows where the picture ends", Font::Small, color::muted);
        drawColors(p, rect.cutTop(p.u(44)), canvas.background, colors_, [this](Color to) {
            session().change([to](timeline::Project& project) {
                project.canvas.background = to;
                project.canvas.blur = 0;
            });
        });
        studio::Session& session = this->session();
        p.slider(rect.cutTop(p.u(44)), "Blurred", canvas.blur, {0, 1, 0}, percent(canvas.blur),
                 [&session](float to) { session.tweakProject("canvas blur", [to](timeline::Project& project) { project.canvas.blur = to; }); }, [&session] { session.release(); });
    }

private:
    Scroll ratios_, colors_;
};

// ---------------------------------------------------------------- captions

class CaptionPanel final : public Panel {
public:
    using Panel::Panel;

    std::string_view title() const override { return "Captions"; }
    float height() const override { return 312; }

    void draw(Painter& p, Rect rect) override {
        Rect buttons = rect.cutTop(p.u(38));
        const float gap = p.u(8), width = (buttons.w - 2 * gap) / 3;
        p.button(buttons.cutLeft(width), "Add", [this] { add(); }, ButtonStyle::Accent, Icon::Add);
        buttons.cutLeft(gap);
        p.button(buttons.cutLeft(width), "Import", [this] { import(); });
        buttons.cutLeft(gap);
        p.button(buttons, "Export", [this] { chooseFormat(); });
        rect.cutTop(p.u(8));

        Column rows(p, rect, scroll_, length_);
        for (const auto& transcriber : session().tools().transcribers) {
            const Rect row = rows.row(56).inset(0, p.u(3));
            p.canvas.fill(row, color::raised, p.u(radius::medium));
            Rect inner = row.inset(p.u(12), p.u(7));
            p.icon(inner.cutLeft(p.u(26)), Icon::Listen, color::accent);
            inner.cutLeft(p.u(12));
            p.label(inner.cutTop(inner.h / 2), transcriber->name());
            p.label(inner, transcriber->description(), Font::Small, color::muted);
            p.onTap(row, [this, transcriber] { listen(transcriber); });
        }
        for (const timeline::Track& track : session().project().tracks) {
            if (track.kind != timeline::TrackKind::Caption) continue;
            for (const timeline::Clip& clip : track.clips) drawCaption(p, rows.row(36), clip);
        }
    }

private:
    void drawCaption(Painter& p, const Rect& row, const timeline::Clip& clip) {
        if (!p.visible(row)) return;
        if (clip.covers(session().playhead())) p.canvas.fill(row, color::raised, p.u(radius::small));
        Rect inner = row.inset(p.u(8), 0);
        const std::string& text = clip.as<timeline::TextContent>()->text;
        const bool blank = text.empty() || text == captions::kToBeWritten;
        p.label(inner.cutLeft(p.u(58)), preciseClockText(clip.start), Font::Small, color::muted);
        p.label(inner, blank ? "Tap to write" : text, Font::Body, blank ? color::faint : color::text);
        p.onTap(row, [this, id = clip.id, start = clip.start] {
            session().seek(start);
            session().select(id);
            desk_.open(ui::panels::text(desk_, true));
        });
    }

    bool any() const { return !captions::fromProject(session().project()).empty(); }

    void add() {
        const Micros at = session().playhead();
        session().change([&](timeline::Project& project) { captions::addToProject(project, {{at, at + 2 * kSecond, "", {}}}, false); });
        for (const timeline::Track& track : session().project().tracks) {
            const timeline::Clip* clip = track.kind == timeline::TrackKind::Caption ? session().project().clipAt(track, at) : nullptr;
            if (clip != nullptr) session().select(clip->id);
        }
        desk_.open(ui::panels::text(desk_, true));
    }

    // Asks before captions the user has are thrown away.
    static void replace(Host& host, const studio::Session& session, std::function<void()> action) {
        if (captions::fromProject(session.project()).empty()) action();
        else host.ask(Dialog::confirm("Replace the captions?", "The ones there are now go. Undo brings them back.", "Replace", std::move(action)));
    }

    void import() {
        session().tools().phone.pick(studio::PickKind::Subtitles, false, [&host = host(), &session = session(), life = session().life()](std::vector<studio::PickedFile> files) {
            if (files.empty() || life.expired()) return;
            replace(host, session, [&session, file = files.front()] { studio::importSubtitles(session, file, true); });
        });
    }

    void listen(const std::shared_ptr<captions::Transcriber>& transcriber) {
        replace(host(), session(), [&session = session(), &worker = host().worker(), transcriber] { studio::transcribe(session, worker, transcriber); });
    }

    void chooseFormat() {
        if (!any()) {
            session().say("There are no captions yet");
            return;
        }
        host().ask(Dialog::menu("Export captions", {{"SubRip (.srt)", Icon::Caption, [&session = session()] { studio::exportSubtitles(session, ".srt"); }},
                                                    {"WebVTT (.vtt)", Icon::Caption, [&session = session()] { studio::exportSubtitles(session, ".vtt"); }}}));
    }

    Scroll scroll_;
    float length_ = 0;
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

PanelPtr stickers(Desk& desk) {
    return std::make_unique<AddPanel>(desk, "Stickers", engine::SampleKind::Shape, tilesOf(render::shapes()),
                                      [](timeline::Project& project, const std::string& id, Micros at) { return edit::addClip(project, timeline::ShapeContent{id, color::accent}, at, kNewClip); });
}

PanelPtr backdrops(Desk& desk) {
    return std::make_unique<AddPanel>(desk, "Backdrops", engine::SampleKind::Backdrop, tilesOf(render::patterns()), [](timeline::Project& project, const std::string& id, Micros at) {
        return edit::insertContentIntoMain(project, timeline::BackdropContent{id, Color::fromHex(0x28145A), Color::fromHex(0xFF7A3D)}, at, kNewClip);
    });
}

PanelPtr canvas(Desk& desk) { return std::make_unique<CanvasPanel>(desk); }
PanelPtr captions(Desk& desk) { return std::make_unique<CaptionPanel>(desk); }
PanelPtr voice(Desk& desk) { return std::make_unique<VoicePanel>(desk); }

}  // namespace claquete::ui::panels
