#include "chess/game_record.h"

#include <algorithm>
#include <iterator>

namespace nightfile::chess {

int GameRecord::repetitions() const {
    return static_cast<int>(std::ranges::count(positions_, current().key(), &Position::key));
}

std::vector<zobrist::Key> GameRecord::keys() const {
    std::vector<zobrist::Key> keys;
    keys.reserve(positions_.size());
    std::ranges::transform(positions_, std::back_inserter(keys), &Position::key);
    return keys;
}

}  // namespace nightfile::chess
