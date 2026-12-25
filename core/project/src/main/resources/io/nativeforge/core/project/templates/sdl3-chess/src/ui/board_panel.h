#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include "game/game_observer.h"
#include "game/game_session.h"
#include "ui/board_geometry.h"
#include "ui/board_input.h"
#include "ui/canvas.h"
#include "ui/piece_slide.h"
#include "ui/promotion_picker.h"

namespace nightfile::ui {

/// The board of a game in progress: it shows the live position or an earlier one, and turns the player's
/// gestures into moves and premoves.
class BoardPanel final : public game::GameObserver {
public:
    explicit BoardPanel(game::GameSession& session);

    void place(const Rect& bounds) { geometry_ = BoardGeometry(bounds, geometry_.bottom()); }
    void flip() { geometry_ = BoardGeometry(geometry_.bounds(), chess::opposite(geometry_.bottom())); }
    chess::Color bottom() const { return geometry_.bottom(); }

    void update(std::chrono::milliseconds elapsed);
    void draw(Canvas& canvas, const std::optional<chess::Move>& hint) const;
    void onPointer(const PointerEvent& event);
    /// Drops whatever the player was doing; false when there was nothing to drop.
    bool cancelGesture();
    bool isAnimating() const { return slide_.has_value() || input_.isDragging(); }

    /// The number of moves in the position on show.
    int viewedPly() const { return viewedPly_; }
    void showPly(int ply);

    void onMovePlayed(const game::MovePlayed& event) override;
    void onMovesTakenBack() override;

private:
    bool isLive() const { return viewedPly_ == session_.record().plyCount(); }
    bool canPick(chess::Square square) const;
    std::vector<chess::Square> targetsOf(chess::Square from) const;
    void carryOut(const BoardInput::Intent& intent);
    void playOrAskPromotion(const BoardInput::Intent& intent);
    void premove(const BoardInput::Intent& intent);
    void answerPromotion(const PointerEvent& event);

    game::GameSession& session_;
    BoardGeometry geometry_;
    BoardInput input_;
    std::optional<PromotionPicker> promotion_;
    std::optional<PieceSlide> slide_;
    int viewedPly_;
    bool isDropping_ = false;  ///< The player's hand already moved the piece: it must not slide.
};

}  // namespace nightfile::ui
