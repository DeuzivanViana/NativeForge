#include "ui.h"

#include <SDL3_ttf/SDL_ttf.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace ui {

Theme theme;
float dp = 1.0f;

namespace {

constexpr float kPi = 3.14159265f;
constexpr int kFonts = 5;

SDL_Renderer* renderer = nullptr;
TTF_TextEngine* engine = nullptr;
TTF_Font* fonts[kFonts] = {};
Uint64 frame = 0;

// Laying out text is slow, so each text is laid out once and kept while it is on screen.
struct Laid {
    TTF_Text* text;
    Uint64 used;
};
std::map<std::tuple<int, int, std::string>, Laid> cache;

SDL_Texture* contourMap = nullptr;
int contourWidth = 0, contourHeight = 0;
SDL_Color contourColor{};

struct Touch {
    bool down = false, dragging = false, tap = false;
    float x = 0, y = 0, startX = 0, startY = 0;
    float scroll = 0;    // moved since the list last asked
    float velocity = 0;  // pixels per second, for sliding on after the finger left
    Uint64 time = 0;
} touch;

TTF_Font* open(std::initializer_list<const char*> paths, float size) {
    for (const char* path : paths) {
        if (TTF_Font* font = TTF_OpenFont(path, size)) return font;
    }
    return nullptr;
}

TTF_Text* laidOut(Font font, const std::string& text, int width) {
    TTF_Font* face = fonts[static_cast<int>(font)];
    if (face == nullptr || text.empty()) return nullptr;
    auto [entry, added] = cache.try_emplace({static_cast<int>(font), width, text}, Laid{nullptr, frame});
    if (added) {
        entry->second.text = TTF_CreateText(engine, face, text.c_str(), text.size());
        if (entry->second.text != nullptr && width > 0) TTF_SetTextWrapWidth(entry->second.text, width);
    }
    entry->second.used = frame;
    return entry->second.text;
}

void dropCache() {
    for (auto& [key, laid] : cache) TTF_DestroyText(laid.text);
    cache.clear();
}

SDL_FColor real(SDL_Color c) { return {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f}; }

// Fills a convex shape and adds a rim one pixel wide that fades out: smooth edges without multisampling.
void convex(const std::vector<SDL_FPoint>& points, SDL_Color color) {
    const int n = static_cast<int>(points.size());
    if (n < 3 || color.a == 0) return;
    const SDL_FColor inside = real(color);
    SDL_FColor outside = inside;
    outside.a = 0;
    std::vector<SDL_Vertex> vertices;
    std::vector<int> indices;
    for (int i = 0; i < n; i++) {
        const SDL_FPoint a = points[(i + n - 1) % n], p = points[i], b = points[(i + 1) % n];
        // Outward normal of the corner, for points in clockwise order on the screen.
        float nx = (p.y - a.y) + (b.y - p.y), ny = -((p.x - a.x) + (b.x - p.x));
        const float length = std::max(std::hypot(nx, ny), 0.0001f);
        nx /= length;
        ny /= length;
        vertices.push_back({{p.x - nx * 0.5f, p.y - ny * 0.5f}, inside, {0, 0}});
        vertices.push_back({{p.x + nx * 0.5f, p.y + ny * 0.5f}, outside, {0, 0}});
    }
    for (int i = 1; i + 1 < n; i++) indices.insert(indices.end(), {0, i * 2, (i + 1) * 2});
    for (int i = 0; i < n; i++) {
        const int in = i * 2, out = in + 1, nextIn = ((i + 1) % n) * 2, nextOut = nextIn + 1;
        indices.insert(indices.end(), {in, out, nextOut, in, nextOut, nextIn});
    }
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices.data(),
                       static_cast<int>(indices.size()));
}

void arc(std::vector<SDL_FPoint>& points, float x, float y, float radius, float from, float to) {
    const int steps = std::clamp(static_cast<int>(radius * std::fabs(to - from) / 4), 3, 48);
    for (int i = 0; i <= steps; i++) {
        const float angle = from + (to - from) * i / steps;
        points.push_back({x + std::cos(angle) * radius, y + std::sin(angle) * radius});
    }
}

void curve(float x, float y, float radius, float from, float to, float width, SDL_Color color) {
    std::vector<SDL_FPoint> points;
    arc(points, x, y, radius, from, to);
    for (size_t i = 1; i < points.size(); i++) line(points[i - 1].x, points[i - 1].y, points[i].x, points[i].y, width, color);
}

