#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ui/layer.h"
#include "ui/workbench.h"

namespace inode::ui {

struct Choice {
    std::string label;
    Icon icon = Icon::ArrowRight;
    std::function<void()> action;
    std::string detail = {};
    bool isDangerous = false;
};

// A list of choices that slides up from the bottom. Two columns when every entry is short, as an action menu is.
class MenuSheet final : public Layer {
public:
    enum class Layout { List, Grid };

    MenuSheet(Workbench& bench, std::string title, std::string message, std::vector<Choice> choices, Layout layout)
        : bench_(bench), title_(std::move(title)), message_(std::move(message)), choices_(std::move(choices)), layout_(layout) {}

    void draw(Painter& painter) override;
    bool isOverlay() const override { return true; }
    bool isAnimating() const override { return !entrance_.done(); }

private:
    void drawChoice(Painter& painter, const Choice& choice, const Rect& rect, const Rect& visible);

    Workbench& bench_;
    std::string title_, message_;
    std::vector<Choice> choices_;
    Layout layout_;
    float scroll_ = 0;
    Entrance entrance_;
};

void showMenu(Workbench& bench, std::string title, std::vector<Choice> choices, MenuSheet::Layout layout = MenuSheet::Layout::List,
              std::string message = {});

}  // namespace inode::ui
