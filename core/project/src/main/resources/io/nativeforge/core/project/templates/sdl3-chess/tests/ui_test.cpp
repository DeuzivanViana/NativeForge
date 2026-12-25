#include <iterator>

#include "check.h"
#include "fake_advisor.h"
#include "recording_canvas.h"
#include "ui/app.h"
#include "ui/board_geometry.h"
#include "ui/game_layout.h"
#include "ui/player_panel.h"

using namespace nightfile;
using namespace std::chrono_literals;
using ui::PointerEvent;

namespace {

constexpr ui::Viewport kPhone{{0, 0, 400, 800}, 1};
constexpr ui::Viewport kPhoneOnItsSide{{0, 0, 800, 380}, 1};

class SilentPlayer final : public ui::SoundPlayer {
public:
    void play(ui::Sound sound) override { played.push_back(sound); }
    void setMuted(bool muted) override { isMuted_ = muted; }
    bool isMuted() const override { return isMuted_; }

    std::vector<ui::Sound> played;

private:
    bool isMuted_ = false;
};

class MemoryStore final : public game::GameStore {
public:
    void save(const game::SavedGame& saved) override { saved_ = saved; }
    std::optional<game::SavedGame> load() override { return saved_; }
    void clear() override { saved_.reset(); }

private:
    std::optional<game::SavedGame> saved_;
};

/// The whole program with a fake screen, opponent, store and speaker.
struct Program {
    Program() { app.resize(kPhone); }

    void tap(ui::Point at) {
        app.onPointer({PointerEvent::Kind::Down, at});
        app.onPointer({PointerEvent::Kind::Up, at});
    }
    void drag(ui::Point from, ui::Point to) {
        app.onPointer({PointerEvent::Kind::Down, from});
        app.onPointer({PointerEvent::Kind::Move, to});
        app.onPointer({PointerEvent::Kind::Up, to});
    }
    static ui::Point centerOf(const char* square) {
        const ui::BoardGeometry board(ui::layOutGame(kPhone).board, chess::Color::White);
        return board.rectOf(chess::parseSquare(square).value()).center();
    }
    void opponentPlays(const char* move) {
        opponent.answer(move);
        app.update(0ms);
    }
    bool shows(const std::string& text) {
        canvas.clear();
        app.update(0ms);
        app.draw(canvas);
        return canvas.shows(text);
    }

    FakeAdvisor opponent;
    FakeAdvisor hintAdvisor;
    MemoryStore store;
    SilentPlayer sound;
    RecordingCanvas canvas;
    ui::App app{ui::Services{opponent, hintAdvisor, store, sound, {{"Easy", ""}, {"Medium", ""}, {"Hard", ""}}, [] { return true; }}};
};

struct StartedProgram : Program {
    StartedProgram() { app.startGame({}); app.update(0ms); }
};

bool overlap(const ui::Rect& a, const ui::Rect& b) {
    return a.x < b.right() - 0.5F && b.x < a.right() - 0.5F && a.y < b.bottom() - 0.5F && b.y < a.bottom() - 0.5F;
}

void checkLayout(const ui::Viewport& viewport) {
    const ui::GameLayout layout = ui::layOutGame(viewport);
    const ui::Rect parts[] = {layout.header, layout.moves, layout.opponent, layout.board, layout.player, layout.toolbar};
    for (std::size_t i = 0; i < std::size(parts); ++i) {
        CHECK(parts[i].x >= -0.5F && parts[i].y >= -0.5F);
        CHECK(parts[i].right() <= viewport.area.right() + 0.5F && parts[i].bottom() <= viewport.area.bottom() + 0.5F);
        for (std::size_t j = i + 1; j < std::size(parts); ++j) CHECK(!overlap(parts[i], parts[j]));
    }
}

}  // namespace

TEST(boardGeometryGoesBothWays) {
    for (const chess::Color bottom : {chess::Color::White, chess::Color::Black}) {
        const ui::BoardGeometry board({10, 20, 320, 320}, bottom);
        for (int index = 0; index < chess::kSquareCount; ++index) {
            const chess::Square square = chess::Square::fromIndex(index);
            CHECK(board.squareAt(board.rectOf(square).center()) == square);
        }
        CHECK(!board.squareAt({5, 5}));
    }
}

TEST(whiteIsAtTheBottomForWhite) {
    const ui::BoardGeometry board({0, 0, 80, 80}, chess::Color::White);
    CHECK(board.squareAt({1, 79}) == chess::Square(0, 0));
}

TEST(thePartsOfTheGameNeverOverlap) {
    checkLayout(kPhone);
    checkLayout(kPhoneOnItsSide);
    checkLayout({{0, 0, 360, 560}, 1});
    checkLayout({{0, 0, 800, 1280}, 1});
}

TEST(clocksShowTenthsAtTheEnd) {
    CHECK_EQ("15:00", ui::formatClock(15min));
    CHECK_EQ("0:59", ui::formatClock(59999ms));
    CHECK_EQ("0:09.3", ui::formatClock(9345ms));
}

TEST(theMenuStartsAGame) {
    Program program;
    CHECK(program.shows("Nightfile"));
    program.app.startGame({.level = 1, .playerColor = chess::Color::White, .timeControl = {}});
    CHECK(program.shows("You"));
    CHECK(program.shows("Medium"));
}

TEST(aMoveIsPlayedWithTwoTaps) {
    StartedProgram program;
    program.tap(program.centerOf("e2"));
    program.tap(program.centerOf("e4"));
    CHECK(program.shows("e4"));
    CHECK(program.sound.played == std::vector{ui::Sound::Move});
}

TEST(aMoveIsPlayedByDragging) {
    StartedProgram program;
    program.drag(program.centerOf("g1"), program.centerOf("f3"));
    CHECK(program.shows("Nf3"));
}

TEST(anIllegalDragChangesNothing) {
    StartedProgram program;
    program.drag(program.centerOf("g1"), program.centerOf("g3"));
    CHECK_EQ(0, program.opponent.requests);
}

TEST(aPremoveIsMadeWhileTheOpponentThinks) {
    StartedProgram program;
    program.drag(program.centerOf("e2"), program.centerOf("e4"));
    program.drag(program.centerOf("e4"), program.centerOf("d5"));
    program.opponentPlays("d7d5");
    CHECK(program.shows("exd5"));
}

TEST(aPromotionAsksForThePiece) {
    Program program;
    chess::MoveList moves;
    for (const char* move : {"a2a4", "b7b5", "a4b5", "a7a6", "b5a6", "c8b7", "a6b7", "h7h6"}) {
        moves.push_back(chess::parseCoordinates(move).value());
    }
    program.store.save({{}, {}, moves});
    program.app.resumeSavedGame();
    program.app.update(0ms);
    program.drag(program.centerOf("b7"), program.centerOf("a8"));
    program.tap(program.centerOf("a7"));  // the knight is second in the column
    CHECK(program.shows("bxa8=N"));
}

TEST(mateShowsTheResult) {
    StartedProgram program;
    program.drag(program.centerOf("f2"), program.centerOf("f3"));
    program.opponentPlays("e7e5");
    program.drag(program.centerOf("g2"), program.centerOf("g4"));
    program.opponentPlays("d8h4");
    CHECK(program.shows("You lost"));
    CHECK(program.shows("by checkmate"));
    CHECK(program.sound.played.back() == ui::Sound::GameEnd);
    CHECK(!program.store.load());
}

TEST(leavingAGameKeepsItForLater) {
    StartedProgram program;
    program.drag(program.centerOf("e2"), program.centerOf("e4"));
    program.app.onBack();
    CHECK(program.shows("Continue your game"));
}
