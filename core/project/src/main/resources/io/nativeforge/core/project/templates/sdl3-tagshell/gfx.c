/*
 * Drawing: text, icons, shapes and the terminal effects.
 *
 * Everything is drawn with SDL3's 2D renderer. Text uses SDL's built-in 8x8 debug font at a
 * whole zoom so it stays sharp; icons are 8x8 pixel art defined below as strings. The frame is
 * drawn into a texture first, so it can be shown in shifted slices for a glitch, and covered
 * with scanlines. Sizes are in "units": 1/360 of the short side of the screen, counted as at
 * most 480 dp on a tablet so text and buttons keep a phone-like size there.
 */
#include "tagshell.h"

Gfx g;

/* ---------------------------------------------------------------- icons */

static const char *const icon_art[ICON_COUNT][8] = {
    [ICON_TAG] = {"..#..#..", ".#.##.#.", "#.#..#.#", "#.#..#.#", "#.#..#.#", "#.#..#.#", ".#.##.#.", "..#..#.."},
    [ICON_CHIP] = {"..#.#.#.", ".######.", "##....##", ".#.##.#.", "##.##.##", ".#....#.", ".######.", "..#.#.#."},
    [ICON_KEY] = {"........", ".###....", "#...#...", "#...####", "#...#.##", ".###..#.", "........", "........"},
    [ICON_LOCK] = {"..####..", ".#....#.", ".#....#.", "########", "###..###", "###..###", "####.###", "########"},
    [ICON_UNLOCK] = {"..####..", ".#....#.", "......#.", "########", "###..###", "###..###", "########", "########"},
    [ICON_SIGN] = {"......##", ".....###", "....###.", "...###..", "..###...", ".##.....", "#.#.....", "##......"},
    [ICON_MEMORY] = {".######.", "#......#", ".######.", "#......#", ".######.", "#......#", ".######.", "........"},
    [ICON_FORMAT] = {"########", "#..#..##", "########", "#..#..##", "########", "#..#..##", "########", "........"},
    [ICON_SIZE] = {"........", "..#..#..", ".##..##.", "########", ".##..##.", "..#..#..", "........", "........"},
    [ICON_PEN] = {"......#.", ".....###", "....###.", "...###..", "..###...", ".###....", "##......", "#......."},
    [ICON_EYE] = {"........", "..####..", ".#....#.", "#..##..#", "#..##..#", ".#....#.", "..####..", "........"},
    [ICON_LINK] = {"........", ".##.....", "#..#....", "#..####.", ".####..#", "....#..#", ".....##.", "........"},
    [ICON_TEXT] = {"#######.", "#.....##", "#.###..#", "#......#", "#.####.#", "#......#", "#.###..#", "########"},
    [ICON_PHONE] = {"##......", "###.....", ".##.....", ".##.....", "..##....", "...###.#", "....####", ".....##."},
    [ICON_MAIL] = {"########", "##....##", "#.#..#.#", "#..##..#", "#......#", "#......#", "########", "........"},
    [ICON_SMS] = {".######.", "#......#", "#.#.#.##", "#......#", ".######.", "...#....", "..#.....", "........"},
    [ICON_GEO] = {"..####..", ".#....#.", "#..##..#", "#..##..#", ".#....#.", "..#..#..", "...##...", "........"},
    [ICON_WIFI] = {"........", ".######.", "#......#", "..####..", ".#....#.", "...##...", "...##...", "........"},
    [ICON_CONTACT] = {"...##...", "..####..", "..####..", "...##...", "........", ".######.", "########", "########"},
    [ICON_APP] = {"###.###.", "###.###.", "###.###.", "........", "###.###.", "###.###.", "###.###.", "........"},
    [ICON_IMAGE] = {"########", "#......#", "#.#....#", "#......#", "#...#..#", "#..###.#", "#.######", "########"},
    [ICON_MIME] = {"#####...", "#...##..", "#...###.", "#......#", "#.####.#", "#......#", "#.####.#", "########"},
    [ICON_BLUETOOTH] = {"...#....", "...##...", ".#.#.#..", "..###...", "..###...", ".#.#.#..", "...##...", "...#...."},
    [ICON_RAW] = {".##...#.", "#..#.##.", "#..#..#.", ".##..###", "........", "..#..##.", ".##.#..#", "..#..##."},
    [ICON_TRASH] = {"..####..", "########", ".#....#.", ".#.##.#.", ".#.##.#.", ".#.##.#.", ".#....#.", "..####.."},
    [ICON_COPY] = {"#####...", "#...#...", "#..#####", "#..#...#", "####...#", "...#...#", "...#####", "........"},
    [ICON_SHIELD] = {"########", "#......#", "#.####.#", "#.####.#", ".#.##.#.", ".#....#.", "..#..#..", "...##..."},
    [ICON_TERMINAL] = {"########", "#......#", "#.#....#", "#..#...#", "#.#....#", "#...##.#", "#......#", "########"},
    [ICON_SOUND] = {"...#....", "..##..#.", "####.#..", "####.#.#", "####.#.#", "####.#..", "..##..#.", "...#...."},
    [ICON_MUTE] = {"...#....", "..##....", "####.#.#", "####..#.", "####..#.", "####.#.#", "..##....", "...#...."},
    [ICON_PLUS] = {"...##...", "...##...", "...##...", "########", "########", "...##...", "...##...", "...##..."},
    [ICON_GEAR] = {"...##...", ".#.##.#.", "..####..", "###..###", "###..###", "..####..", ".#.##.#.", "...##..."},
    [ICON_PLAY] = {".#......", ".###....", ".#####..", ".#######", ".#####..", ".###....", ".#......", "........"},
    [ICON_UP] = {"...##...", "..####..", ".######.", "########", "...##...", "...##...", "...##...", "........"},
    [ICON_DOWN] = {"........", "...##...", "...##...", "...##...", "########", ".######.", "..####..", "...##..."},
    [ICON_WARN] = {"...##...", "...##...", "..#..#..", "..#..#..", ".#.##.#.", ".#....#.", "#..##..#", "########"},
    [ICON_CHECK] = {"........", ".......#", "......##", "#....##.", "##..##..", ".####...", "..##....", "........"},
    [ICON_CROSS] = {"#......#", ".#....#.", "..#..#..", "...##...", "...##...", "..#..#..", ".#....#.", "#......#"},
    [ICON_RADAR] = {"..####..", ".#....#.", "#..##..#", "#.#..#.#", "#.#.##.#", "#..##..#", ".#....#.", "..####.."},
    [ICON_GHOST] = {"..####..", ".######.", "##.##.##", "########", "########", "########", "#.##.##.", "#..#..#."},
    [ICON_INFO] = {"..####..", ".#.##.#.", "#......#", "#..##..#", "#..##..#", "#..##..#", ".#....#.", "..####.."},
    [ICON_BOLT] = {"....##..", "...##...", "..##....", ".######.", "....##..", "...##...", "..##....", ".#......"},
    [ICON_CARD] = {"........", "########", "#......#", "########", "#......#", "#.##.#.#", "########", "........"},
};

