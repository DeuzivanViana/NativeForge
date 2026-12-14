// Drawing helpers: fonts from the system, a density-independent unit, touch input with
// fling scrolling, and the few widgets the screens share.
#include "ui.h"

#include <algorithm>
#include <cmath>

Ui ui;

namespace {

// While a scrolling area is clipped, touches outside it do not reach the rows hidden there.
Rectangle clipArea{0, 0, 0, 0};
bool clipping = false;

struct FontSet {
    Font small{}, large{};
    bool custom = false;
};
FontSet sans, bold, mono;
float fontUnit = 0;
std::vector<int> codepoints;

const char* const kSansFiles[] = {
    "/system/fonts/RobotoStatic-Regular.ttf", "/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSans-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "C:/Windows/Fonts/segoeui.ttf", nullptr};
const char* const kBoldFiles[] = {
    "/system/fonts/Roboto-Medium.ttf", "/system/fonts/Roboto-Bold.ttf", "/system/fonts/NotoSans-Bold.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
    "C:/Windows/Fonts/segoeuib.ttf", nullptr};
const char* const kMonoFiles[] = {
    "/system/fonts/DroidSansMono.ttf", "/system/fonts/NotoSansMono-Regular.ttf", "/system/fonts/CutiveMono.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "C:/Windows/Fonts/consola.ttf", nullptr};

// ASCII, Latin-1, Latin Extended-A (device names) and the symbols the screens use.
void buildCodepoints() {
    if (!codepoints.empty()) return;
    for (int c = 32; c < 127; c++) codepoints.push_back(c);
    for (int c = 160; c < 384; c++) codepoints.push_back(c);
    for (int c : {0x2013, 0x2014, 0x2022, 0x2026, 0x2190, 0x2192, 0x2248, 0x2264, 0x2265, 0x03C3, 0x2212}) codepoints.push_back(c);
}

void unload(FontSet& set) {
    if (!set.custom) return;
    UnloadFont(set.small);
    UnloadFont(set.large);
    set.custom = false;
}

std::string load(FontSet& set, const char* const* files, float smallSize, float largeSize) {
    unload(set);
    for (const char* const* path = files; *path != nullptr; path++) {
        if (!FileExists(*path)) continue;
        Font small = LoadFontEx(*path, static_cast<int>(std::lround(smallSize)), codepoints.data(), static_cast<int>(codepoints.size()));
        Font large = LoadFontEx(*path, static_cast<int>(std::lround(largeSize)), codepoints.data(), static_cast<int>(codepoints.size()));
        if (small.texture.id == 0 || large.texture.id == 0) continue;
        SetTextureFilter(small.texture, TEXTURE_FILTER_BILINEAR);
        SetTextureFilter(large.texture, TEXTURE_FILTER_BILINEAR);
        set.small = small;
        set.large = large;
        set.custom = true;
        return GetFileName(*path);
    }
    set.small = set.large = GetFontDefault();
    return "raylib default";
}

void loadFonts() {
    buildCodepoints();
    ui.sansName = load(sans, kSansFiles, U(12), U(24));
    load(bold, kBoldFiles, U(13), U(26));
    if (!bold.custom) bold = FontSet{sans.small, sans.large, false};
    ui.monoName = load(mono, kMonoFiles, U(11), U(16));
    fontUnit = ui.unit;
}

const Font& fontFor(float size, Face face) {
    const FontSet& set = face == Face::Bold ? bold : face == Face::Mono ? mono : sans;
    return size <= set.small.baseSize * 1.15f ? set.small : set.large;
}

float spacingFor(float size, Face face) {
    const FontSet& set = face == Face::Bold ? bold : face == Face::Mono ? mono : sans;
    return set.custom ? 0.0f : size / 10.0f;
}

}  // namespace

// ---------------------------------------------------------------- colours

Color alpha(Color c, float a) {
    c.a = static_cast<unsigned char>(std::clamp(a, 0.0f, 1.0f) * c.a);
    return c;
}

Color mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    auto channel = [t](unsigned char x, unsigned char y) { return static_cast<unsigned char>(x + (y - x) * t); };
    return {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a)};
}

