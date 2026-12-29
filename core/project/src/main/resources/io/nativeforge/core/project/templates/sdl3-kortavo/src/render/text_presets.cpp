#include "render/catalog.h"
#include "render/find_entry.h"

namespace kortavo::render {
namespace {

using timeline::Karaoke;
using timeline::Motion;
using timeline::TextContent;

constexpr Color kWhite = Color::fromHex(0xFFFFFF), kInk = Color::fromHex(0x121212), kYellow = Color::fromHex(0xFFE14A), kGreen = Color::fromHex(0x5CF08A), kNone{0, 0, 0, 0};

// The size and the text stay as they are.
void base(TextContent& t, Motion& m, std::string_view font, bool bold, Color color, float outline, float shadow) {
    timeline::TextStyle& s = t.style;
    s.font = font;
    s.bold = bold;
    s.italic = s.uppercase = false;
    s.color = color;
    s.outline = outline;
    s.outlineColor = kInk;
    s.shadow = shadow;
    s.box = kNone;
    s.highlight = kYellow;
    t.karaoke = Karaoke::None;
    m = {};
}

constexpr TextPresetEntry kPresets[] = {
    {"plain", "Plain", [](TextContent& t, Motion& m) { base(t, m, "sans", true, kWhite, 0.09f, 0); }},
    {"loud", "Loud", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kWhite, 0.14f, 0.05f);
         t.style.uppercase = true;
         t.karaoke = Karaoke::Grow;
     }},
    {"green", "Green word", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kWhite, 0.12f, 0.04f);
         t.style.highlight = kGreen;
         t.style.uppercase = true;
         t.karaoke = Karaoke::Color;
         m.in = "pop";
         m.inTime = kSecond / 5;
     }},
    {"marker", "Marker", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kWhite, 0.06f, 0);
         t.style.highlight = Color::fromHex(0x7A5BE0);
         t.karaoke = Karaoke::Box;
     }},
    {"word-by-word", "Word by word", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kWhite, 0.1f, 0.05f);
         t.karaoke = Karaoke::OneByOne;
         m.in = "words-pop";
     }},
    {"rise", "Rising words", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kWhite, 0, 0.07f);
         t.karaoke = Karaoke::OneByOne;
         m.in = "words-up";
     }},
    {"card", "Card", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kInk, 0, 0);
         t.style.box = kWhite;
         m.in = "slide-up";
         m.inTime = kSecond / 4;
     }},
    {"cinema", "Cinema", [](TextContent& t, Motion& m) {
         base(t, m, "serif", false, Color::fromHex(0xF3E9D2), 0, 0.05f);
         t.style.italic = true;
         m.in = m.out = "fade";
         m.inTime = m.outTime = kSecond * 3 / 10;
     }},
    {"typed", "Typed", [](TextContent& t, Motion& m) {
         base(t, m, "mono", true, kGreen, 0, 0);
         t.style.box = Color{0, 0, 0, 170};
         m.in = "type";
         m.inTime = kSecond;
     }},
    {"slam", "Slam", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kYellow, 0.14f, 0.08f);
         t.style.uppercase = t.style.italic = true;
         m.in = "words-slam";
     }},
    {"wave", "Wave", [](TextContent& t, Motion& m) {
         base(t, m, "sans", true, kWhite, 0.1f, 0);
         m.in = "letters-pop";
         m.loop = "letters-wave";
     }},
    {"scatter", "Gathering", [](TextContent& t, Motion& m) {
         base(t, m, "serif", true, kWhite, 0, 0.05f);
         m.in = m.out = "letters-gather";
         m.inTime = m.outTime = kSecond * 8 / 10;
     }},
    {"hand", "By hand", [](TextContent& t, Motion& m) {
         base(t, m, "hand", false, kWhite, 0.05f, 0.05f);
         m.in = "letters-up";
     }},
};

}  // namespace

std::span<const TextPresetEntry> textPresets() { return kPresets; }
const TextPresetEntry* findTextPreset(std::string_view id) { return findEntry(textPresets(), id); }

}  // namespace kortavo::render
