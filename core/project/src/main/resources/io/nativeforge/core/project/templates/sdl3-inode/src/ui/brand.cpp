#include "ui/brand.h"

namespace inode::ui {

void drawBrand(Painter& p, const Rect& rect) {
    const float height = p.height(Font::Title) * 0.8f;
    p.fill({rect.x, rect.center().y - height / 2, p.u(8), height}, color::accent, 2.5f);
    p.labelLeft({rect.x + p.u(15), rect.y, rect.w - p.u(15), rect.h}, Font::Title, "inode", color::bright);
}

}  // namespace inode::ui
