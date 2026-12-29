#include <array>
#include <cmath>

#include "edit/drawing.h"
#include "edit/operations.h"
#include "render/catalog.h"
#include "ui/panels.h"

namespace kortavo::ui::panels {
namespace {

using timeline::Clip;
using timeline::Fill;
using timeline::ShapeContent;

constexpr Micros kNewClip = 3 * kSecond;
constexpr Color kNewColor = Color::fromHex(0xF2EFE9);

ShapeContent& shapeOf(Clip& clip) { return *clip.as<ShapeContent>(); }

// ---------------------------------------------------------------- choosing one

class ShapesPanel final : public Panel {
public:
    using Panel::Panel;

    std::string_view title() const override { return "Shapes"; }
    float height() const override { return 290; }

    void draw(Painter& p, Rect rect) override {
        p.button(rect.cutTop(p.u(38)), "Draw with a finger", [this] { desk_.open(panels::draw(desk_)); }, ButtonStyle::Plain, Icon::Edit);
        rect.cutTop(p.u(8));
        drawTiles(p, rect, host().samples(), engine::SampleKind::Shape, tilesOf(render::shapes()), "-", false, scroll_, [this](const std::string& id) {
            timeline::ClipId added = timeline::ClipId::None;
            session().change([&](timeline::Project& project) { added = edit::addClip(project, render::makeShape(id, kNewColor), session().playhead(), kNewClip); });
            session().select(added);
            desk_.open(shape(desk_));
        });
    }

private:
    Scroll scroll_;
};

// ---------------------------------------------------------------- everything about one

class ShapePanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Shape"; }
    float height() const override { return 300; }
    bool stillFits() const override { return ClipPanel::stillFits() && clip().as<ShapeContent>() != nullptr; }

    void draw(Painter& p, Rect rect) override {
        static constexpr std::array<std::string_view, 5> kTabs{"Form", "Fill", "Line", "Copies", "Glow"};
        p.chips(rect.cutTop(p.u(32)), kTabs, tab_, tabs_, [this](int i) {
            tab_ = i;
            rows_ = {};
        });
        rect.cutTop(p.u(6));
        switch (tab_) {
            case 0: drawForm(p, rect); break;
            case 1: drawFill(p, rect); break;
            case 2: drawLine(p, rect); break;
            case 3: drawCopies(p, rect); break;
            default: {
                Column rows(p, rect, rows_, length_);
                animate(p, rows, "glow");
                animate(p, rows, "blur");
                animate(p, rows, "opacity");
            }
        }
    }

private:
    const ShapeContent& content() const { return *clip().as<ShapeContent>(); }

    void drawForm(Painter& p, Rect rect) {
        std::vector<std::string_view> names;
        std::vector<const render::OutlineEntry*> entries;
        for (const render::OutlineEntry& entry : render::outlines()) {
            // Those of the user's are there when there is one.
            if (entry.draw == nullptr && (entry.id == "path" ? content().path.empty() : content().drawn.empty())) continue;
            names.push_back(entry.label);
            entries.push_back(&entry);
        }
        const auto now = std::find_if(entries.begin(), entries.end(), [this](const auto* entry) { return entry->id == content().outline; });
        p.chips(rect.cutTop(p.u(32)), names, static_cast<int>(now - entries.begin()), outlines_, [this, entries](int i) {
            apply([entry = entries[static_cast<size_t>(i)]](Clip& c) {
                ShapeContent& shape = shapeOf(c);
                shape.outline = entry->id;
                for (size_t d = 0; d < shape.dials.size(); d++) shape.dials[d] = entry->dials[d].start;
                // A line has nothing inside, so it needs a stroke to be seen.
                if (!entry->isClosed && !shape.stroke.isAnimated() && shape.stroke.base() == 0) {
                    shape.stroke = 0.1f;
                    shape.strokeColor = shape.color;
                    shape.fill = Fill::None;
                }
            });
        });
        Column rows(p, rect, rows_, length_);
        for (const std::string_view id : {"dial-1", "dial-2", "dial-3", "width", "height"}) animate(p, rows, id);
        if (hasCorners()) animate(p, rows, "corner");
        p.button(rows.row(44).inset(0, p.u(3)), "Edit points", [this] { editPoints(desk_); }, ButtonStyle::Plain, Icon::Points);
    }

    bool hasCorners() const {
        const render::OutlineEntry* entry = render::findOutline(content().outline);
        if (entry == nullptr || entry->draw == nullptr) return entry != nullptr;
        std::vector<render::OutlinePoint> points;
        entry->draw({entry->dials[0].start, entry->dials[1].start, entry->dials[2].start}, points);
        return std::any_of(points.begin(), points.end(), [](const render::OutlinePoint& point) { return point.isCorner; });
    }

