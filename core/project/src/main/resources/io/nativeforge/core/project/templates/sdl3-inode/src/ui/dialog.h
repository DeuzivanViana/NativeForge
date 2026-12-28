#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "browser/row.h"
#include "ui/layer.h"
#include "ui/workbench.h"

namespace inode::ui {

// A card in the middle of the screen: a title, a body that subclasses draw, and buttons.
class Dialog : public Layer {
public:
    struct Button {
        std::string label;
        ButtonStyle style = ButtonStyle::Plain;
        std::function<void()> action = nullptr;  // runs after the dialog closed
    };

    void draw(Painter& painter) final;
    bool isOverlay() const final { return true; }
    bool isAnimating() const override { return !entrance_.done(); }

protected:
    Dialog(Workbench& bench, std::string title, std::vector<Button> buttons)
        : bench_(bench), title_(std::move(title)), buttons_(std::move(buttons)) {}

    virtual float bodyHeight(Painter& painter, float width) = 0;
    virtual void drawBody(Painter& painter, const Rect& body) = 0;
    // What a button does; closing first is right for most dialogs.
    virtual void press(const Button& button);
    // A tap outside closes the dialog, unless something typed would be lost.
    virtual bool closesOutside() const { return true; }

    Workbench& bench() { return bench_; }
    const std::vector<Button>& buttons() const { return buttons_; }

private:
    float buttonsHeight(Painter& painter, float width) const;
    void drawButtons(Painter& painter, Rect area);

    Workbench& bench_;
    std::string title_;
    std::vector<Button> buttons_;
    float scroll_ = 0;
    Entrance entrance_;
};

// A question or a message.
class MessageDialog final : public Dialog {
public:
    MessageDialog(Workbench& bench, std::string title, std::string message, std::vector<Button> buttons)
        : Dialog(bench, std::move(title), std::move(buttons)), message_(std::move(message)) {}

protected:
    float bodyHeight(Painter& painter, float width) override;
    void drawBody(Painter& painter, const Rect& body) override;

private:
    std::string message_;
};

// Labels and values, with a button that copies them all. It can show a picture beside a heading.
class FactsDialog final : public Dialog {
public:
    FactsDialog(Workbench& bench, std::string title, browser::Facts facts, std::vector<Button> more = {},
                std::unique_ptr<Picture> picture = nullptr);

protected:
    float bodyHeight(Painter& painter, float width) override;
    void drawBody(Painter& painter, const Rect& body) override;

private:
    float pictureHeight(const Painter& painter) const;
    float factHeight(Painter& painter, const browser::Fact& fact, float width);

    browser::Facts facts_;
    std::unique_ptr<Picture> picture_;
};

void showFacts(Workbench& bench, std::string title, browser::Facts facts);

}  // namespace inode::ui
