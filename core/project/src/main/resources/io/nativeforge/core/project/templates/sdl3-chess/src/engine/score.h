#pragma once

namespace nightfile::engine {

/// Hundredths of a pawn; positive is good for the side the score belongs to.
using Score = int;

inline constexpr Score kDraw = 0;
inline constexpr Score kMate = 30'000;
inline constexpr Score kInfinity = kMate + 1;
inline constexpr int kMaxPly = 64;

/// Mates count from here, a little less for each move they take, so the search prefers the shortest one.
inline constexpr Score kMateThreshold = kMate - 2 * kMaxPly;

constexpr Score matedIn(int ply) { return -kMate + ply; }
constexpr bool isMateScore(Score score) { return score >= kMateThreshold || score <= -kMateThreshold; }

}  // namespace nightfile::engine