    void drawFill(Painter& p, Rect rect) {
        static constexpr std::array<std::string_view, 4> kNames{"None", "One color", "Gradient", "Round gradient"};  // as timeline::Fill
        p.chips(rect.cutTop(p.u(32)), kNames, static_cast<int>(content().fill), fills_, [this](int i) { apply([i](Clip& c) { shapeOf(c).fill = static_cast<Fill>(i); }); });
        if (content().fill == Fill::None) return;
        Column rows(p, rect, rows_, length_);
        drawColors(p, rows.row(44), content().color, first_, [this](Color to) { apply([to](Clip& c) { shapeOf(c).color = to; }); });
        if (content().fill != Fill::Plain) drawColors(p, rows.row(44), content().second, second_, [this](Color to) { apply([to](Clip& c) { shapeOf(c).second = to; }); });
        animate(p, rows, "gradient");
    }

    void drawLine(Painter& p, const Rect& rect) {
        Column rows(p, rect, rows_, length_);
        animate(p, rows, "stroke");
        if (!timeline::property("trim-to").fits(clip())) return;
        drawColors(p, rows.row(44), content().strokeColor, first_, [this](Color to) { apply([to](Clip& c) { shapeOf(c).strokeColor = to; }); });
        for (const std::string_view id : {"trim-from", "trim-to", "trim-shift", "dash"}) animate(p, rows, id);
        p.button(rows.row(44).inset(0, p.u(3)), "Make it draw itself", [this] {
            apply([](Clip& c) {
                const Micros time = std::min(c.duration / 2, kSecond);
                timeline::Animated& to = shapeOf(c).trimTo;
                to = 0.0f;
                to.addKey({0, 0, {}});
                to.addKey({time, 1, {}});
            });
            session().seek(clip().start);
            session().play();
        });
    }

    void drawCopies(Painter& p, const Rect& rect) {
        Column rows(p, rect, rows_, length_);
        for (const std::string_view id : {"copies", "around", "step-x", "step-y", "step-turn", "step-scale", "step-opacity"}) animate(p, rows, id);
    }

    int tab_ = 0;
    Scroll tabs_, outlines_, fills_, rows_, first_, second_;
    float length_ = 0;
};

// ---------------------------------------------------------------- drawing one

class DrawPanel final : public Panel {
public:
    explicit DrawPanel(Desk& desk) : Panel(desk) { session().pause(); }

    std::string_view title() const override { return "Draw"; }
    float height() const override { return 190; }

    void draw(Painter& p, Rect rect) override {
        p.label(rect.cutTop(p.u(30)), "Draw on the picture. Each line becomes a shape", Font::Small, color::muted);
        drawColors(p, rect.cutTop(p.u(46)), color_, colors_, [this](Color to) { color_ = to; });
        p.slider(rect.cutTop(p.u(Column::kRow)), "Width", width_, {0.004f, 0.06f, 0.014f}, percent(width_ / 0.06f), [this](float to) { width_ = to; }, [] {});
        p.toggle(rect.cutTop(p.u(Column::kRow)), "It draws itself", drawsItself_, [this] { drawsItself_ = !drawsItself_; });
    }

    void drawOver(Painter& p, const Rect& movie) override {
        for (size_t i = 1; i < line_.size(); i++) p.canvas.line(line_[i - 1], line_[i], color_, std::max(width_ * movie.h, 1.0f));
        const auto add = [this](Point at) {
            if (line_.empty() || std::hypot(at.x - line_.back().x, at.y - line_.back().y) > 2) line_.push_back(at);
        };
        p.onTap(movie, {});
        p.onDrag(movie, {.begin = [this, add](Point at) {
                             session().pause();
                             line_.clear();
                             add(at);
                         },
                         .move = [add](Point at, Point) { add(at); },
                         .end = [this, movie](Point) { finish(movie); }});
    }

private:
    void finish(const Rect& movie) {
        std::vector<timeline::Point> points;
        for (const Point& at : line_) points.push_back({(at.x - movie.center().x) / movie.h, (at.y - movie.center().y) / movie.h});
        line_.clear();
        session().change([&](timeline::Project& project) { edit::addDrawing(project, points, {color_, width_, drawsItself_}, session().playhead(), kNewClip); });
    }

    std::vector<Point> line_;  // on the screen
    Color color_ = Color::fromHex(0xFFFFFF);
    float width_ = 0.014f;
    bool drawsItself_ = false;
    Scroll colors_;
};

}  // namespace

PanelPtr shapes(Desk& desk) { return std::make_unique<ShapesPanel>(desk); }
PanelPtr shape(Desk& desk) { return std::make_unique<ShapePanel>(desk); }
PanelPtr draw(Desk& desk) { return std::make_unique<DrawPanel>(desk); }

}  // namespace kortavo::ui::panels
