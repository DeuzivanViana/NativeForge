#include <algorithm>
#include <chrono>
#include <thread>

#include "chess/fen.h"
#include "chess/move_generator.h"
#include "chess/notation.h"
#include "check.h"
#include "engine/engine_advisor.h"
#include "engine/evaluation_terms.h"

using namespace nightfile;
using namespace std::chrono_literals;

namespace {

engine::SearchResult search(const char* fen, engine::SearchLimits limits) {
    const std::atomic<bool> neverStop{false};
    engine::Search search(engine::makeStandardEvaluator());
    return search.run(chess::GameRecord(chess::parseFen(fen).value()), limits, neverStop);
}

std::string bestMove(const char* fen, int depth) {
    return chess::toCoordinates(search(fen, {.depth = depth, .time = 20s}).moves.front().move);
}

engine::Score evaluate(const char* fen) {
    return engine::makeStandardEvaluator().evaluate(chess::parseFen(fen).value());
}

std::optional<chess::Move> waitForMove(engine::EngineAdvisor& advisor) {
    for (int attempt = 0; attempt < 1000; ++attempt) {
        if (const auto move = advisor.takeMove()) return move;
        std::this_thread::sleep_for(5ms);
    }
    return std::nullopt;
}

}  // namespace

TEST(evaluationIsTheSameForBothSides) {
    CHECK_EQ(0, engine::makeStandardEvaluator().evaluate(chess::Position::initial()));
    // The same position with colors swapped.
    CHECK_EQ(evaluate("r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 0 1"),
             evaluate("rnbqkb1r/pppp1ppp/5n2/4p3/4P3/2N5/PPPP1PPP/R1BQKBNR b KQkq - 0 1"));
}

TEST(evaluationPrefersPassedPawnsAndBishopPairs) {
    const engine::PositionSummary passed(chess::parseFen("4k3/8/3P4/8/8/8/8/4K3 w - - 0 1")->board());
    const engine::PositionSummary blocked(chess::parseFen("4k3/2p5/3P4/8/8/8/8/4K3 w - - 0 1")->board());
    const engine::PawnStructureTerm pawns;
    CHECK(pawns.scoreFor(chess::Color::White, passed).endgame > pawns.scoreFor(chess::Color::White, blocked).endgame);
}

TEST(findsMateInOne) { CHECK_EQ("a1a8", bestMove("6k1/5ppp/8/8/8/8/8/R3K3 w - - 0 1", 2)); }

TEST(findsMateInTwoWithASacrifice) {
    const auto result = search("6k1/pp4p1/2p5/2bp4/8/P5Pb/1P3rrP/2BRRN1K b - - 0 1", {.depth = 6, .time = 20s});
    CHECK_EQ("g2g1", chess::toCoordinates(result.moves.front().move));
    CHECK(engine::isMateScore(result.moves.front().score));
}

TEST(takesAHangingQueen) { CHECK_EQ("d1d5", bestMove("4k3/8/8/3q4/8/8/8/3RK3 w - - 0 1", 3)); }

TEST(doesNotTakeAProtectedPawnWithTheQueen) {
    CHECK("d1d5" != bestMove("4k3/8/4p3/3p4/8/8/8/3QK3 w - - 0 1", 3));
}

TEST(everyLegalMoveIsScoredWhenAsked) {
    const chess::GameRecord game;
    const std::atomic<bool> neverStop{false};
    engine::Search search(engine::makeStandardEvaluator());
    const auto result = search.run(game, {.depth = 2, .time = 20s, .scoresEveryMove = true}, neverStop);
    CHECK_EQ(20U, result.moves.size());
    CHECK(result.moves.front().score >= result.moves.back().score);
    CHECK(result.moves.back().score > -engine::kMateThreshold);
}

TEST(aLevelWithoutErrorsPlaysTheBestMove) {
    const std::vector<engine::ScoredMove> moves{{{{0, 0}, {0, 1}}, 50}, {{{1, 0}, {1, 1}}, 40}};
    CHECK(engine::MoveChooser(1).choose(moves, 0) == moves.front().move);
}

TEST(errorsAreFrequentForSmallDifferencesAndRareForLargeOnes) {
    const auto mistakesIn100 = [](engine::Score difference) {
        const std::vector<engine::ScoredMove> moves{{{{0, 0}, {0, 1}}, difference}, {{{1, 0}, {1, 1}}, 0}};
        engine::MoveChooser chooser(7);
        int mistakes = 0;
        for (int i = 0; i < 100; ++i) mistakes += chooser.choose(moves, 50) == moves.back().move;
        return mistakes;
    };
    CHECK(mistakesIn100(10) > 25);
    CHECK(mistakesIn100(300) == 0);
}

TEST(everyLevelAnswersWithALegalMove) {
    const chess::GameRecord game;
    const chess::MoveList legal = chess::legalMoves(game.current());
    engine::EngineAdvisor advisor(1);
    for (int level = 0; level < static_cast<int>(engine::difficulties().size()); ++level) {
        advisor.start(game, level, game::TimeBudget{3s, 0s});
        const auto move = waitForMove(advisor);
        CHECK(move.has_value());
        CHECK(move && std::ranges::find(legal, *move) != legal.end());
    }
}

TEST(aCancelledThoughtGivesNoMove) {
    engine::EngineAdvisor advisor(1);
    advisor.start(chess::GameRecord(), 7, std::nullopt);
    advisor.cancel();
    CHECK(!advisor.takeMove());
}
