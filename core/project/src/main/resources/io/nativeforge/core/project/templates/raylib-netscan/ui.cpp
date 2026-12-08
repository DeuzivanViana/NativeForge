// Drawing helpers: the layout unit, a monospace system font, touch input, widgets, digital rain,
// and the CRT look.
//
// Each frame is drawn into an off-screen render texture, then copied to the screen through a
// fragment shader that adds scanlines, a soft phosphor glow, colour fringes, grain, a rolling
// bright band, a vignette, flicker and, on events, glitch tearing. The shader only changes
// colours, never positions, so touches still land where things are drawn.
#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstring>

Ui ui;

namespace {

Font smallFont, largeFont;
bool customFont = false;
float fontUnit = 0;
RenderTexture2D target{};
Shader crt{};
int timeLocation = -1, glitchLocation = -1, resolutionLocation = -1, scaleLocation = -1;
bool clipping = false;
Rectangle clipArea{};

#if defined(__ANDROID__) || defined(GRAPHICS_API_OPENGL_ES2)
// OpenGL ES 2 (GLSL ES 1.00), what raylib uses on phones.
const char* const kShaderHeader =
    "#version 100\n"
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "#define VARYING_IN varying\n#define TEXTURE texture2D\n#define FRAGMENT gl_FragColor\n";
#else
// Desktop OpenGL 3.3, for a build of the same code on a computer.
const char* const kShaderHeader =
    "#version 330\n#define VARYING_IN in\n#define TEXTURE texture\nout vec4 fragmentColor;\n#define FRAGMENT fragmentColor\n";
#endif

const char* const kCrtShader = R"(
VARYING_IN vec2 fragTexCoord;
VARYING_IN vec4 fragColor;
uniform sampler2D texture0;
uniform vec2 resolution;
uniform float time;
uniform float glitch;
uniform float scale;

float rand(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }

void main() {
    vec2 uv = fragTexCoord;
    float frame = floor(time * 24.0);
    // Glitch: some horizontal bands slide sideways for a few frames.
    float band = floor(uv.y * 42.0);
    float hit = step(1.0 - glitch * 0.45, rand(vec2(band, frame)));
    uv.x += hit * (rand(vec2(band, frame + 7.0)) - 0.5) * 0.12 * glitch;
    // Colour fringes (red and blue a little apart), stronger while glitching.
    float split = (0.9 + glitch * 9.0) / resolution.x * scale;
    vec3 c;
    c.r = TEXTURE(texture0, uv + vec2(split, 0.0)).r;
    c.g = TEXTURE(texture0, uv).g;
    c.b = TEXTURE(texture0, uv - vec2(split, 0.0)).b;
    // Phosphor glow: neighbours bleed in.
    vec2 px = vec2(1.6 * scale) / resolution;
    vec3 glow = TEXTURE(texture0, uv + vec2(px.x, 0.0)).rgb + TEXTURE(texture0, uv - vec2(px.x, 0.0)).rgb +
                TEXTURE(texture0, uv + vec2(0.0, px.y)).rgb + TEXTURE(texture0, uv - vec2(0.0, px.y)).rgb;
    c += glow * 0.13;
    // Scanlines, one dark line every `scale` pixels (one layout unit).
    float line = sin(fragTexCoord.y * resolution.y * 3.14159 / max(1.5, scale));
    c *= 0.84 + 0.16 * line * line;
    // A soft bright band rolling down the screen.
    float roll = fract(fragTexCoord.y * 0.6 + time * 0.09) - 0.5;
    c += vec3(0.0, 0.05, 0.02) * exp(-roll * roll * 300.0);
    // Grain, vignette, flicker.
    c += (rand(fragTexCoord * resolution + vec2(time, -time)) - 0.5) * 0.055;
    vec2 d = fragTexCoord - 0.5;
    c *= 1.0 - dot(d, d) * 0.85;
    c *= 0.975 + 0.025 * sin(time * 97.0);
    FRAGMENT = vec4(c, 1.0) * fragColor;
}
)";

