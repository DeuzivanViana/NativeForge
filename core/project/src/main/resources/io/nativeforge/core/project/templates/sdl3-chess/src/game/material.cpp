#include "game/material.h"

#include <algorithm>

namespace nightfile::game {
namespace {

constexpr int pointsOf(chess::PieceKind kind) {
    constexpr int kPoints[chess::kPieceKindCount] = {0, 1, 3, 3, 5, 9, 0};
    return kPoints[chess::indexOf(kind)];
}

}  // namespace

std::vector<chess::PieceKind> capturedPieces(const chess::GameRecord& game, int ply, chess::Color color) {
    std::vector<chess::PieceKind> captured;
    for (int index = 0; index < ply; ++index) {
        const chess::Position& position = game.positionAt(index);
        const chess::Piece taken = position.capturedBy(game.moves()[static_cast<std::size_t>(index)]);
        if (taken.belongsTo(chess::opposite(color))) captured.push_back(taken.kind);
    }
    std::ranges::sort(captured);
    return captured;
}

int materialLead(const chess::Board& board, chess::Color color) {
    int lead = 0;
    board.forEachPiece([&](chess::Square, chess::Piece piece) {
        lead += piece.color == color ? pointsOf(piece.kind) : -pointsOf(piece.kind);
    });
    return lead;
}

}  // namespace nightfile::game
