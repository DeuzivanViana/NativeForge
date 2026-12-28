#include "ui/job_sheet.h"

#include <algorithm>

#include "base/format.h"

namespace inode::ui {
namespace {

constexpr double kHiddenSeconds = 0.25;  // quicker jobs would only make the screen flash
constexpr float kWidest = 420, kPadding = 18;

// Bytes when their total is known, else items; negative when neither is.
float fractionOf(const Progress::Snapshot& progress) {
    if (progress.totalBytes > 0) return static_cast<float>(static_cast<double>(progress.bytes) / static_cast<double>(progress.totalBytes));
    if (progress.totalItems > 0) return static_cast<float>(progress.items) / static_cast<float>(progress.totalItems);
    return -1;
}

std::string numbersOf(const Progress::Snapshot& progress, double elapsed) {
    if (progress.totalBytes > 0) {
        const double speed = static_cast<double>(progress.bytes) / std::max(0.1, elapsed);
        return format("%.0f%%  %s of %s  %s/s", 100.0 * std::min(1.0f, fractionOf(progress)), formatSize(progress.bytes).c_str(),
                      formatSize(progress.totalBytes).c_str(), formatSize(static_cast<uint64_t>(speed)).c_str());
    }
    if (progress.totalItems > 0) return formatCount(progress.items) + " of " + formatCount(progress.totalItems) + " items";
    if (progress.items > 0) return formatCount(progress.items) + " found  " + formatDuration(elapsed);
    return formatDuration(elapsed);
}

}  // namespace

bool JobSheet::onBack() {
    job_.progress().cancel();
    return true;
}

void JobSheet::draw(Painter& p) {
    p.touch().cover();
    p.touch().onTap(p.viewport().screen, [] {});
    if (job_.elapsed() < kHiddenSeconds) return;

    const Progress::Snapshot progress = job_.progress().snapshot();
    const Rect& safe = p.viewport().safe;
    const float pad = p.u(kPadding), gap = p.u(10);
    const float width = std::min(safe.w - 2 * p.u(16), p.u(kWidest));
    const float height = 2 * pad + p.height(Font::Title) + 2 * p.height(Font::Small) + p.u(8) + 4 * gap + p.u(size::button);
    const Rect card{safe.x + (safe.w - width) / 2, safe.y + (safe.h - height) / 2, width, height};
    p.fill(p.viewport().screen, color::dim);
    p.fill(card, color::surface, radius::sheet);
    p.outline(card, color::line, radius::sheet);

    Rect content = card.inset(pad, pad);
    p.labelLeft(content.cutTop(p.height(Font::Title)), Font::Title, job_.title(), color::bright, Elide::Middle);
    content.cutTop(gap);
    p.labelLeft(content.cutTop(p.height(Font::Small)), Font::Small, progress.current, color::muted, Elide::Middle);
    content.cutTop(gap);
    p.progressBar(content.cutTop(p.u(8)), fractionOf(progress));
    content.cutTop(gap);
    p.labelLeft(content.cutTop(p.height(Font::Small)), Font::Small, numbersOf(progress, job_.elapsed()), color::text);

    const bool cancelling = job_.progress().cancelled();
    const char* label = cancelling ? "Cancelling..." : "Cancel";
    Rect line = content.cutBottom(p.u(size::button));
    p.button(line.cutRight(p.buttonWidth(label)), label, ButtonStyle::Plain,
             cancelling ? TouchMap::Action() : [this] { job_.progress().cancel(); });
}

}  // namespace inode::ui
