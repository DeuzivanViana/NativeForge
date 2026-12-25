#include "ui/game_screen.h"

#include <iterator>
#include <string>
#include <utility>

#include "game/material.h"
#include "ui/outcome_text.h"

namespace nightfile::ui {
namespace {

constexpr float kHeaderButtonSize = 44;
constexpr float kHeaderMargin = 4;

Icon iconOf(const chess::Outcome& outcome, chess::Color player) {
    if (outcome.isDraw()) return Icon::Equal;
    return outcome.winner == player ? Icon::Trophy : Icon::Flag;
}

}  // namespace

void GameScreen::observeSession() {
    // In this order: the board first, so what the others trigger already sees the new position.
    session_.addObserver(board_);
    session_.addObserver(hints_);
    session_.addObserver(autoSave_);
    session_.addObserver(soundEffects_);
    session_.addObserver(*this);
    refreshControls();
}

void GameScreen::resize(const Viewport& viewport) {
    viewport_ = viewport;
    layout_ = layOutGame(viewport);
    const float unit = viewport.unit;
    board_.place(layout_.board);
    moves_.place(layout_.moves, unit);

    Rect header = layout_.header.inset(kHeaderMargin * unit);
    back_.place(header.takeLeft(kHeaderButtonSize * unit), unit);
    end_.place(header.takeRight(kHeaderButtonSize * unit), unit);

    Button* const toolbar[] = {&flip_, &takeBack_, &hint_, &previous_, &next_};
    Rect rest = layout_.toolbar;
    const float width = rest.width / static_cast<float>(std::size(toolbar));
    for (Button* button : toolbar) button->place(rest.takeLeft(width).inset(kHeaderMargin * unit), unit);
    if (dialog_) dialog_->resize(viewport);
}

void GameScreen::update(std::chrono::milliseconds elapsed) {
    session_.update(elapsed);
    hints_.update();
    board_.update(elapsed);
    refreshControls();
}

void GameScreen::refreshControls() {
    const int ply = board_.viewedPly();
    const int lastPly = session_.record().plyCount();
    takeBack_.setEnabled(session_.canTakeBack());
    hint_.setEnabled(session_.isPlayersTurn() && ply == lastPly && !hints_.isSearching());
    previous_.setEnabled(ply > 0);
    next_.setEnabled(ply < lastPly);
    end_.setIcon(session_.isOver() ? Icon::Trophy : Icon::Flag);
    moves_.show(session_.record(), ply);
}

void GameScreen::draw(Canvas& canvas) {
    drawHeader(canvas);
    moves_.draw(canvas);
    const chess::Color bottom = board_.bottom();
    panelOf(chess::opposite(bottom)).draw(canvas, layout_.opponent, viewport_.unit);
    panelOf(bottom).draw(canvas, layout_.player, viewport_.unit);
    for (const Button* button : {&flip_, &takeBack_, &hint_, &previous_, &next_}) button->draw(canvas);
    board_.draw(canvas, hints_.hint());  // last: a dragged piece may leave the board
    if (dialog_) dialog_->draw(canvas);
}

void GameScreen::drawHeader(Canvas& canvas) const {
    back_.draw(canvas);
    end_.draw(canvas);
    const auto& outcome = session_.outcome();
    const std::string title = outcome ? titleOf(*outcome, session_.settings().playerColor) + " " + explanationOf(outcome->reason)
                                      : "Level " + std::to_string(session_.settings().level + 1);
    canvas.text(title, layout_.header.inset(kHeaderButtonSize * viewport_.unit / 2), TextStyle::Strong, theme::kText, Align::Center);
}

PlayerPanel GameScreen::panelOf(chess::Color color) const {
    const bool isPlayer = color == session_.settings().playerColor;
    const bool isActive = !session_.isOver() && session_.record().current().sideToMove() == color;
    const int ply = board_.viewedPly();
    PlayerPanel panel;
    panel.avatar = isPlayer ? Icon::Person : Icon::Computer;
    panel.name = isPlayer ? "You" : services_.levels[static_cast<std::size_t>(session_.settings().level)].name;
    if (!isPlayer && isActive) panel.name += " is thinking\u2026";
    panel.color = color;
    panel.captured = game::capturedPieces(session_.record(), ply, color);
    panel.materialLead = game::materialLead(session_.record().positionAt(ply).board(), color);
    if (!session_.settings().timeControl.isUnlimited()) panel.clock = session_.clock().remaining(color);
    panel.isActive = isActive;
    return panel;
}

void GameScreen::onPointer(const PointerEvent& event) {
    if (dialog_) {
        const Dialog::Response response = dialog_->onPointer(event);
        if (response.closes) dialog_.reset();
        if (response.action) response.action();
        return;
    }
    onHeader(event);
    onToolbar(event);
    if (const auto ply = moves_.onPointer(event)) board_.showPly(*ply);
    board_.onPointer(event);
    refreshControls();
}

void GameScreen::onHeader(const PointerEvent& event) {
    if (back_.onPointer(event)) navigator_.showMenu();
    if (!end_.onPointer(event)) return;
    if (session_.isOver()) showResult();
    else askToResign();
}

void GameScreen::onToolbar(const PointerEvent& event) {
    if (flip_.onPointer(event)) board_.flip();
    if (takeBack_.onPointer(event)) session_.takeBack();
    if (hint_.onPointer(event)) hints_.request(session_.record());
    if (previous_.onPointer(event)) board_.showPly(board_.viewedPly() - 1);
    if (next_.onPointer(event)) board_.showPly(board_.viewedPly() + 1);
}

void GameScreen::onBack() {
    if (dialog_) dialog_.reset();
    else if (!board_.cancelGesture()) navigator_.showMenu();
}

std::chrono::milliseconds GameScreen::untilNextFrame() const {
    if (board_.isAnimating()) return kDrawNow;
    const bool isClockRunning = !session_.isOver() && !session_.settings().timeControl.isUnlimited();
    const bool isWaiting = session_.isOpponentsTurn() || hints_.isSearching();
    return isClockRunning || isWaiting ? kDrawSoon : kNothingToDraw;
}

void GameScreen::onGameEnded(const chess::Outcome&) { showResult(); }

void GameScreen::askToResign() {
    open(Dialog(Icon::Flag, "Resign?", "The game counts as lost.",
                {{"Resign", Button::Style::Danger, [this] { session_.resign(); }},
                 {"Keep playing", Button::Style::Raised, {}}}));
}

void GameScreen::showResult() {
    const chess::Outcome& outcome = session_.outcome().value();
    const chess::Color player = session_.settings().playerColor;
    open(Dialog(iconOf(outcome, player), titleOf(outcome, player), explanationOf(outcome.reason),
                {{"Rematch", Button::Style::Primary, [this] { navigator_.startGame(session_.settings()); }},
                 {"New game", Button::Style::Raised, [this] { navigator_.showMenu(); }},
                 {"Review the moves", Button::Style::Raised, {}}}));
}

void GameScreen::open(Dialog dialog) {
    board_.cancelGesture();
    dialog_ = std::move(dialog);
    dialog_->resize(viewport_);
}

}  // namespace nightfile::ui
