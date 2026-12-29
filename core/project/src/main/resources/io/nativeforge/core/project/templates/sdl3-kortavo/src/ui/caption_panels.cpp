#include <algorithm>
#include <array>

#include "captions/caption_track.h"
#include "captions/languages.h"
#include "captions/speech_model.h"
#include "studio/captioning.h"
#include "ui/panels.h"

namespace kortavo::ui::panels {
namespace {

using timeline::TrackKind;

// Asks before captions the user has are thrown away.
void replace(Host& host, bool any, std::function<void()> action) {
    if (!any) action();
    else host.ask(Dialog::confirm("Replace the captions?", "The ones there are now go. Undo brings them back.", "Replace", std::move(action)));
}

// A row that leads somewhere: an icon, a name and a line about it.
void drawEntry(Painter& p, const Rect& row, Icon icon, std::string_view name, std::string_view about, Painter::Action action) {
    p.canvas.fill(row, color::raised, p.u(radius::medium));
    Rect inner = row.inset(p.u(12), p.u(7));
    p.icon(inner.cutLeft(p.u(26)), icon, color::accent);
    inner.cutLeft(p.u(12));
    p.label(inner.cutTop(inner.h / 2), name);
    p.label(inner, about, Font::Small, color::muted);
    p.onTap(row, std::move(action));
}

// ---------------------------------------------------------------- all captions

class CaptionPanel final : public Panel {
public:
    using Panel::Panel;

    std::string_view title() const override { return "Captions"; }
    float height() const override { return 330; }

    void draw(Painter& p, Rect rect) override {
        const std::vector<std::string> languages = captions::languagesOf(session().project());
        if (std::find(languages.begin(), languages.end(), language_) == languages.end()) language_ = languages.empty() ? "" : languages.front();

        Rect buttons = rect.cutTop(p.u(38));
        const float gap = p.u(8), width = (buttons.w - 3 * gap) / 4;
        const auto button = [&](std::string_view label, Painter::Action action, ButtonStyle style = ButtonStyle::Plain) {
            p.button(buttons.cutLeft(width), label, std::move(action), style);
            buttons.cutLeft(gap);
        };
        button("Add", [this] { add(); }, ButtonStyle::Accent);
        button("Style", [this] { restyle(); });
        button("Import", [this] { import(); });
        button("Export", [this] { chooseFormat(); });
        rect.cutTop(p.u(8));
        if (!languages.empty()) {
            drawLanguages(p, rect.cutTop(p.u(34)), languages);
            rect.cutTop(p.u(6));
        }

        Column rows(p, rect, scroll_, length_);
        for (const auto& transcriber : session().tools().transcribers) {
            drawEntry(p, rows.row(56).inset(0, p.u(3)), transcriber->needsModel() ? Icon::Caption : Icon::Listen, transcriber->name(), transcriber->description(), [this, transcriber] { listen(transcriber); });
        }
        for (const timeline::Track& track : session().project().tracks) {
            if (track.kind != TrackKind::Caption || track.language != language_) continue;
            for (const timeline::Clip& clip : track.clips) drawCaption(p, rows.row(36), clip);
        }
    }

private:
    void drawLanguages(Painter& p, Rect rect, const std::vector<std::string>& languages) {
        if (languages.size() > 1) p.iconButton(rect.cutRight(p.u(34)), Icon::Delete, [this] { session().change([this](timeline::Project& project) { captions::removeLanguage(project, language_); }); }, color::muted);
        std::vector<std::string_view> names;
        for (const std::string& code : languages) names.push_back(captions::languageName(code));
        names.push_back("+ Language");
        const auto current = std::find(languages.begin(), languages.end(), language_) - languages.begin();
        p.chips(rect, names, static_cast<int>(current), chips_, [this, languages](int i) {
            if (static_cast<size_t>(i) < languages.size()) language_ = languages[static_cast<size_t>(i)];
            else desk_.open(translate(desk_, language_));
        });
    }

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

    // The caption at the playhead, or the first one.
    const timeline::Clip* nearest() const {
        const timeline::Clip* first = nullptr;
        for (const timeline::Track& track : session().project().tracks) {
            if (track.kind != TrackKind::Caption || track.language != language_ || track.clips.empty()) continue;
            if (const timeline::Clip* here = session().project().clipAt(track, session().playhead())) return here;
            if (first == nullptr) first = &track.clips.front();
        }
        return first;
    }

