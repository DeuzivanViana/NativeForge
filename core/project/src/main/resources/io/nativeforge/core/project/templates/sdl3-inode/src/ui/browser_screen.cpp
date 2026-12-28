#include "ui/browser_screen.h"

#include <algorithm>

#include "base/format.h"
#include "ui/brand.h"
#include "ui/drawer.h"
#include "ui/features.h"
#include "ui/menu_sheet.h"

namespace inode::ui {
namespace {

constexpr float kTabsHeight = 40, kGap = 8;
constexpr float kWideEnough = 560;  // for both panes, in units
constexpr float kTallEnough = 480;  // for a bar at the bottom too
constexpr float kBrandWidth = 90, kToolsWidth = 340;
constexpr size_t kRowButtons = 4;   // beside "More"
constexpr size_t kPaneButtons = 1;
constexpr float kKeyScroll = 58;

}  // namespace

bool BrowserScreen::showsBoth(const Viewport& view) const {
    const bool landscape = view.safe.w > view.safe.h * 1.15f && view.safe.w / view.unit > kWideEnough;
    return landscape || bench_.browser().alwaysTwoPanes();
}

void BrowserScreen::draw(Painter& p) {
    Rect area = p.viewport().safe.inset(p.u(size::gutter - 2), 0);
    const Rect top = area.cutTop(p.u(size::bar));
    Rect middle = bench_.browser().active().isSelecting() ? drawSelectionBar(p, top) : drawTopBar(p, top);
    if (p.viewport().safe.h < p.u(kTallEnough)) {
        drawBottomTools(p, middle.cutRight(std::min(middle.w, p.u(kToolsWidth))));
        area.cutBottom(p.u(kGap));
    } else {
        const Rect bottom = area.cutBottom(p.u(size::bottomBar + 2 * kGap)).inset(0, p.u(kGap));
        p.fill(bottom, color::surface, radius::large);
        p.outline(bottom, color::line, radius::large);
        drawBottomTools(p, bottom.inset(p.u(6), 0));
    }
    if (bench_.services().storage.access() != browser::Storage::Access::Granted) drawAccessCard(p, area);
    if (!showsBoth(p.viewport())) {
        drawTabs(p, area.cutTop(p.u(kTabsHeight)));
        area.cutTop(p.u(kGap));
    }
    drawPanes(p, area);
}

void BrowserScreen::drawBottomTools(Painter& p, const Rect& rect) {
    if (bench_.browser().active().isSelecting()) drawRowActions(p, rect);
    else drawNavigation(p, rect);
}

Rect BrowserScreen::drawTopBar(Painter& p, Rect rect) {
    browser::Browser& browser = bench_.browser();
    const float side = p.u(size::touch);
    p.iconButton(rect.cutLeft(side), Icon::Menu, [this] { bench_.show(std::make_unique<Drawer>(bench_)); });
    // The first actions offered here get a button; the menu has the rest.
    std::vector<Choice> choices = choicesFor(bench_, bench_.features().forPane, {browser.active().placePtr(), {}});
    const auto rest = choices.begin() + static_cast<std::ptrdiff_t>(std::min(choices.size(), kPaneButtons));
    p.iconButton(rect.cutRight(side), Icon::More, [this, more = std::vector<Choice>(rest, choices.end())] { showMenu(bench_, {}, more); });
    p.iconButton(rect.cutRight(side), Icon::TwoPanes, [&browser] { browser.setAlwaysTwoPanes(!browser.alwaysTwoPanes()); },
                 browser.alwaysTwoPanes() ? color::accent : color::text);
    for (auto choice = choices.begin(); choice != rest; ++choice) p.iconButton(rect.cutRight(side), choice->icon, choice->action);
    rect.cutLeft(p.u(6));
    drawBrand(p, rect.cutLeft(p.u(kBrandWidth)));
    return rect;
}

Rect BrowserScreen::drawSelectionBar(Painter& p, Rect rect) {
    browser::Pane& pane = bench_.browser().active();
    const float side = p.u(size::touch);
    p.iconButton(rect.cutLeft(side), Icon::Close, [&pane] { pane.clearSelection(); });
    p.iconButton(rect.cutRight(side), Icon::Invert, [&pane] { pane.invertSelection(); });
    p.iconButton(rect.cutRight(side), Icon::SelectAll, [&pane] { pane.selectAll(); });
    rect.cutLeft(p.u(6));
    rect.cutLeft(p.labelLeft(rect, Font::Title, format("%zu selected", pane.selectedCount()), color::accent) + p.u(kGap));
    return rect;
}

void BrowserScreen::drawTabs(Painter& p, const Rect& rect) {
    p.fill(rect, color::surface, radius::medium);
    for (int i = 0; i < 2; i++) {
        const Rect half{rect.x + rect.w / 2 * static_cast<float>(i), rect.y, rect.w / 2, rect.h};
        const Rect tab = half.inset(p.u(3), p.u(3));
        const bool active = bench_.browser().activeIndex() == i;
        if (active) p.fill(tab, color::accentDark, radius::medium - 2);
        Rect content = tab.inset(p.u(10), 0);
        const std::string letter = i == 0 ? "A" : "B";
        content.cutLeft(p.labelLeft(content, Font::Body, letter, active ? color::accent : color::faint) + p.u(8));
        p.labelLeft(content, Font::Body, bench_.browser().pane(i).place().title(), active ? color::bright : color::muted, Elide::Middle);
        p.touch().onTap(half, [this, i] { bench_.browser().activate(i); });
    }
}

void BrowserScreen::drawAccessCard(Painter& p, Rect& area) {
    browser::Storage& storage = bench_.services().storage;
    const bool asking = storage.access() == browser::Storage::Access::Asking;
    const float pad = p.u(14), inner = area.w - 2 * pad, button = p.u(size::button);
    const std::string hint = storage.accessHint();
    const float text = p.paragraphHeight(Font::Small, hint, inner);
    const Rect card = area.cutTop(text + 2 * pad + (asking ? 0 : button + p.u(10)));
    area.cutTop(p.u(kGap));
    p.fill(card, color::accentDark, radius::large);
    p.outline(card, color::accent, radius::large);
    Rect content = card.inset(pad, pad);
    p.paragraph(Font::Small, hint, {content.x, content.y}, inner, color::text);
    if (asking) return;
    Rect buttons = content.cutBottom(button);
    p.button(buttons.cutLeft(p.buttonWidth("Allow")), "Allow", ButtonStyle::Primary, [this, &storage] { notifyFailure(bench_, storage.requestAccess()); });
    buttons.cutLeft(p.u(kGap));
    p.button(buttons.cutLeft(p.buttonWidth("App settings")), "App settings", ButtonStyle::Plain, [this, &storage] { notifyFailure(bench_, storage.openAppSettings()); });
}

void BrowserScreen::drawPanes(Painter& p, const Rect& area) {
    if (!showsBoth(p.viewport())) {
        p.touch().onSwipe(area, [this](int direction) { swiped(direction); });
        panes_[static_cast<size_t>(bench_.browser().activeIndex())].draw(p, area, false);
        return;
    }
    const float gap = p.u(6), width = (area.w - gap) / 2;
    panes_[0].draw(p, {area.x, area.y, width, area.h}, true);
    panes_[1].draw(p, {area.x + width + gap, area.y, width, area.h}, true);
}

void BrowserScreen::drawNavigation(Painter& p, Rect rect) {
    browser::Browser& browser = bench_.browser();
    const browser::Pane& pane = browser.active();
    const Target target{pane.placePtr(), {}};
    const bool canCreate = !pane.place().writableFolder().empty();
    struct Button {
        Icon icon;
        TouchMap::Action action;
        Color color = color::text;
    };
    const Button buttons[] = {
        {Icon::Previous, pane.canGoBack() ? [&browser] { browser.goBack(); } : TouchMap::Action()},
        {Icon::Next, pane.canGoForward() ? [&browser] { browser.goForward(); } : TouchMap::Action()},
        {Icon::Add, canCreate ? [this, target] { showMenu(bench_, "Create", choicesFor(bench_, bench_.features().forNew, target)); } : TouchMap::Action(),
         color::accent},
        {Icon::Swap, [&browser] { browser.swapPanes(); }},
        {Icon::Up, pane.canGoUp() ? [&browser] { browser.goUp(); } : TouchMap::Action()},
    };
    const float width = rect.w / static_cast<float>(std::size(buttons));
    for (const Button& button : buttons) p.iconButton(rect.cutLeft(width), button.icon, button.action, button.color);
}

void BrowserScreen::drawRowActions(Painter& p, const Rect& rect) {
    const browser::Pane& pane = bench_.browser().active();
    const Target target{pane.placePtr(), pane.selectedRows()};
    std::vector<Choice> choices = choicesFor(bench_, bench_.features().forRows, target);
    const size_t direct = std::min(choices.size(), kRowButtons);
    const bool hasMore = choices.size() > direct;
    const float width = rect.w / static_cast<float>(direct + (hasMore ? 1 : 0));
    Rect rest = rect;
    for (size_t i = 0; i < direct; i++) {
        p.toolButton(rest.cutLeft(width), choices[i].icon, choices[i].label, choices[i].isDangerous ? color::danger : color::text, choices[i].action);
    }
    if (!hasMore) return;
    p.toolButton(rest, Icon::More, "More", color::text, [this, target] {
        const std::string title = target.isOne() ? target.rows.front().name : format("%zu selected", target.rows.size());
        showMenu(bench_, title, choicesFor(bench_, bench_.features().forRows, target), MenuSheet::Layout::Grid);
    });
}

void BrowserScreen::swiped(int direction) {
    browser::Browser& browser = bench_.browser();
    const int next = browser.activeIndex() - direction;
    if (next < 0) bench_.show(std::make_unique<Drawer>(bench_));
    else if (next < 2) browser.activate(next);
}

bool BrowserScreen::onBack() {
    browser::Pane& pane = bench_.browser().active();
    if (pane.isSelecting()) pane.clearSelection();
    else if (pane.canGoBack()) bench_.browser().goBack();
    else return false;
    return true;
}

void BrowserScreen::onKey(Key key) {
    browser::Browser& browser = bench_.browser();
    switch (key) {
        case Key::Tab: browser.switchPane(); break;
        case Key::Refresh: browser.reload(); break;
        case Key::Backspace: browser.goUp(); break;
        case Key::SelectAll: browser.active().selectAll(); break;
        case Key::Down: browser.active().scroll += kKeyScroll; break;
        case Key::Up: browser.active().scroll -= kKeyScroll; break;
        default: break;
    }
}

}  // namespace inode::ui
