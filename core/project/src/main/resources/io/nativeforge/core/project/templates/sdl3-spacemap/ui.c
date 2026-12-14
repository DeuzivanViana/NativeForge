/*
 * Drawing helpers: the phone's fonts through SDL_ttf, a cache of laid-out texts (laying out a
 * string is the slow part, so each one is made once and reused while it stays on screen),
 * rectangles with rounded corners, and number formatting.
 */
#include "spacemap.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

float dp = 1.0f;

static SDL_Renderer *renderer;
static TTF_TextEngine *engine;
static TTF_Font *fonts[FONT_COUNT];
static uint64_t frame;

#define CACHE_SIZE 2048

typedef struct {
    uint64_t hash;
    uint64_t last_used;
    TTF_Text *text;
    int font;
} cached_text;

static cached_text cache[CACHE_SIZE];

static TTF_Font *open_first(const char *const *paths, float size)
{
    for (int i = 0; paths[i] != NULL; i++) {
        if (access(paths[i], R_OK) != 0) continue;
        TTF_Font *font = TTF_OpenFont(paths[i], size);
        if (font != NULL) return font;
    }
    return NULL;
}

bool ui_init(SDL_Renderer *r, float density)
{
    renderer = r;
    dp = density < 1.0f ? 1.0f : density;
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    engine = TTF_CreateRendererTextEngine(renderer);
    static const char *const sans[] = {
        "/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "C:/Windows/Fonts/segoeui.ttf", NULL,
    };
    static const char *const bold[] = {
        "/system/fonts/Roboto-Medium.ttf", "/system/fonts/Roboto-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "C:/Windows/Fonts/segoeuib.ttf", NULL,
    };
    static const char *const mono[] = {
        "/system/fonts/DroidSansMono.ttf", "/system/fonts/NotoSansMono-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "C:/Windows/Fonts/consola.ttf", NULL,
    };
    fonts[FONT_SMALL] = open_first(sans, 12 * dp);
    fonts[FONT_BODY] = open_first(sans, 14.5f * dp);
    fonts[FONT_TITLE] = open_first(bold, 19 * dp);
    fonts[FONT_MONO] = open_first(mono, 12.5f * dp);
    if (fonts[FONT_TITLE] == NULL) fonts[FONT_TITLE] = open_first(sans, 19 * dp);
    if (fonts[FONT_MONO] == NULL) fonts[FONT_MONO] = open_first(sans, 12.5f * dp);
    if (engine == NULL || fonts[FONT_BODY] == NULL) {
        SDL_Log("No usable font: %s", SDL_GetError());
        return false;
    }
    return true;
}

void ui_quit(void)
{
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache[i].text != NULL) TTF_DestroyText(cache[i].text);
        cache[i].text = NULL;
    }
    for (int i = 0; i < FONT_COUNT; i++) {
        if (fonts[i] != NULL) TTF_CloseFont(fonts[i]);
        fonts[i] = NULL;
    }
    if (engine != NULL) TTF_DestroyRendererTextEngine(engine);
    engine = NULL;
}

void ui_begin_frame(void) { frame++; }

static uint64_t hash_text(font_id font, const char *text, size_t length)
{
    uint64_t hash = 0xcbf29ce484222325ULL ^ (uint64_t)font;
    for (size_t i = 0; i < length; i++) hash = (hash ^ (unsigned char)text[i]) * 0x100000001b3ULL;
    return hash ? hash : 1;
}

/* The laid-out text for (font, text): found in the cache or made and stored there. */
static TTF_Text *text_for(font_id font, const char *text, size_t length)
{
    if (fonts[font] == NULL || length == 0) return NULL;
    uint64_t hash = hash_text(font, text, length);
    size_t slot = hash % CACHE_SIZE, oldest = slot;
    for (size_t probe = 0; probe < 8; probe++) {
        size_t i = (slot + probe) % CACHE_SIZE;
        if (cache[i].text != NULL && cache[i].hash == hash && cache[i].font == (int)font) {
            cache[i].last_used = frame;
            return cache[i].text;
        }
        if (cache[i].text == NULL || cache[i].last_used < cache[oldest].last_used) oldest = i;
    }
    /* Replace the least recently drawn text of the neighbourhood. */
    if (cache[oldest].text != NULL) TTF_DestroyText(cache[oldest].text);
    cache[oldest].text = TTF_CreateText(engine, fonts[font], text, length);
    cache[oldest].hash = hash;
    cache[oldest].font = (int)font;
    cache[oldest].last_used = frame;
    return cache[oldest].text;
}

float ui_text_width(font_id font, const char *text)
{
    int w = 0, h = 0;
    if (fonts[font] != NULL) TTF_GetStringSize(fonts[font], text, 0, &w, &h);
    return (float)w;
}

