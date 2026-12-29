#include "ui/dialog.h"

#include "base/text.h"

namespace claquete::ui {
namespace {

constexpr float kWidth = 300, kPadding = 18, kRow = 46, kButton = 42, kGap = 12;

}  // namespace

Dialog Dialog::confirm(std::string title, std::string message, std::string accept, std::function<void()> action) {
    Dialog dialog;
    dialog.title = std::move(title);
    dialog.message = std::move(message);
    dialog.accept = std::move(accept);
    dialog.onAccept = [action = std::move(action)](const std::string&) { action(); };
    dialog.danger = true;
    return dialog;
}

Dialog Dialog::prompt(std::string title, std::string text, std::string accept, std::function<void(const std::string&)> action) {
    Dialog dialog;
    dialog.title = std::move(title);
    dialog.field.emplace(std::move(text));
    dialog.accept = std::move(accept);
    dialog.onAccept = std::move(action);
    return dialog;
}

Dialog Dialog::menu(std::string title, std::vector<Choice> choices) {
    Dialog dialog;
    dialog.title = std::move(title);
    dialog.choices = std::move(choices);
    return dialog;
}

void acceptDialog(Dialog& dialog, const std::function<void()>& close) {
    const std::string text(trimmed(dialog.field ? dialog.field->text() : std::string()));
    if (dialog.accept.empty() || (dialog.field && text.empty())) return;
    const auto accept = dialog.onAccept;
    close();
    accept(text);
}

void drawDialog(Painter& p, Dialog& dialog, const Rect& area, const std::function<void()>& close) {
    p.touch.cover();
    p.canvas.fill(p.view.screen, color::dim, 0);
    p.onTap(p.view.screen, close);

    const float width = std::min(p.u(kWidth), area.w - p.u(32)), padding = p.u(kPadding);
    const Rect column{0, 0, width - 2 * padding, 0};
    const float titleHeight = p.canvas.textHeight(Font::Title) + p.u(8);
    const float messageHeight = dialog.message.empty() ? 0 : p.paragraph(column, dialog.message, Font::Body, color::muted, false) + p.u(6);
    float height = 2 * padding + titleHeight + messageHeight + static_cast<float>(dialog.choices.size()) * p.u(kRow);
    if (dialog.field) height += p.u(kButton);
    if (!dialog.accept.empty()) height += p.u(kButton + kGap);
    const Rect box{area.x + (area.w - width) / 2, area.y + (area.h - height) / 2, width, height};
    p.canvas.fill(box, color::surface, p.u(radius::large));
    p.canvas.outline(box, color::line, p.u(radius::large), p.u(1));
    p.onTap(box, {});

    Rect rest = box.inset(padding, padding);
    p.label(rest.cutTop(titleHeight), dialog.title, Font::Title);
    if (messageHeight > 0) p.paragraph(rest.cutTop(messageHeight), dialog.message, Font::Body, color::muted);
    if (dialog.field) dialog.field->draw(p, rest.cutTop(p.u(kButton)), "Name");
    for (const Dialog::Choice& choice : dialog.choices) {
        const Rect row = rest.cutTop(p.u(kRow));
        Rect inner = row;
        const Color color = choice.danger ? color::danger : color::text;
        if (choice.icon) {
            p.icon(inner.cutLeft(p.u(size::icon)), *choice.icon, color);
            inner.cutLeft(p.u(14));
        }
        p.label(inner, choice.label, Font::Body, color);
        p.onTap(row, [close, action = choice.action] {
            close();
            if (action) action();
        });
    }
    if (dialog.accept.empty()) return;
    rest.cutTop(p.u(kGap));
    Rect buttons = rest.cutTop(p.u(kButton));
    const float half = (buttons.w - p.u(10)) / 2;
    p.button(buttons.cutLeft(half), "Cancel", close);
    p.button(buttons.cutRight(half), dialog.accept, [&dialog, close] { acceptDialog(dialog, close); }, dialog.danger ? ButtonStyle::Danger : ButtonStyle::Accent);
}

}  // namespace claquete::ui
