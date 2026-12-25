#include "chess/piece_letters.h"

#include <string_view>

namespace nightfile::chess {
namespace {

constexpr std::string_view kLetters = " PNBRQK";  // in the order of PieceKind

}  // namespace

char letterOf(PieceKind kind) { return kLetters[indexOf(kind)]; }

std::optional<PieceKind> pieceKindOf(char letter) {
    const auto index = kLetters.find(letter);
    if (index == std::string_view::npos || index == 0) return std::nullopt;
    return static_cast<PieceKind>(index);
}

}  // namespace nightfile::chess