// Smooth random heights: the ground whose height lines the header shows.
float hash(int x, int y) {
    Uint32 n = static_cast<Uint32>(x) * 374761393u + static_cast<Uint32>(y) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return static_cast<float>((n ^ (n >> 16)) & 0xffff) / 65535.0f;
}

float ground(float x, float y) {
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * fx * (fx * (fx * 6 - 15) + 10);
    fy = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
    const float top = hash(ix, iy) + (hash(ix + 1, iy) - hash(ix, iy)) * fx;
    const float bottom = hash(ix, iy + 1) + (hash(ix + 1, iy + 1) - hash(ix, iy + 1)) * fx;
    return top + (bottom - top) * fy;
}

}  // namespace

void setTheme(bool dark) {
    if (dark) {
        theme = {{13, 20, 17, 255},   {24, 34, 29, 255},    {226, 235, 228, 255}, {139, 156, 146, 255},
                 {42, 55, 48, 255},   {11, 43, 34, 255},    {236, 244, 238, 255}, {40, 92, 73, 255},
                 {255, 122, 48, 255}, {29, 12, 2, 255},     {110, 178, 222, 255}, {240, 104, 92, 255}};
    } else {
        theme = {{229, 235, 228, 255}, {255, 255, 255, 255}, {22, 34, 28, 255},    {99, 116, 106, 255},
                 {214, 222, 214, 255}, {16, 58, 45, 255},    {240, 247, 242, 255}, {47, 104, 82, 255},
                 {238, 99, 22, 255},   {255, 255, 255, 255}, {32, 105, 158, 255},  {196, 48, 38, 255}};
    }
}

bool init(SDL_Renderer* target, float density) {
    renderer = target;
    dp = std::max(density, 1.0f);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    engine = TTF_CreateRendererTextEngine(renderer);
    const std::initializer_list<const char*> plain = {"/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSans-Regular.ttf"};
    const std::initializer_list<const char*> strong = {"/system/fonts/Roboto-Medium.ttf", "/system/fonts/Roboto-Bold.ttf",
                                                       "/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSans-Regular.ttf"};
    const std::initializer_list<const char*> mono = {"/system/fonts/DroidSansMono.ttf", "/system/fonts/RobotoMono-Regular.ttf",
                                                     "/system/fonts/Roboto-Regular.ttf"};
    fonts[static_cast<int>(Font::Small)] = open(plain, 13 * dp);
    fonts[static_cast<int>(Font::Body)] = open(plain, 16 * dp);
    fonts[static_cast<int>(Font::Strong)] = open(strong, 14 * dp);
    fonts[static_cast<int>(Font::Title)] = open(strong, 24 * dp);
    fonts[static_cast<int>(Font::Mono)] = open(mono, 12.5f * dp);
    // Emoji and other scripts, which dictated and typed notes may have.
    for (const char* path : {"/system/fonts/NotoColorEmoji.ttf", "/system/fonts/NotoSansCJK-Regular.ttc"}) {
        TTF_Font* extra = TTF_OpenFont(path, 16 * dp);
        TTF_Font* body = fonts[static_cast<int>(Font::Body)];
        if (extra != nullptr && (body == nullptr || !TTF_AddFallbackFont(body, extra))) TTF_CloseFont(extra);
    }
    return engine != nullptr && fonts[static_cast<int>(Font::Body)] != nullptr;
}

void quit() {
    dropCache();
    if (contourMap != nullptr) SDL_DestroyTexture(contourMap);
    contourMap = nullptr;
    for (TTF_Font*& font : fonts) {
        if (font != nullptr) TTF_CloseFont(font);
        font = nullptr;
    }
    if (engine != nullptr) TTF_DestroyRendererTextEngine(engine);
    engine = nullptr;
}

void beginFrame() {
    frame++;
    // Texts that have not been drawn for a while.
    for (auto entry = cache.begin(); entry != cache.end();) {
        if (entry->second.used + 120 < frame) {
            TTF_DestroyText(entry->second.text);
            entry = cache.erase(entry);
        } else {
            ++entry;
        }
    }
}

