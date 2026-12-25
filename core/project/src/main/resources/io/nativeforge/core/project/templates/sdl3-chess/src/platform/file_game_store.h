#pragma once

#include <filesystem>
#include <utility>

#include "game/saved_game.h"

namespace nightfile::platform {

/// Keeps the game in a small text file.
class FileGameStore final : public game::GameStore {
public:
    explicit FileGameStore(std::filesystem::path file) : file_(std::move(file)) {}

    void save(const game::SavedGame& game) override;
    std::optional<game::SavedGame> load() override;
    void clear() override;

private:
    std::filesystem::path file_;
};

}  // namespace nightfile::platform