static SDL_Texture *make_icons(void)
{
    SDL_Surface *surface = SDL_CreateSurface(8 * ICON_COUNT, 8, SDL_PIXELFORMAT_RGBA32);
    if (surface == NULL) return NULL;
    SDL_FillSurfaceRect(surface, NULL, 0);
    for (int i = 0; i < ICON_COUNT; i++) {
        for (int y = 0; y < 8; y++) {
            const char *line = icon_art[i][y];
            for (int x = 0; line && x < 8; x++) {
                if (line[x] != '#') continue;
                SDL_Rect pixel = {i * 8 + x, y, 1, 1};
                SDL_FillSurfaceRect(surface, &pixel, SDL_MapSurfaceRGBA(surface, 255, 255, 255, 255));
            }
        }
    }
    SDL_Texture *texture = SDL_CreateTextureFromSurface(g.renderer, surface);
    SDL_DestroySurface(surface);
    if (texture) SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    return texture;
}

/* Every third row darker: the CRT look, tiled over the screen. */
static SDL_Texture *make_scanlines(void)
{
    SDL_Surface *surface = SDL_CreateSurface(1, 3, SDL_PIXELFORMAT_RGBA32);
    if (surface == NULL) return NULL;
    SDL_FillSurfaceRect(surface, NULL, 0);
    SDL_Rect dark = {0, 2, 1, 1};
    SDL_FillSurfaceRect(surface, &dark, SDL_MapSurfaceRGBA(surface, 0, 0, 0, 90));
    SDL_Texture *texture = SDL_CreateTextureFromSurface(g.renderer, surface);
    SDL_DestroySurface(surface);
    if (texture) {
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    }
    return texture;
}

