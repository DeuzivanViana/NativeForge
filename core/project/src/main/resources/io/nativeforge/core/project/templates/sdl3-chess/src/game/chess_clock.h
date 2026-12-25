#pragma once

#include <algorithm>
#include <array>
#include <chrono>

#include "chess/piece.h"

namespace nightfile::game {

struct TimeControl {
    std::chrono::milliseconds initial{0};
    std::chrono::milliseconds increment{0};

    bool isUnlimited() const { return initial.count() == 0; }
    bool operator==(const TimeControl&) const = default;
};

/// The time of both players. It is told how much time passed and never reads the system's clock.
class ChessClock {
public:
    explicit ChessClock(TimeControl control) : control_(control), remaining_{control.initial, control.initial} {}

    const TimeControl& control() const { return control_; }
    std::chrono::milliseconds remaining(chess::Color color) const { return remaining_[chess::indexOf(color)]; }
    void setRemaining(chess::Color color, std::chrono::milliseconds time) { remaining_[chess::indexOf(color)] = time; }

    void spend(chess::Color color, std::chrono::milliseconds elapsed) {
        if (control_.isUnlimited()) return;
        auto& time = remaining_[chess::indexOf(color)];
        time = std::max(time - elapsed, std::chrono::milliseconds::zero());
    }

    void moveMade(chess::Color color) {
        if (!control_.isUnlimited()) remaining_[chess::indexOf(color)] += control_.increment;
    }

    bool hasRunOut(chess::Color color) const { return !control_.isUnlimited() && remaining(color).count() == 0; }

private:
    TimeControl control_;
    std::array<std::chrono::milliseconds, chess::kColorCount> remaining_;
};

}  // namespace nightfile::game
