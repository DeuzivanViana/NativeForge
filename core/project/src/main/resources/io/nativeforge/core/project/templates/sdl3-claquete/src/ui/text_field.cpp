#include "ui/text_field.h"

#include <cmath>

#include "base/text.h"

namespace claquete::ui {
namespace {

struct Line {
    size_t from, to;
};

// The lines as they are shown: broken at line ends and where the width ends.
std::vector<Line> linesOf(Painter& p, std::string_view text, float width) {
    std::vector<Line> lines;
    size_t from = 0;
    while (true) {
        const size_t end = std::min(text.find('\n', from), text.size());
        size_t fits = from + p.canvas.fitLength(Font::Body, text.substr(from, end - from), width);
        if (fits < end) {
            const size_t space = text.rfind(' ', fits);
            if (space != std::string_view::npos && space > from) fits = space + 1;
            fits = std::max(fits, nextCharacter(text, from));
            lines.push_back({from, fits});
            from = fits;
            continue;
        }
        lines.push_back({from, end});
        if (end == text.size()) return lines;
        from = end + 1;
    }
}

}  // namespace

void TextField::insert(std::string_view typed) {
    std::string clean = validUtf8(typed);
    if (!manyLines_) std::erase(clean, '\n');
    text_.insert(caret_, clean);
    caret_ += clean.size();
}

bool TextField::onKey(Key key) {
    const size_t before = caret_ == 0 ? 0 : characterStart(text_, caret_ - 1), after = nextCharacter(text_, caret_);
    switch (key) {
        case Key::Backspace:
            text_.erase(before, caret_ - before);
            caret_ = before;
            return true;
        case Key::Delete: text_.erase(caret_, after - caret_); return true;
        case Key::Left: caret_ = before; return true;
        case Key::Right: caret_ = after; return true;
        case Key::Home: caret_ = 0; return true;
        case Key::End: caret_ = text_.size(); return true;
        case Key::Enter:
            if (!manyLines_) return false;
            insert("\n");
            return true;
        default: return false;
    }
}

void TextField::draw(Painter& p, const Rect& rect, std::string_view hint) {
    p.canvas.fill(rect, color::raised, p.u(radius::medium));
    const Rect inner = rect.inset(p.u(12), p.u(9));
    const float lineHeight = p.canvas.textHeight(Font::Body) * 1.2f;
    const std::vector<Line> lines = linesOf(p, text_, inner.w - p.u(4));

    size_t caretLine = 0;
    while (caretLine + 1 < lines.size() && lines[caretLine + 1].from <= caret_) caretLine++;
    // The line with the caret is always seen.
    const float top = manyLines_ ? inner.y - std::max(0.0f, static_cast<float>(caretLine + 1) * lineHeight - inner.h) : inner.y + (inner.h - lineHeight) / 2;
    {
        const Painter::Clipped clipped = p.clip(rect.inset(p.u(4), p.u(4)));
        if (text_.empty()) p.label({inner.x, top, inner.w, lineHeight}, hint, Font::Body, color::faint);
        for (size_t i = 0; i < lines.size(); i++) {
            const std::string_view shown = std::string_view(text_).substr(lines[i].from, lines[i].to - lines[i].from);
            p.canvas.text(Font::Body, shown, {inner.x, top + static_cast<float>(i) * lineHeight}, color::text);
        }
        p.lookAgainIn(0.25f);
        if (std::fmod(p.seconds, 1.0) < 0.55) {
            const Line& line = lines[caretLine];
            const float x = inner.x + p.canvas.textWidth(Font::Body, std::string_view(text_).substr(line.from, caret_ - line.from));
            p.canvas.fill({x, top + static_cast<float>(caretLine) * lineHeight, p.u(1.6f), lineHeight}, color::accent, 0);
        }
    }
    p.onTouch(rect, [this, lines, inner, top, lineHeight, canvas = &p.canvas](Point at) {
        const auto row = static_cast<size_t>(std::clamp((at.y - top) / lineHeight, 0.0f, static_cast<float>(lines.size() - 1)));
        const Line& line = lines[row];
        if (line.to > text_.size()) return;
        caret_ = line.from + canvas->fitLength(Font::Body, std::string_view(text_).substr(line.from, line.to - line.from), at.x - inner.x + lineHeight / 4);
    });
}

}  // namespace claquete::ui
