#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "chess/move.h"
#include "chess/zobrist.h"
#include "engine/score.h"

namespace nightfile::engine {

/// What a stored score says about the real one.
enum class Bound : std::uint8_t { Exact, AtLeast, AtMost };

struct SearchedPosition {
    chess::zobrist::Key key = 0;
    Score score = 0;
    chess::Move bestMove;
    std::int8_t depth = -1;
    Bound bound = Bound::Exact;
};

/// Remembers searched positions, so another order of the same moves is not searched again.
class TranspositionTable {
public:
    TranspositionTable() : entries_(kEntryCount) {}

    /// The entry for [key], or null.
    const SearchedPosition* find(chess::zobrist::Key key) const {
        const SearchedPosition& entry = entries_[slotOf(key)];
        return entry.depth >= 0 && entry.key == key ? &entry : nullptr;
    }

    /// Replaces whatever used the same slot: recent positions are the useful ones.
    void store(const SearchedPosition& position) { entries_[slotOf(position.key)] = position; }

    void clear() { entries_.assign(kEntryCount, {}); }

private:
    static constexpr std::size_t kEntryCount = std::size_t{1} << 18;  // about 6 MB

    static std::size_t slotOf(chess::zobrist::Key key) { return static_cast<std::size_t>(key) & (kEntryCount - 1); }

    std::vector<SearchedPosition> entries_;
};

}  // namespace nightfile::engine
