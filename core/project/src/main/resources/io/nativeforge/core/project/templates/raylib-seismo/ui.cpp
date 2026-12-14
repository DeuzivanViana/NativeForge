// Drawing helpers on raylib: the phone's fonts with the symbols a lab needs (µ, °, ², σ),
// text that fits, buttons, chips, touch scrolling with flings, and number formatting.
#include "seismo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace seismo {

Ui ui;

namespace {

Font sansSmall, sansLarge, mono;
bool customFonts = false;
float fontUnit = 0;
bool clipping = false;
Rectangle clipArea{};

const char* const kSans[] = {
    "/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "C:/Windows/Fonts/segoeui.ttf",
};
const char* const kMono[] = {
    "/system/fonts/DroidSansMono.ttf", "/system/fonts/NotoSansMono-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "C:/Windows/Fonts/consola.ttf",
};

// ASCII and the few symbols the screens use; raylib bakes only the code points it is given.
std::vector<int> codepoints() {
    std::vector<int> list;
    for (int c = 32; c < 127; c++) list.push_back(c);
    for (int c : {0xb0, 0xb1, 0xb2, 0xb3, 0xb5, 0xb7, 0xd7, 0x394, 0x3c3, 0x3c9, 0x2013, 0x2026, 0x2191, 0x2193, 0x2212, 0x221a, 0x25b2, 0x25bc, 0x25cf})
        list.push_back(c);
    return list;
}

Font loadFirst(const char* const* paths, size_t count, float size) {
    std::vector<int> points = codepoints();
    for (size_t i = 0; i < count; i++) {
        if (!FileExists(paths[i])) continue;
        Font font = LoadFontEx(paths[i], static_cast<int>(std::lround(size)), points.data(), static_cast<int>(points.size()));
        if (font.texture.id == 0) continue;
        SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
        return font;
    }
    return Font{};
}

void unloadFonts() {
    if (!customFonts) return;
    for (Font* f : {&sansSmall, &sansLarge, &mono})
        if (f->texture.id != 0 && f->texture.id != GetFontDefault().texture.id) UnloadFont(*f);
    customFonts = false;
}

void loadFonts() {
    unloadFonts();
    sansSmall = loadFirst(kSans, std::size(kSans), U(15));
    sansLarge = loadFirst(kSans, std::size(kSans), U(46));
    mono = loadFirst(kMono, std::size(kMono), U(14));
    if (sansSmall.texture.id == 0) sansSmall = GetFontDefault();
    if (sansLarge.texture.id == 0) sansLarge = sansSmall;
    if (mono.texture.id == 0) mono = sansSmall;
    customFonts = true;
    fontUnit = ui.unit;
}

const Font& fontFor(float size, bool monospace) {
    if (monospace) return mono;
    return size <= sansSmall.baseSize * 1.4f ? sansSmall : sansLarge;
}

float spacingFor(const Font& font, float size) { return font.texture.id == GetFontDefault().texture.id ? size / 10 : 0; }

}  // namespace

Color channelColor(int channel) {
    static const Color kColors[kMaxChannels + 1] = {
        {255, 210, 63, 255},   // x: yellow
        {61, 220, 255, 255},   // y: cyan
        {255, 79, 216, 255},   // z: magenta
        {255, 255, 255, 255},  // w
        {255, 150, 60, 255},
        {170, 140, 255, 255},
        {120, 255, 140, 255},  // |v|: green
    };
    return kColors[std::clamp(channel, 0, kMaxChannels)];
}

Color fade(Color c, float alpha) {
    c.a = static_cast<unsigned char>(std::clamp(alpha, 0.0f, 1.0f) * c.a);
    return c;
}

void uiInit() { uiLayout(); }

void uiQuit() { unloadFonts(); }

void uiLayout() {
    ui.width = static_cast<float>(GetScreenWidth());
    ui.height = static_cast<float>(GetScreenHeight());
    // One unit is 1/360 of the short side; a tablet counts as at most 480 dp.
    const float density = std::max(1.0f, GetWindowScaleDPI().x);
    ui.unit = std::max(1.0f, std::min(std::min(ui.width, ui.height), 480.0f * density) / 360.0f);
    if (std::fabs(ui.unit - fontUnit) > 0.01f) loadFonts();
}

void uiInput() {
    if (ui.scripted) return;
    Input& in = ui.in;
    const Vector2 m = GetMousePosition();
    const bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    in.pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    in.released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    in.dy = 0;
    if (in.pressed) {
        in.pressAt = in.pos = m;
        in.dragging = false;
    } else if (down) {
        in.dy = m.y - in.pos.y;
        in.pos = m;
        if (std::hypot(m.x - in.pressAt.x, m.y - in.pressAt.y) > U(9)) in.dragging = true;
    } else if (!in.released) {
        in.pos = m;
    }
    in.down = down;
}