const char* const kFontFiles[] = {
    "/system/fonts/DroidSansMono.ttf",      // Android
    "/system/fonts/CutiveMono.ttf",
    "/system/fonts/NotoSansMono-Regular.ttf",
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",  // Linux computers
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    "/usr/share/fonts/truetype/ubuntu/UbuntuMono-R.ttf",
};

void loadFonts() {
    if (customFont) {
        UnloadFont(smallFont);
        UnloadFont(largeFont);
    }
    customFont = false;
    for (const char* path : kFontFiles) {
        if (!FileExists(path)) continue;
        smallFont = LoadFontEx(path, static_cast<int>(std::lround(U(13))), nullptr, 0);
        largeFont = LoadFontEx(path, static_cast<int>(std::lround(U(36))), nullptr, 0);
        if (smallFont.texture.id == 0 || largeFont.texture.id == 0) continue;
        SetTextureFilter(smallFont.texture, TEXTURE_FILTER_BILINEAR);
        SetTextureFilter(largeFont.texture, TEXTURE_FILTER_BILINEAR);
        customFont = true;
        ui.fontName = GetFileName(path);
        break;
    }
    if (!customFont) {  // raylib's built-in pixel font: still very terminal
        smallFont = largeFont = GetFontDefault();
        ui.fontName = "raylib default";
    }
    fontUnit = ui.unit;
}

const Font& fontFor(float size) { return size <= smallFont.baseSize * 1.3f ? smallFont : largeFont; }
float spacingFor(float size) { return customFont ? 0.0f : size / 10.0f; }

uint32_t hash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

}  // namespace

Color alpha(Color c, float a) {
    c.a = static_cast<unsigned char>(std::clamp(a, 0.0f, 1.0f) * c.a);
    return c;
}

Color typeColor(DeviceType type) {
    switch (type) {
        case DeviceType::Router:
        case DeviceType::Network: return pal::amber;
        case DeviceType::Phone:
        case DeviceType::Tablet:
        case DeviceType::Wearable: return pal::cyan;
        case DeviceType::Computer:
        case DeviceType::Virtual: return pal::green;
        case DeviceType::Tv:
        case DeviceType::Streamer:
        case DeviceType::Speaker:
        case DeviceType::Console: return pal::magenta;
        case DeviceType::Camera: return pal::red;
        case DeviceType::Printer:
        case DeviceType::Storage: return pal::white;
        case DeviceType::SmartHome: return Color{190, 255, 60, 255};
        default: return pal::grey;
    }
}

// ---------------------------------------------------------------- frame

void uiInit() {
    uiLayout();
    const std::string source = std::string(kShaderHeader) + kCrtShader;
    crt = LoadShaderFromMemory(nullptr, source.c_str());  // nullptr: raylib's default vertex shader
    timeLocation = GetShaderLocation(crt, "time");
    glitchLocation = GetShaderLocation(crt, "glitch");
    resolutionLocation = GetShaderLocation(crt, "resolution");
    scaleLocation = GetShaderLocation(crt, "scale");
}

void uiQuit() {
    if (customFont) {
        UnloadFont(smallFont);
        UnloadFont(largeFont);
    }
    if (target.id != 0) UnloadRenderTexture(target);
    UnloadShader(crt);
}

void uiLayout() {
    ui.width = static_cast<float>(GetScreenWidth());
    ui.height = static_cast<float>(GetScreenHeight());
    // The short side counts as at most 480 dp: on a tablet the program keeps a phone-like scale.
    const float density = std::max(1.0f, GetWindowScaleDPI().x);
    ui.unit = std::min(std::min(ui.width, ui.height), 480.0f * density) / 360.0f;
    if (std::fabs(ui.unit - fontUnit) > 0.01f) loadFonts();
    if (target.id == 0 || target.texture.width != GetScreenWidth() || target.texture.height != GetScreenHeight()) {
        if (target.id != 0) UnloadRenderTexture(target);
        target = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
    }
    const float dt = GetFrameTime();
    ui.time += dt;
    ui.glitch = std::max(0.0f, ui.glitch - dt * 2.2f);
}

