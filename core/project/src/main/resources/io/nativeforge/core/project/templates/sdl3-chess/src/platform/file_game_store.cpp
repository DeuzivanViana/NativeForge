#include "platform/file_game_store.h"

#include <fstream>
#include <sstream>

namespace nightfile::platform {

void FileGameStore::save(const game::SavedGame& game) {
    // Written beside the old file and then renamed: being stopped half-way loses at most the last move.
    std::filesystem::path unfinished = file_;
    unfinished += ".new";
    {
        std::ofstream output(unfinished);
        output << game::serialize(game);
        if (!output.flush()) return;
    }
    std::error_code ignored;
    std::filesystem::rename(unfinished, file_, ignored);
}

std::optional<game::SavedGame> FileGameStore::load() {
    std::ifstream input(file_);
    if (!input) return std::nullopt;
    std::ostringstream text;
    text << input.rdbuf();
    return game::deserialize(text.str());
}

void FileGameStore::clear() {
    std::error_code ignored;
    std::filesystem::remove(file_, ignored);
}

}  // namespace nightfile::platform
