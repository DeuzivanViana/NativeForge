#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "ui/canvas.h"

/// Draws nothing and remembers the texts and pieces, so tests can look at a screen.
class RecordingCanvas final : public nightfile::ui::Canvas {
public:
    std::vector<std::string> texts;
    int pieces = 0;

    void clear() {
        texts.clear();
        pieces = 0;
    }
    bool shows(const std::string& text) const { return std::ranges::find(texts, text) != texts.end(); }

    void fill(const nightfile::ui::Rect&, nightfile::ui::Rgba, float) override {}
    void disc(nightfile::ui::Point, float, nightfile::ui::Rgba) override {}
    void ring(nightfile::ui::Point, float, float, nightfile::ui::Rgba) override {}
    void piece(nightfile::chess::Piece, const nightfile::ui::Rect&, float) override { ++pieces; }
    void icon(nightfile::ui::Icon, const nightfile::ui::Rect&, nightfile::ui::Rgba) override {}
    void text(std::string_view text, const nightfile::ui::Rect&, nightfile::ui::TextStyle, nightfile::ui::Rgba,
              nightfile::ui::Align) override {
        texts.emplace_back(text);
    }
    float textWidth(std::string_view text, nightfile::ui::TextStyle) override { return 8.0F * static_cast<float>(text.size()); }
    void pushClip(const nightfile::ui::Rect&) override {}
    void popClip() override {}
};