    void add() {
        const Micros at = session().playhead();
        session().change([&](timeline::Project& project) { captions::addToProject(project, {{at, at + 2 * kSecond, "", {}}}, false, language_); });
        if (const timeline::Clip* clip = nearest()) session().select(clip->id);
        desk_.open(ui::panels::text(desk_, true));
    }

    void restyle() {
        const timeline::Clip* clip = nearest();
        if (clip == nullptr) return session().say("There are no captions yet");
        if (!clip->covers(session().playhead())) session().seek(clip->start);
        session().select(clip->id);
        desk_.open(ui::panels::text(desk_, false));
    }

    void import() {
        session().tools().phone.pick(studio::PickKind::Subtitles, false, [&host = host(), &session = session(), life = session().life()](std::vector<studio::PickedFile> files) {
            if (files.empty() || life.expired()) return;
            const bool any = !captions::fromProject(session.project(), "").empty();
            replace(host, any, [&session, file = files.front()] { studio::importSubtitles(session, file, true); });
        });
    }

    void listen(const std::shared_ptr<captions::Transcriber>& transcriber) {
        if (transcriber->needsModel()) return desk_.open(writeCaptions(desk_));
        replace(host(), !captions::languagesOf(session().project()).empty(),
                [&session = session(), &worker = host().worker(), transcriber] { studio::transcribe(session, worker, transcriber, {}); });
    }

    void chooseFormat() {
        const auto choice = [this](std::string label, std::string extension) {
            return Dialog::Choice{std::move(label), Icon::Caption, [&session = session(), extension = std::move(extension), language = language_] { studio::exportSubtitles(session, extension, language); }};
        };
        host().ask(Dialog::menu("Export captions", {choice("SubRip (.srt)", ".srt"), choice("WebVTT (.vtt)", ".vtt")}));
    }

    std::string language_;
    Scroll scroll_, chips_;
    float length_ = 0;
};

// ---------------------------------------------------------------- captions written by a recognizer

class WritePanel final : public Panel {
public:
    using Panel::Panel;

    std::string_view title() const override { return "Auto captions"; }
    float height() const override { return 330; }

    void draw(Painter& p, Rect rect) override {
        if (studio::hasModel(session().tools()) && !choosing_) drawWishes(p, rect);
        else drawModels(p, rect);
    }

private:
    storage::PreferencesFile& preferences() const { return session().tools().preferences; }

    void drawWishes(Painter& p, Rect rect) {
        const storage::Preferences& now = preferences().get();
        p.button(rect.cutBottom(p.u(size::button)), "Write them", [this] { write(); }, ButtonStyle::Accent, Icon::Caption);
        rect.cutBottom(p.u(8));
        Column rows(p, rect, scroll_, length_);
        p.label(rows.row(28), "Spoken language", Font::Small, color::muted);
        std::vector<std::string_view> names{"Find it out"};
        int current = 0;
        const std::string spoken = studio::spokenLanguage(session().tools());
        for (const captions::Language& language : captions::languages()) {
            if (language.code == spoken) current = static_cast<int>(names.size());
            names.push_back(language.name);
        }
        p.chips(rows.row(36).inset(0, p.u(1)), names, current, languages_, [this](int i) {
            preferences().change([i](storage::Preferences& to) { to.speechLanguage = i == 0 ? "auto" : std::string(captions::languages()[static_cast<size_t>(i - 1)].code); });
        });
        p.toggle(rows.row(48), "English translation too", now.speechToEnglish, [this] { preferences().change([](storage::Preferences& to) { to.speechToEnglish = !to.speechToEnglish; }); });
        const Rect about = rows.row(52);
        p.paragraph(about, "Other languages: + Language in the captions. All is done on this phone. A long movie takes a while.", Font::Small, color::muted);
        p.button(rows.row(38).inset(0, p.u(1)), "Another model", [this] { choosing_ = true; });
    }