float ui_line_height(font_id font) { return fonts[font] != NULL ? (float)TTF_GetFontHeight(fonts[font]) : 16 * dp; }

void ui_text(font_id font, const char *text, float x, float y, SDL_Color color, text_align align, float max_width)
{
    if (text == NULL || text[0] == '\0' || fonts[font] == NULL) return;
    size_t length = strlen(text);
    char shortened[512];
    const char *shown = text;
    if (max_width > 0) {
        int measured = 0;
        size_t fits = 0;
        TTF_MeasureString(fonts[font], text, length, (int)max_width, &measured, &fits);
        if (fits < length) {
            /* Leave room for the ellipsis, then back off to a whole UTF-8 character. */
            float ellipsis = ui_text_width(font, "\xe2\x80\xa6");
            TTF_MeasureString(fonts[font], text, length, (int)(max_width - ellipsis), &measured, &fits);
            while (fits > 0 && ((unsigned char)text[fits] & 0xc0) == 0x80) fits--;
            if (fits + 4 > sizeof shortened) fits = sizeof shortened - 4;
            memcpy(shortened, text, fits);
            memcpy(shortened + fits, "\xe2\x80\xa6", 4);
            shown = shortened;
            length = fits + 3;
        }
    }
    TTF_Text *t = text_for(font, shown, length);
    if (t == NULL) return;
    int w = 0, h = 0;
    TTF_GetTextSize(t, &w, &h);
    if (align == ALIGN_CENTER) x -= (float)w / 2;
    else if (align == ALIGN_RIGHT) x -= (float)w;
    TTF_SetTextColor(t, color.r, color.g, color.b, color.a);
    TTF_DrawRendererText(t, SDL_roundf(x), SDL_roundf(y));
}

void ui_fill(SDL_FRect r, SDL_Color color)
{
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &r);
}

void ui_rounded(SDL_FRect r, float radius, SDL_Color color)
{
    if (radius * 2 > r.h) radius = r.h / 2;
    if (radius * 2 > r.w) radius = r.w / 2;
    if (radius < 1) {
        ui_fill(r, color);
        return;
    }
    /* A rounded box as three rectangles and four quarter discs drawn with scanlines. */
    ui_fill((SDL_FRect){ r.x + radius, r.y, r.w - radius * 2, r.h }, color);
    ui_fill((SDL_FRect){ r.x, r.y + radius, radius, r.h - radius * 2 }, color);
    ui_fill((SDL_FRect){ r.x + r.w - radius, r.y + radius, radius, r.h - radius * 2 }, color);
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    for (float dy = 0; dy < radius; dy += 1) {
        float y = radius - dy - 0.5f;
        float dx = radius - SDL_sqrtf(radius * radius - y * y);
        SDL_FRect lines[4] = {
            { r.x + dx, r.y + dy, radius - dx, 1 },
            { r.x + r.w - radius, r.y + dy, radius - dx, 1 },
            { r.x + dx, r.y + r.h - dy - 1, radius - dx, 1 },
            { r.x + r.w - radius, r.y + r.h - dy - 1, radius - dx, 1 },
        };
        SDL_RenderFillRects(renderer, lines, 4);
    }
}

void ui_outline(SDL_FRect r, float width, SDL_Color color)
{
    ui_fill((SDL_FRect){ r.x, r.y, r.w, width }, color);
    ui_fill((SDL_FRect){ r.x, r.y + r.h - width, r.w, width }, color);
    ui_fill((SDL_FRect){ r.x, r.y + width, width, r.h - width * 2 }, color);
    ui_fill((SDL_FRect){ r.x + r.w - width, r.y + width, width, r.h - width * 2 }, color);
}

bool ui_inside(SDL_FRect r, float x, float y) { return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

void format_size(char *out, size_t size, uint64_t bytes)
{
    static const char *const units[] = { "B", "KB", "MB", "GB", "TB" };
    double value = (double)bytes;
    int unit = 0;
    /* Decimal units, as phones and storage makers count them. */
    while (value >= 1000 && unit < 4) {
        value /= 1000;
        unit++;
    }
    if (unit == 0) snprintf(out, size, "%llu B", (unsigned long long)bytes);
    else snprintf(out, size, value >= 100 ? "%.0f %s" : value >= 10 ? "%.1f %s" : "%.2f %s", value, units[unit]);
}

void format_count(char *out, size_t size, uint64_t value)
{
    char digits[32];
    snprintf(digits, sizeof digits, "%llu", (unsigned long long)value);
    size_t length = strlen(digits), used = 0;
    for (size_t i = 0; i < length && used + 2 < size; i++) {
        if (i > 0 && (length - i) % 3 == 0) out[used++] = ',';
        out[used++] = digits[i];
    }
    out[used] = '\0';
}
