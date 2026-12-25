#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "ui/button.h"
#include "ui/canvas.h"
#include "ui/screen.h"

namespace nightfile::ui {

/// A card in the middle of the screen with a message and buttons. A tap outside closes it.
class Dialog {
public:
    struct Action {
        std::string label;
        Button::Style style;
        std::function<void()> run;
    };

    Dialog(Icon icon, std::string title, std::string message, std::vector<Action> actions);

    void resize(const Viewport& viewport);
    void draw(Canvas& canvas) const;

    /// What a tap asks for.
    struct Response {
        bool closes = false;
        std::function<void()> action;  ///< May be empty. Run it after the dialog is gone: it may open another.
    };
    Response onPointer(const PointerEvent& event);

private:
    Icon icon_;
    std::string title_;
    std::string message_;
    std::vector<Action> actions_;
    std::vector<Button> buttons_;
    Rect card_;
    Rect screen_;
    float unit_ = 1;
    bool isPressedOutside_ = false;
};

}  // namespace nightfile::ui