void handle(const SDL_Event& event) {
    const Uint64 now = SDL_GetTicks();
    switch (event.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:  // SDL also reports the first finger as a mouse
            touch = {};
            touch.down = true;
            touch.x = touch.startX = event.button.x;
            touch.y = touch.startY = event.button.y;
            touch.time = now;
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            if (!touch.down) break;
            if (!touch.dragging && std::hypot(event.motion.x - touch.startX, event.motion.y - touch.startY) > 10 * dp) {
                touch.dragging = true;
            }
            if (touch.dragging) {
                const float step = touch.y - event.motion.y;
                const float seconds = std::max<float>(now - touch.time, 1) / 1000.0f;
                touch.scroll += step;
                touch.velocity = touch.velocity * 0.6f + step / seconds * 0.4f;
            }
            touch.x = event.motion.x;
            touch.y = event.motion.y;
            touch.time = now;
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_UP:
            touch.tap = touch.down && !touch.dragging;
            // A finger that stopped before leaving does not throw the list.
            if (!touch.dragging || now - touch.time > 80) touch.velocity = 0;
            touch.down = false;
            touch.time = now;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            touch.scroll -= event.wheel.y * 60 * dp;
            break;
        default: break;
    }
}

bool tapped(const SDL_FRect& area) {
    const SDL_FPoint point{touch.startX, touch.startY};
    if (!touch.tap || !SDL_PointInRectFloat(&point, &area)) return false;
    touch.tap = false;  // only one thing answers a tap
    return true;
}

bool pressed(const SDL_FRect& area) {
    const SDL_FPoint point{touch.startX, touch.startY};
    return touch.down && !touch.dragging && SDL_PointInRectFloat(&point, &area);
}

bool moving() { return touch.down || std::fabs(touch.velocity) > 20; }

float takeScroll(float limit, float offset) {
    if (!touch.down && std::fabs(touch.velocity) > 20) {
        const Uint64 now = SDL_GetTicks();
        const float seconds = std::min<float>(now - touch.time, 50) / 1000.0f;
        touch.scroll += touch.velocity * seconds;
        touch.velocity *= std::exp(-3.5f * seconds);
        touch.time = now;
    }
    const float wanted = offset + touch.scroll;
    const float next = std::clamp(wanted, 0.0f, std::max(limit, 0.0f));
    if (next != wanted) touch.velocity = 0;
    touch.scroll = 0;
    return next;
}

void endFrame() {
    // A tap that nothing answered, and a drag on a screen without a list, are over.
    touch.tap = false;
    touch.scroll = 0;
}

void rect(const SDL_FRect& area, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &area);
}

void rounded(const SDL_FRect& area, float radius, SDL_Color color) {
    radius = std::min({radius, area.w / 2, area.h / 2});
    std::vector<SDL_FPoint> points;
    const float left = area.x + radius, right = area.x + area.w - radius;
    const float top = area.y + radius, bottom = area.y + area.h - radius;
    arc(points, left, top, radius, kPi, kPi * 1.5f);
    arc(points, right, top, radius, kPi * 1.5f, kPi * 2);
    arc(points, right, bottom, radius, 0, kPi * 0.5f);
    arc(points, left, bottom, radius, kPi * 0.5f, kPi);
    convex(points, color);
}

void circle(float x, float y, float radius, SDL_Color color) { rounded({x - radius, y - radius, radius * 2, radius * 2}, radius, color); }

void line(float x1, float y1, float x2, float y2, float width, SDL_Color color) {
    const float angle = std::atan2(y2 - y1, x2 - x1);
    std::vector<SDL_FPoint> points;
    arc(points, x2, y2, width / 2, angle - kPi / 2, angle + kPi / 2);
    arc(points, x1, y1, width / 2, angle + kPi / 2, angle + kPi * 1.5f);
    convex(points, color);
}

