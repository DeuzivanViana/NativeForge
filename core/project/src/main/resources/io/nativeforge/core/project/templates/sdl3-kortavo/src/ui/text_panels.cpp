#include <array>

#include "captions/caption_track.h"
#include "render/catalog.h"
#include "ui/panels.h"

namespace kortavo::ui::panels {
namespace {

using timeline::Clip;
using timeline::TextContent;
using timeline::TextStyle;

bool isPlaceholder(const std::string& text) { return text == kNewText || text == captions::kToBeWritten; }

// What a text says and how it looks. Captions all look the same, so a change of one goes to every one.
class TextPanel final : public ClipPanel {
public:
    TextPanel(Desk& desk, bool writing) : ClipPanel(desk), field_(isPlaceholder(content().text) ? std::string() : content().text, true), tab_(writing ? Tab::Write : Tab::Ready) {}

    std::string_view title() const override { return isCaption() ? "Style of the captions" : "Text"; }
    float height() const override { return tab_ == Tab::Write ? 190 : 262; }
    bool stillFits() const override { return ClipPanel::stillFits() && clip().as<TextContent>() != nullptr; }
    bool wantsKeyboard() const override { return tab_ == Tab::Write; }

    void onText(std::string_view text) override {
        if (tab_ != Tab::Write) return;
        field_.insert(text);
        store();
    }
    bool onKey(Key key) override {
        if (tab_ != Tab::Write || !field_.onKey(key)) return false;
        store();
        return true;
    }

    void draw(Painter& p, Rect rect) override {
        static constexpr std::array<std::string_view, 6> kTabs{"Write", "Ready", "Style", "Font", "Color", "Words"};
        p.chips(rect.cutTop(p.u(32)), kTabs, static_cast<int>(tab_), tabs_, [this](int i) {
            tab_ = static_cast<Tab>(i);
            session().release();
        });
        rect.cutTop(p.u(8));
        switch (tab_) {
            case Tab::Write: field_.draw(p, rect, "Type here"); break;
            case Tab::Ready:
                drawTiles(p, rect, host().samples(), engine::SampleKind::TextPreset, tilesOf(render::textPresets()), "-", false, scroll_, [this](const std::string& id) { useReady(id); });
                break;
            case Tab::Style: drawStyle(p, rect); break;
            case Tab::Font:
                drawTiles(p, rect, host().samples(), engine::SampleKind::Font, tilesOf(render::fonts()), style().font, false, scroll_, [this](const std::string& id) {
                    set([&](TextContent& text) { text.style.font = id; });
                });
                break;
            case Tab::Color: drawColorRows(p, rect); break;
            case Tab::Words: drawKaraoke(p, rect); break;
        }
    }

private:
    enum class Tab { Write, Ready, Style, Font, Color, Words };

    const TextContent& content() const { return *clip().as<TextContent>(); }
    const TextStyle& style() const { return content().style; }
    bool isCaption() const { return session().project().trackOf(clip().id)->kind == timeline::TrackKind::Caption; }

    void store() {
        session().tweak("write", [this](Clip& c, Micros) {
            auto* text = c.as<TextContent>();
            text->text = field_.text();
            text->words.clear();  // their times belonged to the old ones
        });
    }

    // A change of the style that ends at once.
    void set(const std::function<void(TextContent&)>& change) const {
        session().change([&](timeline::Project& project) {
            change(*project.clip(clip().id)->as<TextContent>());
            shareStyle(project);
        });
    }
    void shareStyle(timeline::Project& project) const {
        const timeline::Track* track = project.trackOf(clip().id);
        if (track != nullptr && track->kind == timeline::TrackKind::Caption) captions::styleAll(project, *project.clip(clip().id));
    }
    // A whole look with its movement, shown at once.
    void useReady(const std::string& id) const {
        const render::TextPresetEntry* preset = render::findTextPreset(id);
        session().change([&](timeline::Project& project) {
            Clip& c = *project.clip(clip().id);
            preset->apply(*c.as<TextContent>(), c.look.motion);
            shareStyle(project);
        });
        session().seek(clip().start);
        session().play();
    }
    void tuneStyle(Painter& p, const Rect& rect, std::string_view name, float value, const SliderRange& range, float TextStyle::* member) const {
        studio::Session& session = this->session();
        p.slider(rect, name, value, range, percent(value / (range.to > 1 ? 1 : range.to)),
                 [this, &session, member, what = std::string(name)](float to) {
                     session.tweakProject(what, [&](timeline::Project& project) {
                         project.clip(session.selection())->as<TextContent>()->style.*member = to;
                         shareStyle(project);
                     });
                 },
                 [&session] { session.release(); });
    }

