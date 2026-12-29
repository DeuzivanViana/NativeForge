#include <array>
#include <cmath>

#include "ui/panels.h"

namespace kortavo::ui::panels {
namespace {

using timeline::Animated;
using timeline::Clip;
using timeline::Easing;
using timeline::Property;

constexpr float kHighest = 1.6f, kLowest = -0.6f;  // of the curve, so that it can overshoot

// Every number of the clip that can move: its keyframes on a line of time, and the way between two of them as a curve.
class KeyPanel final : public ClipPanel {
public:
    explicit KeyPanel(Desk& desk) : ClipPanel(desk) {
        for (const Property& property : timeline::properties()) {
            if (property.fits(clip()) && property.of(clip())->isAnimated()) {
                property_ = &property;
                break;
            }
        }
        if (property_ == nullptr) property_ = &firstOf(clip());
    }

    std::string_view title() const override { return "Keyframes"; }
    float height() const override { return 330; }

    void draw(Painter& p, Rect rect) override {
        if (!property_->fits(clip())) property_ = &firstOf(clip());
        drawNames(p, rect.cutTop(p.u(34)));
        rect.cutTop(p.u(4));
        animate(p, rect.cutTop(p.u(Column::kRow)), *property_);
        drawTime(p, rect.cutTop(p.u(38)));
        rect.cutTop(p.u(6));
        drawWay(p, rect);
    }

private:
    static const Property& firstOf(const Clip& clip) {
        for (const Property& property : timeline::properties()) {
            if (property.fits(clip)) return property;
        }
        return timeline::properties().front();
    }
    const Animated& value() const { return *property_->of(clip()); }

    void change(const std::string& what, const std::function<void(Animated&, Micros)>& change) const {
        session().tweak(what, [&](Clip& changed, Micros at) { change(*property_->of(changed), at); });
    }

    // What moves already comes first.
    void drawNames(Painter& p, const Rect& rect) {
        std::vector<const Property*> all;
        for (const bool moving : {true, false}) {
            for (const Property& property : timeline::properties()) {
                if (property.fits(clip()) && property.of(clip())->isAnimated() == moving && PropertyView(property, clip()).exists()) all.push_back(&property);
            }
        }
        std::vector<std::string> names;
        for (const Property* property : all) {
            const PropertyView view(*property, clip());
            names.push_back((property->of(clip())->isAnimated() ? "• " : "") + (view.owner.empty() ? "" : view.owner + ": ") + view.label);
        }
        const std::vector<std::string_view> labels(names.begin(), names.end());
        const auto current = std::find(all.begin(), all.end(), property_);
        p.chips(rect, labels, static_cast<int>(current - all.begin()), names_, [this, all](int i) { property_ = all[static_cast<size_t>(i)]; });
    }

    // The clip from its beginning to its end, with the keyframes to drag.
    void drawTime(Painter& p, Rect rect) {
        const float button = p.u(34);
        const Micros start = clip().start;
        const auto step = [&](const Rect& place, Icon icon, const timeline::Keyframe* key) {
            p.iconButton(place, icon, [this, at = key == nullptr ? 0 : start + key->at] { session().seek(at); }, color::text, key != nullptr);
        };
        step(rect.cutLeft(button), Icon::Previous, value().before(local()));
        step(rect.cutRight(button), Icon::Next, value().after(local()));
        const Rect line = rect.inset(p.u(10), 0);
        const float middle = line.center().y;
        const auto length = static_cast<float>(std::max<Micros>(clip().duration, 1));
        const auto placeOf = [&](Micros at) { return line.x + line.w * std::clamp(static_cast<float>(at) / length, 0.0f, 1.0f); };
        p.canvas.fill({line.x, middle - p.u(1.5f), line.w, p.u(3)}, color::line, p.u(1.5f));
        if (!value().keys().empty()) {
            const float from = placeOf(value().keys().front().at), to = placeOf(value().keys().back().at);
            p.canvas.fill({from, middle - p.u(1.5f), to - from, p.u(3)}, color::key, p.u(1.5f));
        }
        const float now = placeOf(local());
        p.canvas.fill({now - p.u(1), line.y + p.u(4), p.u(2), line.h - p.u(8)}, color::bright, p.u(1));
        p.onDrag(line, {.begin = [this] (Point) { session().pause(); from_ = session().playhead(); },
                        .move = [this, line, length](Point, Point delta) { session().seek(std::clamp(from_ + static_cast<Micros>(delta.x / line.w * length), clip().start, clip().end() - 1)); },
                        .end = {}}, Axis::Across);
        p.onTouch(line, [this, line, length, start](Point at) { session().seek(start + std::min(static_cast<Micros>((at.x - line.x) / line.w * length), clip().duration - 1)); });
        for (const timeline::Keyframe& key : value().keys()) {
            const Rect mark = Rect{placeOf(key.at) - p.u(9), middle - p.u(9), p.u(18), p.u(18)};
            p.icon(mark, Icon::KeyframeOn, value().keyAt(local()) == &key ? color::bright : color::key, 18);
            const Rect touch = mark.inset(-p.u(5), -p.u(9));
            p.onTap(touch, [this, at = start + key.at] { session().seek(at); });
            p.onDrag(touch, {.begin = [this, at = key.at](Point) {
                                 session().pause();
                                 from_ = moved_ = at;
                             },
                             .move = [this, line, length](Point, Point delta) {
                                 const Micros to = std::clamp<Micros>(from_ + static_cast<Micros>(delta.x / line.w * length), 0, clip().duration);
                                 change("move key", [&](Animated& v, Micros) { moved_ = v.moveKey(moved_, to); });
                                 session().seek(clip().start + std::min(moved_, clip().duration - 1));
                             },
                             .end = [this](Point) { session().release(); }}, Axis::Across);
        }
    }