// Icons are drawn on a 24 by 24 grid, so they stay sharp at any size.
void icon(Icon what, float cx, float cy, float size, SDL_Color c) {
    const float u = size / 24, ox = cx - size / 2, oy = cy - size / 2, w = 2 * u;
    auto l = [&](float x1, float y1, float x2, float y2) { line(ox + x1 * u, oy + y1 * u, ox + x2 * u, oy + y2 * u, w, c); };
    auto box = [&](float x, float y, float bw, float bh, float r) { rounded({ox + x * u, oy + y * u, bw * u, bh * u}, r * u, c); };
    auto bend = [&](float x, float y, float r, float from, float to) { curve(ox + x * u, oy + y * u, r * u, from * kPi, to * kPi, w, c); };
    auto shape = [&](std::initializer_list<SDL_FPoint> grid) {
        std::vector<SDL_FPoint> points;
        for (SDL_FPoint p : grid) points.push_back({ox + p.x * u, oy + p.y * u});
        convex(points, c);
    };
    switch (what) {
        case Icon::Pencil:
            l(5, 19, 6, 15), l(6, 15, 16, 5), l(16, 5, 19, 8), l(19, 8, 9, 18), l(9, 18, 5, 19), l(13.5f, 7.5f, 16.5f, 10.5f);
            break;
        case Icon::Microphone:
            box(9, 3, 6, 11, 3), bend(12, 11, 6, 0, 1), l(12, 17, 12, 21), l(9, 21, 15, 21);
            break;
        case Icon::Camera:
            l(4, 8, 8, 8), l(8, 8, 9.5f, 5), l(9.5f, 5, 14.5f, 5), l(14.5f, 5, 16, 8), l(16, 8, 20, 8), l(20, 8, 20, 19), l(20, 19, 4, 19),
                l(4, 19, 4, 8), bend(12, 13, 3.2f, 0, 2);
            break;
        case Icon::Torch:
            shape({{8, 3}, {16, 3}, {16, 7}, {14, 11}, {14, 21}, {10, 21}, {10, 11}, {8, 7}});
            break;
        case Icon::Menu:
            for (float y : {5.0f, 12.0f, 19.0f}) circle(ox + 12 * u, oy + y * u, 1.9f * u, c);
            break;
        case Icon::Back:
            l(19, 12, 5, 12), l(5, 12, 11, 6), l(5, 12, 11, 18);
            break;
        case Icon::Lock:
            box(5, 11, 14, 10, 2), bend(12, 8.5f, 4, 1, 2), l(8, 8.5f, 8, 12), l(16, 8.5f, 16, 12);
            break;
        case Icon::Pin:
            l(8, 4, 16, 4), l(9.5f, 4, 9.5f, 10), l(14.5f, 4, 14.5f, 10), l(9.5f, 10, 7, 14), l(14.5f, 10, 17, 14), l(7, 14, 17, 14),
                l(12, 14, 12, 21);
            break;
        case Icon::Place:
            bend(12, 10, 6, 0.85f, 2.15f), l(6.7f, 12.7f, 12, 21), l(17.3f, 12.7f, 12, 21), circle(ox + 12 * u, oy + 10 * u, 2.2f * u, c);
            break;
        case Icon::Speaker:
            shape({{4, 9}, {8, 9}, {12, 5}, {12, 19}, {8, 15}, {4, 15}});
            bend(12.5f, 12, 4, -0.3f, 0.3f), bend(12.5f, 12, 7.5f, -0.3f, 0.3f);
            break;
        case Icon::Stop: box(6, 6, 12, 12, 2); break;
        case Icon::Copy:
            l(9, 8, 19, 8), l(19, 8, 19, 20), l(19, 20, 9, 20), l(9, 20, 9, 8), l(5, 16, 5, 4), l(5, 4, 15, 4);
            break;
        case Icon::Share:
            l(6.5f, 12, 17, 6), l(6.5f, 12, 17, 18);
            for (SDL_FPoint p : {SDL_FPoint{6.5f, 12}, SDL_FPoint{17, 6}, SDL_FPoint{17, 18}}) circle(ox + p.x * u, oy + p.y * u, 2.8f * u, c);
            break;
        case Icon::Trash:
            l(4.5f, 7, 19.5f, 7), l(9.5f, 7, 9.5f, 4), l(9.5f, 4, 14.5f, 4), l(14.5f, 4, 14.5f, 7), l(6.5f, 7, 7.5f, 20), l(7.5f, 20, 16.5f, 20),
                l(16.5f, 20, 17.5f, 7);
            break;
        case Icon::Battery:
            l(3, 8, 19, 8), l(19, 8, 19, 16), l(19, 16, 3, 16), l(3, 16, 3, 8), l(21.5f, 11, 21.5f, 13);
            break;
    }
}

