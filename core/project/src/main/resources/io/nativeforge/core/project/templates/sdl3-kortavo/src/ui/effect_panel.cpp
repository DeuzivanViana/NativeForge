#include <algorithm>
#include <cmath>

#include "base/text.h"
#include "edit/operations.h"
#include "render/catalog.h"
#include "ui/panels.h"
#include "ui/text_field.h"

namespace kortavo::ui::panels {
namespace {

using timeline::Clip;
using timeline::EffectUse;

constexpr float kRow = 42;
constexpr Micros kShortest = kSecond / 20;  // of a stretch

// The effects of a clip, one lying over the other: the stack, everything about one of them, and the browser to add more.
class EffectPanel final : public ClipPanel {
public:
    explicit EffectPanel(Desk& desk) : ClipPanel(desk) {
        // A single one is what the user came for.
        if (stack().empty()) page_ = Page::Browser;
        else if (stack().size() == 1) show(0);
    }

    std::string_view title() const override { return page_ == Page::Browser ? "Add an effect" : "Effects"; }
    float height() const override { return 330; }

    std::function<void()> forAll() override {
        if (page_ != Page::Stack || session().project().trackOf(session().selection())->kind != timeline::TrackKind::Main) return {};
        return [this] {
            const std::vector<EffectUse> like = stack();
            session().change([&](timeline::Project& project) {
                for (Clip& clip : project.main().clips) clip.look.effects = like;
            });
            session().say("All main clips look like this now");
        };
    }

    void draw(Painter& p, Rect rect) override {
        if (page_ == Page::One && open_ >= stack().size()) page_ = Page::Stack;  // undone
        switch (page_) {
            case Page::Stack: drawStack(p, rect); break;
            case Page::One: drawOne(p, rect); break;
            case Page::Browser: drawBrowser(p, rect); break;
        }
    }

    bool wantsKeyboard() const override { return page_ == Page::Browser && searches_; }
    void onText(std::string_view text) override {
        search_.insert(text);
        tiles_ = {};
    }
    bool onKey(Key key) override {
        if (wantsKeyboard() && key != Key::Back && key != Key::Undo && key != Key::Redo) {
            if (key == Key::Enter) stopSearch();
            else search_.onKey(key);
            return true;
        }
        if (key != Key::Back) return false;
        if (wantsKeyboard()) stopSearch();
        else if (page_ != Page::Stack && !stack().empty()) page_ = Page::Stack;
        else return false;
        return true;
    }

private:
    enum class Page { Stack, One, Browser };

    const std::vector<EffectUse>& stack() const { return clip().look.effects; }
    static std::string_view nameOf(const EffectUse& use) {
        const render::EffectEntry* entry = render::findEffect(use.id);
        return entry == nullptr ? "Unknown effect" : entry->label;
    }
    void show(size_t place) {
        open_ = place;
        page_ = Page::One;
        settings_ = {};
    }
    void stopSearch() {
        searches_ = false;
        search_ = TextField();
    }

    // ---------------------------------------------------------------- the stack

    void drawStack(Painter& p, Rect rect) {
        Rect buttons = rect.cutBottom(p.u(40)).inset(0, p.u(2));
        const float gap = p.u(8), small = p.u(74);
        const bool copied = !session().copiedEffects().empty();
        p.button(buttons.cutRight(small), "Paste", [this, copied] {
            if (copied) paste();
            else session().say("Copy the effects of a clip first");
        });
        buttons.cutRight(gap);
        p.button(buttons.cutRight(small), "Copy", [this] {
            session().copyEffects(stack());
            session().say("Copied. Open the effects of another clip to paste them");
        });
        buttons.cutRight(gap);
        p.button(buttons, "Add effect", [this] { browse(); }, ButtonStyle::Accent, Icon::Add);
        if (stack().empty()) {
            p.paragraph(rect.inset(p.u(2), p.u(8)), "Effects lie one over the other. Each works on what those above it in this list made, for the whole clip or only a stretch of it.", Font::Small, color::muted);
            return;
        }
        Column rows(p, rect, list_, listLength_);
        for (size_t i = 0; i < stack().size(); i++) drawRow(p, rows.row(kRow).inset(0, p.u(2)), i);
    }

    void drawRow(Painter& p, Rect row, size_t place) {
        const EffectUse& use = stack()[place];
        p.canvas.fill(row, color::raised, p.u(radius::medium));
        p.onTap(row, [this, place] { show(place); });
        p.iconButton(row.cutLeft(p.u(38)), use.on ? Icon::Eye : Icon::EyeOff, [this, place] { apply([place](Clip& c) { c.look.effects[place].on = !c.look.effects[place].on; }); },
                     use.on ? color::text : color::faint);
        const Rect grip = row.cutRight(p.u(38));
        p.icon(grip, Icon::Grip, color::muted);
        p.onDrag(grip, {.begin = [this, place](Point) { held_ = from_ = place; },
                        .move = [this, step = p.u(kRow)](Point, Point delta) { carry(static_cast<int>(std::lround(delta.y / step))); },
                        .end = [this](Point) { session().release(); }}, Axis::Down);
        // Where in the clip it is.
        const Rect bar = row.cutRight(p.u(72)).inset(p.u(4), 0);
        const auto [from, to] = stretchOf(use);
        const float middle = bar.center().y, length = static_cast<float>(clip().duration);
        p.canvas.fill({bar.x, middle - p.u(1.5f), bar.w, p.u(3)}, color::line, p.u(1.5f));
        p.canvas.fill({bar.x + bar.w * static_cast<float>(from) / length, middle - p.u(1.5f), bar.w * static_cast<float>(to - from) / length, p.u(3)}, use.on ? color::accent : color::faint, p.u(1.5f));
        p.label(row, nameOf(use), Font::Body, use.on ? color::text : color::muted);
    }

