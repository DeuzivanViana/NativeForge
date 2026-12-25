#pragma once

#include <array>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "chess/move.h"
#include "game/game_settings.h"

namespace nightfile::game {

/// An unfinished game as it is kept between runs of the program.
struct SavedGame {
    GameSettings settings;
    std::array<std::chrono::milliseconds, chess::kColorCount> remaining{};
    chess::MoveList moves;
};

std::string serialize(const SavedGame& game);
/// Nothing when [text] is damaged or holds an illegal move.
std::optional<SavedGame> deserialize(std::string_view text);

/// Keeps one unfinished game.
class GameStore {
public:
    virtual ~GameStore() = default;

    virtual void save(const SavedGame& game) = 0;
    virtual std::optional<SavedGame> load() = 0;
    virtual void clear() = 0;
};

}  // namespace nightfile::game
