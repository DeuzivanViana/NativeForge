#include "ui/player_panel.h"

#include <iomanip>
#include <sstream>

namespace nightfile::ui {
namespace {

using namespace std::chrono_literals;

constexpr float kAvatarSize = 38;
constexpr float kGap = 10;
constexpr float kClockWidth = 88;
constexpr float kClockHeight = 34;
constexpr float kRowHeight = 19;
constexpr float kChipPadding = 4;
constexpr float kSamePieceStep = 6;   // like pieces overlap
constexpr float kOtherPieceStep = 12;
constexpr auto kLowTime = 20s;
constexpr auto kTimeWithTenths = 10s;

float stepBetween(chess::PieceKind left, chess::PieceKind right) { return left == right ? kSamePieceStep : kOtherPieceStep; }

}  // namespace

std::string formatClock(std::chrono::milliseconds time) {
    const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(time);
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(time - minutes);
    std::ostringstream text;
    text << minutes.count() << ':' << std::setw(2) << std::setfill('0') << seconds.count();
    if (time < kTimeWithTenths) text << '.' << (time % 1s) / 100ms;
    return text.str();
}

void PlayerPanel::draw(Canvas& canvas, const Rect& bounds, float unit) const {
    Rect rest = bounds;
    if (clock) {
        drawClock(canvas, rest.takeRight(kClockWidth * unit), unit);
        rest.takeRight(kGap * unit);
    }

    const Rect avatarBox = Rect::squareAround(rest.takeLeft(kAvatarSize * unit).center(), kAvatarSize * unit);
    canvas.fill(avatarBox, theme::kSurfaceRaised, 10 * unit);
    canvas.icon(avatar, avatarBox.inset(9 * unit), isActive ? theme::kAccent : theme::kTextMuted);
    rest.takeLeft(kGap * unit);

    Rect lines{rest.x, rest.center().y - kRowHeight * unit, rest.width, 2 * kRowHeight * unit};
    canvas.text(name, lines.takeTop(kRowHeight * unit), TextStyle::Strong, theme::kText);
    drawCaptured(canvas, lines, unit);
}

void PlayerPanel::drawCaptured(Canvas& canvas, Rect row, float unit) const {
    if (!captured.empty()) {
        // Black pieces would vanish on the dark background without a lighter one behind them.
        Rect chip = row.takeLeft(capturedWidth() * unit).inset(unit);
        canvas.fill(chip, theme::kDarkSquare, chip.height / 2);
        chip.takeLeft(kChipPadding * unit);
        auto previous = captured.front();
        for (std::size_t index = 0; index < captured.size(); ++index) {
            if (index > 0) chip.takeLeft(stepBetween(previous, captured[index]) * unit);
            canvas.piece({captured[index], chess::opposite(color)}, {chip.x, chip.y, chip.height, chip.height});
            previous = captured[index];
        }
        row.takeLeft(kGap / 2 * unit);
    }
    if (materialLead <= 0) return;
    canvas.text("+" + std::to_string(materialLead), row, TextStyle::Caption, theme::kTextMuted);
}

float PlayerPanel::capturedWidth() const {
    float width = 2 * kChipPadding + kRowHeight;
    for (std::size_t index = 1; index < captured.size(); ++index) width += stepBetween(captured[index - 1], captured[index]);
    return width;
}

void PlayerPanel::drawClock(Canvas& canvas, const Rect& bounds, float unit) const {
    const Rect box{bounds.x, bounds.center().y - kClockHeight * unit / 2, bounds.width, kClockHeight * unit};
    const bool isLow = *clock < kLowTime;
    Rgba background = isActive ? theme::kLightClock : theme::kSurface;
    Rgba foreground = isActive ? theme::kOnLightClock : theme::kTextMuted;
    if (isLow && isActive) {
        background = theme::kDanger;
        foreground = theme::kText;
    }
    canvas.fill(box, background, 8 * unit);
    canvas.text(formatClock(*clock), box, TextStyle::Title, foreground, Align::Center);
}

}  // namespace nightfile::ui
