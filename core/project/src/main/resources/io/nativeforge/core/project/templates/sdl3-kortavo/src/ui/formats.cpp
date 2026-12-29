#include "ui/formats.h"

namespace kortavo::ui {

void drawFormat(Painter& p, const Rect& box, const Format& format, float most, Color ink) {
    const float ratio = static_cast<float>(format.width) / static_cast<float>(format.height);
    const float w = ratio > 1 ? most : most * ratio, h = ratio > 1 ? most / ratio : most;
    p.canvas.outline({box.center().x - w / 2, box.center().y - h / 2, w, h}, ink, p.u(3), p.u(1.8f));
}

}  // namespace kortavo::ui
