#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "engine/samples.h"
#include "ui/desk.h"
#include "ui/property_view.h"

namespace kortavo::ui {

// Tools with more to them than a button: takes the place of the timeline while it is open. panels.h makes them.
class Panel {
public:
    explicit Panel(Desk& desk) : desk_(desk) {}
    virtual ~Panel() = default;
    Panel(const Panel&) = delete;
    Panel& operator=(const Panel&) = delete;

    virtual std::string_view title() const = 0;
    virtual float height() const { return 250; }  // in units, with the title
    virtual void draw(Painter& p, Rect rect) = 0;
    // False when what it is about is gone, and it closes.
    virtual bool stillFits() const { return true; }
    // True when one looks closely at the clip on the preview: fingers enlarge the picture there, not the clip.
    virtual bool looksClosely() const { return false; }
    // Draws over the preview, whose movie is at `movie`, and takes its touches.
    virtual void drawOver(Painter&, const Rect& movie) { (void)movie; }
    // "To all" beside the title; empty: no such button.
    virtual std::function<void()> forAll() { return {}; }

    virtual bool wantsKeyboard() const { return false; }
    virtual void onText(std::string_view) {}
    virtual bool onKey(Key) { return false; }

protected:
    studio::Session& session() const { return desk_.session(); }
    Host& host() const { return desk_.host(); }

    Desk& desk_;
};

class Column;

// A panel about the clip that was selected when it was opened.
class ClipPanel : public Panel {
public:
    explicit ClipPanel(Desk& desk) : Panel(desk), clip_(desk.session().selection()) {}

    bool stillFits() const override { return session().selection() == clip_ && session().selected() != nullptr; }

protected:
    using Set = std::function<void(timeline::Clip&, Micros local, float value)>;

    const timeline::Clip& clip() const { return *session().selected(); }
    Micros local() const { return session().localTime(clip()); }
    // A slider that changes the clip.
    void tune(Painter& p, const Rect& rect, std::string_view text, float value, const SliderRange& range, std::string_view shown, Set set) const;
    // The same for a number that keyframes can move, with a diamond beside it that sets one. By its id in
    // timeline/properties.cpp. Draws nothing for one the clip does not have now.
    void animate(Painter& p, Column& rows, std::string_view property) const;
    void animate(Painter& p, const Rect& rect, const timeline::Property& property) const;
    void toggle(Painter& p, const Rect& rect, std::string_view text, bool on, std::function<void(timeline::Clip&)> change) const;
    // A change that ends at once.
    void apply(const std::function<void(timeline::Clip&)>& change) const;

private:
    timeline::ClipId clip_;
};

// ---------------------------------------------------------------- parts that panels share

// A keyframe with the value there is now, or none.
void switchKey(timeline::Animated& value, Micros at, bool on);

// Rows from top to bottom that scroll when there are too many. `length` remembers their height between frames.
class Column {
public:
    static constexpr float kRow = 40;

    Column(Painter& p, const Rect& rect, Scroll& scroll, float& length);
    ~Column() { length_ = y_ - top_; }
    Column(const Column&) = delete;
    Column& operator=(const Column&) = delete;

    Rect row(float units = kRow);

private:
    Painter& p_;
    Rect rect_;
    float& length_;
    Painter::Clipped clipped_;
    float top_, y_;
};

struct Tile {
    std::string_view id, label;
};
// Entries of a catalog as pictures in a grid, "None" first when `none`.
void drawTiles(Painter& p, const Rect& rect, engine::Samples& samples, engine::SampleKind kind, const std::vector<Tile>& tiles, std::string_view current, bool none, Scroll& scroll,
               const std::function<void(const std::string&)>& pick);
template <typename Entries>
std::vector<Tile> tilesOf(const Entries& entries) {
    std::vector<Tile> tiles;
    for (const auto& entry : entries) tiles.push_back({entry.id, entry.label});
    return tiles;
}

// Round colors to choose from, in a row that scrolls.
void drawColors(Painter& p, const Rect& rect, Color current, Scroll& scroll, const std::function<void(Color)>& pick);

}  // namespace kortavo::ui