Color rssiColor(float rssi) {
    if (rssi >= -55) return pal::green;
    if (rssi >= -70) return mix(pal::green, pal::accent, (-55 - rssi) / 15);
    if (rssi >= -85) return mix(pal::accent, pal::amber, (-70 - rssi) / 15);
    return mix(pal::amber, pal::red, (-85 - rssi) / 10);
}

// ---------------------------------------------------------------- frame

void uiInit() {
    ui.width = static_cast<float>(GetScreenWidth());
    ui.height = static_cast<float>(GetScreenHeight());
    uiFrame();
}

void uiQuit() {
    unload(sans);
    if (bold.custom) unload(bold);
    unload(mono);
}

void uiFrame() {
    ui.width = static_cast<float>(GetScreenWidth());
    ui.height = static_cast<float>(GetScreenHeight());
    // The short side counts as at most 480 dp: on a tablet the program keeps a phone-like scale.
    const float density = std::max(1.0f, GetWindowScaleDPI().x);
    ui.unit = std::min(std::min(ui.width, ui.height), 480.0f * density) / 360.0f;
    if (std::fabs(ui.unit - fontUnit) > 0.01f) loadFonts();
    ui.dt = std::min(GetFrameTime(), 0.1f);
    ui.time += ui.dt;

    const Vector2 m = GetMousePosition();
    ui.pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    ui.released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    ui.down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    ui.consumed = false;
    if (ui.pressed) {
        ui.pressAt = m;
        ui.dragging = false;
    } else if (ui.down && std::hypot(m.x - ui.pressAt.x, m.y - ui.pressAt.y) > U(8)) {
        ui.dragging = true;
    }
    ui.delta = ui.down && !ui.pressed ? Vector2{m.x - ui.pointer.x, m.y - ui.pointer.y} : Vector2{0, 0};
    ui.pointer = m;
}

// ---------------------------------------------------------------- text

float textWidth(const std::string& text, float size, Face face) {
    return MeasureTextEx(fontFor(size, face), text.c_str(), size, spacingFor(size, face)).x;
}

void drawText(const std::string& text, float x, float y, float size, Color color, Face face) {
    DrawTextEx(fontFor(size, face), text.c_str(), {std::round(x), std::round(y)}, size, spacingFor(size, face), color);
}

void drawTextRight(const std::string& text, float right, float y, float size, Color color, Face face) {
    drawText(text, right - textWidth(text, size, face), y, size, color, face);
}

void drawTextCenter(const std::string& text, float cx, float y, float size, Color color, Face face) {
    drawText(text, cx - textWidth(text, size, face) / 2, y, size, color, face);
}

float drawTextFit(const std::string& text, float x, float y, float size, Color color, float maxWidth, Face face) {
    std::string shown = text;
    if (textWidth(shown, size, face) > maxWidth) {
        const std::string ellipsis = "\u2026";
        while (!shown.empty() && textWidth(shown + ellipsis, size, face) > maxWidth) {
            shown.pop_back();
            while (!shown.empty() && (static_cast<unsigned char>(shown.back()) & 0xC0) == 0x80) shown.pop_back();  // whole UTF-8 characters
            if (!shown.empty() && (static_cast<unsigned char>(shown.back()) & 0xC0) == 0xC0) shown.pop_back();
        }
        shown += ellipsis;
    }
    drawText(shown, x, y, size, color, face);
    return textWidth(shown, size, face);
}

float drawWrapped(const std::string& text, float x, float y, float size, Color color, float maxWidth, Face face, bool draw) {
    const float lineHeight = size * 1.3f;
    float height = 0;
    std::string line;
    auto flush = [&] {
        if (draw) drawText(line, x, y + height, size, color, face);
        height += lineHeight;
        line.clear();
    };
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(' ', start);
        if (end == std::string::npos) end = text.size();
        std::string word = text.substr(start, end - start);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (textWidth(candidate, size, face) <= maxWidth) {
            line = candidate;
        } else {
            if (!line.empty()) flush();
            // A word longer than the line (a URL, a key) is cut anywhere.
            while (textWidth(word, size, face) > maxWidth && word.size() > 1) {
                size_t cut = word.size() - 1;
                while (cut > 1 && textWidth(word.substr(0, cut), size, face) > maxWidth) cut--;
                line = word.substr(0, cut);
                flush();
                word = word.substr(cut);
            }
            line = word;
        }
        start = end + 1;
    }
    if (!line.empty() || height == 0) flush();
    return height;
}

