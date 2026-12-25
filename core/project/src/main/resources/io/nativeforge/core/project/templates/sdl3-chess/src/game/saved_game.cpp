#include "game/saved_game.h"

#include <algorithm>
#include <sstream>

#include "chess/game_record.h"
#include "chess/move_generator.h"
#include "chess/notation.h"

namespace nightfile::game {
namespace {

using std::chrono::milliseconds;

constexpr std::string_view kHeader = "nightfile-1";

bool isPlayable(const chess::MoveList& moves) {
    chess::GameRecord game;
    for (const chess::Move move : moves) {
        const chess::MoveList legal = chess::legalMoves(game.current());
        if (std::ranges::find(legal, move) == legal.end()) return false;
        game.add(move);
    }
    return true;
}

std::istream& operator>>(std::istream& input, milliseconds& time) {
    milliseconds::rep count = 0;
    if (input >> count) time = milliseconds(count);
    return input;
}

}  // namespace

std::string serialize(const SavedGame& game) {
    const GameSettings& settings = game.settings;
    std::ostringstream text;
    text << kHeader << '\n'
         << settings.level << ' ' << chess::indexOf(settings.playerColor) << '\n'
         << settings.timeControl.initial.count() << ' ' << settings.timeControl.increment.count() << '\n'
         << game.remaining[0].count() << ' ' << game.remaining[1].count() << '\n';
    for (const chess::Move move : game.moves) text << chess::toCoordinates(move) << ' ';
    return text.str();
}

std::optional<SavedGame> deserialize(std::string_view text) {
    std::istringstream input{std::string(text)};
    std::string header;
    int color = 0;
    SavedGame game;
    GameSettings& settings = game.settings;
    input >> header >> settings.level >> color;
    input >> settings.timeControl.initial >> settings.timeControl.increment >> game.remaining[0] >> game.remaining[1];
    if (!input || header != kHeader || color < 0 || color >= chess::kColorCount) return std::nullopt;
    settings.playerColor = static_cast<chess::Color>(color);

    for (std::string word; input >> word;) {
        const auto move = chess::parseCoordinates(word);
        if (!move) return std::nullopt;
        game.moves.push_back(*move);
    }
    return isPlayable(game.moves) ? std::optional(game) : std::nullopt;
}

}  // namespace nightfile::game
