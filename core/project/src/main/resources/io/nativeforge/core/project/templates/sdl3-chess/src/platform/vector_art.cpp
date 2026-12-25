#include "platform/vector_art.h"

#include <string_view>

namespace nightfile::platform {
namespace {

using chess::PieceKind;
using ui::Icon;

// ---------------------------------------------------------------- pieces, on a 100 x 100 grid

/// The colors of one side: the body, its shaded right half, the outline and the engraved lines.
struct Palette {
    std::string_view body;
    std::string_view shade;
    std::string_view outline;
    std::string_view line;
};

constexpr Palette kWhitePieces{"#fbf7ef", "#e2dccf", "#2b2f3a", "#2b2f3a"};
constexpr Palette kBlackPieces{"#3a3f4d", "#2b2f3b", "#0f1117", "#a9b1c2"};

/// Every piece stands on this foot.
constexpr std::string_view kFoot = R"(
<path class="body" d="M27 80 H73 A5 5 0 0 1 78 85 V88 A3 3 0 0 1 75 91 H25 A3 3 0 0 1 22 88 V85 A5 5 0 0 1 27 80 Z"/>)";

constexpr std::string_view bodyOf(PieceKind kind) {
    switch (kind) {
        case PieceKind::Pawn: return R"(
<path class="body" d="M43 50 H57 C58 63 63 72 70 80 H30 C37 72 42 63 43 50 Z"/>
<path class="body" d="M37 45 H63 A3 3 0 0 1 63 52 H37 A3 3 0 0 1 37 45 Z"/>
<circle class="body" cx="50" cy="32" r="13.5"/>)";
        case PieceKind::Knight: return R"(
<path class="body" d="M31 80 C31 66 41 61 46 52 C40 54 36 54 33 58 C30 62 24 62 21 57 C18 52 20 48 24 43 C29 37 31 30 38 24 L38 13 L48 20 C66 21 77 36 76 58 C76 67 74 74 73 80 Z"/>
<path class="line" d="M57 28 C67 35 69 50 66 68"/>
<circle class="dot" cx="41" cy="33" r="3"/>
<circle class="dot" cx="26" cy="52" r="1.8"/>)";
        case PieceKind::Bishop: return R"(
<path class="body" d="M42 62 H58 C59 70 63 75 69 80 H31 C37 75 41 70 42 62 Z"/>
<path class="body" d="M50 20 C62 30 68 39 67 48 C66 56 60 60 50 60 C40 60 34 56 33 48 C32 39 38 30 50 20 Z"/>
<path class="body" d="M36 58 H64 A3 3 0 0 1 64 65 H36 A3 3 0 0 1 36 58 Z"/>
<circle class="body" cx="50" cy="15" r="5.5"/>
<path class="line" d="M59 32 L49 44"/>)";
        case PieceKind::Rook: return R"(
<path class="body" d="M36 42 H64 L67 80 H33 Z"/>
<path class="body" d="M27 17 A2 2 0 0 1 29 15 H37 V23 H45 V15 H55 V23 H63 V15 H71 A2 2 0 0 1 73 17 V35 L66 43 H34 L27 35 Z"/>
<path class="line" d="M38 35 H62"/>)";
        case PieceKind::Queen: return R"(
<path class="body" d="M31 80 L20 36 L35 52 L38 28 L50 49 L62 28 L65 52 L80 36 L69 80 Z"/>
<circle class="body" cx="19" cy="32" r="5.5"/>
<circle class="body" cx="38" cy="23" r="5.5"/>
<circle class="body" cx="62" cy="23" r="5.5"/>
<circle class="body" cx="81" cy="32" r="5.5"/>
<path class="line" d="M35 69 H65"/>)";
        case PieceKind::King: return R"(
<path class="body" d="M46 8 H54 V14 H60 V22 H54 V30 H46 V22 H40 V14 H46 Z"/>
<path class="body" d="M32 80 C20 68 16 58 20 49 C25 39 39 39 50 50 C61 39 75 39 80 49 C84 58 80 68 68 80 Z"/>
<path class="body" d="M50 28 C57 34 58 42 50 51 C42 42 43 34 50 28 Z"/>
<path class="line" d="M36 70 H64"/>)";
        case PieceKind::None: break;
    }
    return "";
}

