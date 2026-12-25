#pragma once

#include <optional>
#include <utility>

#include "chess/notation.h"
#include "game/move_advisor.h"

/// An opponent that answers with the move the test gives it.
class FakeAdvisor final : public nightfile::game::MoveAdvisor {
public:
    void answer(const char* coordinates) { answer_ = nightfile::chess::parseCoordinates(coordinates); }

    int requests = 0;
    std::optional<nightfile::game::TimeBudget> lastBudget;

    void start(const nightfile::chess::GameRecord&, int, std::optional<nightfile::game::TimeBudget> budget) override {
        ++requests;
        lastBudget = budget;
    }
    std::optional<nightfile::chess::Move> takeMove() override { return std::exchange(answer_, std::nullopt); }
    void cancel() override { answer_.reset(); }

private:
    std::optional<nightfile::chess::Move> answer_;
};
