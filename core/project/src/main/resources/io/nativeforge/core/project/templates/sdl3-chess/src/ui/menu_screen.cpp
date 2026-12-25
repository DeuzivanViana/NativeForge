#include "ui/menu_screen.h"

#include <algorithm>

namespace nightfile::ui {
namespace {

constexpr float kMargin = 20;
constexpr float kMaxColumnWidth = 440;
constexpr float kTitleHeight = 72;
constexpr float kLogoSize = 52;
constexpr float kLabelHeight = 34;
constexpr float kRowHeight = 46;
constexpr float kButtonHeight = 54;
constexpr float kGap = 14;
constexpr float kColumnGap = 32;

std::vector<std::string> timeLabels() {
    std::vector<std::string> labels;
    for (const TimeOption& option : kTimeOptions) labels.emplace_back(option.label);
    return labels;
}

/// A column no wider than is comfortable, in the middle of [area].
Rect columnIn(const Rect& area, float height, float unit) {
    const float width = std::min(area.width, kMaxColumnWidth * unit);
    return {area.center().x - width / 2, std::max(area.y, area.center().y - height * unit / 2), width, height * unit};
}

}  // namespace

MenuScreen::MenuScreen(MenuChoices& choices, Services& services, Navigator& navigator)
    : choices_(choices),
      services_(services),
      navigator_(navigator),
      hasSavedGame_(services.store.load().has_value()),
      level_(services.levels, choices.level),
      side_({"White", "Random", "Black"}, static_cast<int>(choices.side)),
      time_(timeLabels(), choices.timeOption) {
    sound_.setIcon(services.sound.isMuted() ? Icon::SoundOff : Icon::SoundOn);
}

void MenuScreen::resize(const Viewport& viewport) {
    unit_ = viewport.unit;
    constexpr float kOpponentHeight = kTitleHeight + kGap + LevelCard::kHeight;
    const float optionsHeight = 2 * (kLabelHeight + kRowHeight) + kGap * 2 + kButtonHeight + (hasSavedGame_ ? kButtonHeight + kGap : 0);

    Rect area = viewport.area.inset(kMargin * unit_);
    const bool isWide = area.width > area.height;
    Rect opponent;
    Rect options;
    if (isWide) {
        opponent = columnIn(area.takeLeft((area.width - kColumnGap * unit_) / 2), kOpponentHeight, unit_);
        area.takeLeft(kColumnGap * unit_);
        options = columnIn(area, optionsHeight, unit_);
    } else {
        Rect column = columnIn(area, kOpponentHeight + optionsHeight, unit_);
        opponent = column.takeTop(kOpponentHeight * unit_);
        options = column;
    }

    title_ = opponent.takeTop(kTitleHeight * unit_);
    Rect titleRow = title_;
    sound_.place(Rect::squareAround(titleRow.takeRight(kRowHeight * unit_).center(), kRowHeight * unit_), unit_);
    opponent.takeTop(kGap * unit_);
    level_.place(opponent, unit_);

    sideLabel_ = options.takeTop(kLabelHeight * unit_);
    side_.place(options.takeTop(kRowHeight * unit_), unit_);
    timeLabel_ = options.takeTop(kLabelHeight * unit_);
    time_.place(options.takeTop(kRowHeight * unit_), unit_);
    options.takeTop(2 * kGap * unit_);
    play_.place(options.takeTop(kButtonHeight * unit_), unit_);
    options.takeTop(kGap * unit_);
    if (hasSavedGame_) resume_.place(options.takeTop(kButtonHeight * unit_), unit_);
}

void MenuScreen::draw(Canvas& canvas) {
    Rect titleRow = title_;
    const Rect logo = Rect::squareAround(titleRow.takeLeft(kLogoSize * unit_).center(), kLogoSize * unit_);
    canvas.piece({chess::PieceKind::Knight, chess::Color::White}, logo);
    titleRow.takeLeft(8 * unit_);
    canvas.text("Nightfile", titleRow, TextStyle::Display, theme::kText);
    sound_.draw(canvas);

    level_.draw(canvas);
    canvas.text("You play", sideLabel_, TextStyle::Body, theme::kTextMuted);
    side_.draw(canvas);
    canvas.text("Clock", timeLabel_, TextStyle::Body, theme::kTextMuted);
    time_.draw(canvas);
    play_.draw(canvas);
    if (hasSavedGame_) resume_.draw(canvas);
}

void MenuScreen::onPointer(const PointerEvent& event) {
    if (level_.onPointer(event)) choices_.level = level_.selected();
    if (side_.onPointer(event)) choices_.side = static_cast<SideChoice>(side_.selected());
    if (time_.onPointer(event)) choices_.timeOption = time_.selected();
    if (sound_.onPointer(event)) toggleSound();
    if (play_.onPointer(event)) navigator_.startGame(chosenSettings());
    if (hasSavedGame_ && resume_.onPointer(event)) navigator_.resumeSavedGame();
}

void MenuScreen::toggleSound() {
    const bool isMuted = !services_.sound.isMuted();
    services_.sound.setMuted(isMuted);
    sound_.setIcon(isMuted ? Icon::SoundOff : Icon::SoundOn);
    services_.sound.play(Sound::Move);  // silent when it was just turned off
}

game::GameSettings MenuScreen::chosenSettings() const {
    const bool wantsWhite = choices_.side == SideChoice::Random ? services_.tossCoin() : choices_.side == SideChoice::White;
    return {choices_.level, wantsWhite ? chess::Color::White : chess::Color::Black,
            kTimeOptions[static_cast<std::size_t>(choices_.timeOption)].control};
}

}  // namespace nightfile::ui
