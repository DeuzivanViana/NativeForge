#include "ui/move_strip.h"

#include "chess/notation.h"

namespace nightfile::ui {
namespace {

constexpr float kMargin = 14;
constexpr float kPadding = 7;
constexpr float kNumberGap = 4;
constexpr float kDragSlop = 8;
constexpr float kMarkMargin = 5;

/// "12." before White's twelfth move.
std::string numberBefore(int ply) { return ply % 2 == 0 ? std::to_string(ply / 2 + 1) + "." : ""; }

}  // namespace

void MoveStrip::show(const chess::GameRecord& game, int viewedPly) {
    const chess::MoveList& moves = game.moves();
    // Notation is slow to work out, so only moves that were not here before are.
    std::size_t known = 0;
    while (known < entries_.size() && known < moves.size() && entries_[known].move == moves[known]) ++known;
    entries_.resize(known);
    for (int ply = entryCount(); ply < game.plyCount(); ++ply) {
        const chess::Move move = moves[static_cast<std::size_t>(ply)];
        entries_.push_back({move, chess::toSan(game.positionAt(ply), move), {}});
    }
    viewedPly_ = viewedPly;
}

void MoveStrip::layOut(Canvas& canvas) {
    float x = kMargin * unit_;
    for (int ply = 0; ply < entryCount(); ++ply) {
        const std::string number = numberBefore(ply);
        if (!number.empty()) x += canvas.textWidth(number, TextStyle::Body) + kNumberGap * unit_;
        Entry& entry = entries_[static_cast<std::size_t>(ply)];
        const float width = canvas.textWidth(entry.text, TextStyle::Strong) + 2 * kPadding * unit_;
        entry.bounds = {x, 0, width, bounds_.height};
        x += width;
    }
    scroll_.setRange(x + kMargin * unit_, bounds_.width);
    if (revealedPly_ == viewedPly_) return;
    revealedPly_ = viewedPly_;
    if (viewedPly_ == entryCount()) scroll_.scrollToEnd();
    else if (viewedPly_ == 0) scroll_.reveal(0, 0, bounds_.width);
    else {
        const Rect& viewed = entries_[static_cast<std::size_t>(viewedPly_ - 1)].bounds;
        scroll_.reveal(viewed.x - viewed.width, viewed.right() + viewed.width, bounds_.width);
    }
}

void MoveStrip::draw(Canvas& canvas) {
    layOut(canvas);
    canvas.fill(bounds_, theme::kSurface);
    canvas.pushClip(bounds_);
    for (int ply = 0; ply < entryCount(); ++ply) {
        const Entry& entry = entries_[static_cast<std::size_t>(ply)];
        Rect box = entry.bounds;
        box.x += bounds_.x - scroll_.offset();
        box.y = bounds_.y;
        const bool isViewed = ply + 1 == viewedPly_;
        if (isViewed) {
            canvas.fill({box.x, box.y + kMarkMargin * unit_, box.width, box.height - 2 * kMarkMargin * unit_},
                        theme::kSurfaceRaised, 6 * unit_);
        }
        const float beforeWidth = 60 * unit_;
        canvas.text(numberBefore(ply), {box.x - beforeWidth - kNumberGap * unit_ + kPadding * unit_ / 2, box.y, beforeWidth, box.height},
                    TextStyle::Body, theme::kTextDisabled, Align::Right);
        canvas.text(entry.text, box, TextStyle::Strong, isViewed ? theme::kAccent : theme::kTextMuted, Align::Center);
    }
    canvas.popClip();
}

std::optional<int> MoveStrip::onPointer(const PointerEvent& event) {
    switch (event.kind) {
        case PointerEvent::Kind::Down:
            if (bounds_.contains(event.at)) scroll_.press(event.at.x);
            return std::nullopt;
        case PointerEvent::Kind::Move: scroll_.drag(event.at.x, kDragSlop * unit_); return std::nullopt;
        case PointerEvent::Kind::Cancel: scroll_.cancel(); return std::nullopt;
        case PointerEvent::Kind::Up: break;
    }
    if (!scroll_.release()) return std::nullopt;
    const Point inContent{event.at.x - bounds_.x + scroll_.offset(), event.at.y - bounds_.y};
    for (int ply = 0; ply < entryCount(); ++ply) {
        if (entries_[static_cast<std::size_t>(ply)].bounds.contains(inContent)) return ply + 1;
    }
    return std::nullopt;
}

}  // namespace nightfile::ui