float textWidth(const char* text, float size, bool monospace) {
    const Font& font = fontFor(size, monospace);
    return MeasureTextEx(font, text, size, spacingFor(font, size)).x;
}

void drawText(const char* text, float x, float y, float size, Color color, Align align, bool monospace) {
    const Font& font = fontFor(size, monospace);
    const float spacing = spacingFor(font, size);
    if (align != Align::Left) {
        const float w = MeasureTextEx(font, text, size, spacing).x;
        x -= align == Align::Center ? w / 2 : w;
    }
    DrawTextEx(font, text, {std::round(x), std::round(y)}, size, spacing, color);
}

void drawTextFit(const std::string& text, float x, float y, float size, Color color, float maxWidth, bool monospace) {
    if (textWidth(text.c_str(), size, monospace) <= maxWidth) {
        drawText(text.c_str(), x, y, size, color, Align::Left, monospace);
        return;
    }
    std::string cut = text;
    while (!cut.empty() && textWidth((cut + "...").c_str(), size, monospace) > maxWidth) {
        cut.pop_back();
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xc0) == 0x80) cut.pop_back();  // whole UTF-8 characters
        if (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xc0) == 0xc0) cut.pop_back();
    }
    drawText((cut + "...").c_str(), x, y, size, color, Align::Left, monospace);
}

bool tapped(Rectangle area) {
    const Input& in = ui.in;
    if (!in.released || in.dragging) return false;
    if (clipping && !CheckCollisionPointRec(in.pressAt, clipArea)) return false;
    return CheckCollisionPointRec(in.pressAt, area) && CheckCollisionPointRec(in.pos, area);
}

void panel(Rectangle area, Color color, float radius) {
    const float r = std::min(U(radius) * 2 / std::max(1.0f, std::min(area.width, area.height)), 1.0f);
    DrawRectangleRounded(area, r, 8, color);
}

bool button(Rectangle area, const char* label, Color fill, Color ink, bool enabled) {
    const bool pressed = enabled && ui.in.down && !ui.in.dragging && CheckCollisionPointRec(ui.in.pos, area) && CheckCollisionPointRec(ui.in.pressAt, area);
    panel(area, enabled ? (pressed ? ColorBrightness(fill, -0.25f) : fill) : fade(fill, 0.4f));
    const float size = U(14);
    drawText(label, area.x + area.width / 2, area.y + (area.height - size) / 2, size, enabled ? ink : fade(ink, 0.5f), Align::Center);
    return enabled && tapped(area);
}

bool chip(Rectangle area, const char* label, bool on, Color color) {
    DrawRectangleRounded(area, 1.0f, 8, on ? fade(color, 0.22f) : pal::raised);
    if (on) DrawRectangleRoundedLinesEx(area, 1.0f, 8, std::max(1.0f, U(1)), color);
    const float size = U(12.5f);
    drawText(label, area.x + area.width / 2, area.y + (area.height - size) / 2, size, on ? pal::text : pal::dim, Align::Center);
    return tapped(area);
}

void Scroll::update(Rectangle area) {
    const float dt = GetFrameTime();
    const float limit = std::max(0.0f, content - area.height);
    const Input& in = ui.in;
    if (in.down && in.dragging && CheckCollisionPointRec(in.pressAt, area)) {
        offset -= in.dy;
        velocity = dt > 0 ? -in.dy / dt : 0;
    } else if (!in.down) {
        offset += velocity * dt;
        velocity *= std::pow(0.03f, dt);
        if (std::fabs(velocity) < U(5)) velocity = 0;
    }
    offset = std::clamp(offset, 0.0f, limit);
}

void beginClip(Rectangle area) {
    clipping = true;
    clipArea = area;
    BeginScissorMode(static_cast<int>(area.x), static_cast<int>(area.y), static_cast<int>(area.width), static_cast<int>(area.height));
}

void endClip() {
    EndScissorMode();
    clipping = false;
}

std::string formatValue(double value, int significant) {
    if (!std::isfinite(value)) return "-";
    char buffer[48];
    const double magnitude = std::fabs(value);
    if (magnitude != 0 && (magnitude >= 1e6 || magnitude < 1e-4)) std::snprintf(buffer, sizeof buffer, "%.*e", std::max(1, significant - 2), value);
    else {
        // A fixed number of significant digits, without exponent notation.
        int decimals = magnitude == 0 ? significant - 1 : significant - 1 - static_cast<int>(std::floor(std::log10(magnitude)));
        std::snprintf(buffer, sizeof buffer, "%.*f", std::clamp(decimals, 0, 8), value);
    }
    return buffer;
}

std::string formatCount(uint64_t value) {
    std::string digits = std::to_string(value), out;
    for (size_t i = 0; i < digits.size(); i++) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

}  // namespace seismo
