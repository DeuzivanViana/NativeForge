#include "ui/outcome_text.h"

namespace nightfile::ui {

std::string titleOf(const chess::Outcome& outcome, chess::Color player) {
    if (outcome.isDraw()) return "Draw";
    return outcome.winner == player ? "You won" : "You lost";
}

std::string explanationOf(chess::EndReason reason) {
    switch (reason) {
        case chess::EndReason::Checkmate: return "by checkmate";
        case chess::EndReason::Resignation: return "by resignation";
        case chess::EndReason::Timeout: return "on time";
        case chess::EndReason::Stalemate: return "by stalemate";
        case chess::EndReason::InsufficientMaterial: return "by insufficient material";
        case chess::EndReason::ThreefoldRepetition: return "by repetition";
        case chess::EndReason::FiftyMoveRule: return "by the fifty-move rule";
        case chess::EndReason::TimeoutWithoutMaterial: return "out of time, but no material to mate";
    }
    return "";
}

}  // namespace nightfile::ui