/* ---------------------------------------------------------------- set-up */

void gfx_layout(void)
{
    int width = 0, height = 0;
    SDL_GetRenderOutputSize(g.renderer, &width, &height);
    g.w = (float)width;
    g.h = (float)height;
    /* The short side counts as at most 480 dp: on a tablet the program keeps a phone-like scale. */
    g.unit = SDL_min((float)SDL_min(width, height), 480.0f * SDL_max(1.0f, SDL_GetWindowDisplayScale(g.window))) / 360.0f;
    int base = SDL_max(1, (int)SDL_roundf(g.unit * 0.92f));
    g.zoom = SDL_clamp(base + g.zoom_offset, 1, 8);
    g.zoom_small = SDL_max(1, g.zoom - 1);
    if (g.unit >= 2.6f && g.zoom_small < 2) g.zoom_small = 2;
    g.safe = (SDL_FRect){0, 0, (float)width, (float)height};
    SDL_Rect safe;
    float density = SDL_GetWindowPixelDensity(g.window);
    if (density > 0 && SDL_GetWindowSafeArea(g.window, &safe)) {
        g.safe = (SDL_FRect){safe.x * density, safe.y * density, safe.w * density, safe.h * density};
    }
    if (g.target) SDL_DestroyTexture(g.target);
    g.target = SDL_CreateTexture(g.renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, width, height);
    if (g.target) SDL_SetTextureScaleMode(g.target, SDL_SCALEMODE_NEAREST);
}

void gfx_init(SDL_Window *window, SDL_Renderer *renderer)
{
    g.window = window;
    g.renderer = renderer;
    g.effects = true;
    g.icons = make_icons();
    g.scanlines = make_scanlines();
    g.now = SDL_GetTicks();
    gfx_layout();
}

void gfx_quit(void)
{
    if (g.target) SDL_DestroyTexture(g.target);
    if (g.icons) SDL_DestroyTexture(g.icons);
    if (g.scanlines) SDL_DestroyTexture(g.scanlines);
}

void glitch(int ms)
{
    if (g.effects) g.glitch_until = SDL_max(g.glitch_until, g.now + (Uint64)ms);
}

void gfx_begin(void)
{
    Uint64 now = SDL_GetTicks();
    g.dt = SDL_min((float)(now - g.now) / 1000.0f, 0.1f);
    g.now = now;
    if (g.target) SDL_SetRenderTarget(g.renderer, g.target);
    SDL_SetRenderDrawBlendMode(g.renderer, SDL_BLENDMODE_BLEND);
    set_color(COL_BG, 255);
    SDL_RenderClear(g.renderer);
}

void gfx_end(void)
{
    SDL_Renderer *r = g.renderer;
    if (g.effects && g.scanlines) {
        SDL_FRect all = {0, 0, g.w, g.h};
        SDL_RenderTextureTiled(r, g.scanlines, NULL, SDL_max(1.0f, SDL_floorf(g.unit * 0.7f)), &all);
    }
    if (g.target == NULL) {
        SDL_RenderPresent(r);
        return;
    }
    SDL_SetRenderTarget(r, NULL);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
    SDL_RenderClear(r);
    /* A random short glitch every few seconds, longer ones when something happens. */
    if (g.effects && SDL_rand(900) == 0) glitch(70 + SDL_rand(90));
    if (g.now < g.glitch_until) {
        int slices = 10 + SDL_rand(8);
        float height = g.h / (float)slices;
        for (int i = 0; i < slices; i++) {
            float shift = SDL_rand(5) == 0 ? (float)(SDL_rand(41) - 20) * g.unit : 0;
            SDL_FRect source = {0, height * (float)i, g.w, height};
            SDL_FRect dest = {shift, height * (float)i, g.w, height};
            SDL_RenderTexture(r, g.target, &source, &dest);
        }
        /* colour split */
        SDL_SetTextureBlendMode(g.target, SDL_BLENDMODE_ADD);
        SDL_SetTextureColorMod(g.target, 160, 0, 40);
        SDL_FRect offset = {3 * g.unit, 0, g.w, g.h};
        SDL_RenderTexture(r, g.target, NULL, &offset);
        SDL_SetTextureColorMod(g.target, 255, 255, 255);
        SDL_SetTextureBlendMode(g.target, SDL_BLENDMODE_BLEND);
    } else {
        SDL_RenderTexture(r, g.target, NULL, NULL);
    }
    /* A faint flicker, like an old monitor. */
    if (g.effects) {
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, 0, 0, 0, (Uint8)SDL_rand(10));
        SDL_RenderFillRect(r, NULL);
    }
    SDL_RenderPresent(r);
}

