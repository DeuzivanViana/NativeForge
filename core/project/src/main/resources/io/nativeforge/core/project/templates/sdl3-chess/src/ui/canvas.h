#pragma once

#include <string_view>

#include "chess/piece.h"
#include "ui/geometry.h"
#include "ui/theme.h"

namespace nightfile::ui {

enum class TextStyle { Caption, Body, Strong, Title, Display };

enum class Align { Left, Center, Right };

enum class Icon { Back, TakeBack, Hint, Flip, Previous, Next, Flag, SoundOn, SoundOff, Computer, Person, Trophy, Equal };

/// What the screens draw on. They know no graphics library: the program gives them an SDL canvas and the
/// tests one that only takes notes.
class Canvas {
public:
    virtual ~Canvas() = default;

    virtual void fill(const Rect& rect, Rgba color, float cornerRadius = 0) = 0;
    virtual void disc(Point center, float radius, Rgba color) = 0;
    virtual void ring(Point center, float radius, float thickness, Rgba color) = 0;
    virtual void piece(chess::Piece piece, const Rect& rect, float opacity = 1) = 0;
    virtual void icon(Icon icon, const Rect& rect, Rgba color) = 0;

    /// Draws [text] centred vertically in [rect] and cut off at its end if it does not fit.
    virtual void text(std::string_view text, const Rect& rect, TextStyle style, Rgba color, Align align = Align::Left) = 0;
    virtual float textWidth(std::string_view text, TextStyle style) = 0;

    /// Draws only inside [rect] until the matching popClip().
    virtual void pushClip(const Rect& rect) = 0;
    virtual void popClip() = 0;
};

}  // namespace nightfile::ui