float lineHeight(Font font) {
    TTF_Font* face = fonts[static_cast<int>(font)];
    return face != nullptr ? static_cast<float>(TTF_GetFontHeight(face)) : 16 * dp;
}

float textWidth(Font font, const std::string& text) {
    int w = 0, h = 0;
    TTF_Text* laid = laidOut(font, text, 0);
    if (laid != nullptr) TTF_GetTextSize(laid, &w, &h);
    return static_cast<float>(w);
}

void text(Font font, const std::string& text, float x, float y, SDL_Color color, Align align) {
    TTF_Text* laid = laidOut(font, text, 0);
    if (laid == nullptr) return;
    if (align == Align::Center) x -= textWidth(font, text) / 2;
    if (align == Align::Right) x -= textWidth(font, text);
    TTF_SetTextColor(laid, color.r, color.g, color.b, color.a);
    TTF_DrawRendererText(laid, std::round(x), std::round(y));
}

float paragraph(Font font, const std::string& text, float x, float y, float width, SDL_Color color) {
    TTF_Text* laid = laidOut(font, text, std::max(static_cast<int>(width), 1));
    if (laid == nullptr) return 0;
    int w = 0, h = 0;
    TTF_GetTextSize(laid, &w, &h);
    if (color.a != 0) {
        TTF_SetTextColor(laid, color.r, color.g, color.b, color.a);
        TTF_DrawRendererText(laid, std::round(x), std::round(y));
    }
    return static_cast<float>(h);
}

void clip(const SDL_FRect* area) {
    if (area == nullptr) {
        SDL_SetRenderClipRect(renderer, nullptr);
        return;
    }
    const SDL_Rect whole{static_cast<int>(area->x), static_cast<int>(area->y), static_cast<int>(area->w), static_cast<int>(area->h)};
    SDL_SetRenderClipRect(renderer, &whole);
}

void contours(const SDL_FRect& area) {
    const int w = static_cast<int>(area.w), h = static_cast<int>(area.h);
    rect(area, theme.header);
    if (w <= 0 || h <= 0) return;
    const SDL_Color color = theme.headerLine;
    if (contourMap == nullptr || w != contourWidth || h != contourHeight || color.g != contourColor.g) {
        if (contourMap != nullptr) SDL_DestroyTexture(contourMap);
        contourMap = nullptr;
        SDL_Surface* map = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
        if (map == nullptr) return;
        // One row of heights at a time; the slope between neighbours keeps every line equally thin.
        const float scale = 1 / (92 * dp), step = 9.0f;
        std::vector<float> above(w + 1), row(w + 1);
        auto fill = [&](std::vector<float>& to, int y) {
            for (int x = 0; x <= w; x++) to[x] = (ground(x * scale + 7, y * scale + 3) + 0.35f * ground(x * scale * 2.3f, y * scale * 2.3f + 40)) * step;
        };
        fill(above, 0);
        for (int y = 0; y < h; y++) {
            fill(row, y + 1);
            auto* pixels = static_cast<Uint8*>(map->pixels) + static_cast<size_t>(y) * map->pitch;
            for (int x = 0; x < w; x++) {
                const float height = above[x];
                const float slope = std::max(std::hypot(above[x + 1] - height, row[x] - height), 0.0001f);
                const float distance = std::fabs(height - std::round(height)) / slope;  // to the nearest line, in pixels
                // Every fifth line is stronger, as on printed maps.
                const bool strong = static_cast<int>(std::round(height)) % 5 == 0;
                const float cover = std::clamp((strong ? 1.1f : 0.6f) * dp * 0.55f + 0.5f - distance, 0.0f, 1.0f);
                pixels[x * 4] = color.r;
                pixels[x * 4 + 1] = color.g;
                pixels[x * 4 + 2] = color.b;
                pixels[x * 4 + 3] = static_cast<Uint8>(cover * (strong ? 255 : 150));
            }
            std::swap(above, row);
        }
        contourMap = SDL_CreateTextureFromSurface(renderer, map);
        SDL_DestroySurface(map);
        contourWidth = w;
        contourHeight = h;
        contourColor = color;
    }
    SDL_RenderTexture(renderer, contourMap, nullptr, &area);
}

SDL_Color fade(SDL_Color color, float alpha) {
    color.a = static_cast<Uint8>(color.a * std::clamp(alpha, 0.0f, 1.0f));
    return color;
}

}  // namespace ui
