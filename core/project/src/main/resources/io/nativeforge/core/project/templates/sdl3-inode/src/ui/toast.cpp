#include "ui/toast.h"

#include <algorithm>

namespace inode::ui {
namespace {

constexpr uint64_t kInfoMs = 2800, kProblemMs = 5500;
constexpr float kWidest = 420, kPadding = 14;

}  // namespace

void Toast::show(std::string message, Tone tone) {
    message_ = std::move(message);
    tone_ = tone;
    until_ = 0;
}

void Toast::draw(Painter& p) {
    if (message_.empty()) return;
    const bool problem = tone_ == Tone::Problem;
    if (until_ == 0) until_ = p.now() + (problem ? kProblemMs : kInfoMs);
    if (p.now() >= until_) {
        message_.clear();
        return;
    }
    const Rect& safe = p.viewport().safe;
    const float pad = p.u(kPadding), widest = std::min(safe.w - p.u(32), p.u(kWidest)) - 2 * pad;
    const float textWidth = std::min(widest, p.width(Font::Small, message_) + 1), textHeight = p.paragraphHeight(Font::Small, message_, textWidth);
    const Rect box{safe.x + (safe.w - textWidth) / 2 - pad, safe.bottom() - p.u(size::bottomBar + 24) - textHeight - 1.6f * pad, textWidth + 2 * pad,
                   textHeight + 1.6f * pad};
    p.fill(box, color::raised, radius::large);
    p.outline(box, problem ? color::accent : color::line, radius::large);
    p.paragraph(Font::Small, message_, {box.x + pad, box.y + 0.8f * pad}, textWidth, problem ? color::accent : color::text);
    p.touch().onTap(box, [this] { message_.clear(); });
}

}  // namespace inode::ui
