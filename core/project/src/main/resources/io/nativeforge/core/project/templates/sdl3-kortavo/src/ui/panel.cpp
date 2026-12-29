#include "ui/panel.h"

#include <array>

namespace kortavo::ui {
namespace {

constexpr float kTile = 66, kTileLabel = 20, kTileGap = 8, kDot = 28;

constexpr std::array<uint32_t, 20> kColors{0xFFFFFF, 0xC9CDD3, 0x7A818B, 0x33373D, 0x000000, 0xFF5238, 0xFF8A3D, 0xFFC234, 0xFFE94D, 0xB6E34B,
                                           0x3CC46B, 0x18A999, 0x36C5F0, 0x2F7FF0, 0x4B4FE0, 0x8A56E8, 0xD158D6, 0xFF6FA5, 0x8C5A3C, 0x173A5E};

}  // namespace

void ClipPanel::tune(Painter& p, const Rect& rect, std::string_view text, float value, const SliderRange& range, std::string_view shown, Set set) const {
    studio::Session& session = this->session();
    p.slider(rect, text, value, range, shown,
             [&session, set = std::move(set), what = std::string(text)](float to) {
                 session.tweak(what, [&](timeline::Clip& clip, Micros local) { set(clip, local, to); });
             },
             [&session] { session.release(); });
}

void ClipPanel::animate(Painter& p, Column& rows, std::string_view id) const {
    const timeline::Property& property = timeline::property(id);
    if (property.fits(clip()) && PropertyView(property, clip()).exists()) animate(p, rows.row(), property);
}

void ClipPanel::animate(Painter& p, const Rect& rect, const timeline::Property& property) const {
    const timeline::Animated* value = property.of(clip());
    if (value == nullptr) return;
    const PropertyView view(property, clip());
    const float now = value->at(local());
    const bool isKey = value->keyAt(local()) != nullptr;
    Rect line = rect;
    p.iconButton(line.cutRight(p.u(30)).movedBy(p.u(4), 0), isKey ? Icon::KeyframeOn : Icon::Keyframe,
                 [this, &property, isKey] {
                     session().tweak(std::string("key ") + std::string(property.id), [&](timeline::Clip& changed, Micros at) { switchKey(*property.of(changed), at, !isKey); });
                     session().release();
                 },
                 value->isAnimated() ? color::key : color::faint);
    tune(p, line, view.label, view.toSlider(now), view.slider(), view.text(now), [&property, view](timeline::Clip& changed, Micros at, float to) { property.of(changed)->set(at, view.fromSlider(to)); });
}

void switchKey(timeline::Animated& value, Micros at, bool on) {
    if (on) value.addKey({at, value.at(at), {}});
    else value.removeKey(at);
}

void ClipPanel::toggle(Painter& p, const Rect& rect, std::string_view text, bool on, std::function<void(timeline::Clip&)> change) const {
    p.toggle(rect, text, on, [this, change = std::move(change)] { apply(change); });
}

void ClipPanel::apply(const std::function<void(timeline::Clip&)>& change) const {
    session().change([&](timeline::Project& project) {
        if (timeline::Clip* clip = project.clip(clip_)) change(*clip);
    });
}

Column::Column(Painter& p, const Rect& rect, Scroll& scroll, float& length) : p_(p), rect_(rect), length_(length), clipped_(p, rect) {
    p.scroll(rect, scroll, length, Axis::Down);
    top_ = y_ = rect.y - scroll.at;
}

Rect Column::row(float units) {
    const Rect place{rect_.x, y_, rect_.w, p_.u(units)};
    y_ += place.h;
    return place;
}

void drawTiles(Painter& p, const Rect& rect, engine::Samples& samples, engine::SampleKind kind, const std::vector<Tile>& tiles, std::string_view current, bool none, Scroll& scroll,
               const std::function<void(const std::string&)>& pick) {
    std::vector<Tile> all;
    if (none) all.push_back({"", "None"});
    all.insert(all.end(), tiles.begin(), tiles.end());
    const float gap = p.u(kTileGap);
    const auto columns = static_cast<size_t>(std::max(3.0f, (rect.w + gap) / (p.u(kTile) + gap)));
    const float side = (rect.w - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns), height = side + p.u(kTileLabel) + gap;
    const Painter::Clipped clipped = p.clip(rect);
    p.scroll(rect, scroll, static_cast<float>((all.size() + columns - 1) / columns) * height, Axis::Down);
    for (size_t i = 0; i < all.size(); i++) {
        const Rect box{rect.x + static_cast<float>(i % columns) * (side + gap), rect.y + static_cast<float>(i / columns) * height - scroll.at, side, side};
        const Rect whole{box.x, box.y, side, height};
        if (!p.visible(whole)) continue;
        const bool on = all[i].id == current;
        p.canvas.fill(box, color::raised, p.u(radius::medium));
        if (all[i].id.empty()) p.icon(box, Icon::Close, color::muted);
        else if (const auto picture = samples.get(kind, all[i].id)) p.canvas.picture(picture, box, p.u(radius::medium));
        if (on) p.canvas.outline(box, color::accent, p.u(radius::medium), p.u(2));
        p.label({box.x, box.bottom() + p.u(2), side, p.u(kTileLabel - 2)}, all[i].label, Font::Small, on ? color::text : color::muted, Side::Center);
        p.onTap(whole, [pick, id = std::string(all[i].id)] { pick(id); });
    }
}

void drawColors(Painter& p, const Rect& rect, Color current, Scroll& scroll, const std::function<void(Color)>& pick) {
    const float dot = p.u(kDot), step = dot + p.u(10);
    const Painter::Clipped clipped = p.clip(rect);
    p.scroll(rect, scroll, step * static_cast<float>(kColors.size()), Axis::Across);
    for (size_t i = 0; i < kColors.size(); i++) {
        const Color color = Color::fromHex(kColors[i]);
        const Rect place{rect.x + p.u(2) + static_cast<float>(i) * step - scroll.at, rect.center().y - dot / 2, dot, dot};
        p.canvas.fill(place, color, dot / 2);
        const bool on = color.withAlpha(1) == current.withAlpha(1);
        p.canvas.outline(on ? place.inset(-p.u(3), -p.u(3)) : place, on ? color::bright : color::line, dot / 2 + (on ? p.u(3) : 0), p.u(on ? 2 : 1));
        p.onTap(place.inset(-p.u(4), -p.u(4)), [pick, color] { pick(color); });
    }
}

}  // namespace kortavo::ui
