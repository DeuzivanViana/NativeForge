#include "ui/pane_view.h"

#include <algorithm>

#include "base/format.h"
#include "ui/features.h"
#include "ui/menu_sheet.h"
#include "ui/opening.h"
#include "ui/thumbnails.h"

namespace inode::ui {
namespace {

constexpr float kRowHeight = 58, kPathHeight = 38, kTotalsHeight = 24;
constexpr float kTile = 40, kRowGap = 11, kRowPadding = 6;
constexpr float kNarrow = 250;     // panes below this width give up some space
constexpr float kNarrowTile = 34;
constexpr float kRevealedAt = 2;   // rows above one that is scrolled to

std::string counted(size_t count, const char* one, const char* many) { return formatCount(count) + " " + (count == 1 ? one : many); }

std::string totalsOf(const browser::Pane& pane) {
    if (pane.isSelecting()) {
        uint64_t bytes = 0;
        for (const browser::Row& row : pane.selectedRows()) bytes += row.directory ? 0 : row.size;
        return format("%zu selected", pane.selectedCount()) + (bytes > 0 ? "  " + formatSize(bytes) : "");
    }
    const auto folders =
        static_cast<size_t>(std::count_if(pane.rows().begin(), pane.rows().end(), [](const browser::Row& row) { return row.directory; }));
    const size_t files = pane.rows().size() - folders;
    std::string text;
    if (folders > 0) text = counted(folders, "folder", "folders") + "  ";
    const bool areApps = pane.place().kind() == browser::Place::Kind::Apps;
    if (files > 0 || folders == 0) text += areApps ? counted(files, "app", "apps") : counted(files, "file", "files");
    if (!pane.summary().empty()) text += "  " + pane.summary();
    return text;
}

bool isNarrow(const Painter& p, const Rect& rect) { return rect.w < p.u(kNarrow); }

}  // namespace

void PaneView::draw(Painter& p, Rect rect, bool beside) {
    const bool active = bench_.browser().activeIndex() == index_;
    if (beside) {
        p.fill(rect, color::surface, radius::large);
        p.outline(rect, active ? color::accent : color::line, radius::large);
        p.touch().onTap(rect, [this] { activate(); });
        rect = rect.inset(p.u(6), p.u(5));
    }
    drawPath(p, rect.cutTop(p.u(kPathHeight)), beside);
    drawTotals(p, rect.cutTop(p.u(kTotalsHeight)).inset(p.u(12), 0));
    drawList(p, rect);
}

void PaneView::drawPath(Painter& p, const Rect& rect, bool beside) {
    const browser::Place& place = pane().place();
    if (!beside) p.fill(rect, color::surface, radius::medium);
    Rect content = rect.inset(p.u(12), 0);
    const std::string folder = place.writableFolder();
    if (!folder.empty() && !isNarrow(p, rect)) {
        const bool marked = bench_.browser().isBookmarked(folder);
        const Rect star = content.cutRight(p.u(30));
        p.icon(marked ? Icon::Bookmarked : Icon::Bookmark, star, marked ? color::accent : color::muted, 18);
        p.touch().onTap({star.x, rect.y, rect.right() - star.x, rect.h}, [this, folder] { bench_.browser().toggleBookmark(folder); });
    }
    const bool active = bench_.browser().activeIndex() == index_;
    p.labelLeft(content, Font::Small, place.path(), active ? color::accent : color::text, Elide::Middle);
    p.touch().onTap(content, [this] {
        activate();
        showAncestors();
    });
}

void PaneView::drawTotals(Painter& p, const Rect& rect) {
    p.labelLeft(rect, Font::Small, totalsOf(pane()), pane().isSelecting() ? color::accent : color::muted);
}

void PaneView::drawList(Painter& p, const Rect& rect) {
    browser::Pane& pane = this->pane();
    const float rowHeight = p.u(kRowHeight);
    const size_t above = pane.canGoUp() ? 1 : 0;  // the ".." row
    const size_t count = pane.rows().size() + above;
    if (const int revealed = pane.takeRevealed(); revealed >= 0) {
        pane.scroll = std::max(0.0f, (static_cast<float>(revealed) + static_cast<float>(above) - kRevealedAt) * rowHeight);
    }
    const float contentHeight = static_cast<float>(count) * rowHeight + p.u(16);
    p.touch().onScroll(rect, &pane.scroll, contentHeight - rect.h);

    const ClipScope clip(p, rect);
    // Only what shows is drawn: a camera folder can hold thousands of files.
    for (auto i = static_cast<size_t>(pane.scroll / rowHeight); i < count; i++) {
        const Rect row{rect.x, rect.y + static_cast<float>(i) * rowHeight - pane.scroll, rect.w, rowHeight};
        if (row.y > rect.bottom()) break;
        const Rect visible = row.intersected(rect);
        if (i < above) drawParentRow(p, row, visible);
        else drawRow(p, pane.rows()[i - above], row, visible);
    }
    if (pane.rows().empty()) drawEmpty(p, {rect.x, rect.y + static_cast<float>(above) * rowHeight - pane.scroll, rect.w, rect.h});
    p.scrollBar(rect, pane.scroll, contentHeight);
}

void PaneView::drawParentRow(Painter& p, const Rect& rect, const Rect& visible) {
    const float side = p.u(isNarrow(p, rect) ? kNarrowTile : kTile);
    const Rect tile{rect.x + p.u(kRowPadding), rect.center().y - side / 2, side, side};
    p.fill(tile, color::raised, radius::medium);
    p.icon(Icon::Up, tile, color::muted);
    const float x = tile.right() + p.u(kRowGap);
    p.labelLeft({x, rect.y, rect.right() - x, rect.h}, Font::Body, "..", color::muted);
    p.touch().onTap(visible, [this] {
        activate();
        bench_.browser().goUp();
    });
}

void PaneView::drawRow(Painter& p, const browser::Row& row, const Rect& rect, const Rect& visible) {
    const bool selected = pane().isSelected(row), narrow = isNarrow(p, rect);
    if (selected) p.fill(rect.inset(0, p.u(1.5f)), color::accentDark, radius::medium);
    const float side = p.u(narrow ? kNarrowTile : kTile);
    const Rect tile{rect.x + p.u(kRowPadding), rect.center().y - side / 2, side, side};
    drawTile(p, row, tile, selected);

    const float x = tile.right() + p.u(kRowGap), right = rect.right() - p.u(10);
    const float lines = p.height(Font::Body) + p.u(2) + p.height(Font::Small);
    const float nameY = rect.center().y - lines / 2, detailY = nameY + p.height(Font::Body) + p.u(2);
    const Color ink = row.broken ? color::muted : selected ? color::bright : color::text;
    p.label(Font::Body, row.name, {x, nameY}, ink, right - x, Elide::Middle);
    float detailRight = right;
    if (!row.directory) {
        const std::string size = formatSize(row.size);
        const float width = p.width(Font::Small, size);
        detailRight -= width;
        p.label(Font::Small, size, {detailRight, detailY}, color::muted, width + 1);
        detailRight -= p.u(8);
    }
    // A narrow pane has room for the size, not for permissions and dates too.
    if (!narrow || row.directory) p.label(Font::Small, row.detail, {x, detailY}, color::muted, detailRight - x);

    // The row opens, or selects while something is selected; the tile always selects; a long press shows the menu.
    const auto menu = [this, row] { showRowMenu(row); };
    p.touch().onTap(visible, [this, row] {
        activate();
        if (pane().isSelecting()) pane().toggle(row);
        else openRow(bench_, pane(), row);
    }, menu);
    p.touch().onTap(Rect{rect.x, rect.y, tile.right() + p.u(kRowGap) / 2 - rect.x, rect.h}.intersected(visible), [this, row] {
        activate();
        pane().toggle(row);
    }, menu);
}

void PaneView::drawTile(Painter& p, const browser::Row& row, const Rect& tile, bool selected) {
    if (selected) {
        p.fill(tile, color::accent, radius::medium);
        p.icon(Icon::Check, tile, color::background);
        return;
    }
    p.fill(tile, color::raised, radius::medium);
    const Picture* thumbnail = bench_.thumbnails().of(pane().place(), row, static_cast<int>(tile.w), p.u(radius::medium));
    const bool opensLikeFolder = row.kind == files::Kind::Archive || row.kind == files::Kind::Package;
    if (thumbnail != nullptr) thumbnail->draw(tile, true);
    else if (row.directory) p.icon(Icon::Folder, tile, color::text, 22);
    else p.labelCentered(tile, Font::Small, files::badgeOf(row.name), opensLikeFolder ? color::accent : color::muted);
    if (row.symlink) p.fill({tile.right() - p.u(9), tile.bottom() - p.u(9), p.u(8), p.u(8)}, row.broken ? color::faint : color::accent, 4);
}

void PaneView::drawEmpty(Painter& p, const Rect& rect) {
    const std::string& error = pane().error();
    const Rect text = rect.inset(p.u(14), p.u(18));
    if (error.empty()) p.label(Font::Small, "Nothing here", {text.x, text.y}, color::muted, text.w);
    else p.paragraph(Font::Small, error, {text.x, text.y}, text.w, color::accent);
}

void PaneView::showAncestors() {
    std::vector<Choice> choices;
    for (const browser::PlacePtr& place : browser::ancestorsOf(pane().place())) {
        choices.push_back({place->path(), Icon::Up, [this, place] {
                               activate();
                               bench_.browser().open(place);
                           }});
    }
    choices.push_back({"Copy path", Icon::Copy, [this, path = pane().place().path()] {
                           bench_.services().apps.copyText(path);
                           bench_.notify("Path copied");
                       }});
    showMenu(bench_, pane().place().path(), std::move(choices));
}

void PaneView::showRowMenu(const browser::Row& row) {
    activate();
    // Inside a selection the menu is about all of it.
    const Target target{pane().placePtr(), pane().isSelected(row) ? pane().selectedRows() : std::vector{row}};
    showMenu(bench_, target.isOne() ? row.name : format("%zu selected", target.rows.size()),
             choicesFor(bench_, bench_.features().forRows, target), MenuSheet::Layout::Grid);
}

}  // namespace inode::ui