// ---------------------------------------------------------------- icons, on a 24 x 24 grid

constexpr std::string_view shapeOf(Icon icon) {
    switch (icon) {
        case Icon::Back: return R"(<path d="M19 12 H5 M11 6 L5 12 L11 18"/>)";
        case Icon::TakeBack: return R"(<path d="M8 5 L4 9 L8 13 M4 9 H14 A5 5 0 0 1 14 19 H9"/>)";
        case Icon::Hint: return R"(<path d="M9 17 C9 14 6 13 6 9 A6 6 0 0 1 18 9 C18 13 15 14 15 17 Z M10 21 H14"/>)";
        case Icon::Flip: return R"(<path d="M8 4 V19 M4 8 L8 4 L12 8 M16 20 V5 M12 16 L16 20 L20 16"/>)";
        case Icon::Previous: return R"(<path d="M15 5 L8 12 L15 19"/>)";
        case Icon::Next: return R"(<path d="M9 5 L16 12 L9 19"/>)";
        case Icon::Flag: return R"(<path d="M6 21 V4 H18 L15 8.5 L18 13 H6"/>)";
        case Icon::SoundOn: return R"(<path d="M4 9 H8 L13 5 V19 L8 15 H4 Z M16.5 9 A4 4 0 0 1 16.5 15 M19 6.5 A8 8 0 0 1 19 17.5"/>)";
        case Icon::SoundOff: return R"(<path d="M4 9 H8 L13 5 V19 L8 15 H4 Z M16.5 9.5 L21 14.5 M21 9.5 L16.5 14.5"/>)";
        case Icon::Computer: return R"(<path d="M7 7 H17 V17 H7 Z M10 3 V7 M14 3 V7 M10 17 V21 M14 17 V21 M3 10 H7 M3 14 H7 M17 10 H21 M17 14 H21"/>)";
        case Icon::Person: return R"(<path d="M12 4 A4 4 0 0 1 12 12 A4 4 0 0 1 12 4 Z M4.5 20 C5 16 8 15 12 15 C16 15 19 16 19.5 20"/>)";
        case Icon::Trophy: return R"(<path d="M8 4 H16 V10 A4 4 0 0 1 8 10 Z M8 5 H4 C4 9 5 11 8 11 M16 5 H20 C20 9 19 11 16 11 M12 14 V18 M8 20 H16"/>)";
        case Icon::Equal: return R"(<path d="M5 9 H19 M5 15 H19"/>)";
    }
    return "";
}

// ----------------------------------------------------------------

void replaceAll(std::string& text, std::string_view what, std::string_view with) {
    for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + with.size())) {
        text.replace(at, what.size(), with);
    }
}

std::string attributes(std::string_view fill, std::string_view stroke, std::string_view width) {
    std::string text;
    text.append("fill=\"").append(fill).append("\" stroke=\"").append(stroke).append("\" stroke-width=\"").append(width);
    return text.append("\" stroke-linejoin=\"round\" stroke-linecap=\"round\"");
}

}  // namespace

std::string svgOf(chess::Piece piece) {
    const Palette& palette = piece.color == chess::Color::White ? kWhitePieces : kBlackPieces;
    std::string svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100" viewBox="0 0 100 100">)";
    // The light comes from the left, across the whole piece.
    svg.append(R"(<defs><linearGradient id="body" gradientUnits="userSpaceOnUse" x1="38" y1="0" x2="74" y2="0"><stop offset="0" stop-color=")")
        .append(palette.body)
        .append(R"("/><stop offset="1" stop-color=")")
        .append(palette.shade)
        .append(R"("/></linearGradient></defs>)");
    svg.append(bodyOf(piece.kind)).append(kFoot).append("</svg>");
    replaceAll(svg, R"(class="body")", attributes("url(#body)", palette.outline, "3.2"));
    replaceAll(svg, R"(class="line")", attributes("none", palette.line, "3"));
    replaceAll(svg, R"(class="dot")", attributes(palette.line, "none", "0"));
    return svg;
}

std::string svgOf(ui::Icon icon) {
    std::string svg = R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24"><g )";
    svg.append(attributes("none", "#ffffff", "1.9")).append(">").append(shapeOf(icon)).append("</g></svg>");
    return svg;
}

}  // namespace nightfile::platform