void uiInput() {
    const Vector2 m = GetMousePosition();
    ui.pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    ui.released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    const bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    if (ui.pressed) {
        ui.pressAt = ui.pointer = m;
        ui.dragging = false;
        ui.delta = {0, 0};
    } else if (down) {
        ui.delta = {m.x - ui.pointer.x, m.y - ui.pointer.y};
        ui.pointer = m;
        if (std::hypot(m.x - ui.pressAt.x, m.y - ui.pressAt.y) > U(9)) ui.dragging = true;
    } else {
        ui.delta = {0, 0};
        if (!ui.released) ui.pointer = m;
    }
    ui.down = down;
}

void beginFrame() {
    BeginTextureMode(target);
    ClearBackground(pal::bg);
}

void endFrame() {
    EndTextureMode();
    BeginDrawing();
    ClearBackground(BLACK);
    const Rectangle source{0, 0, static_cast<float>(target.texture.width), -static_cast<float>(target.texture.height)};
    if (ui.fx && crt.id != 0) {
        const float time = std::fmod(ui.time, 1000.0f);
        const float resolution[2] = {ui.width, ui.height};
        const float scale = std::max(1.0f, ui.unit);
        SetShaderValue(crt, timeLocation, &time, SHADER_UNIFORM_FLOAT);
        SetShaderValue(crt, glitchLocation, &ui.glitch, SHADER_UNIFORM_FLOAT);
        SetShaderValue(crt, resolutionLocation, resolution, SHADER_UNIFORM_VEC2);
        SetShaderValue(crt, scaleLocation, &scale, SHADER_UNIFORM_FLOAT);
        BeginShaderMode(crt);
        DrawTextureRec(target.texture, source, {0, 0}, WHITE);
        EndShaderMode();
    } else {
        DrawTextureRec(target.texture, source, {0, 0}, WHITE);
    }
    EndDrawing();
}

void glitch(float amount) { ui.glitch = std::min(1.0f, std::max(ui.glitch, amount)); }

// ---------------------------------------------------------------- text

float textWidth(const char* text, float size) { return MeasureTextEx(fontFor(size), text, size, spacingFor(size)).x; }

void drawText(const char* text, float x, float y, float size, Color color) {
    DrawTextEx(fontFor(size), text, {std::round(x), std::round(y)}, size, spacingFor(size), color);
}

void drawTextRight(const char* text, float right, float y, float size, Color color) { drawText(text, right - textWidth(text, size), y, size, color); }

void drawTextCenter(const char* text, float cx, float y, float size, Color color) { drawText(text, cx - textWidth(text, size) / 2, y, size, color); }

float drawTextFit(const std::string& text, float x, float y, float size, Color color, float maxWidth) {
    std::string shown = text;
    if (textWidth(shown.c_str(), size) > maxWidth) {
        while (shown.size() > 1 && textWidth((shown + "..").c_str(), size) > maxWidth) shown.pop_back();
        shown += "..";
    }
    drawText(shown.c_str(), x, y, size, color);
    return textWidth(shown.c_str(), size);
}

void drawGlow(const char* text, float x, float y, float size, Color color) {
    const float o = std::max(1.0f, U(0.8f));
    drawText(text, x - o, y, size, alpha(color, 0.25f));
    drawText(text, x + o, y, size, alpha(color, 0.25f));
    drawText(text, x, y - o, size, alpha(color, 0.18f));
    drawText(text, x, y + o, size, alpha(color, 0.18f));
    drawText(text, x, y, size, color);
}

