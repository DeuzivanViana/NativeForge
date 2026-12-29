#pragma once

#include <string>

#include "ui/input.h"
#include "ui/painter.h"

namespace claquete::ui {

// Text being typed, with a caret.
class TextField {
public:
    explicit TextField(std::string text = {}, bool manyLines = false) : text_(std::move(text)), caret_(text_.size()), manyLines_(manyLines) {}

    const std::string& text() const { return text_; }
    void insert(std::string_view typed);
    // True when the text or the caret changed.
    bool onKey(Key key);
    void draw(Painter& p, const Rect& rect, std::string_view hint);

private:
    std::string text_;
    size_t caret_;
    bool manyLines_;
};

}  // namespace claquete::ui
