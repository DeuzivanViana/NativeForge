#include "chess/move_generator.h"

#include "chess/fen.h"
#include "check.h"

using namespace nightfile::chess;

namespace {

/// Counts the positions reachable in [depth] moves. The right totals are published for these positions, so
/// one wrong rule (a pin, en passant, castling through check) shows up as a different number.
long perft(const Position& position, int depth) {
    if (depth == 0) return 1;
    long nodes = 0;
    for (const Move move : legalMoves(position)) nodes += perft(position.after(move), depth - 1);
    return nodes;
}

long perft(const char* fen, int depth) { return perft(parseFen(fen).value(), depth); }

}  // namespace

TEST(perftFromTheInitialPosition) {
    CHECK_EQ(20, perft(Position::initial(), 1));
    CHECK_EQ(8902, perft(Position::initial(), 3));
}

TEST(perftWithCastlingPinsAndPromotions) {
    CHECK_EQ(97862, perft("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3));
}

TEST(perftWithEnPassantThatWouldExposeTheKing) {
    CHECK_EQ(43238, perft("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4));
}

TEST(perftWithPromotionsUnderCheck) {
    CHECK_EQ(9467, perft("r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 3));
}

TEST(perftWithDiscoveredChecks) {
    CHECK_EQ(62379, perft("rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3));
}

TEST(incrementalKeyMatchesAFreshOne) {
    Position position = parseFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1").value();
    for (const Move move : legalMoves(position)) {
        const Position next = position.after(move);
        CHECK(next.key() == Position(next.board(), next.state()).key());
    }
}
