#include "ui/dialog.h"

#include <algorithm>

namespace inode::ui {
namespace {

constexpr float kWidest = 420, kMargin = 16, kPadding = 18, kButtonGap = 8;
constexpr float kMostBody = 0.66f;  // of the screen's height
constexpr float kFactGap = 7, kPictureSide = 64;
constexpr float kLabelWidth = 92, kMostLabel = 0.34f;

float labelWidth(const Painter& p, float width) { return std::min(p.u(kLabelWidth), width * kMostLabel); }

std::string asText(const browser::Facts& facts) {
    std::string out;
    for (const browser::Fact& fact : facts) out += fact.label + ": " + fact.value + "\n";
    return out;
}

}  // namespace

void Dialog::draw(Painter& p) {
    const Rect& safe = p.viewport().safe;
    const float pad = p.u(kPadding);
    const float width = std::min(safe.w - 2 * p.u(kMargin), p.u(kWidest)), inner = width - 2 * pad;
    const float titleHeight = p.paragraphHeight(Font::Title, title_, inner) + p.u(10);
    const float buttonsBlock = buttonsHeight(p, inner);
    const float wanted = bodyHeight(p, inner);
    const float body = std::min(wanted, safe.h * kMostBody - titleHeight - buttonsBlock);
    const float height = 2 * pad + titleHeight + body + p.u(16) + buttonsBlock;

    const float shown = entrance_.progress(p.now());
    p.fill(p.viewport().screen, color::dim.withAlpha(0.66f * shown));
    p.touch().cover();
    if (closesOutside()) p.touch().onTap(p.viewport().screen, [this] { bench_.close(*this); });

    // With a keyboard the card sits high, above it.
    const float top = wantsKeyboard() ? p.u(40) : (safe.h - height) / 2;
    const Rect card{safe.x + (safe.w - width) / 2, safe.y + std::max(0.0f, top) + (1 - shown) * p.u(24), width, height};
    p.fill(card, color::surface, radius::sheet);
    p.outline(card, color::line, radius::sheet);
    p.touch().onTap(card, [] {});

    Rect content = card.inset(pad, pad);
    p.paragraph(Font::Title, title_, {content.x, content.y}, inner, color::bright);
    content.cutTop(titleHeight);
    drawButtons(p, content.cutBottom(buttonsBlock));
    const Rect area{content.x, content.y, inner, body};
    p.touch().onScroll(area, &scroll_, wanted - body);
    const ClipScope clip(p, area);
    drawBody(p, {area.x, area.y - scroll_, inner, wanted});
    p.scrollBar({area.x, area.y, area.w + p.u(8), area.h}, scroll_, wanted);
}

void Dialog::press(const Button& button) {
    const auto action = button.action;
    bench_.close(*this);
    if (action) action();
}

// Buttons share a line, right-aligned, or get one each when they do not fit.
float Dialog::buttonsHeight(Painter& p, float width) const {
    float total = 0;
    for (const Button& button : buttons_) total += p.buttonWidth(button.label) + p.u(kButtonGap);
    const float lines = total - p.u(kButtonGap) <= width ? 1 : static_cast<float>(buttons_.size());
    return lines * p.u(size::button + kButtonGap) - p.u(kButtonGap);
}

void Dialog::drawButtons(Painter& p, Rect area) {
    const float height = p.u(size::button), gap = p.u(kButtonGap);
    const bool stacked = area.h > height * 1.5f;
    // From the last, which is the main one: at the right, or on top.
    for (auto button = buttons_.rbegin(); button != buttons_.rend(); ++button) {
        const Rect rect = stacked ? area.cutTop(height) : area.cutRight(p.buttonWidth(button->label));
        p.button(rect, button->label, button->style, [this, chosen = *button] { press(chosen); });
        if (stacked) area.cutTop(gap);
        else area.cutRight(gap);
    }
}

// ---------------------------------------------------------------- messages

float MessageDialog::bodyHeight(Painter& p, float width) { return p.paragraphHeight(Font::Body, message_, width); }

void MessageDialog::drawBody(Painter& p, const Rect& body) { p.paragraph(Font::Body, message_, {body.x, body.y}, body.w, color::text); }

// ---------------------------------------------------------------- facts

FactsDialog::FactsDialog(Workbench& bench, std::string title, browser::Facts facts, std::vector<Button> more, std::unique_ptr<Picture> picture)
    : Dialog(bench, std::move(title),
             [&] {
                 std::vector<Button> buttons = {{"Copy", ButtonStyle::Plain, [&bench, text = asText(facts)] {
                                                     bench.services().apps.copyText(text);
                                                     bench.notify("Copied to the clipboard");
                                                 }}};
                 if (more.empty()) more.push_back({"Close", ButtonStyle::Primary});
                 std::move(more.begin(), more.end(), std::back_inserter(buttons));
                 return buttons;
             }()),
      facts_(std::move(facts)),
      picture_(std::move(picture)) {}

float FactsDialog::pictureHeight(const Painter& p) const { return picture_ ? p.u(kPictureSide + 12) : 0; }

float FactsDialog::factHeight(Painter& p, const browser::Fact& fact, float width) {
    return p.paragraphHeight(Font::Small, fact.value, width - labelWidth(p, width)) + p.u(kFactGap);
}

float FactsDialog::bodyHeight(Painter& p, float width) {
    float height = pictureHeight(p);
    for (const browser::Fact& fact : facts_) height += factHeight(p, fact, width);
    return height;
}

void FactsDialog::drawBody(Painter& p, const Rect& body) {
    if (picture_) picture_->draw({body.x, body.y, p.u(kPictureSide), p.u(kPictureSide)}, true);
    float y = body.y + pictureHeight(p);
    const float indent = labelWidth(p, body.w);
    for (const browser::Fact& fact : facts_) {
        p.label(Font::Small, fact.label, {body.x, y}, color::muted, indent - p.u(6));
        p.paragraph(Font::Small, fact.value, {body.x + indent, y}, body.w - indent, color::text);
        y += factHeight(p, fact, body.w);
    }
}

void showFacts(Workbench& bench, std::string title, browser::Facts facts) {
    bench.show(std::make_unique<FactsDialog>(bench, std::move(title), std::move(facts)));
}

}  // namespace inode::ui
