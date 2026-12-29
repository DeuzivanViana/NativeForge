#include "platform/text_artist.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "base/text.h"

namespace claquete::platform {
namespace {

using timeline::Align;
using timeline::Karaoke;

constexpr size_t kMostRecent = 64;
constexpr int kLargestSide = 4096;

SDL_Color toSdl(Color color) { return {color.r, color.g, color.b, color.a}; }

// `color` over the pixel, both with alpha that is not multiplied in.
void blend(uint8_t* pixel, const uint8_t* color, unsigned alpha) {
    if (alpha == 0) return;
    const unsigned under = pixel[3] * (255 - alpha) / 255, total = alpha + under;
    for (int c = 0; c < 3; c++) pixel[c] = static_cast<uint8_t>((color[c] * alpha + pixel[c] * under) / total);
    pixel[3] = static_cast<uint8_t>(total);
}

// With `tint`, only the shape of the surface counts, in that color.
void stamp(Pixels& picture, const SDL_Surface* surface, int left, int top, const Color* tint) {
    if (surface == nullptr) return;
    const uint8_t shade[3] = {tint != nullptr ? tint->r : uint8_t{0}, tint != nullptr ? tint->g : uint8_t{0}, tint != nullptr ? tint->b : uint8_t{0}};
    for (int y = std::max(0, -top); y < surface->h && top + y < picture.height; y++) {
        const auto* row = static_cast<const uint8_t*>(surface->pixels) + y * surface->pitch;
        for (int x = std::max(0, -left); x < surface->w && left + x < picture.width; x++) {
            const uint8_t* source = row + x * 4;
            const unsigned alpha = tint != nullptr ? source[3] * tint->a / 255u : source[3];
            blend(picture.at(left + x, top + y), tint != nullptr ? shade : source, alpha);
        }
    }
}

void fillBox(Pixels& picture, float left, float top, float width, float height, float radius, Color color) {
    const uint8_t shade[3] = {color.r, color.g, color.b};
    const float middleX = left + width / 2, middleY = top + height / 2;
    radius = std::min({radius, width / 2, height / 2});
    for (int y = std::max(0, static_cast<int>(top)); y < std::min(picture.height, static_cast<int>(top + height) + 1); y++) {
        for (int x = std::max(0, static_cast<int>(left)); x < std::min(picture.width, static_cast<int>(left + width) + 1); x++) {
            const float dx = std::fabs(static_cast<float>(x) + 0.5f - middleX) - width / 2 + radius;
            const float dy = std::fabs(static_cast<float>(y) + 0.5f - middleY) - height / 2 + radius;
            const float distance = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - radius;
            blend(picture.at(x, y), shade, static_cast<unsigned>(std::clamp(0.5f - distance, 0.0f, 1.0f) * static_cast<float>(color.a)));
        }
    }
}

// Latin, Greek and Cyrillic letters become capitals; that covers what has them on a keyboard.
std::string capitals(std::string_view text) {
    std::string result;
    for (size_t at = 0; at < text.size();) {
        const size_t next = nextCharacter(text, at);
        std::string letter(text.substr(at, next - at));
        if (letter.size() == 1 && letter[0] >= 'a' && letter[0] <= 'z') letter[0] = static_cast<char>(letter[0] - 32);
        if (letter.size() == 2) {
            unsigned code = (static_cast<unsigned char>(letter[0]) & 0x1Fu) << 6 | (static_cast<unsigned char>(letter[1]) & 0x3Fu);
            if ((code >= 0xE0 && code <= 0xFE && code != 0xF7) || (code >= 0x3B1 && code <= 0x3C9 && code != 0x3C2) || (code >= 0x430 && code <= 0x44F)) code -= 32;
            else if (code >= 0x450 && code <= 0x45F) code -= 80;
            else if (code >= 0x100 && code <= 0x137) code &= ~1u;
            letter = {static_cast<char>(0xC0 | code >> 6), static_cast<char>(0x80 | (code & 0x3F))};
        }
        result += letter;
        at = next;
    }
    return result;
}

}  // namespace

std::shared_ptr<const Pixels> TextArtist::paint(const render::TextSource& source, int canvasHeight) {
    const auto found = std::find_if(recent_.begin(), recent_.end(), [&](const Painted& p) { return p.canvasHeight == canvasHeight && p.source == source; });
    if (found != recent_.end()) {
        recent_.splice(recent_.begin(), recent_, found);
        return recent_.front().pixels;
    }
    recent_.push_front({source, canvasHeight, std::make_shared<const Pixels>(draw(source, canvasHeight))});
    if (recent_.size() > kMostRecent) recent_.pop_back();
    return recent_.front().pixels;
}

std::vector<TextArtist::Line> TextArtist::layOut(const render::TextSource& source, const FontBook::Face& face, float maxWidth) {
    const auto widthOf = [&](std::string_view text) { return static_cast<float>(book_.width(face, text)); };
    const float space = widthOf(" ");
    std::vector<Line> lines;
    int number = 0;
    size_t characters = 0;
    for (const std::string& paragraph : linesOf(source.style.uppercase ? capitals(source.text) : source.text)) {
        Line* line = &lines.emplace_back();
        for (std::string& text : wordsOf(paragraph)) {
            const float width = widthOf(text);
            if (!line->words.empty() && line->width + space + width > maxWidth) line = &lines.emplace_back();
            const float x = line->words.empty() ? 0 : line->width + space;
            const size_t length = characterCount(text) + 1;
            line->words.push_back({std::move(text), number++, x, width, characters});
            line->width = x + width;
            characters += length;
        }
    }
    return lines;
}

Pixels TextArtist::draw(const render::TextSource& source, int canvasHeight) {
    const timeline::TextStyle& style = source.style;
    const float size = std::clamp(style.size * static_cast<float>(canvasHeight * source.detail), 6.0f, 600.0f);
    FontBook::Face face{style.font, style.bold, style.italic, static_cast<int>(std::lround(size)), 0};
    TTF_Font* font = book_.font(face);
    if (font == nullptr) return {};
    const std::vector<Line> lines = layOut(source, face, source.maxWidth * static_cast<float>(canvasHeight * source.detail));
    if (lines.empty()) return {};

    const int outline = static_cast<int>(std::lround(style.outline * size));
    const float shadow = style.shadow * size, pad = std::ceil(size * 0.3f) + static_cast<float>(outline) + shadow;
    const float letters = static_cast<float>(TTF_GetFontHeight(font)), lineHeight = letters * style.lineSpacing;
    float widest = 0;
    for (const Line& line : lines) widest = std::max(widest, line.width);
    const int width = static_cast<int>(std::ceil(widest + pad * 2)), height = static_cast<int>(std::ceil(lineHeight * static_cast<float>(lines.size()) + pad * 2));
    if (width > kLargestSide || height > kLargestSide || widest <= 0) return {};
    Pixels picture = Pixels::blank(width, height);
    if (style.box.a > 0) fillBox(picture, 0, 0, static_cast<float>(width), static_cast<float>(height), size * 0.28f, style.box);

    // Calls `each(word, left, top)` for the words that are seen.
    const auto forEachWord = [&](auto each) {
        for (size_t i = 0; i < lines.size(); i++) {
            const float free = widest - lines[i].width;
            const float left = pad + (style.align == Align::Left ? 0 : style.align == Align::Right ? free : free / 2);
            for (const Word& word : lines[i].words) {
                if (source.karaoke == Karaoke::OneByOne && word.number > source.spokenWord) continue;
                if (word.firstCharacter >= source.characters) continue;
                Word seen = word;
                if (source.characters - word.firstCharacter < characterCount(word.text)) {
                    size_t end = 0;
                    for (size_t n = word.firstCharacter; n < source.characters; n++) end = nextCharacter(word.text, end);
                    seen.text.resize(end);
                }
                // The space between lines is half above and half below each.
                each(seen, left + word.x, pad + (lineHeight - letters) / 2 + lineHeight * static_cast<float>(i));
            }
        }
    };

    if (source.karaoke == Karaoke::Box) {
        forEachWord([&](const Word& word, float left, float top) {
            const float room = size * 0.14f;
            if (word.number == source.spokenWord) fillBox(picture, left - room, top - room / 2, word.width + room * 2, letters + room, size * 0.2f, style.highlight);
        });
    }
    FontBook::Face around = face;
    around.outline = outline;
    const auto toPixel = [](float value) { return static_cast<int>(std::lround(value)); };
    if (shadow > 0) {
        const Color shade{0, 0, 0, 150};
        forEachWord([&](const Word& word, float left, float top) {
            stamp(picture, book_.render(around, word.text, toSdl(Color{})).get(), toPixel(left + shadow) - outline, toPixel(top + shadow) - outline, &shade);
        });
    }
    if (outline > 0) {
        forEachWord([&](const Word& word, float left, float top) {
            stamp(picture, book_.render(around, word.text, toSdl(style.outlineColor)).get(), toPixel(left) - outline, toPixel(top) - outline, &style.outlineColor);
        });
    }
    forEachWord([&](const Word& word, float left, float top) {
        const bool spoken = word.number == source.spokenWord && source.karaoke == Karaoke::Color;
        stamp(picture, book_.render(face, word.text, toSdl(spoken ? style.highlight : style.color)).get(), toPixel(left), toPixel(top), nullptr);
    });
    return picture;
}

}  // namespace claquete::platform