    void drawModels(Painter& p, Rect rect) {
        Rect buttons = rect.cutBottom(p.u(size::button));
        const float half = (buttons.w - p.u(8)) / 2;
        p.button(buttons.cutLeft(half), "I have a file", [this] { choose(); }, ButtonStyle::Plain, Icon::Import);
        p.button(buttons.cutRight(half), "In the browser", [this] {
            if (const Status status = session().tools().phone.openPage(std::string(captions::kModelPage)); !status.ok()) session().say(status);
        });
        rect.cutBottom(p.u(8));
        Column rows(p, rect, scroll_, length_);
        p.paragraph(rows.row(34), "It needs a speech model, once. Tap one to download it. What is said never leaves this phone.", Font::Small, color::muted);
        // First the ones that know the language the user speaks.
        const std::string spoken = studio::spokenLanguage(session().tools());
        for (const bool fitting : {true, false}) {
            for (const captions::SpeechModel& model : captions::speechModels()) {
                if ((spoken == "en" || model.many) != fitting) continue;
                drawEntry(p, rows.row(50).inset(0, p.u(3)), Icon::Save, std::string(model.name) + "  \u00B7  " + std::string(model.size), model.about, [this, &model] {
                    choosing_ = false;
                    studio::downloadModel(session(), host().worker(), model);
                });
            }
        }
    }

    void choose() {
        session().tools().phone.pick(studio::PickKind::Models, false, [&worker = host().worker(), &session = session(), life = session().life()](std::vector<studio::PickedFile> files) {
            if (!files.empty() && !life.expired()) studio::importModel(session, worker, files.front());
        });
        choosing_ = false;
    }

    void write() {
        const captions::Transcribers& all = session().tools().transcribers;
        const auto found = std::find_if(all.begin(), all.end(), [](const auto& transcriber) { return transcriber->needsModel(); });
        if (found == all.end()) return;
        const storage::Preferences& now = preferences().get();
        const captions::Request request{studio::spokenLanguage(session().tools()), now.speechToEnglish};
        replace(host(), !captions::languagesOf(session().project()).empty(),
                [&session = session(), &worker = host().worker(), transcriber = *found, request] { studio::transcribe(session, worker, transcriber, request); });
        desk_.open(captions(desk_));
    }

    bool choosing_ = false;
    Scroll scroll_, languages_;
    float length_ = 0;
};

// ---------------------------------------------------------------- another language

class TranslationPanel final : public Panel {
public:
    TranslationPanel(Desk& desk, std::string from) : Panel(desk), from_(std::move(from)), to_(from_ == "en" ? "es" : "en") {}

    std::string_view title() const override { return "Another language"; }
    float height() const override { return 250; }

    void draw(Painter& p, Rect rect) override {
        std::vector<std::string_view> names;
        int current = 0;
        for (const captions::Language& language : captions::languages()) {
            if (language.code == to_) current = static_cast<int>(names.size());
            names.push_back(language.name);
        }
        p.chips(rect.cutTop(p.u(34)), names, current, languages_, [this](int i) { to_ = captions::languages()[static_cast<size_t>(i)].code; });
        rect.cutTop(p.u(10));
        p.paragraph(rect.cutTop(p.u(56)), "Copy the lines, give them to any translator or assistant, copy the answer and paste it here. The times stay, and both languages are seen.",
                    Font::Small, color::muted);
        Rect buttons = rect.cutTop(p.u(44));
        const float gap = p.u(8), width = (buttons.w - gap) / 2;
        p.button(buttons.cutLeft(width), "1. Copy", [this] { studio::copyForTranslation(session(), from_, to_); }, ButtonStyle::Accent, Icon::Duplicate);
        buttons.cutLeft(gap);
        p.button(buttons, "2. Paste", [this] { paste(); }, ButtonStyle::Accent, Icon::Paste);
    }

private:
    void paste() {
        studio::pasteTranslation(session(), from_, to_);
        if (!captions::fromProject(session().project(), to_).empty()) desk_.open(captions(desk_));
    }

    std::string from_, to_;
    Scroll languages_;
};

}  // namespace

PanelPtr captions(Desk& desk) { return std::make_unique<CaptionPanel>(desk); }
PanelPtr writeCaptions(Desk& desk) { return std::make_unique<WritePanel>(desk); }
PanelPtr translate(Desk& desk, const std::string& from) { return std::make_unique<TranslationPanel>(desk, from); }

}  // namespace kortavo::ui::panels
