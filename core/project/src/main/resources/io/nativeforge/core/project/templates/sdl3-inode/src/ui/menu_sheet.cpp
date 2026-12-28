#include "ui/menu_sheet.h"

#include <algorithm>
#include <cmath>

namespace inode::ui {
namespace {

constexpr float kWidest = 460, kItemHeight = 50, kPadding = 14, kGap = 6;
constexpr float kMostOfScreen = 0.85f;
constexpr float kMostDetail = 0.5f;  // of an item's width

}  // namespace

void MenuSheet::draw(Painter& p) {
    const Rect& safe = p.viewport().safe;
    const float pad = p.u(kPadding), gap = p.u(kGap), itemHeight = p.u(kItemHeight);
    const float width = std::min(safe.w, p.u(kWidest)), inner = width - 2 * pad;
    const size_t columns = layout_ == Layout::Grid ? 2 : 1;
    const auto rows = static_cast<float>((choices_.size() + columns - 1) / columns);

    const float handle = p.u(18);
    const float titleHeight = title_.empty() ? 0 : p.height(Font::Body) + p.u(12);
    const float messageHeight = message_.empty() ? 0 : p.paragraphHeight(Font::Small, message_, inner) + p.u(10);
    const float listHeight = rows * (itemHeight + gap) - gap;
    const float height = std::min(handle + titleHeight + messageHeight + listHeight + pad, safe.h * kMostOfScreen);

    const float shown = entrance_.progress(p.now());
    p.fill(p.viewport().screen, color::dim.withAlpha(0.66f * shown));
    p.touch().cover();
    p.touch().onTap(p.viewport().screen, [this] { bench_.close(*this); });

    // The rounded bottom goes below the screen's edge.
    const float below = p.viewport().screen.bottom() - safe.bottom();
    Rect sheet{safe.x + (safe.w - width) / 2, safe.bottom() - height + (1 - shown) * height, width, height};
    const Rect panel{sheet.x, sheet.y, sheet.w, sheet.h + below + p.u(radius::sheet) + 1};
    p.fill(panel, color::surface, radius::sheet);
    p.outline(panel, color::line, radius::sheet);
    p.touch().onTap(sheet, [] {});

    const Rect grip = sheet.cutTop(handle);
    p.fill({grip.center().x - p.u(18), grip.y + p.u(8), p.u(36), p.u(4)}, color::line, 2);
    Rect content = sheet.inset(pad, 0);
    if (!title_.empty()) p.labelLeft(content.cutTop(titleHeight), Font::Body, title_, color::accent, Elide::Middle);
    if (!message_.empty()) {
        const Rect box = content.cutTop(messageHeight);
        p.paragraph(Font::Small, message_, {box.x, box.y}, inner, color::muted);
    }
    content.h -= pad;
    p.touch().onScroll(content, &scroll_, listHeight - content.h);
    const ClipScope clip(p, content);
    const float itemWidth = (content.w - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    for (size_t i = 0; i < choices_.size(); i++) {
        const Rect item{content.x + static_cast<float>(i % columns) * (itemWidth + gap),
                        content.y + static_cast<float>(i / columns) * (itemHeight + gap) - scroll_, itemWidth, itemHeight};
        const Rect visible = item.intersected(content);
        if (visible.h > 0) drawChoice(p, choices_[i], item, visible);
    }
}

void MenuSheet::drawChoice(Painter& p, const Choice& choice, const Rect& rect, const Rect& visible) {
    p.fill(rect, color::raised, radius::medium);
    const Color ink = choice.isDangerous ? color::danger : color::text;
    Rect content = rect.inset(p.u(6), 0);
    p.icon(choice.icon, content.cutLeft(p.u(36)), choice.isDangerous ? color::danger : color::accent);
    content.w -= p.u(6);
    if (!choice.detail.empty()) {
        const float width = std::min(p.width(Font::Small, choice.detail), content.w * kMostDetail);
        p.labelLeft(content.cutRight(width), Font::Small, choice.detail, color::muted, Elide::Middle);
        content.w -= p.u(8);
    }
    p.labelLeft(content, Font::Body, choice.label, ink, Elide::Middle);
    p.touch().onTap(visible, [this, action = choice.action] {
        bench_.close(*this);
        if (action) action();
    });
}

void showMenu(Workbench& bench, std::string title, std::vector<Choice> choices, MenuSheet::Layout layout, std::string message) {
    bench.show(std::make_unique<MenuSheet>(bench, std::move(title), std::move(message), std::move(choices), layout));
}

}  // namespace inode::ui
