#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "ui/text_field.h"

namespace claquete::ui {

// A question over the screen: a sentence, maybe a line to type, a list to choose from, and buttons.
struct Dialog {
    struct Choice {
        std::string label;
        std::optional<Icon> icon;
        std::function<void()> action;
        bool danger = false;
    };

    std::string title, message;
    std::optional<TextField> field;
    std::vector<Choice> choices;                       // rows; one of them ends the dialog
    std::string accept;                                // the button; empty: none
    std::function<void(const std::string&)> onAccept;  // gets the text of the field
    bool danger = false;

    static Dialog confirm(std::string title, std::string message, std::string accept, std::function<void()> action);
    static Dialog prompt(std::string title, std::string text, std::string accept, std::function<void(const std::string&)> action);
    static Dialog menu(std::string title, std::vector<Choice> choices);
};

// Draws it in the middle of `area`; `close` takes it away.
void drawDialog(Painter& p, Dialog& dialog, const Rect& area, const std::function<void()>& close);
void acceptDialog(Dialog& dialog, const std::function<void()>& close);

}  // namespace claquete::ui
