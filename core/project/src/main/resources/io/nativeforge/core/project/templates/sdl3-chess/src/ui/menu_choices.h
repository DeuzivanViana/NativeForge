#pragma once

#include <array>
#include <string_view>

#include "game/chess_clock.h"

namespace nightfile::ui {

/// Which pieces the player asks for.
enum class SideChoice { White, Random, Black };

struct TimeOption {
    std::string_view label;
    game::TimeControl control;
};

inline constexpr std::array<TimeOption, 6> kTimeOptions{{
    {"None", {}},
    {"1 min", {std::chrono::minutes(1), std::chrono::seconds(0)}},
    {"3 + 2", {std::chrono::minutes(3), std::chrono::seconds(2)}},
    {"5 min", {std::chrono::minutes(5), std::chrono::seconds(0)}},
    {"10 min", {std::chrono::minutes(10), std::chrono::seconds(0)}},
    {"15 + 10", {std::chrono::minutes(15), std::chrono::seconds(10)}},
}};

/// The menu as the player left it, kept while the program runs.
struct MenuChoices {
    int level = 2;
    SideChoice side = SideChoice::White;
    int timeOption = 0;
};

}  // namespace nightfile::ui