/* ---------------------------------------------------------------- shapes */

Uint32 ink_color(Uint8 ink)
{
    static const Uint32 colors[INK_COUNT] = {COL_TEXT, COL_DIM, COL_AMBER, COL_WHITE, COL_GREEN, 0xffd75e, COL_RED, COL_CYAN, COL_VIOLET, 0x5fb8a0, 0xff6ad5};
    return ink < INK_COUNT ? colors[ink] : COL_TEXT;
}

void set_color(Uint32 rgb, Uint8 alpha)
{
    SDL_SetRenderDrawColor(g.renderer, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, alpha);
}

void fill_rect(SDL_FRect r, Uint32 rgb, Uint8 alpha)
{
    set_color(rgb, alpha);
    SDL_RenderFillRect(g.renderer, &r);
}

void outline(SDL_FRect r, Uint32 rgb, Uint8 alpha)
{
    set_color(rgb, alpha);
    SDL_RenderRect(g.renderer, &r);
}

/* Corner marks, like a targeting HUD. */
void brackets(SDL_FRect r, float size, Uint32 rgb, Uint8 alpha)
{
    float t = SDL_max(1.0f, SDL_floorf(g.unit * 0.7f));
    SDL_FRect bars[8] = {
        {r.x, r.y, size, t}, {r.x, r.y, t, size},
        {r.x + r.w - size, r.y, size, t}, {r.x + r.w - t, r.y, t, size},
        {r.x, r.y + r.h - t, size, t}, {r.x, r.y + r.h - size, t, size},
        {r.x + r.w - size, r.y + r.h - t, size, t}, {r.x + r.w - t, r.y + r.h - size, t, size},
    };
    set_color(rgb, alpha);
    SDL_RenderFillRects(g.renderer, bars, 8);
}

void draw_line(float x1, float y1, float x2, float y2, Uint32 rgb, Uint8 alpha)
{
    set_color(rgb, alpha);
    SDL_RenderLine(g.renderer, x1, y1, x2, y2);
}

void draw_circle(float cx, float cy, float radius, Uint32 rgb, Uint8 alpha)
{
    SDL_FPoint points[49];
    for (int i = 0; i <= 48; i++) {
        float a = (float)i * 2.0f * SDL_PI_F / 48.0f;
        points[i] = (SDL_FPoint){cx + SDL_cosf(a) * radius, cy + SDL_sinf(a) * radius};
    }
    set_color(rgb, alpha);
    SDL_RenderLines(g.renderer, points, 49);
}

float ease_out(float t)
{
    t = SDL_clamp(t, 0.0f, 1.0f);
    return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
}

/* ---------------------------------------------------------------- text */

float char_w(int zoom) { return 8.0f * (float)zoom; }

int utf8_length(const char *text)
{
    int n = 0;
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) {
        if ((*c & 0xC0) != 0x80) n++;
    }
    return n;
}

float text_width(const char *text, int zoom) { return (float)utf8_length(text) * char_w(zoom); }

/* The clip rectangle, in pixels. SDL scales it with SDL_SetRenderScale(), so text (drawn scaled) needs its own. */
static bool clipping;
static SDL_Rect clip_pixels;

void set_clip(const SDL_Rect *rect)
{
    clipping = rect != NULL;
    if (rect) clip_pixels = *rect;
    SDL_SetRenderClipRect(g.renderer, rect);
}

float draw_text(float x, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text)
{
    float z = (float)zoom;
    set_color(rgb, alpha);
    SDL_SetRenderScale(g.renderer, z, z);
    if (clipping) {
        SDL_Rect scaled = {clip_pixels.x / zoom, clip_pixels.y / zoom, (clip_pixels.w + zoom - 1) / zoom, (clip_pixels.h + zoom - 1) / zoom};
        SDL_SetRenderClipRect(g.renderer, &scaled);
    }
    SDL_RenderDebugText(g.renderer, SDL_floorf(x / z), SDL_floorf(y / z), text);
    SDL_SetRenderScale(g.renderer, 1.0f, 1.0f);
    if (clipping) SDL_SetRenderClipRect(g.renderer, &clip_pixels);
    return text_width(text, zoom);
}