    void drawStyle(Painter& p, const Rect& rect) {
        const TextStyle& s = style();
        Column rows(p, rect, scroll_, length_);
        Rect line = rows.row(42).inset(0, p.u(3));
        const float gap = p.u(6), width = (line.w - 5 * gap) / 6;
        const auto option = [&](std::string_view label, bool on, std::function<void(TextStyle&)> change) {
            p.chip(line.cutLeft(width), label, on, [this, change = std::move(change)] { set([&](TextContent& text) { change(text.style); }); });
            line.cutLeft(gap);
        };
        option("B", s.bold, [](TextStyle& t) { t.bold = !t.bold; });
        option("I", s.italic, [](TextStyle& t) { t.italic = !t.italic; });
        option("AA", s.uppercase, [](TextStyle& t) { t.uppercase = !t.uppercase; });
        option("L", s.align == timeline::Align::Left, [](TextStyle& t) { t.align = timeline::Align::Left; });
        option("C", s.align == timeline::Align::Center, [](TextStyle& t) { t.align = timeline::Align::Center; });
        option("R", s.align == timeline::Align::Right, [](TextStyle& t) { t.align = timeline::Align::Right; });
        tuneStyle(p, rows.row(), "Size", s.size, {0.015f, 0.25f, 0.06f}, &TextStyle::size);
        tuneStyle(p, rows.row(), "Outline", s.outline, {0, 0.25f, 0}, &TextStyle::outline);
        tuneStyle(p, rows.row(), "Shadow", s.shadow, {0, 0.2f, 0}, &TextStyle::shadow);
        tuneStyle(p, rows.row(), "Lines", s.lineSpacing, {0.8f, 2, 1.15f}, &TextStyle::lineSpacing);
    }

    void drawColorRows(Painter& p, const Rect& rect) {
        Column rows(p, rect, scroll_, length_);
        colorRow(p, rows, "Text", style().color, letters_, [](TextStyle& s, Color c) { s.color = c; });
        colorRow(p, rows, "Outline", style().outlineColor, outline_, [](TextStyle& s, Color c) {
            s.outlineColor = c;
            if (s.outline == 0) s.outline = 0.09f;
        });
        const bool hasBox = style().box.a > 0;
        p.toggle(rows.row(), "Box behind the text", hasBox, [this, hasBox] { set([hasBox](TextContent& t) { t.style.box = t.style.box.withAlpha(hasBox ? 0.0f : 0.7f); }); });
        if (hasBox) colorRow(p, rows, "Box", style().box, box_, [](TextStyle& s, Color c) { s.box = c.withAlpha(0.7f); });
    }
    void colorRow(Painter& p, Column& rows, std::string_view name, Color current, Scroll& scroll, void (*change)(TextStyle&, Color)) const {
        Rect row = rows.row(46);
        p.label(row.cutLeft(p.u(64)), name, Font::Body, color::muted);
        drawColors(p, row, current, scroll, [this, change](Color to) { set([&](TextContent& text) { change(text.style, to); }); });
    }

    void drawKaraoke(Painter& p, Rect rect) {
        static constexpr std::array<std::string_view, 5> kNames{"Off", "Color", "Box", "One by one", "Grow"};  // as timeline::Karaoke
        p.label(rect.cutTop(p.u(26)), "Show the word being said", Font::Body, color::muted);
        p.chips(rect.cutTop(p.u(34)), kNames, static_cast<int>(content().karaoke), modes_, [this](int i) { set([i](TextContent& text) { text.karaoke = static_cast<timeline::Karaoke>(i); }); });
        rect.cutTop(p.u(6));
        drawColors(p, rect.cutTop(p.u(46)), style().highlight, letters_, [this](Color to) { set([to](TextContent& text) { text.style.highlight = to; }); });
        if (content().words.empty()) p.paragraph(rect, "The time is shared among the words by their length. Captions made from the sound have exact times.", Font::Small, color::faint);
    }

    TextField field_;
    Tab tab_;
    Scroll tabs_, scroll_, letters_, outline_, box_, modes_;
    float length_ = 0;
};

}  // namespace

PanelPtr text(Desk& desk, bool writing) { return std::make_unique<TextPanel>(desk, writing); }

}  // namespace kortavo::ui::panels