void drawScramble(const std::string& text, float x, float y, float size, Color color, float progress, float maxWidth) {
    if (progress >= 1) {
        drawTextFit(text, x, y, size, color, maxWidth);
        return;
    }
    static const char glyphs[] = "0123456789ABCDEF#$%&*+=<>/\\|";
    std::string shown = text;
    const size_t settled = static_cast<size_t>(std::max(0.0f, progress) * static_cast<float>(text.size()));
    const uint32_t tick = static_cast<uint32_t>(ui.time * 30);
    for (size_t i = settled; i < shown.size(); i++) {
        if (shown[i] != ' ') shown[i] = glyphs[hash(static_cast<uint32_t>(i) * 977u + tick) % (sizeof glyphs - 1)];
    }
    drawTextFit(shown, x, y, size, color, maxWidth);
}

float drawWrapped(const std::string& text, float x, float y, float size, Color color, float maxWidth, bool draw) {
    float height = 0;
    std::string line;
    size_t start = 0;
    auto flush = [&] {
        if (draw) drawText(line.c_str(), x, y + height, size, color);
        height += size * 1.25f;
        line.clear();
    };
    while (start <= text.size()) {
        size_t end = text.find(' ', start);
        if (end == std::string::npos) end = text.size();
        const std::string word = text.substr(start, end - start);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && textWidth(candidate.c_str(), size) > maxWidth) {
            flush();
            line = word;
        } else {
            line = candidate;
        }
        start = end + 1;
    }
    if (!line.empty()) flush();
    return height;
}

// ---------------------------------------------------------------- widgets

bool tapped(Rectangle area) {
    if (!ui.released || ui.dragging) return false;
    if (clipping && !CheckCollisionPointRec(ui.pressAt, clipArea)) return false;
    return CheckCollisionPointRec(ui.pressAt, area) && CheckCollisionPointRec(ui.pointer, area);
}

bool button(Rectangle area, const char* label, Color color, bool active, bool enabled) {
    const bool held = enabled && ui.down && !ui.dragging && CheckCollisionPointRec(ui.pressAt, area) && CheckCollisionPointRec(ui.pointer, area);
    const Color c = enabled ? color : pal::grey;
    DrawRectangleRec(area, active ? c : alpha(c, held ? 0.45f : 0.08f));
    DrawRectangleLinesEx(area, std::max(1.0f, U(1)), alpha(c, active ? 1.0f : 0.75f));
    brackets(area, c, U(5));
    const float size = std::min(U(13), area.height * 0.42f);
    drawTextCenter(label, area.x + area.width / 2, area.y + (area.height - size) / 2, size, active ? pal::bg : c);
    const bool hit = enabled && tapped(area);
    if (hit) sfx(Sfx::Click);
    return hit;
}

void frame(Rectangle area, Color color, float alphaFill) {
    DrawRectangleRec(area, alpha(pal::panel, alphaFill));
    DrawRectangleLinesEx(area, std::max(1.0f, U(0.8f)), alpha(color, 0.35f));
    brackets(area, color, U(6));
}

void brackets(Rectangle r, Color color, float size) {
    const float t = std::max(1.0f, U(1.5f));
    DrawRectangleRec({r.x, r.y, size, t}, color);
    DrawRectangleRec({r.x, r.y, t, size}, color);
    DrawRectangleRec({r.x + r.width - size, r.y, size, t}, color);
    DrawRectangleRec({r.x + r.width - t, r.y, t, size}, color);
    DrawRectangleRec({r.x, r.y + r.height - t, size, t}, color);
    DrawRectangleRec({r.x, r.y + r.height - size, t, size}, color);
    DrawRectangleRec({r.x + r.width - size, r.y + r.height - t, size, t}, color);
    DrawRectangleRec({r.x + r.width - t, r.y + r.height - size, t, size}, color);
}

void bar(Rectangle area, float value, Color color) {
    DrawRectangleRec(area, alpha(pal::greenDark, 0.6f));
    // Segmented, like an old LED meter.
    const float step = std::max(3.0f, U(4));
    const float filled = area.width * std::clamp(value, 0.0f, 1.0f);
    for (float x = 0; x < filled; x += step) {
        DrawRectangleRec({area.x + x, area.y, std::min(step * 0.7f, filled - x), area.height}, color);
    }
}

