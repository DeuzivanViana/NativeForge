#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "ui/canvas.h"

// Draws nothing and remembers where each text is, so tests can read a screen and touch it.
class FakeCanvas final : public inode::ui::Canvas {
public:
    struct Text {
        std::string text;
        inode::ui::Point at;
    };
    std::vector<Text> texts;

    // The front-most text that is exactly this, else the front-most with this start, or null.
    const Text* find(const std::string& wanted) const {
        auto found = std::find_if(texts.rbegin(), texts.rend(), [&wanted](const Text& text) { return text.text == wanted; });
        if (found == texts.rend()) found = std::find_if(texts.rbegin(), texts.rend(), [&wanted](const Text& text) { return text.text.starts_with(wanted); });
        return found == texts.rend() ? nullptr : &*found;
    }

    void fill(const inode::ui::Rect&, inode::ui::Color, float) override {}
    void outline(const inode::ui::Rect&, inode::ui::Color, float, float) override {}
    void icon(inode::ui::Icon, const inode::ui::Rect&, inode::ui::Color) override {}
    void text(inode::ui::Font, std::string_view text, inode::ui::Point at, inode::ui::Color) override { texts.push_back({std::string(text), at}); }
    float textWidth(inode::ui::Font, std::string_view text) override { return kCharacter * static_cast<float>(text.size()); }
    float textHeight(inode::ui::Font) const override { return 14; }
    size_t fitLength(inode::ui::Font, std::string_view text, float width) override {
        return std::min(text.size(), static_cast<size_t>(std::max(width, 0.0f) / kCharacter));
    }
    void setClip(const std::optional<inode::ui::Rect>&) override {}

private:
    static constexpr float kCharacter = 6;
};