// ---------------------------------------------------------------- shapes

void roundRect(Rectangle r, float radius, Color color) {
    const float shortSide = std::min(r.width, r.height);
    if (shortSide <= 0) return;
    DrawRectangleRounded(r, std::min(1.0f, 2 * radius / shortSide), 10, color);
}

void roundRectLines(Rectangle r, float radius, float thickness, Color color) {
    const float shortSide = std::min(r.width, r.height);
    if (shortSide <= 0) return;
    DrawRectangleRoundedLinesEx(r, std::min(1.0f, 2 * radius / shortSide), 10, thickness, color);
}

void card(Rectangle r) {
    roundRect(r, U(14), pal::surface);
    roundRectLines(r, U(14), std::max(1.0f, U(0.6f)), alpha(pal::line, 0.9f));
}

// Three arcs like a Wi-Fi icon, lit according to the signal; a pulse when a packet just arrived.
void signalArcs(Vector2 c, float radius, float rssi, bool fresh) {
    const Color color = rssiColor(rssi);
    const int lit = rssi >= -60 ? 3 : rssi >= -75 ? 2 : rssi > -127 ? 1 : 0;
    DrawCircleV(c, radius, alpha(color, 0.12f));
    if (fresh) DrawCircleV(c, radius, alpha(color, 0.10f));
    const Vector2 base{c.x, c.y + radius * 0.42f};
    DrawCircleV(base, radius * 0.11f, lit > 0 ? color : alpha(pal::faint, 0.6f));
    for (int i = 1; i <= 2; i++) {
        const float r = radius * (0.30f + 0.28f * i);
        DrawRing(base, r - radius * 0.09f, r, 225, 315, 16, lit > i ? color : alpha(pal::faint, 0.45f));
    }
}

void sparkline(Rectangle a, const std::vector<float>& values, float low, float high, Color color, bool fill) {
    if (values.size() < 2 || high <= low) return;
    const float step = a.width / static_cast<float>(values.size() - 1);
    auto y = [&](float v) { return a.y + a.height - (std::clamp(v, low, high) - low) / (high - low) * a.height; };
    for (size_t i = 1; i < values.size(); i++) {
        const Vector2 p0{a.x + step * (i - 1), y(values[i - 1])};
        const Vector2 p1{a.x + step * i, y(values[i])};
        if (fill) {
            const Color top = alpha(color, 0.22f), bottom = alpha(color, 0.0f);
            DrawTriangle(p0, {p0.x, a.y + a.height}, {p1.x, a.y + a.height}, mix(top, bottom, 0.5f));
            DrawTriangle(p0, {p1.x, a.y + a.height}, p1, mix(top, bottom, 0.5f));
        }
        DrawLineEx(p0, p1, std::max(1.0f, U(1.3f)), color);
    }
}

float pillWidth(const std::string& text, float size) { return textWidth(text, U(size), Face::Bold) + U(12); }

float pill(float x, float y, const std::string& text, Color color, float size) {
    const float w = pillWidth(text, size), h = U(size + 7);
    roundRect({x, y, w, h}, h / 2, alpha(color, 0.14f));
    drawText(text, x + U(6), y + (h - U(size)) / 2 - U(0.5f), U(size), color, Face::Bold);
    return w;
}

// ---------------------------------------------------------------- widgets

bool tapped(Rectangle area) {
    if (!ui.released || ui.dragging || ui.consumed) return false;
    if (!CheckCollisionPointRec(ui.pressAt, area) || !CheckCollisionPointRec(ui.pointer, area)) return false;
    if (clipping && !CheckCollisionPointRec(ui.pressAt, clipArea)) return false;
    ui.consumed = true;
    return true;
}

bool button(Rectangle r, const std::string& label, bool primary, bool enabled) {
    const bool held = enabled && ui.down && !ui.dragging && CheckCollisionPointRec(ui.pressAt, r) && CheckCollisionPointRec(ui.pointer, r);
    Color fill = primary ? pal::accent : pal::raised;
    if (held) fill = primary ? mix(pal::accent, WHITE, 0.15f) : mix(pal::raised, pal::text, 0.08f);
    if (!enabled) fill = alpha(fill, 0.4f);
    roundRect(r, U(10), fill);
    if (!primary) roundRectLines(r, U(10), std::max(1.0f, U(0.6f)), pal::line);
    const float size = U(12.5f);
    drawTextCenter(label, r.x + r.width / 2, r.y + (r.height - size) / 2 - U(0.5f), size,
                   enabled ? (primary ? WHITE : pal::text) : pal::faint, Face::Bold);
    return enabled && tapped(r);
}