    // How it goes from one keyframe to the next: ready ways, and the curve with its two handles.
    void drawWay(Painter& p, Rect rect) {
        const timeline::Keyframe* key = value().segmentAt(local());
        if (key == nullptr) {
            p.paragraph(rect.inset(p.u(2), p.u(6)), value().keys().size() < 2 ? "Tap the diamond, go to another moment, and change the value: it moves from one to the other." : "Go between two keyframes to choose how the value moves there.",
                        Font::Small, color::muted);
            return;
        }
        const float side = std::min(rect.h, p.u(150));
        drawCurve(p, rect.cutLeft(side), key->easing);
        rect.cutLeft(p.u(12));
        const Painter::Clipped clipped = p.clip(rect);
        const std::span<const timeline::EasingEntry> ways = timeline::easings();
        const float gap = p.u(6), width = (rect.w - gap) / 2, height = p.u(32);
        p.scroll(rect, ways_, static_cast<float>((ways.size() + 1) / 2) * (height + gap), Axis::Down);
        for (size_t i = 0; i < ways.size(); i++) {
            const Rect place{rect.x + static_cast<float>(i % 2) * (width + gap), rect.y + static_cast<float>(i / 2) * (height + gap) - ways_.at, width, height};
            if (p.visible(place)) p.chip(place, ways[i].label, ways[i].easing == key->easing, [this, easing = ways[i].easing] { setEasing(easing); });
        }
    }

    void setEasing(const Easing& easing) const {
        change("easing", [&](Animated& v, Micros at) { v.setEasing(at, easing); });
        session().release();
    }

    void drawCurve(Painter& p, const Rect& rect, const Easing& easing) {
        p.canvas.fill(rect, color::raised, p.u(radius::medium));
        const Rect box = rect.inset(p.u(12), p.u(4));
        const auto placeOf = [&](float x, float y) { return Point{box.x + x * box.w, box.y + (kHighest - y) / (kHighest - kLowest) * box.h}; };
        for (const float level : {0.0f, 1.0f}) p.canvas.line(placeOf(0, level), placeOf(1, level), color::line, p.u(1));
        constexpr int kSteps = 40;
        Point last = placeOf(0, 0);
        for (int i = 1; i <= kSteps; i++) {
            const float t = static_cast<float>(i) / kSteps;
            const Point next = placeOf(t, easing.at(t));
            p.canvas.line(last, next, color::text, p.u(2));
            last = next;
        }
        if (easing.kind != Easing::Kind::Curve) return;
        for (const bool first : {true, false}) {
            const Point end = placeOf(first ? 0 : 1, first ? 0 : 1), handle = first ? placeOf(easing.x1, easing.y1) : placeOf(easing.x2, easing.y2);
            p.canvas.line(end, handle, color::key, p.u(1.4f));
            p.canvas.fill({handle.x - p.u(6), handle.y - p.u(6), p.u(12), p.u(12)}, color::key, p.u(6));
            p.onDrag(Rect{handle.x, handle.y, 0, 0}.inset(-p.u(20), -p.u(20)),
                     {.begin = [this, easing](Point) { held_ = easing; },
                      .move = [this, first, box](Point, Point delta) {
                          Easing to = held_;
                          float &x = first ? to.x1 : to.x2, &y = first ? to.y1 : to.y2;
                          x = std::clamp(x + delta.x / box.w, 0.0f, 1.0f);
                          y = std::clamp(y - delta.y / box.h * (kHighest - kLowest), kLowest, kHighest);
                          change("curve", [&](Animated& v, Micros at) { v.setEasing(at, to); });
                      },
                      .end = [this](Point) { session().release(); }});
        }
    }

    const Property* property_ = nullptr;
    Scroll names_, ways_;
    // While a finger moves.
    Micros from_ = 0, moved_ = 0;
    Easing held_;
};

}  // namespace

PanelPtr keyframes(Desk& desk) { return std::make_unique<KeyPanel>(desk); }

}  // namespace kortavo::ui::panels
