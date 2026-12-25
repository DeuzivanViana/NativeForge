#include "chess/move_generator.h"

#include <algorithm>
#include <span>

#include "chess/attacks.h"

namespace nightfile::chess {
namespace {

enum class Scope { All, CapturesOnly };

constexpr std::array<PieceKind, 4> kPromotions{PieceKind::Queen, PieceKind::Knight, PieceKind::Rook, PieceKind::Bishop};
constexpr std::size_t kUsualMoveCount = 48;

class Generator {
public:
    Generator(const Position& position, Scope scope)
        : position_(position), board_(position.board()), us_(position.sideToMove()), scope_(scope) {
        moves_.reserve(kUsualMoveCount);
    }

    MoveList run() {
        board_.forEachPiece([this](Square square, Piece piece) {
            if (piece.color == us_) addMovesOf(square, piece.kind);
        });
        return std::move(moves_);
    }

private:
    void addMovesOf(Square from, PieceKind kind) {
        switch (kind) {
            case PieceKind::Pawn: addPawnMoves(from); break;
            case PieceKind::Knight: addSteps(from, kKnightSteps); break;
            case PieceKind::Bishop: addSlides(from, kDiagonalSteps); break;
            case PieceKind::Rook: addSlides(from, kStraightSteps); break;
            case PieceKind::Queen: addSlides(from, kKingSteps); break;
            case PieceKind::King:
                addSteps(from, kKingSteps);
                addCastling(from);
                break;
            case PieceKind::None: break;
        }
    }

    void addSteps(Square from, std::span<const Offset> steps) {
        for (const Offset step : steps) {
            if (const auto to = from.shifted(step)) addIfNotBlocked(from, *to);
        }
    }

    void addSlides(Square from, std::span<const Offset> steps) {
        for (const Offset step : steps) {
            for (auto to = from.shifted(step); to; to = to->shifted(step)) {
                addIfNotBlocked(from, *to);
                if (!board_.isEmpty(*to)) break;
            }
        }
    }

    void addIfNotBlocked(Square from, Square to) {
        const Piece target = board_.at(to);
        const bool wanted = target.isEmpty() ? scope_ == Scope::All : target.color != us_;
        if (wanted) moves_.push_back({from, to});
    }

    void addPawnMoves(Square from) {
        addPawnCaptures(from);
        const auto oneStep = from.shifted({0, forwardStep(us_)});
        if (!oneStep || !board_.isEmpty(*oneStep)) return;
        if (oneStep->rank() == lastRank(us_)) {
            addPromotions(from, *oneStep);
            return;
        }
        if (scope_ == Scope::CapturesOnly) return;
        moves_.push_back({from, *oneStep});
        if (from.rank() != pawnStartRank(us_)) return;
        const auto twoSteps = oneStep->shifted({0, forwardStep(us_)});
        if (board_.isEmpty(*twoSteps)) moves_.push_back({from, *twoSteps});
    }

    void addPawnCaptures(Square from) {
        for (const int side : {-1, 1}) {
            const auto to = from.shifted({side, forwardStep(us_)});
            if (!to) continue;
            const bool takes = board_.at(*to).belongsTo(opposite(us_)) || position_.state().enPassantTarget == *to;
            if (!takes) continue;
            if (to->rank() == lastRank(us_)) addPromotions(from, *to);
            else moves_.push_back({from, *to});
        }
    }

    void addPromotions(Square from, Square to) {
        for (const PieceKind kind : kPromotions) moves_.push_back({from, to, kind});
    }

    void addCastling(Square from) {
        if (scope_ == Scope::CapturesOnly) return;
        for (const CastlingLane& lane : kCastlingLanes) {
            if (position_.state().castling.has(us_, lane.side) && isLaneFree(lane) && isKingPathSafe(lane)) {
                moves_.push_back({from, {lane.kingTo, homeRank(us_)}});
            }
        }
    }

    bool isLaneFree(const CastlingLane& lane) const {
        const auto [first, last] = std::minmax(lane.rookFrom, kKingStartFile);
        for (int file = first + 1; file < last; ++file) {
            if (!board_.isEmpty({file, homeRank(us_)})) return false;
        }
        return true;
    }

    /// The king may not castle out of, through or into check.
    bool isKingPathSafe(const CastlingLane& lane) const {
        const auto [first, last] = std::minmax(lane.kingTo, kKingStartFile);
        for (int file = first; file <= last; ++file) {
            if (isAttacked(board_, {file, homeRank(us_)}, opposite(us_))) return false;
        }
        return true;
    }

    const Position& position_;
    const Board& board_;
    Color us_;
    Scope scope_;
    MoveList moves_;
};

}  // namespace

MoveList pseudoLegalMoves(const Position& position) { return Generator(position, Scope::All).run(); }

MoveList pseudoLegalCaptures(const Position& position) { return Generator(position, Scope::CapturesOnly).run(); }

bool isLegalAfterMove(const Position& next) { return !next.isInCheck(opposite(next.sideToMove())); }

MoveList legalMoves(const Position& position) {
    MoveList moves = pseudoLegalMoves(position);
    std::erase_if(moves, [&](Move move) { return !isLegalAfterMove(position.after(move)); });
    return moves;
}

bool hasLegalMove(const Position& position) {
    return std::ranges::any_of(pseudoLegalMoves(position),
                               [&](Move move) { return isLegalAfterMove(position.after(move)); });
}

}  // namespace nightfile::chess