bool chip(Rectangle r, const std::string& label, bool active) {
    roundRect(r, r.height / 2, active ? alpha(pal::accent, 0.22f) : pal::surface);
    roundRectLines(r, r.height / 2, std::max(1.0f, U(0.6f)), active ? alpha(pal::accent, 0.8f) : pal::line);
    const float size = U(11);
    drawTextCenter(label, r.x + r.width / 2, r.y + (r.height - size) / 2 - U(0.5f), size, active ? pal::text : pal::dim,
                   active ? Face::Bold : Face::Sans);
    return tapped(r);
}

bool toggle(Rectangle r, const std::string& label, const std::string& detail, bool& value) {
    const float size = U(13);
    drawText(label, r.x, r.y + U(4), size, pal::text);
    if (!detail.empty()) drawTextFit(detail, r.x, r.y + U(22), U(10.5f), pal::dim, r.width - U(60));
    const Rectangle track{r.x + r.width - U(40), r.y + (r.height - U(22)) / 2, U(40), U(22)};
    roundRect(track, track.height / 2, value ? pal::accent : pal::line);
    const float knobX = value ? track.x + track.width - track.height / 2 : track.x + track.height / 2;
    DrawCircleV({knobX, track.y + track.height / 2}, track.height / 2 - U(3), WHITE);
    if (tapped(r)) {
        value = !value;
        return true;
    }
    return false;
}

void checkMark(Vector2 c, float radius, int state) {
    const Color color = state > 0 ? pal::green : state == 0 ? pal::red : pal::faint;
    DrawCircleV(c, radius, alpha(color, 0.16f));
    const float t = std::max(1.0f, radius * 0.22f);
    if (state > 0) {
        DrawLineEx({c.x - radius * 0.45f, c.y + radius * 0.02f}, {c.x - radius * 0.1f, c.y + radius * 0.38f}, t, color);
        DrawLineEx({c.x - radius * 0.1f, c.y + radius * 0.38f}, {c.x + radius * 0.48f, c.y - radius * 0.35f}, t, color);
    } else if (state == 0) {
        DrawLineEx({c.x - radius * 0.38f, c.y - radius * 0.38f}, {c.x + radius * 0.38f, c.y + radius * 0.38f}, t, color);
        DrawLineEx({c.x + radius * 0.38f, c.y - radius * 0.38f}, {c.x - radius * 0.38f, c.y + radius * 0.38f}, t, color);
    } else {
        DrawLineEx({c.x - radius * 0.4f, c.y}, {c.x + radius * 0.4f, c.y}, t, color);
    }
}

void chevron(Vector2 c, float size, bool left, Color color) {
    const float d = left ? 1.0f : -1.0f, t = std::max(1.5f, size * 0.18f);
    DrawLineEx({c.x + d * size * 0.25f, c.y - size * 0.5f}, {c.x - d * size * 0.25f, c.y}, t, color);
    DrawLineEx({c.x - d * size * 0.25f, c.y}, {c.x + d * size * 0.25f, c.y + size * 0.5f}, t, color);
}

// ---------------------------------------------------------------- scrolling

void Scroll::update(Rectangle area) {
    const float limit = std::max(0.0f, content - area.height);
    if (ui.down && ui.dragging && CheckCollisionPointRec(ui.pressAt, area)) {
        offset -= ui.delta.y;
        velocity = -ui.delta.y / std::max(ui.dt, 1e-3f);
    } else {
        offset += velocity * ui.dt;
        velocity *= std::pow(0.03f, ui.dt);  // fling friction
        if (std::fabs(velocity) < 5) velocity = 0;
    }
    if (offset < 0 || offset > limit) velocity = 0;
    offset = std::clamp(offset, 0.0f, limit);
}

void beginClip(Rectangle area) {
    clipArea = area;
    clipping = true;
    BeginScissorMode(static_cast<int>(area.x), static_cast<int>(area.y), static_cast<int>(area.width), static_cast<int>(area.height));
}

void endClip() {
    EndScissorMode();
    clipping = false;
}