void sparkline(Rectangle area, const std::vector<float>& values, float low, float high, Color color, bool fill) {
    DrawRectangleLinesEx(area, 1, alpha(color, 0.15f));
    for (int i = 1; i < 4; i++) DrawLineV({area.x, area.y + area.height * i / 4}, {area.x + area.width, area.y + area.height * i / 4}, alpha(color, 0.07f));
    if (values.size() < 2 || high <= low) return;
    const size_t n = values.size();
    auto point = [&](size_t i) {
        const float v = std::clamp((values[i] - low) / (high - low), 0.0f, 1.0f);
        return Vector2{area.x + area.width * static_cast<float>(i) / static_cast<float>(n - 1), area.y + area.height * (1 - v)};
    };
    for (size_t i = 1; i < n; i++) {
        const Vector2 a = point(i - 1), b = point(i);
        if (fill) DrawRectangleRec({a.x, b.y, std::max(1.0f, b.x - a.x), area.y + area.height - b.y}, alpha(color, 0.12f));
        DrawLineEx(a, b, std::max(1.0f, U(1.2f)), color);
    }
    const Vector2 last = point(n - 1);
    DrawCircleV(last, U(2.2f), color);
}

void sectionTitle(const char* text, float x, float y, float width, Color color) {
    drawText(text, x, y, U(10), color);
    const float w = textWidth(text, U(10));
    DrawRectangleRec({x + w + U(6), y + U(5), std::max(0.0f, width - w - U(6)), std::max(1.0f, U(0.8f))}, alpha(color, 0.35f));
}

void Scroll::update(Rectangle area) {
    const float dt = GetFrameTime();
    const float limit = std::max(0.0f, content - area.height);
    if (ui.down && ui.dragging && CheckCollisionPointRec(ui.pressAt, area)) {
        offset -= ui.delta.y;
        velocity = dt > 0 ? -ui.delta.y / dt : 0;
        follow = false;
    } else if (!ui.down) {
        offset += velocity * dt;
        velocity *= std::pow(0.03f, dt);
        if (std::fabs(velocity) < U(5)) velocity = 0;
    }
    offset = std::clamp(offset, 0.0f, limit);
    if (follow) offset = limit;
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

// ---------------------------------------------------------------- effects

void drawRain(Rectangle area, float intensity) {
    if (intensity <= 0) return;
    const float size = U(11), step = U(13);
    const int columns = static_cast<int>(area.width / step);
    const int tail = 14;
    beginClip(area);
    for (int c = 0; c < columns; c++) {
        const uint32_t h = hash(static_cast<uint32_t>(c) * 7919u + 17u);
        const float speed = U(40 + static_cast<float>(h % 90));
        const float span = area.height + tail * size;
        const float head = std::fmod(ui.time * speed + static_cast<float>(h % 1000) * U(1), span);
        for (int k = 0; k < tail; k++) {
            const float y = area.y + head - static_cast<float>(k) * size;
            if (y < area.y - size || y > area.y + area.height) continue;
            const uint32_t g = hash(h + static_cast<uint32_t>(k) * 131u + static_cast<uint32_t>(ui.time * (6 + h % 5)));
            const char glyph[2] = {"0123456789ABCDEF"[g % 16], 0};
            const float fade = 1.0f - static_cast<float>(k) / tail;
            const Color color = k == 0 ? alpha(pal::white, intensity * 0.8f) : alpha(pal::green, intensity * fade * 0.45f);
            drawText(glyph, area.x + static_cast<float>(c) * step + U(2), y, size, color);
        }
    }
    endClip();
}

void drawScanBand(Rectangle area, Color color) {
    const float h = U(40);
    const float y = area.y + std::fmod(ui.time * U(120), area.height + h) - h;
    beginClip(area);
    DrawRectangleGradientV(static_cast<int>(area.x), static_cast<int>(y), static_cast<int>(area.width), static_cast<int>(h), alpha(color, 0.0f), alpha(color, 0.10f));
    DrawRectangleRec({area.x, y + h - U(1), area.width, std::max(1.0f, U(1))}, alpha(color, 0.35f));
    endClip();
}
