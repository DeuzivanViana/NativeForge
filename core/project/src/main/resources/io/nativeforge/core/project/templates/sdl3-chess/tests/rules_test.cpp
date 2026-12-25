#include <initializer_list>

#include "chess/fen.h"
#include "chess/notation.h"
#include "chess/outcome.h"
#include "check.h"

using namespace nightfile::chess;

namespace {

Position positionOf(const char* fen) { return parseFen(fen).value(); }

GameRecord play(std::initializer_list<const char*> moves, GameRecord game = GameRecord()) {
    for (const char* move : moves) game.add(parseCoordinates(move).value());
    return game;
}

std::string san(const char* fen, const char* move) { return toSan(positionOf(fen), parseCoordinates(move).value()); }

}  // namespace

TEST(gameInProgressHasNoOutcome) { CHECK(!outcomeOnBoard(play({"e2e4", "e7e5"}))); }

TEST(foolsMateIsCheckmate) {
    const auto outcome = outcomeOnBoard(play({"f2f3", "e7e5", "g2g4", "d8h4"}));
    CHECK((outcome == Outcome{EndReason::Checkmate, Color::Black}));
}

TEST(noMovesWithoutCheckIsStalemate) {
    const auto outcome = outcomeOnBoard(GameRecord(positionOf("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1")));
    CHECK((outcome == Outcome{EndReason::Stalemate, std::nullopt}));
}

TEST(thirdRepetitionIsADraw) {
    GameRecord game = play({"g1f3", "g8f6", "f3g1", "f6g8", "g1f3", "g8f6", "f3g1"});
    CHECK(!outcomeOnBoard(game));
    game.add(parseCoordinates("f6g8").value());
    CHECK((outcomeOnBoard(game) == Outcome{EndReason::ThreefoldRepetition, std::nullopt}));
}

TEST(fiftyMovesWithoutProgressIsADraw) {
    GameRecord game(positionOf("4k3/8/8/8/8/8/8/R3K3 w - - 99 80"));
    CHECK(!outcomeOnBoard(game));
    game.add(parseCoordinates("a1a2").value());
    CHECK((outcomeOnBoard(game) == Outcome{EndReason::FiftyMoveRule, std::nullopt}));
}

TEST(insufficientMaterial) {
    CHECK(isMaterialInsufficient(positionOf("4k3/8/8/8/8/8/8/4K1N1 w - - 0 1").board()));
    CHECK(isMaterialInsufficient(positionOf("4kb2/8/8/8/8/8/8/2B1K3 w - - 0 1").board()));  // both on dark squares
    CHECK(!isMaterialInsufficient(positionOf("2b1k3/8/8/8/8/8/8/2B1K3 w - - 0 1").board()));
    CHECK(!isMaterialInsufficient(positionOf("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1").board()));
}

TEST(timeoutAgainstABareKingIsADraw) {
    const Position position = positionOf("4k3/8/8/8/8/8/8/R3K3 w - - 0 1");
    CHECK((outcomeOnTimeout(position.board(), Color::Black) == Outcome{EndReason::Timeout, Color::White}));
    CHECK(outcomeOnTimeout(position.board(), Color::White).isDraw());
}

TEST(sanOfCommonMoves) {
    CHECK_EQ("e4", toSan(Position::initial(), parseCoordinates("e2e4").value()));
    CHECK_EQ("Nf3", toSan(Position::initial(), parseCoordinates("g1f3").value()));
    CHECK_EQ("O-O", san("4k3/8/8/8/8/8/8/4K2R w K - 0 1", "e1g1"));
    CHECK_EQ("O-O-O", san("4k3/8/8/8/8/8/8/R3K3 w Q - 0 1", "e1c1"));
    CHECK_EQ("exd6", san("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", "e5d6"));
    CHECK_EQ("bxa8=Q+", san("n3k3/1P6/8/8/8/8/8/4K3 w - - 0 1", "b7a8q"));
}

TEST(sanTellsLikePiecesApart) {
    CHECK_EQ("Nbd2", san("4k3/8/8/8/8/5N2/8/1N2K3 w - - 0 1", "b1d2"));
    CHECK_EQ("R1a3", san("4k3/8/8/R7/8/8/8/R3K3 w - - 0 1", "a1a3"));
    CHECK_EQ("Qa1b2", san("4k3/8/8/8/8/Q7/8/Q1Q1K3 w - - 0 1", "a1b2"));
}

TEST(sanMarksMate) { CHECK_EQ("Ra8#", san("6k1/5ppp/8/8/8/8/8/R3K3 w - - 0 1", "a1a8")); }

TEST(fenSurvivesARoundTrip) {
    for (const char* fen : {
             "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
             "r3k2r/8/8/3pP3/8/8/8/R3K2R w Kq d6 4 21",
         }) {
        CHECK_EQ(std::string(fen), toFen(positionOf(fen)));
    }
}

TEST(malformedFenIsRefused) {
    CHECK(!parseFen(""));
    CHECK(!parseFen("8/8/8/8/8/8/8/8 w - - 0 1"));                                // no kings
    CHECK(!parseFen("rnbqkbnr/ppppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"));  // nine pawns in a rank
    CHECK(!parseFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR x KQkq - 0 1"));
}

TEST(coordinatesSurviveARoundTrip) {
    CHECK_EQ("a7a8n", toCoordinates(parseCoordinates("a7a8n").value()));
    CHECK(!parseCoordinates("e2e9"));
    CHECK(!parseCoordinates("e2"));
}