float draw_text_fit(float x, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text, int max_chars)
{
    if (max_chars <= 0) return 0;
    if (utf8_length(text) <= max_chars) return draw_text(x, y, zoom, rgb, alpha, text);
    char cut[512];
    int chars = 0;
    size_t i = 0;
    for (; text[i] && i < sizeof cut - 4; i++) {
        if (((unsigned char)text[i] & 0xC0) != 0x80) {
            if (chars == max_chars - 1) break;
            chars++;
        }
        cut[i] = text[i];
    }
    cut[i] = '~';
    cut[i + 1] = '\0';
    return draw_text(x, y, zoom, rgb, alpha, cut);
}

void draw_text_center(float cx, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text)
{
    draw_text(cx - text_width(text, zoom) / 2, y, zoom, rgb, alpha, text);
}

void draw_scramble(float x, float y, int zoom, Uint32 rgb, const char *text, float progress, int max_chars)
{
    static const char noise[] = "0123456789ABCDEF#$%&@*<>/\\|=+";
    char out[256];
    int n = 0, length = utf8_length(text);
    int settled = (int)(progress * (float)length);
    const unsigned char *c = (const unsigned char *)text;
    Uint32 tick = (Uint32)(g.now / 45);
    for (int i = 0; *c && n < (int)sizeof out - 5 && i < max_chars; i++) {
        int bytes = *c < 0x80 ? 1 : *c < 0xE0 ? 2 : *c < 0xF0 ? 3 : 4;
        if (i < settled || *c == ' ') {
            for (int k = 0; k < bytes && c[k]; k++) out[n++] = (char)c[k];
        } else {
            out[n++] = noise[(tick * 7u + (Uint32)i * 13u) % (sizeof noise - 1)];
        }
        c += bytes;
    }
    out[n] = '\0';
    draw_text(x, y, zoom, rgb, 255, out);
}

void draw_glitch_text(float x, float y, int zoom, Uint32 rgb, const char *text)
{
    bool hit = g.effects && ((g.now / 90) % 37 == 0 || g.now < g.glitch_until);
    if (hit) {
        float d = SDL_max(1.0f, (float)zoom);
        draw_text(x - d, y, zoom, COL_RED, 170, text);
        draw_text(x + d, y + (SDL_rand(3) - 1) * d, zoom, COL_CYAN, 170, text);
    }
    draw_text(x, y, zoom, rgb, 255, text);
}

int draw_wrapped(float x, float y, int zoom, Uint32 rgb, Uint8 alpha, const char *text, int columns, float line_height, bool draw)
{
    char line[512];
    const char *p = text;
    int lines = 0;
    columns = SDL_max(columns, 4);
    while (*p) {
        const char *end = p, *space = NULL;
        int count = 0;
        while (*end && *end != '\n' && count < columns) {
            if (*end == ' ') space = end;
            do end++; while ((*end & 0xC0) == 0x80);
            count++;
        }
        if (*end && *end != '\n' && *end != ' ' && space != NULL && space > p) end = space;
        if (draw) {
            size_t length = SDL_min((size_t)(end - p), sizeof line - 1);
            SDL_memcpy(line, p, length);
            line[length] = '\0';
            draw_text(x, y + (float)lines * line_height, zoom, rgb, alpha, line);
        }
        lines++;
        p = (*end == ' ' || *end == '\n') ? end + 1 : end;
    }
    return SDL_max(lines, 1);
}

void draw_icon(int icon, float x, float y, float size, Uint32 rgb, Uint8 alpha)
{
    if (g.icons == NULL || icon < 0 || icon >= ICON_COUNT) return;
    SDL_FRect source = {(float)icon * 8, 0, 8, 8}, dest = {SDL_floorf(x), SDL_floorf(y), size, size};
    SDL_SetTextureColorMod(g.icons, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb);
    SDL_SetTextureAlphaMod(g.icons, alpha);
    SDL_RenderTexture(g.renderer, g.icons, &source, &dest);
}

/* ---------------------------------------------------------------- effects */

