#include "platform/text_artist.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "base/text.h"

namespace kortavo::platform {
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

float TextArtist::Page::left(const Line& line, Align align) const {
    const float free = widest - line.width;
    return pad + (align == Align::Left ? 0 : align == Align::Right ? free : free / 2);
}

TextArtist::Page TextArtist::pageOf(const render::TextSource& source, int canvasHeight) {
    const timeline::TextStyle& style = source.style;
    Page page;
    page.size = std::clamp(style.size * static_cast<float>(canvasHeight * source.detail), 6.0f, 600.0f);
    page.face = {style.font, style.bold, style.italic, static_cast<int>(std::lround(page.size)), 0};
    TTF_Font* font = book_.font(page.face);
    if (font == nullptr) return page;
    page.lines = layOut(source, page.face, source.maxWidth * static_cast<float>(canvasHeight * source.detail));
    page.outline = static_cast<int>(std::lround(style.outline * page.size));
    page.shadow = style.shadow * page.size;
    page.pad = std::ceil(page.size * 0.3f) + static_cast<float>(page.outline) + page.shadow;
    page.letters = static_cast<float>(TTF_GetFontHeight(font));
    page.lineHeight = page.letters * style.lineSpacing;
    for (const Line& line : page.lines) page.widest = std::max(page.widest, line.width);
    page.width = static_cast<int>(std::ceil(page.widest + page.pad * 2));
    page.height = static_cast<int>(std::ceil(page.lineHeight * static_cast<float>(page.lines.size()) + page.pad * 2));
    if (page.width > kLargestSide || page.height > kLargestSide || page.widest <= 0) page.lines.clear();
    return page;
}

std::vector<render::TextPiece> TextArtist::pieces(const render::TextSource& source, int canvasHeight, bool letters) {
    const Page page = pageOf(source, canvasHeight);
    std::vector<render::TextPiece> pieces;
    int letter = 0;
    for (size_t i = 0; i < page.lines.size(); i++) {
        const std::vector<Word>& words = page.lines[i].words;
        const float left = page.left(page.lines[i], source.style.align), top = page.top(i);
        const float above = i == 0 ? 0 : page.pad + page.lineHeight * static_cast<float>(i);
        const float below = i + 1 == page.lines.size() ? static_cast<float>(page.height) : page.pad + page.lineHeight * static_cast<float>(i + 1);
        for (size_t w = 0; w < words.size(); w++) {
            const Word& word = words[w];
            const float begin = left + word.x, end = begin + word.width;
            // The space between two words is shared.
            const float from = w == 0 ? 0 : (left + words[w - 1].x + words[w - 1].width + begin) / 2;
            const float to = w + 1 == words.size() ? static_cast<float>(page.width) : (end + left + words[w + 1].x) / 2;
            const float middle = top + page.letters / 2;
            if (!letters) {
                pieces.push_back({word.number, -1, from, above, to, below, (begin + end) / 2, middle});
                continue;
            }
            float before = 0;
            for (size_t at = 0; at < word.text.size();) {
                const bool isFirst = at == 0;
                at = nextCharacter(word.text, at);
                const bool isLast = at >= word.text.size();
                const float after = isLast ? word.width : static_cast<float>(book_.width(page.face, std::string_view(word.text).substr(0, at)));
                pieces.push_back({word.number, letter++, isFirst ? from : begin + before, above, isLast ? to : begin + after, below, begin + (before + after) / 2, middle});
                before = after;
            }
        }
    }
    return pieces;
}

Pixels TextArtist::draw(const render::TextSource& source, int canvasHeight) {
    using Part = render::TextSource::Part;
    const timeline::TextStyle& style = source.style;
    const Page page = pageOf(source, canvasHeight);
    if (page.lines.empty()) return {};
    const float size = page.size, letters = page.letters, shadow = page.shadow;
    const int outline = page.outline;
    const FontBook::Face& face = page.face;
    Pixels picture = Pixels::blank(page.width, page.height);
    if (style.box.a > 0 && source.part != Part::Letters) fillBox(picture, 0, 0, static_cast<float>(page.width), static_cast<float>(page.height), size * 0.28f, style.box);
    if (source.part == Part::Box) return picture;

    // Calls `each(word, left, top)` for the words that are seen.
    const auto forEachWord = [&](auto each) {
        for (size_t i = 0; i < page.lines.size(); i++) {
            const float left = page.left(page.lines[i], style.align);
            for (const Word& word : page.lines[i].words) {
                if (source.karaoke == Karaoke::OneByOne && word.number > source.spokenWord) continue;
                if (word.firstCharacter >= source.characters) continue;
                Word seen = word;
                if (source.characters - word.firstCharacter < characterCount(word.text)) {
                    size_t end = 0;
                    for (size_t n = word.firstCharacter; n < source.characters; n++) end = nextCharacter(word.text, end);
                    seen.text.resize(end);
                }
                // The space between lines is half above and half below each.
                each(seen, left + word.x, page.top(i));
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
        const bool spoken = word.number == source.spokenWord && (source.karaoke == Karaoke::Color || source.karaoke == Karaoke::Grow);
        stamp(picture, book_.render(face, word.text, toSdl(spoken ? style.highlight : style.color)).get(), toPixel(left), toPixel(top), nullptr);
    });
    return picture;
}

}  // namespace kortavo::platform
