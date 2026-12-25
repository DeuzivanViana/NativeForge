#include "game/game_session.h"

#include <algorithm>
#include <utility>

#include "chess/move_generator.h"

namespace nightfile::game {
namespace {

using chess::Color;

chess::GameRecord replay(const chess::MoveList& moves) {
    chess::GameRecord record;
    for (const chess::Move move : moves) record.add(move);
    return record;
}

ChessClock restoredClock(const SavedGame& saved) {
    ChessClock clock(saved.settings.timeControl);
    for (const Color color : {Color::White, Color::Black}) clock.setRemaining(color, saved.remaining[chess::indexOf(color)]);
    return clock;
}

}  // namespace

GameSession::GameSession(const GameSettings& settings, MoveAdvisor& opponent)
    : settings_(settings), opponent_(opponent), clock_(settings.timeControl) {
    askOpponent();
}

GameSession::GameSession(const SavedGame& saved, MoveAdvisor& opponent)
    : settings_(saved.settings),
      opponent_(opponent),
      record_(replay(saved.moves)),
      clock_(restoredClock(saved)),
      outcome_(chess::outcomeOnBoard(record_)) {
    askOpponent();
}

GameSession::~GameSession() { opponent_.cancel(); }

void GameSession::update(std::chrono::milliseconds elapsed) {
    if (isOver()) return;
    runClock(elapsed);
    if (!isOpponentsTurn()) return;
    if (const auto move = opponent_.takeMove()) {
        apply(*move);
        playPremove();
    }
}

void GameSession::runClock(std::chrono::milliseconds elapsed) {
    // As online, the clocks start after the first move.
    if (record_.plyCount() == 0) return;
    const Color side = record_.current().sideToMove();
    clock_.spend(side, elapsed);
    if (clock_.hasRunOut(side)) finish(chess::outcomeOnTimeout(record_.current().board(), side));
}

bool GameSession::play(chess::Move move) {
    if (!isPlayersTurn() || !isLegal(move)) return false;
    apply(move);
    askOpponent();
    return true;
}

void GameSession::setPremove(chess::Move move) {
    if (isOpponentsTurn()) premove_ = move;
}

void GameSession::playPremove() {
    if (const auto move = std::exchange(premove_, std::nullopt)) play(*move);
}

bool GameSession::canTakeBack() const { return !isOver() && record_.plyCount() >= pliesToTakeBack(); }

void GameSession::takeBack() {
    if (!canTakeBack()) return;
    const int plies = pliesToTakeBack();
    opponent_.cancel();
    premove_.reset();
    record_.truncate(record_.plyCount() - plies);
    askOpponent();
    for (GameObserver* observer : observers_) observer->onMovesTakenBack();
}

void GameSession::resign() {
    if (!isOver()) finish({chess::EndReason::Resignation, chess::opposite(settings_.playerColor)});
}

void GameSession::apply(chess::Move move) {
    const chess::Position& before = record_.current();
    MovePlayed event{move, before.sideToMove(), before.isCapture(move), before.isCastling(move)};
    clock_.moveMade(event.by);
    record_.add(move);
    event.givesCheck = record_.current().isInCheck();
    for (GameObserver* observer : observers_) observer->onMovePlayed(event);
    if (const auto outcome = chess::outcomeOnBoard(record_)) finish(*outcome);
}

void GameSession::askOpponent() {
    if (!isOpponentsTurn()) return;
    std::optional<TimeBudget> budget;
    if (!settings_.timeControl.isUnlimited()) {
        budget = TimeBudget{clock_.remaining(chess::opposite(settings_.playerColor)), settings_.timeControl.increment};
    }
    opponent_.start(record_, settings_.level, budget);
}

void GameSession::finish(const chess::Outcome& outcome) {
    outcome_ = outcome;
    premove_.reset();
    opponent_.cancel();
    for (GameObserver* observer : observers_) observer->onGameEnded(outcome);
}

bool GameSession::isLegal(chess::Move move) const {
    const chess::MoveList legal = chess::legalMoves(record_.current());
    return std::ranges::find(legal, move) != legal.end();
}

SavedGame GameSession::snapshot() const {
    return {settings_, {clock_.remaining(Color::White), clock_.remaining(Color::Black)}, record_.moves()};
}

}  // namespace nightfile::game
