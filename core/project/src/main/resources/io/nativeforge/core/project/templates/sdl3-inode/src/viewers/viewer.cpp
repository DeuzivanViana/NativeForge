#include "viewers/viewer.h"

#include <algorithm>

#include "files/path.h"
#include "ui/features.h"
#include "ui/opening.h"

namespace inode::viewers {

using ui::Font;
using ui::Icon;
using ui::Rect;
namespace color = ui::color;

namespace {

constexpr float kFarBelow = 1e9f;  // the scroll area brings it back to the end

}  // namespace

void Viewer::draw(ui::Painter& p) {
    const ui::Viewport& view = p.viewport();
    p.fill(view.screen, color::background);
    p.touch().cover();
    Rect area = view.safe.inset(p.u(ui::size::gutter - 2), 0);
    Rect top = area.cutTop(p.u(ui::size::bar));
    const Rect bottom = area.cutBottom(p.u(ui::size::bottomBar + 16)).inset(0, p.u(8));
    drawContents(p, {view.safe.x, area.y, view.safe.w, area.h});

    p.iconButton(top.cutLeft(p.u(ui::size::touch)), Icon::Previous, [this] { bench_.close(*this); });
    top.cutLeft(p.u(4));
    const float gap = p.u(2), lines = p.height(Font::Body) + gap + p.height(Font::Small);
    const float y = top.center().y - lines / 2;
    p.label(Font::Body, files::nameOf(path_), {top.x, y}, color::bright, top.w, ui::Elide::Middle);
    p.label(Font::Small, details(), {top.x, y + p.height(Font::Body) + gap}, color::muted, top.w);

    p.fill(bottom, color::surface, ui::radius::large);
    p.outline(bottom, color::line, ui::radius::large);
    const std::vector<Tool> all = tools();
    Rect rest = bottom.inset(p.u(6), 0);
    const float width = rest.w / static_cast<float>(std::max<size_t>(1, all.size()));
    for (const Tool& tool : all) p.toolButton(rest.cutLeft(width), tool.icon, tool.label, tool.action ? color::text : color::faint, tool.action);
}

Viewer::Tool Viewer::openWithTool() {
    return {Icon::OpenWith, "Open with", [this] { ui::openInOtherApp(bench_, path_); }};
}

Viewer::Tool Viewer::shareTool() {
    return {Icon::Share, "Share", [this] { ui::share(bench_, path_); }};
}

void Viewer::switchTo(const ui::FileHandler& handler) {
    bench_.close(*this);
    handler.open(bench_, {path_, {}});
}

void scrollWithKey(ui::Key key, float& scroll, float line, float page) {
    switch (key) {
        case ui::Key::Up: scroll -= line; break;
        case ui::Key::Down: scroll += line; break;
        case ui::Key::PageUp: scroll -= page; break;
        case ui::Key::PageDown: scroll += page; break;
        case ui::Key::Home: scroll = 0; break;
        case ui::Key::End: scroll = kFarBelow; break;
        default: break;
    }
    scroll = std::max(0.0f, scroll);
}

}  // namespace inode::viewers
