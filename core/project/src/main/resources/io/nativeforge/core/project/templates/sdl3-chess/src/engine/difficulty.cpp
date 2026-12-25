#include "engine/difficulty.h"

#include <algorithm>
#include <iterator>

namespace nightfile::engine {
namespace {

using namespace std::chrono_literals;

constexpr int kNoDepthLimit = kMaxPly / 2;

const std::vector<Difficulty> kDifficulties{
    {{"Newcomer", "Just learned how the pieces move"}, {1, 1s, true}, 240},
    {{"Beginner", "Leaves pieces hanging now and then"}, {1, 1s, true}, 130},
    {{"Casual", "Sees simple threats, misses the rest"}, {2, 1500ms, true}, 90},
    {{"Hobbyist", "Knows the basics and some tactics"}, {3, 2s, true}, 55},
    {{"Club player", "Solid, with a few inaccuracies"}, {4, 2s, true}, 25},
    {{"Tournament", "Punishes most mistakes"}, {5, 2s, false}, 0},
    {{"Expert", "Calculates deep combinations"}, {8, 3s, false}, 0},
    {{"Master", "The engine at full strength"}, {kNoDepthLimit, 5s, false}, 0},
};

}  // namespace

std::span<const Difficulty> difficulties() { return kDifficulties; }

game::LevelList levels() {
    game::LevelList levels;
    std::ranges::transform(kDifficulties, std::back_inserter(levels), &Difficulty::level);
    return levels;
}

}  // namespace nightfile::engine