    void carry(int steps) {
        const auto last = static_cast<int>(stack().size()) - 1;
        const auto to = static_cast<size_t>(std::clamp(static_cast<int>(from_) + steps, 0, last));
        if (to == held_ || held_ >= stack().size()) return;
        session().tweak("order of effects", [&](Clip& c, Micros) {
            EffectUse moved = std::move(c.look.effects[held_]);
            c.look.effects.erase(c.look.effects.begin() + static_cast<std::ptrdiff_t>(held_));
            c.look.effects.insert(c.look.effects.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
        });
        held_ = to;
        session().tools().tick();
    }

    void paste() const {
        const std::vector<EffectUse>& copied = session().copiedEffects();
        apply([&](Clip& c) {
            for (const EffectUse& use : copied) {
                if (c.look.effects.size() < timeline::kMostEffects) c.look.effects.push_back(use);
            }
        });
    }

    // ---------------------------------------------------------------- one of them

    void drawOne(Painter& p, Rect rect) {
        const EffectUse& use = stack()[open_];
        const render::EffectEntry* entry = render::findEffect(use.id);
        Rect bar = rect.cutTop(p.u(36));
        p.iconButton(bar.cutLeft(p.u(30)), Icon::Back, [this] { page_ = Page::Stack; });
        const auto tool = [&](Icon icon, Painter::Action action, Color ink = color::text) { p.iconButton(bar.cutRight(p.u(36)), icon, std::move(action), ink); };
        tool(Icon::Delete, [this] {
            apply([at = open_](Clip& c) { c.look.effects.erase(c.look.effects.begin() + static_cast<std::ptrdiff_t>(at)); });
            page_ = Page::Stack;
        }, color::danger);
        tool(Icon::Duplicate, [this] {
            if (stack().size() >= timeline::kMostEffects) return session().say("A clip can have eight effects");
            apply([at = open_](Clip& c) { c.look.effects.insert(c.look.effects.begin() + static_cast<std::ptrdiff_t>(at), EffectUse(c.look.effects[at])); });
            show(open_ + 1);
        });
        tool(Icon::Undo, [this] { reset(); });
        tool(use.on ? Icon::Eye : Icon::EyeOff, [this] { apply([at = open_](Clip& c) { c.look.effects[at].on = !c.look.effects[at].on; }); }, use.on ? color::text : color::faint);
        p.label(bar, nameOf(use));

        Column rows(p, rect, settings_, settingsLength_);
        animate(p, rows, timeline::effectAmount(open_).id);
        for (size_t i = 0; i < use.dials.size(); i++) animate(p, rows, timeline::effectDial(open_, i).id);
        if (entry != nullptr && entry->ink) {
            drawColors(p, rows.row(44), use.color, colors_, [this](Color to) { apply([to, at = open_](Clip& c) { c.look.effects[at].color = to; }); });
        }
        drawStretch(p, rows.row(48));
        Rect buttons = rows.row(40).inset(0, p.u(3));
        const float gap = p.u(8), width = (buttons.w - 2 * gap) / 3;
        p.button(buttons.cutLeft(width), "From here", [this] { stretch(session().playhead() - clip().start, stretchOf(stack()[open_]).second); });
        buttons.cutLeft(gap);
        p.button(buttons.cutLeft(width), "Until here", [this] { stretch(stretchOf(stack()[open_]).first, session().playhead() - clip().start); });
        buttons.cutLeft(gap);
        p.button(buttons, "Whole clip", [this] { stretch(0, clip().duration); });
    }

    void reset() const {
        apply([at = open_](Clip& c) {
            EffectUse& use = c.look.effects[at];
            EffectUse fresh = render::makeEffect(use.id);
            fresh.from = use.from;
            fresh.to = use.to;
            use = std::move(fresh);
        });
    }

    std::pair<Micros, Micros> stretchOf(const EffectUse& use) const {
        const Micros length = clip().duration;
        return {std::min(use.from, length), use.to == 0 ? length : std::min(use.to, length)};
    }

    // At once, or as one step of a finger that moves.
    void stretch(Micros from, Micros to) const {
        setStretch(from, to);
        session().release();
    }
    void setStretch(Micros from, Micros to) const {
        const Micros length = clip().duration;
        from = std::clamp<Micros>(from, 0, std::max<Micros>(length - kShortest, 0));
        to = std::clamp(to, std::min(from + kShortest, length), length);
        session().tweak("stretch of effect", [&](Clip& c, Micros) {
            c.look.effects[open_].from = from;
            c.look.effects[open_].to = to == length ? 0 : to;
        });
    }

    // The clip as a bar with the stretch that has the effect: its ends and its middle can be moved.
    void drawStretch(Painter& p, Rect rect) {
        const auto [from, to] = stretchOf(stack()[open_]);
        const auto length = static_cast<float>(std::max<Micros>(clip().duration, 1));
        p.label(rect.cutTop(p.u(18)), preciseClockText(from) + " to " + preciseClockText(to), Font::Small, color::muted);
        const Rect bar = rect.inset(p.u(8), p.u(4));
        const auto placeOf = [&](Micros at) { return bar.x + bar.w * static_cast<float>(at) / length; };
        p.canvas.fill(bar, color::raised, p.u(radius::small));
        const Rect part{placeOf(from), bar.y, placeOf(to) - placeOf(from), bar.h};
        p.canvas.fill(part, color::accent.withAlpha(0.45f), p.u(radius::small));
        const float now = placeOf(local());
        p.canvas.fill({now - p.u(0.8f), bar.y - p.u(3), p.u(1.6f), bar.h + p.u(6)}, color::bright, 0);
        const auto drag = [&](const Rect& touch, bool movesFrom, bool movesTo) {
            p.onDrag(touch, {.begin = [this](Point) {
                                 session().pause();
                                 held0_ = stretchOf(stack()[open_]);
                             },
                             .move = [this, movesFrom, movesTo, length, width = bar.w](Point, Point delta) {
                                 auto by = static_cast<Micros>(delta.x / width * length);
                                 const auto [a, b] = held0_;
                                 if (movesFrom && movesTo) by = std::clamp(by, -a, clip().duration - b);
                                 setStretch(movesFrom ? std::min(a + by, b - kShortest) : a, movesTo ? b + by : b);
                             },
                             .end = [this](Point) { session().release(); }}, Axis::Across);
        };
        drag(part, true, true);
        for (const bool first : {true, false}) {
            const float x = first ? part.x : part.right();
            p.canvas.fill({x - p.u(3), bar.y - p.u(1), p.u(6), bar.h + p.u(2)}, color::bright, p.u(3));
            drag(Rect{x, bar.y, 0, bar.h}.inset(-p.u(13), -p.u(5)), first, !first);
        }
    }

    // ---------------------------------------------------------------- the browser

    void browse() {
        if (stack().size() >= timeline::kMostEffects) return session().say("A clip can have eight effects");
        page_ = Page::Browser;
        stopSearch();
    }

    void drawBrowser(Painter& p, Rect rect) {
        Rect bar = rect.cutTop(p.u(34));
        if (!stack().empty()) p.iconButton(bar.cutLeft(p.u(30)), Icon::Back, [this] { page_ = Page::Stack; });
        p.iconButton(bar.cutRight(p.u(34)), searches_ ? Icon::Close : Icon::Search, [this] {
            if (searches_) return stopSearch();
            searches_ = true;
            tiles_ = {};
        });
        if (searches_) {
            search_.draw(p, bar, "Search effects");
        } else {
            std::vector<std::string_view> names{"All"};
            for (const std::string_view name : render::effectGroups()) names.push_back(name);
            p.chips(bar, names, group_, groups_, [this](int i) {
                group_ = i;
                tiles_ = {};
            });
        }
        rect.cutTop(p.u(6));
        std::vector<Tile> tiles;
        const std::string_view wanted = trimmed(search_.text());
        for (const render::EffectEntry& entry : render::effects()) {
            const bool fits = searches_ ? containsIgnoringCase(entry.label, wanted) || containsIgnoringCase(render::effectGroups()[static_cast<size_t>(entry.group)], wanted)
                                        : group_ == 0 || static_cast<int>(entry.group) == group_ - 1;
            if (fits) tiles.push_back({entry.id, entry.label});
        }
        if (tiles.empty()) p.paragraph(rect.inset(p.u(2), p.u(8)), "No effect has this name.", Font::Small, color::muted);
        drawTiles(p, rect, host().samples(), engine::SampleKind::Effect, tiles, "-", false, tiles_, [this](const std::string& id) {
            stopSearch();
            apply([&](Clip& c) { c.look.effects.push_back(render::makeEffect(id)); });
            show(stack().size() - 1);
        });
    }

    Page page_ = Page::Stack;
    size_t open_ = 0;
    Scroll list_, settings_, colors_, groups_, tiles_;
    float listLength_ = 0, settingsLength_ = 0;
    int group_ = 0;
    bool searches_ = false;
    TextField search_;
    // While a finger moves.
    size_t held_ = 0, from_ = 0;
    std::pair<Micros, Micros> held0_;
};

}  // namespace

PanelPtr effect(Desk& desk) { return std::make_unique<EffectPanel>(desk); }

}  // namespace kortavo::ui::panels