/* Rings going out, a sweeping beam with a fading trail, blips that light up when it passes. */
void draw_radar(float cx, float cy, float radius, Uint32 rgb)
{
    float t = (float)(g.now % 100000) / 1000.0f;
    for (int i = 1; i <= 3; i++) draw_circle(cx, cy, radius * (float)i / 3.0f, rgb, 60);
    draw_line(cx - radius, cy, cx + radius, cy, rgb, 35);
    draw_line(cx, cy - radius, cx, cy + radius, rgb, 35);
    for (int i = 0; i < 3; i++) {
        float phase = SDL_fmodf(t * 0.6f + (float)i / 3.0f, 1.0f);
        draw_circle(cx, cy, radius * phase, rgb, (Uint8)(160 * (1.0f - phase)));
    }
    float angle = t * 2.4f;
    for (int i = 0; i < 24; i++) {
        float a = angle - (float)i * 0.035f;
        draw_line(cx, cy, cx + SDL_cosf(a) * radius, cy + SDL_sinf(a) * radius, rgb, (Uint8)(200 - i * 8));
    }
    for (int i = 0; i < 7; i++) {
        float a = (float)(i * 2654435761u % 628) / 100.0f, d = radius * (0.25f + (float)(i * 40503u % 70) / 100.0f);
        float since = SDL_fmodf(angle - a, 2 * SDL_PI_F);
        if (since < 0) since += 2 * SDL_PI_F;
        Uint8 alpha = (Uint8)(255 * SDL_max(0.0f, 1.0f - since / 2.5f));
        float s = 2.5f * g.unit;
        fill_rect((SDL_FRect){cx + SDL_cosf(a) * d - s / 2, cy + SDL_sinf(a) * d - s / 2, s, s}, rgb, alpha);
    }
}

/* Falling columns of hex digits behind everything, very faint. */
void draw_rain(void)
{
    if (!g.effects) return;
    static float drops[160];
    static Uint8 speeds[160];
    static bool ready = false;
    float cw = char_w(g.zoom_small), step = cw * 1.6f;
    int columns = SDL_min((int)(g.w / step) + 1, 160);
    if (!ready) {
        for (int i = 0; i < 160; i++) {
            drops[i] = (float)SDL_rand(2000) / 1000.0f * g.h;
            speeds[i] = (Uint8)(30 + SDL_rand(70));
        }
        ready = true;
    }
    static const char digits[] = "0123456789ABCDEF";
    char glyph[2] = {0, 0};
    for (int c = 0; c < columns; c++) {
        drops[c] += (float)speeds[c] * g.unit * g.dt;
        if (drops[c] > g.h + 12 * cw) drops[c] = -(float)SDL_rand(400) * g.unit;
        for (int k = 0; k < 10; k++) {
            float y = drops[c] - (float)k * cw * 1.2f;
            if (y < -cw || y > g.h) continue;
            glyph[0] = digits[((Uint32)c * 31u + (Uint32)k * 7u + (Uint32)(g.now / 160)) % 16];
            draw_text((float)c * step, SDL_floorf(y / cw) * cw, g.zoom_small, k == 0 ? COL_GREEN : COL_DIM, (Uint8)(k == 0 ? 60 : 40 - k * 3), glyph);
        }
    }
}

/* The art's pixels scaled into box, all pixels of one colour in one call. */
void draw_art(const Art *art, SDL_FRect box, bool grid)
{
    static SDL_FRect rects[4][ART_MAX * ART_MAX];
    int counts[4] = {0};
    float pw = box.w / (float)art->width, ph = box.h / (float)art->height;
    for (int y = 0; y < art->height; y++) {
        for (int x = 0; x < art->width; x++) {
            int index = art->pixels[y * art->width + x] & 3;
            rects[index][counts[index]++] = (SDL_FRect){box.x + (float)x * pw, box.y + (float)y * ph, SDL_ceilf(pw), SDL_ceilf(ph)};
        }
    }
    for (int i = 0; i < (1 << art->depth); i++) {
        if (counts[i] == 0) continue;
        set_color(art_color(art->palette, art->depth, i), 255);
        SDL_RenderFillRects(g.renderer, rects[i], counts[i]);
    }
    if (grid && pw >= 6) {
        set_color(COL_GREEN, 28);
        for (int x = 1; x < art->width; x++) SDL_RenderLine(g.renderer, box.x + (float)x * pw, box.y, box.x + (float)x * pw, box.y + box.h);
        for (int y = 1; y < art->height; y++) SDL_RenderLine(g.renderer, box.x, box.y + (float)y * ph, box.x + box.w, box.y + (float)y * ph);
    }
}
