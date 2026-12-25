#include "check.h"
#include "chess/reach.h"
#include "fake_advisor.h"
#include "game/auto_save.h"
#include "game/game_session.h"
#include "game/hint_finder.h"
#include "game/material.h"
#include "game/paced_advisor.h"

using namespace nightfile;
using namespace std::chrono_literals;
using chess::Color;

namespace {

chess::Move move(const char* coordinates) { return chess::parseCoordinates(coordinates).value(); }

class MemoryStore final : public game::GameStore {
public:
    void save(const game::SavedGame& saved) override { text = game::serialize(saved); }
    std::optional<game::SavedGame> load() override { return game::deserialize(text); }
    void clear() override { text.clear(); }

    std::string text;
};

struct Fixture {
    explicit Fixture(game::GameSettings settings = {}) : session(settings, opponent) {}

    void playBoth(const char* player, const char* answer) {
        CHECK(session.play(move(player)));
        opponent.answer(answer);
        session.update(0ms);
    }

    FakeAdvisor opponent;
    game::GameSession session;
};

constexpr game::TimeControl kOneMinute{60s, 2s};

}  // namespace

TEST(playerAndOpponentTakeTurns) {
    Fixture game;
    game.playBoth("e2e4", "e7e5");
    CHECK_EQ(2, game.session.record().plyCount());
    CHECK(game.session.isPlayersTurn());
    CHECK(!game.session.play(move("e4e5")));  // blocked
}

TEST(theOpponentOpensWhenThePlayerHasBlack) {
    Fixture game({.playerColor = Color::Black, .timeControl = {}});
    CHECK_EQ(1, game.opponent.requests);
    CHECK(!game.session.play(move("e7e5")));
}

TEST(aLegalPremoveIsPlayedAtOnce) {
    Fixture game;
    CHECK(game.session.play(move("e2e4")));
    game.session.setPremove(move("e4d5"));
    game.opponent.answer("d7d5");
    game.session.update(0ms);
    CHECK_EQ(3, game.session.record().plyCount());
    CHECK(!game.session.premove());
}

TEST(anIllegalPremoveIsDropped) {
    Fixture game;
    CHECK(game.session.play(move("e2e4")));
    game.session.setPremove(move("e4d5"));
    game.opponent.answer("e7e5");
    game.session.update(0ms);
    CHECK_EQ(2, game.session.record().plyCount());
    CHECK(!game.session.premove());
}

TEST(takingBackReturnsToThePlayersTurn) {
    Fixture game;
    CHECK(!game.session.canTakeBack());
    game.playBoth("e2e4", "e7e5");
    game.session.takeBack();
    CHECK_EQ(0, game.session.record().plyCount());
    CHECK(game.session.play(move("d2d4")));
    game.session.takeBack();  // while the opponent thinks
    CHECK(game.session.isPlayersTurn());
}

TEST(clocksRunForTheSideToMoveAndAddTheIncrement) {
    Fixture game({.timeControl = kOneMinute});
    game.session.update(5s);
    CHECK(game.session.clock().remaining(Color::White) == 60s);  // not before the first move
    CHECK(game.session.play(move("e2e4")));
    game.session.update(10s);
    CHECK(game.session.clock().remaining(Color::White) == 62s);
    CHECK(game.session.clock().remaining(Color::Black) == 50s);
    CHECK(game.opponent.lastBudget && game.opponent.lastBudget->remaining == 60s);
}

TEST(runningOutOfTimeEndsTheGame) {
    Fixture game({.timeControl = kOneMinute});
    CHECK(game.session.play(move("e2e4")));
    game.session.update(61s);
    CHECK((game.session.outcome() == chess::Outcome{chess::EndReason::Timeout, Color::White}));
}

TEST(resigningGivesTheOpponentTheGame) {
    Fixture game;
    game.session.resign();
    CHECK((game.session.outcome() == chess::Outcome{chess::EndReason::Resignation, Color::Black}));
    CHECK(!game.session.play(move("e2e4")));
}

TEST(anUnfinishedGameIsSavedAndRestored) {
    Fixture game({.level = 3, .timeControl = kOneMinute});
    MemoryStore store;
    game::AutoSave autoSave(game.session, store);
    game.session.addObserver(autoSave);
    game.playBoth("e2e4", "e7e5");

    const auto saved = store.load();
    CHECK(saved.has_value());
    FakeAdvisor opponent;
    game::GameSession restored(saved.value(), opponent);
    CHECK(restored.settings() == game.session.settings());
    CHECK(restored.record().current().key() == game.session.record().current().key());

    game.session.resign();
    CHECK(!store.load());
}

TEST(damagedSavedGamesAreRefused) {
    CHECK(!game::deserialize(""));
    CHECK(!game::deserialize("nightfile-1\n0 0\n0 0\n0 0\ne2e5"));
    CHECK(!game::deserialize("nightfile-1\n0 7\n0 0\n0 0\n"));
    CHECK(game::deserialize("nightfile-1\n0 0\n0 0\n0 0\ne2e4").has_value());
}

TEST(materialCountsCaptures) {
    Fixture game;
    game.playBoth("e2e4", "d7d5");
    game.playBoth("e4d5", "d8d5");
    const chess::GameRecord& record = game.session.record();
    CHECK(game::capturedPieces(record, 4, Color::White) == std::vector{chess::PieceKind::Pawn});
    CHECK(game::capturedPieces(record, 2, Color::White).empty());
    CHECK_EQ(0, game::materialLead(record.current().board(), Color::White));
    CHECK_EQ(1, game::materialLead(record.positionAt(3).board(), Color::White));
}

TEST(aPacedAdvisorHoldsTheMoveBack) {
    FakeAdvisor fast;
    std::chrono::steady_clock::time_point now;
    game::PacedAdvisor paced(fast, 500ms, [&] { return now; });
    paced.start(chess::GameRecord(), 0, std::nullopt);
    fast.answer("e2e4");
    CHECK(!paced.takeMove());
    now += 500ms;
    CHECK(paced.takeMove() == move("e2e4"));
}

TEST(aHintLastsUntilAMoveIsPlayed) {
    Fixture game;
    FakeAdvisor advisor;
    game::HintFinder hints(advisor, 7);
    game.session.addObserver(hints);
    hints.request(game.session.record());
    advisor.answer("d2d4");
    hints.update();
    CHECK(hints.hint() == move("d2d4"));
    CHECK(game.session.play(move("e2e4")));
    CHECK(!hints.hint());
}

TEST(premoveReachIgnoresPiecesInTheWay) {
    const chess::Board board = chess::Position::initial().board();
    CHECK_EQ(14U, chess::reachableSquares(board, chess::Square(0, 0)).size());  // rook
    CHECK_EQ(4U, chess::reachableSquares(board, chess::Square(4, 1)).size());   // pawn: two pushes, two captures
    CHECK_EQ(7U, chess::reachableSquares(board, chess::Square(4, 0)).size());   // king: five steps, two castlings
}
