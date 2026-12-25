#include "ui/board_panel.h"

#include <algorithm>

#include "chess/move_generator.h"
#include "chess/reach.h"
#include "ui/board_painter.h"

namespace nightfile::ui {
namespace {

bool reachesLastRank(chess::Piece piece, chess::Square to) {
    return piece.kind == chess::PieceKind::Pawn && to.rank() == chess::lastRank(piece.color);
}

}  // namespace

BoardPanel::BoardPanel(game::GameSession& session)
    : session_(session),
      geometry_({}, session.settings().playerColor),
      input_([this](chess::Square square) { return canPick(square); }),
      viewedPly_(session.record().plyCount()) {}

void BoardPanel::update(std::chrono::milliseconds elapsed) {
    if (!slide_) return;
    slide_->advance(elapsed);
    if (slide_->isDone()) slide_.reset();
}

void BoardPanel::draw(Canvas& canvas, const std::optional<chess::Move>& hint) const {
    const chess::GameRecord& record = session_.record();
    BoardScene scene{.position = record.positionAt(viewedPly_),
                     .lastMove = {},
                     .premove = {},
                     .hint = {},
                     .selected = input_.selected(),
                     .targets = {},
                     .slide = slide_ ? &*slide_ : nullptr,
                     .dragPosition = {}};
    if (viewedPly_ > 0) scene.lastMove = record.moves()[static_cast<std::size_t>(viewedPly_ - 1)];
    if (isLive()) {
        scene.premove = session_.premove();
        scene.hint = hint;
    }
    if (scene.selected) scene.targets = targetsOf(*scene.selected);
    if (input_.isDragging()) scene.dragPosition = input_.dragPosition();
    BoardPainter(canvas, geometry_).paint(scene);
    if (promotion_) promotion_->draw(canvas, geometry_);
}

void BoardPanel::onPointer(const PointerEvent& event) {
    if (promotion_) {
        answerPromotion(event);
        return;
    }
    if (event.kind == PointerEvent::Kind::Down && geometry_.bounds().contains(event.at)) session_.cancelPremove();
    if (const auto intent = input_.onPointer(event, geometry_)) carryOut(*intent);
}

bool BoardPanel::cancelGesture() {
    const bool wasBusy = promotion_ || input_.selected() || session_.premove();
    promotion_.reset();
    input_.clear();
    session_.cancelPremove();
    return wasBusy;
}

void BoardPanel::showPly(int ply) {
    const int target = std::clamp(ply, 0, session_.record().plyCount());
    if (target == viewedPly_) return;
    cancelGesture();
    slide_.reset();
    const bool isOneForward = target == viewedPly_ + 1;
    if (isOneForward) slide_.emplace(session_.record().moves()[static_cast<std::size_t>(viewedPly_)]);
    viewedPly_ = target;
}

void BoardPanel::onMovePlayed(const game::MovePlayed& event) {
    viewedPly_ = session_.record().plyCount();
    slide_.reset();
    if (!isDropping_) slide_.emplace(event.move);
    // The piece in the player's hand may have been captured.
    if (input_.selected() && !canPick(*input_.selected())) input_.clear();
}

void BoardPanel::onMovesTakenBack() {
    promotion_.reset();
    input_.clear();
    slide_.reset();
    viewedPly_ = session_.record().plyCount();
}

bool BoardPanel::canPick(chess::Square square) const {
    const chess::Piece piece = session_.record().current().board().at(square);
    return isLive() && !session_.isOver() && piece.belongsTo(session_.settings().playerColor);
}

std::vector<chess::Square> BoardPanel::targetsOf(chess::Square from) const {
    const chess::Position& position = session_.record().current();
    if (!session_.isPlayersTurn()) return chess::reachableSquares(position.board(), from);
    std::vector<chess::Square> targets;
    for (const chess::Move move : chess::legalMoves(position)) {
        const bool isKnown = std::ranges::find(targets, move.to) != targets.end();  // one per promotion
        if (move.from == from && !isKnown) targets.push_back(move.to);
    }
    return targets;
}

void BoardPanel::carryOut(const BoardInput::Intent& intent) {
    const std::vector<chess::Square> targets = targetsOf(intent.from);
    if (std::ranges::find(targets, intent.to) == targets.end()) return;
    if (session_.isPlayersTurn()) playOrAskPromotion(intent);
    else premove(intent);
}

void BoardPanel::playOrAskPromotion(const BoardInput::Intent& intent) {
    const chess::Move move{intent.from, intent.to};
    const chess::Piece piece = session_.record().current().board().at(move.from);
    if (reachesLastRank(piece, move.to)) {
        promotion_.emplace(move, piece.color);
        return;
    }
    isDropping_ = intent.wasDragged;
    session_.play(move);
    isDropping_ = false;
}

/// A premove has no time for questions: a pawn becomes a queen.
void BoardPanel::premove(const BoardInput::Intent& intent) {
    const chess::Piece piece = session_.record().current().board().at(intent.from);
    const auto promotion = reachesLastRank(piece, intent.to) ? chess::PieceKind::Queen : chess::PieceKind::None;
    session_.setPremove({intent.from, intent.to, promotion});
}

void BoardPanel::answerPromotion(const PointerEvent& event) {
    if (event.kind != PointerEvent::Kind::Down) return;
    const auto move = promotion_->choiceAt(event.at, geometry_);
    promotion_.reset();
    if (move) session_.play(*move);
}

}  // namespace nightfile::ui
