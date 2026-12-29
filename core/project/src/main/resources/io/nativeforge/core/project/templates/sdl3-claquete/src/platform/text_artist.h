#pragma once

#include <list>

#include "platform/font_book.h"
#include "render/frame_painter.h"

namespace claquete::platform {

// Titles and captions as pictures: lines, outline, shadow, box, and the word being said.
class TextArtist final : public render::TextPainter {
public:
    std::shared_ptr<const Pixels> paint(const render::TextSource& source, int canvasHeight) override;

private:
    struct Word {
        std::string text;
        int number;  // among all words
        float x = 0, width = 0;
        size_t firstCharacter = 0;
    };
    struct Line {
        std::vector<Word> words;
        float width = 0;
    };
    struct Painted {
        render::TextSource source;
        int canvasHeight;
        std::shared_ptr<const Pixels> pixels;
    };

    std::vector<Line> layOut(const render::TextSource& source, const FontBook::Face& face, float maxWidth);
    Pixels draw(const render::TextSource& source, int canvasHeight);

    FontBook book_;
    std::list<Painted> recent_;  // the last used first
};

}  // namespace claquete::platform
