/*
 * Screens, gestures and the event loop.
 *
 *   Home      free space, the storage permission and the folders worth scanning
 *   Scanning  live counters while the worker thread walks the tree
 *   Map       the treemap of the current folder and a panel: Contents, Largest, Types, Duplicates
 *
 * Tap a tile to select it, tap it again to open a folder. Back clears the selection, then goes
 * up a folder, then home. Deleting needs the button held down for two seconds.
 *
 * Drawing is immediate: every frame lays out the screen again and records the tappable
 * rectangles, and a tap goes to the last one drawn under the finger. The loop sleeps in
 * SDL_WaitEventTimeout() while nothing moves.
 */
#define _GNU_SOURCE
#include "spacemap.h"

#include <SDL3/SDL_main.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TILES 5000
#define MAX_LARGEST 200
#define MAX_HITS 512
#define HOLD_MS 2000
#define DUPES_MIN_SIZE (1024 * 1024)

typedef enum { SCREEN_HOME, SCREEN_SCANNING, SCREEN_MAP } screen_id;
typedef enum { PANEL_CONTENTS, PANEL_LARGEST, PANEL_TYPES, PANEL_DUPES, PANEL_COUNT } panel_id;

typedef enum {
    ACT_NONE, ACT_PLACE, ACT_LAST_SCAN, ACT_GRANT, ACT_CANCEL_SCAN, ACT_UP, ACT_CRUMB, ACT_RESCAN,
    ACT_PANEL, ACT_ROW, ACT_OPEN, ACT_FIND_DUPES, ACT_STOP_DUPES,
} action;

typedef struct {
    SDL_FRect rect;
    action act;
    int index;
    node *target;
} hit;

static const SDL_Color BG = { 0x0b, 0x0e, 0x13, 255 };
static const SDL_Color SURFACE = { 0x15, 0x1a, 0x22, 255 };
static const SDL_Color RAISED = { 0x1f, 0x26, 0x31, 255 };
static const SDL_Color LINE = { 0x2a, 0x32, 0x3f, 255 };
static const SDL_Color TEXT = { 0xe8, 0xec, 0xf2, 255 };
static const SDL_Color DIM = { 0x8a, 0x95, 0xa6, 255 };
static const SDL_Color ACCENT = { 0x7c, 0xc4, 0xff, 255 };
static const SDL_Color DANGER = { 0xf0, 0x52, 0x52, 255 };

static struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    bool running;
    float width, height, u;     /* u: one layout unit, 1/360 of a phone's short side */
    SDL_FRect safe;
    screen_id screen;

    place places[24];
    int place_count;
    uint64_t disk_total, disk_free;

    scan *job;
    node *tree, *current, *selected;
    tile tiles[MAX_TILES];
    int tile_count;
    SDL_FRect map_area;
    bool relayout;

    panel_id panel;
    SDL_FRect list_area;
    float scroll, scroll_max, fling;
    node *largest[MAX_LARGEST];
    int largest_count;
    uint64_t type_bytes[KIND_COUNT], type_files[KIND_COUNT];
    bool stats_dirty;
    dupes *dupes_job;
    node *dupes_root;

    /* The pointer: a press becomes a tap, a drag of the list, or a hold of the delete button. */
    bool pressed, dragging, holding;
    float press_x, press_y, last_y, velocity;
    Uint64 press_ms, last_move_ms, hold_start;
    SDL_FRect delete_button;
    bool can_delete;

    hit hits[MAX_HITS];
    int hit_count;
    char toast[256];
    Uint64 toast_until, last_back;
} app;

/* ---------------------------------------------------------------- small helpers */

static void toast(const char *format, ...) SDL_PRINTF_VARARG_FUNC(1);
static void toast(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(app.toast, sizeof app.toast, format, args);
    va_end(args);
    app.toast_until = SDL_GetTicks() + 3500;
}

static void add_hit(SDL_FRect rect, action act, int index, node *target)
{
    if (app.hit_count < MAX_HITS) app.hits[app.hit_count++] = (hit){ rect, act, index, target };
}

static SDL_Color mix(SDL_Color a, SDL_Color b, float t)
{
    return (SDL_Color){ (Uint8)(a.r + (b.r - a.r) * t), (Uint8)(a.g + (b.g - a.g) * t), (Uint8)(a.b + (b.b - a.b) * t), 255 };
}

static bool is_light(SDL_Color c) { return c.r * 0.299f + c.g * 0.587f + c.b * 0.114f > 150; }

static const char *display_name(const node *n)
{
    if (n->parent != NULL) return n->name;
    const char *slash = strrchr(n->name, '/');
    return slash != NULL && slash[1] != '\0' ? slash + 1 : n->name;
}

static bool is_inside(const node *n, const node *folder)
{
    for (; n != NULL; n = n->parent)
        if (n == folder) return true;
    return false;
}

static float percent_of(uint64_t part, uint64_t whole) { return whole > 0 ? (float)part * 100.0f / (float)whole : 0.0f; }

/* A rounded button with centred text, registered for taps. */
static void button(SDL_FRect r, const char *label, SDL_Color fill, SDL_Color ink, action act, int index, node *target)
{
    float u = app.u;
    ui_rounded(r, 8 * u, fill);
    ui_text(FONT_BODY, label, r.x + r.w / 2, r.y + (r.h - ui_line_height(FONT_BODY)) / 2, ink, ALIGN_CENTER, r.w - 12 * u);
    add_hit(r, act, index, target);
}

/* ---------------------------------------------------------------- state changes */

static void forget_dupes(void)
{
    dupes_free(app.dupes_job);  /* waits for the worker: it reads the tree */
    app.dupes_job = NULL;
    app.dupes_root = NULL;
}

static void close_tree(void)
{
    forget_dupes();
    node_free(app.tree);
    app.tree = app.current = app.selected = NULL;
    app.tile_count = 0;
}

static void refresh_home(void)
{
    app.place_count = platform_places(app.places, (int)SDL_arraysize(app.places));
    app.disk_total = app.disk_free = 0;
    platform_disk_space(platform_storage_root(), &app.disk_total, &app.disk_free);
}

static void go_home(void)
{
    app.screen = SCREEN_HOME;
    app.scroll = app.fling = 0;
    refresh_home();
}

static void open_folder(node *folder, node *select)
{
    app.current = folder;
    app.selected = select;
    app.scroll = app.fling = 0;
    app.relayout = true;
    app.stats_dirty = true;
}

static void start_scan(const char *path)
{
    close_tree();
    app.job = scan_start(path);
    if (app.job == NULL) {
        toast("Could not start the scan");
        return;
    }
    app.screen = SCREEN_SCANNING;
}

static bool go_back(void)
{
    if (app.screen == SCREEN_SCANNING) {
        scan_cancel(app.job);
        return true;
    }
    if (app.screen != SCREEN_MAP) return false;
    if (app.selected != NULL) app.selected = NULL;
    else if (app.current != NULL && app.current->parent != NULL) open_folder(app.current->parent, app.current);
    else go_home();
    return true;
}

/* The selection opens: a folder becomes the current one, a file shows its folder. */
static void open_selected(void)
{
    node *n = app.selected;
    if (n == NULL) return;
    if (n->folder) open_folder(n, NULL);
    else if (n->parent != NULL && n->parent != app.current) open_folder(n->parent, n);
}

static void select_node(node *n)
{
    if (n == app.selected && n->folder) open_selected();
    else app.selected = n;
}

static void delete_selected(void)
{
    node *victim = app.selected;
    if (victim == NULL || victim == app.tree || victim->parent == NULL) return;
    /* The duplicate finder holds pointers into the tree: stop it before the tree changes. */
    forget_dupes();
    char path[4096], error[256], size[32];
    node_path(victim, path, sizeof path);
    format_size(size, sizeof size, victim->size);
    if (!delete_path(path, error, sizeof error)) {
        toast(victim->folder ? "Stopped deleting %s: %s. Rescan to see what is left." : "Could not delete %s: %s", display_name(victim), error);
        return;
    }
    toast("Deleted %s, %s freed", display_name(victim), size);
    if (is_inside(app.current, victim)) app.current = victim->parent;
    node_detach(victim);
    node_free(victim);
    app.selected = NULL;
    app.relayout = true;
    app.stats_dirty = true;
    platform_disk_space(platform_storage_root(), &app.disk_total, &app.disk_free);
}

/* Largest files and the size of each kind, below the current folder. */
static void add_largest(node *file)
{
    if (app.largest_count == MAX_LARGEST && file->size <= app.largest[MAX_LARGEST - 1]->size) return;
    int at = app.largest_count < MAX_LARGEST ? app.largest_count++ : MAX_LARGEST - 1;
    while (at > 0 && app.largest[at - 1]->size < file->size) {
        app.largest[at] = app.largest[at - 1];
        at--;
    }
    app.largest[at] = file;
}

static void collect_stats(node *n)
{
    if (!n->folder) {
        app.type_bytes[n->kind] += n->size;
        app.type_files[n->kind]++;
        if (n->size > 0) add_largest(n);
        return;
    }
    for (int i = 0; i < n->child_count; i++) collect_stats(n->children[i]);
}

static void update_stats(void)
{
    if (!app.stats_dirty || app.current == NULL) return;
    app.largest_count = 0;
    memset(app.type_bytes, 0, sizeof app.type_bytes);
    memset(app.type_files, 0, sizeof app.type_files);
    collect_stats(app.current);
    app.stats_dirty = false;
}

/* ---------------------------------------------------------------- layout */

static void layout(void)
{
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(app.renderer, &w, &h);
    if ((float)w != app.width || (float)h != app.height) app.relayout = true;
    app.width = (float)w;
    app.height = (float)h;
    float scale = SDL_GetWindowDisplayScale(app.window);
    if (scale < 1) scale = 1;
    float short_side = app.width < app.height ? app.width : app.height;
    float u = SDL_min(short_side, 480 * scale) / 360.0f;
    if (u < 1) u = 1;
    app.safe = (SDL_FRect){ 0, 0, app.width, app.height };
    SDL_Rect area;
    int ww = 0, wh = 0;
    if (SDL_GetWindowSafeArea(app.window, &area) && SDL_GetWindowSize(app.window, &ww, &wh) && ww > 0) {
        float k = app.width / (float)ww;
        app.safe = (SDL_FRect){ area.x * k, area.y * k, area.w * k, area.h * k };
    }
    if (SDL_fabsf(u - app.u) > 0.01f) {
        ui_quit();
        if (!ui_init(app.renderer, u)) SDL_Log("Text will be missing: no font could be opened");
        app.u = u;
        app.relayout = true;
    }
}

static bool landscape(void) { return app.safe.w > app.safe.h * 1.15f; }

/* ---------------------------------------------------------------- home */

static void draw_disk_bar(SDL_FRect r)
{
    float u = app.u;
    ui_rounded(r, 6 * u, RAISED);
    if (app.disk_total == 0) return;
    float used = (float)(app.disk_total - app.disk_free) / (float)app.disk_total;
    ui_rounded((SDL_FRect){ r.x, r.y, SDL_max(r.h, r.w * used), r.h }, 6 * u, ACCENT);
}

static void draw_home(void)
{
    float u = app.u, pad = 16 * u;
    SDL_FRect s = app.safe;
    float x = s.x + pad, w = s.w - pad * 2, y = s.y + 18 * u;
    ui_text(FONT_TITLE, "Spacemap", x, y, TEXT, ALIGN_LEFT, w);
    y += ui_line_height(FONT_TITLE);
    ui_text(FONT_SMALL, "See what fills your storage, and free it", x, y, DIM, ALIGN_LEFT, w);
    y += ui_line_height(FONT_SMALL) + 16 * u;

    /* Free space */
    SDL_FRect card = { x, y, w, 76 * u };
    ui_rounded(card, 12 * u, SURFACE);
    char used[32], total[32], free_text[32], line[128];
    format_size(used, sizeof used, app.disk_total - app.disk_free);
    format_size(total, sizeof total, app.disk_total);
    format_size(free_text, sizeof free_text, app.disk_free);
    ui_text(FONT_BODY, "Storage", x + 14 * u, y + 12 * u, TEXT, ALIGN_LEFT, 0);
    snprintf(line, sizeof line, "%s free", free_text);
    ui_text(FONT_BODY, line, x + w - 14 * u, y + 12 * u, ACCENT, ALIGN_RIGHT, 0);
    draw_disk_bar((SDL_FRect){ x + 14 * u, y + 38 * u, w - 28 * u, 10 * u });
    snprintf(line, sizeof line, "%s used of %s", used, total);
    ui_text(FONT_SMALL, line, x + 14 * u, y + 54 * u, DIM, ALIGN_LEFT, w - 28 * u);
    y += card.h + 12 * u;

    /* The permission */
    storage_access access = platform_access();
    if (access != ACCESS_GRANTED) {
        card = (SDL_FRect){ x, y, w, 96 * u };
        ui_rounded(card, 12 * u, mix(SURFACE, DANGER, 0.12f));
        ui_text(FONT_BODY, "Spacemap needs access to all files", x + 14 * u, y + 12 * u, TEXT, ALIGN_LEFT, w - 28 * u);
        ui_text(FONT_SMALL, access == ACCESS_ASKING ? "Waiting for your answer..." : "Without it, only this app's own folder can be measured.",
                x + 14 * u, y + 34 * u, DIM, ALIGN_LEFT, w - 28 * u);
        button((SDL_FRect){ x + 14 * u, y + 56 * u, 140 * u, 30 * u }, "Allow access", ACCENT, BG, ACT_GRANT, 0, NULL);
        y += card.h + 12 * u;
    }

    if (app.tree != NULL) {
        char size[32], label[600];
        format_size(size, sizeof size, app.tree->size);
        snprintf(label, sizeof label, "Back to the last scan: %s (%s)", display_name(app.tree), size);
        button((SDL_FRect){ x, y, w, 40 * u }, label, RAISED, TEXT, ACT_LAST_SCAN, 0, NULL);
        y += 52 * u;
    }

    ui_text(FONT_SMALL, "SCAN A FOLDER", x, y, DIM, ALIGN_LEFT, 0);
    y += ui_line_height(FONT_SMALL) + 6 * u;
    float row = 54 * u;
    for (int i = 0; i < app.place_count && y + row <= s.y + s.h; i++) {
        SDL_FRect r = { x, y, w, row - 6 * u };
        ui_rounded(r, 10 * u, SURFACE);
        ui_text(FONT_BODY, app.places[i].label, r.x + 14 * u, r.y + 7 * u, TEXT, ALIGN_LEFT, r.w - 28 * u);
        ui_text(FONT_SMALL, app.places[i].path, r.x + 14 * u, r.y + 27 * u, DIM, ALIGN_LEFT, r.w - 28 * u);
        add_hit(r, ACT_PLACE, i, NULL);
        y += row;
    }
}

/* ---------------------------------------------------------------- scanning */

static void draw_scanning(void)
{
    float u = app.u, pad = 20 * u;
    SDL_FRect s = app.safe;
    scan_progress p;
    scan_get_progress(app.job, &p);
    float x = s.x + pad, w = s.w - pad * 2, y = s.y + s.h * 0.22f;
    ui_text(FONT_TITLE, p.cancelled ? "Stopping..." : "Scanning", s.x + s.w / 2, y, TEXT, ALIGN_CENTER, w);
    y += ui_line_height(FONT_TITLE) + 6 * u;
    ui_text(FONT_MONO, p.current, s.x + s.w / 2, y, DIM, ALIGN_CENTER, w);
    y += 40 * u;

    char files[32], folders[32], bytes[32], seconds[32];
    format_count(files, sizeof files, p.files);
    format_count(folders, sizeof folders, p.folders);
    format_size(bytes, sizeof bytes, p.bytes);
    snprintf(seconds, sizeof seconds, "%.1f s", p.seconds);
    const char *values[] = { bytes, files, folders, seconds };
    const char *labels[] = { "measured", "files", "folders", "elapsed" };
    float cell = w / 2;
    for (int i = 0; i < 4; i++) {
        float cx = x + cell * (float)(i % 2) + cell / 2, cy = y + (float)(i / 2) * 64 * u;
        ui_text(FONT_TITLE, values[i], cx, cy, i == 0 ? ACCENT : TEXT, ALIGN_CENTER, cell);
        ui_text(FONT_SMALL, labels[i], cx, cy + ui_line_height(FONT_TITLE), DIM, ALIGN_CENTER, cell);
    }
    y += 150 * u;
    /* An indeterminate bar: the total is unknown until the walk ends. */
    SDL_FRect track = { x, y, w, 4 * u };
    ui_fill(track, RAISED);
    float t = (float)(SDL_GetTicks() % 1400) / 1400.0f;
    float start = track.x + (track.w + track.w * 0.3f) * t - track.w * 0.3f;
    float left = SDL_max(start, track.x), right = SDL_min(start + track.w * 0.3f, track.x + track.w);
    if (right > left) ui_fill((SDL_FRect){ left, track.y, right - left, track.h }, ACCENT);
    y += 30 * u;
    if (!p.cancelled) button((SDL_FRect){ s.x + s.w / 2 - 70 * u, y, 140 * u, 40 * u }, "Cancel", RAISED, TEXT, ACT_CANCEL_SCAN, 0, NULL);
}

static void finish_scan(void)
{
    scan_progress p;
    scan_get_progress(app.job, &p);
    if (!p.done) return;
    node *tree = scan_take_tree(app.job);
    scan_free(app.job);
    app.job = NULL;
    if (p.cancelled) {
        node_free(tree);
        toast("Scan cancelled");
        go_home();
        return;
    }
    app.tree = tree;
    app.screen = SCREEN_MAP;
    app.panel = PANEL_CONTENTS;
    open_folder(tree, NULL);
    char seconds[32];
    snprintf(seconds, sizeof seconds, "%.1f s", p.seconds);
    if (tree->unreadable) toast("This folder could not be opened");
    else if (p.errors > 0) toast("Scanned in %s; %llu items could not be read", seconds, (unsigned long long)p.errors);
    else toast("Scanned in %s", seconds);
}

/* ---------------------------------------------------------------- map */

static void draw_top_bar(SDL_FRect bar)
{
    float u = app.u;
    ui_fill(bar, SURFACE);
    SDL_FRect up = { bar.x + 4 * u, bar.y + 4 * u, 44 * u, bar.h - 8 * u };
    ui_text(FONT_TITLE, "<", up.x + up.w / 2, up.y + (up.h - ui_line_height(FONT_TITLE)) / 2, TEXT, ALIGN_CENTER, 0);
    add_hit(up, ACT_UP, 0, NULL);
    SDL_FRect rescan = { bar.x + bar.w - 82 * u, bar.y + 10 * u, 74 * u, bar.h - 20 * u };
    button(rescan, "Rescan", RAISED, TEXT, ACT_RESCAN, 0, NULL);

    node *c = app.current;
    float x = up.x + up.w + 4 * u, w = rescan.x - x - 8 * u;
    ui_text(FONT_BODY, display_name(c), x, bar.y + 7 * u, TEXT, ALIGN_LEFT, w);
    char size[32], files[32], line[128];
    format_size(size, sizeof size, c->size);
    format_count(files, sizeof files, c->files);
    if (c == app.tree) snprintf(line, sizeof line, "%s in %s files", size, files);
    else snprintf(line, sizeof line, "%s in %s files, %.1f%% of the scan", size, files, percent_of(c->size, app.tree->size));
    ui_text(FONT_SMALL, line, x, bar.y + 7 * u + ui_line_height(FONT_BODY), DIM, ALIGN_LEFT, w);
}

/* Folders above the current one, as chips from the right; each opens its folder. */
static void draw_crumbs(SDL_FRect bar)
{
    float u = app.u;
    ui_fill(bar, BG);
    node *chain[64];
    int depth = 0;
    for (node *n = app.current; n != NULL && depth < 64; n = n->parent) chain[depth++] = n;
    float right = bar.x + bar.w - 8 * u;
    for (int i = 0; i < depth; i++) {
        const char *name = display_name(chain[i]);
        float w = SDL_min(ui_text_width(FONT_SMALL, name) + 18 * u, bar.w * 0.45f);
        if (right - w < bar.x + 8 * u) {
            ui_text(FONT_SMALL, "...", bar.x + 8 * u, bar.y + (bar.h - ui_line_height(FONT_SMALL)) / 2, DIM, ALIGN_LEFT, 0);
            break;
        }
        SDL_FRect chip = { right - w, bar.y + 5 * u, w, bar.h - 10 * u };
        ui_rounded(chip, chip.h / 2, i == 0 ? mix(RAISED, ACCENT, 0.25f) : RAISED);
        ui_text(FONT_SMALL, name, chip.x + chip.w / 2, chip.y + (chip.h - ui_line_height(FONT_SMALL)) / 2, i == 0 ? TEXT : DIM, ALIGN_CENTER, chip.w - 12 * u);
        if (i > 0) add_hit(chip, ACT_CRUMB, 0, chain[i]);
        right = chip.x - 6 * u;
    }
}

static SDL_Color tile_color(const tile *t)
{
    node *n = t->item;
    if (n->unreadable) return mix(SURFACE, DANGER, 0.25f);
    SDL_Color c = kind_color((file_kind)n->kind);
    if (n->folder) c = mix(c, BG, t->nested ? 0.82f : 0.45f);
    return mix(c, BG, SDL_min(0.12f * (float)t->depth, 0.36f));
}

static void draw_map(SDL_FRect area)
{
    float u = app.u;
    ui_fill(area, BG);
    if (app.relayout || area.x != app.map_area.x || area.y != app.map_area.y || area.w != app.map_area.w || area.h != app.map_area.h) {
        app.map_area = area;
        app.tile_count = treemap_layout(app.current, area, 2, 18 * u, 3 * u, app.tiles, MAX_TILES);
        app.relayout = false;
    }
    if (app.current->child_count == 0) {
        const char *why = app.current->unreadable ? "Android does not let apps read this folder" : "This folder is empty";
        ui_text(FONT_BODY, why, area.x + area.w / 2, area.y + area.h / 2 - 10 * u, DIM, ALIGN_CENTER, area.w - 20 * u);
        return;
    }
    const tile *marked = NULL;
    for (int i = 0; i < app.tile_count; i++) {
        const tile *t = &app.tiles[i];
        SDL_FRect r = t->rect;
        r.w -= 1;
        r.h -= 1;
        if (r.w < 1 || r.h < 1) continue;
        SDL_Color fill = tile_color(t);
        ui_fill(r, fill);
        if (app.selected != NULL && is_inside(app.selected, t->item)) marked = t;
        /* Labels where they fit: a folder's in its header strip, a file's in its corner. */
        char size[32];
        format_size(size, sizeof size, t->item->size);
        SDL_Color ink = t->nested ? TEXT : is_light(fill) ? (SDL_Color){ 0x10, 0x14, 0x1a, 255 } : TEXT;
        float line = ui_line_height(FONT_SMALL);
        if (t->nested) {
            SDL_FRect header = { r.x, r.y, r.w, 18 * u - 1 };
            ui_fill(header, mix(kind_color((file_kind)t->item->kind), BG, 0.55f));
            if (r.w > 30 * u) {
                float size_w = ui_text_width(FONT_SMALL, size) + 8 * u;
                bool room = r.w > size_w + 60 * u;
                ui_text(FONT_SMALL, display_name(t->item), r.x + 5 * u, r.y + (18 * u - line) / 2, TEXT, ALIGN_LEFT, r.w - 10 * u - (room ? size_w : 0));
                if (room) ui_text(FONT_SMALL, size, r.x + r.w - 5 * u, r.y + (18 * u - line) / 2, DIM, ALIGN_RIGHT, 0);
            }
        } else if (r.w > 34 * u && r.h > line + 4 * u) {
            ui_text(FONT_SMALL, display_name(t->item), r.x + 4 * u, r.y + 3 * u, ink, ALIGN_LEFT, r.w - 8 * u);
            if (r.h > line * 2 + 6 * u) ui_text(FONT_SMALL, size, r.x + 4 * u, r.y + 3 * u + line, mix(ink, fill, 0.35f), ALIGN_LEFT, r.w - 8 * u);
        }
    }
    if (marked != NULL) {
        ui_outline(marked->rect, 3 * u, TEXT);
        ui_outline((SDL_FRect){ marked->rect.x + 3 * u, marked->rect.y + 3 * u, marked->rect.w - 6 * u, marked->rect.h - 6 * u }, 1 * u, BG);
    }
}

/* What is selected, with Open and the hold-to-delete button. */
static void draw_selection(SDL_FRect bar)
{
    float u = app.u;
    ui_fill(bar, SURFACE);
    ui_fill((SDL_FRect){ bar.x, bar.y, bar.w, 1 }, LINE);
    app.can_delete = false;
    node *n = app.selected;
    float x = bar.x + 14 * u;
    char size[32], files[32], line[256];
    if (n == NULL) {
        ui_text(FONT_BODY, "Tap a tile to see what it is", x, bar.y + 10 * u, TEXT, ALIGN_LEFT, bar.w - 28 * u);
        ui_text(FONT_SMALL, "Tap it again to open a folder. Back goes up.", x, bar.y + 10 * u + ui_line_height(FONT_BODY), DIM, ALIGN_LEFT, bar.w - 28 * u);
        return;
    }
    float buttons = 190 * u;
    float w = bar.w - 28 * u - buttons;
    SDL_FRect swatch = { x, bar.y + 14 * u, 10 * u, 10 * u };
    ui_rounded(swatch, 3 * u, kind_color((file_kind)n->kind));
    ui_text(FONT_BODY, display_name(n), x + 16 * u, bar.y + 8 * u, TEXT, ALIGN_LEFT, w - 16 * u);
    format_size(size, sizeof size, n->size);
    if (n->folder) {
        format_count(files, sizeof files, n->files);
        snprintf(line, sizeof line, "%s, %.1f%% here, %s files%s", size, percent_of(n->size, app.current->size), files, n->unreadable ? ", not readable" : "");
    } else {
        char date[32] = "";
        struct tm when;
        time_t modified = n->modified;
        if (localtime_r(&modified, &when) != NULL) strftime(date, sizeof date, "%Y-%m-%d", &when);
        snprintf(line, sizeof line, "%s, %.1f%% here, %s, %s", size, percent_of(n->size, app.current->size), kind_name((file_kind)n->kind), date);
    }
    ui_text(FONT_SMALL, line, x, bar.y + 10 * u + ui_line_height(FONT_BODY), DIM, ALIGN_LEFT, w);

    float bx = bar.x + bar.w - buttons - 6 * u, bh = bar.h - 20 * u;
    bool openable = n->folder || n->parent != app.current;
    if (openable) button((SDL_FRect){ bx, bar.y + 10 * u, 80 * u, bh }, n->folder ? "Open" : "Show", RAISED, TEXT, ACT_OPEN, 0, NULL);
    SDL_FRect del = { bx + 86 * u, bar.y + 10 * u, buttons - 86 * u, bh };
    app.delete_button = del;
    app.can_delete = n != app.tree && n->parent != NULL;
    if (!app.can_delete) return;
    ui_rounded(del, 8 * u, mix(SURFACE, DANGER, 0.25f));
    if (app.holding) {
        float t = SDL_min((float)(SDL_GetTicks() - app.hold_start) / HOLD_MS, 1.0f);
        ui_rounded((SDL_FRect){ del.x, del.y, SDL_max(del.w * t, 16 * u), del.h }, 8 * u, DANGER);
    }
    ui_text(FONT_SMALL, app.holding ? "Keep holding" : "Hold to delete", del.x + del.w / 2, del.y + (del.h - ui_line_height(FONT_SMALL)) / 2, TEXT, ALIGN_CENTER, del.w - 8 * u);
}

static void draw_tabs(SDL_FRect bar)
{
    static const char *const names[PANEL_COUNT] = { "Contents", "Largest", "Types", "Duplicates" };
    float u = app.u, w = bar.w / PANEL_COUNT;
    ui_fill(bar, SURFACE);
    for (int i = 0; i < PANEL_COUNT; i++) {
        SDL_FRect r = { bar.x + w * (float)i, bar.y, w, bar.h };
        bool on = app.panel == (panel_id)i;
        ui_text(FONT_SMALL, names[i], r.x + w / 2, r.y + (r.h - ui_line_height(FONT_SMALL)) / 2, on ? TEXT : DIM, ALIGN_CENTER, w - 4 * u);
        if (on) ui_fill((SDL_FRect){ r.x + 12 * u, r.y + r.h - 3 * u, r.w - 24 * u, 3 * u }, ACCENT);
        add_hit(r, ACT_PANEL, i, NULL);
    }
    ui_fill((SDL_FRect){ bar.x, bar.y + bar.h - 1, bar.w, 1 }, LINE);
}

/* One list row for a file or folder: swatch, name, detail, size and a bar of its share. */
static void draw_node_row(SDL_FRect r, node *n, const char *detail, uint64_t whole)
{
    float u = app.u;
    bool on = n == app.selected;
    if (on) ui_fill(r, mix(BG, ACCENT, 0.14f));
    float x = r.x + 14 * u;
    ui_rounded((SDL_FRect){ x, r.y + 13 * u, 10 * u, 10 * u }, 3 * u, n->unreadable ? DANGER : kind_color((file_kind)n->kind));
    char size[32];
    format_size(size, sizeof size, n->size);
    float size_w = ui_text_width(FONT_BODY, size) + 14 * u;
    char name[300];
    snprintf(name, sizeof name, "%s%s", display_name(n), n->folder ? "/" : "");
    ui_text(FONT_BODY, name, x + 18 * u, r.y + 6 * u, TEXT, ALIGN_LEFT, r.w - 46 * u - size_w);
    ui_text(FONT_BODY, size, r.x + r.w - 14 * u, r.y + 6 * u, on ? TEXT : DIM, ALIGN_RIGHT, 0);
    if (detail != NULL) ui_text(FONT_SMALL, detail, x + 18 * u, r.y + 8 * u + ui_line_height(FONT_BODY), DIM, ALIGN_LEFT, r.w - 46 * u);
    float share = whole > 0 ? (float)n->size / (float)whole : 0;
    SDL_FRect track = { x + 18 * u, r.y + r.h - 6 * u, r.w - 46 * u, 2 * u };
    ui_fill(track, RAISED);
    if (share > 0) ui_fill((SDL_FRect){ track.x, track.y, SDL_max(track.w * share, 2 * u), track.h }, kind_color((file_kind)n->kind));
    ui_fill((SDL_FRect){ r.x, r.y + r.h - 1, r.w, 1 }, LINE);
}

/* Rows are drawn only where they show; a row that shows is also tappable. */
static bool row_visible(SDL_FRect r) { return r.y + r.h > app.list_area.y && r.y < app.list_area.y + app.list_area.h; }

static float draw_contents(float y)
{
    float u = app.u, row = 46 * u;
    SDL_FRect a = app.list_area;
    node *c = app.current;
    for (int i = 0; i < c->child_count; i++, y += row) {
        SDL_FRect r = { a.x, y, a.w, row };
        if (!row_visible(r)) continue;
        node *n = c->children[i];
        char detail[96] = "", files[32];
        if (n->folder) {
            format_count(files, sizeof files, n->files);
            snprintf(detail, sizeof detail, "%.1f%%, %s files", percent_of(n->size, c->size), files);
        } else {
            snprintf(detail, sizeof detail, "%.1f%%", percent_of(n->size, c->size));
        }
        draw_node_row(r, n, NULL, c->size);
        ui_text(FONT_SMALL, detail, r.x + r.w - 14 * u, r.y + 8 * u + ui_line_height(FONT_BODY), DIM, ALIGN_RIGHT, 0);
        add_hit(r, ACT_ROW, i, n);
    }
    return y;
}

static float draw_largest(float y)
{
    float u = app.u, row = 52 * u;
    SDL_FRect a = app.list_area;
    if (app.largest_count == 0) {
        ui_text(FONT_BODY, "No files here", a.x + a.w / 2, y + 20 * u, DIM, ALIGN_CENTER, 0);
        return y + 60 * u;
    }
    for (int i = 0; i < app.largest_count; i++, y += row) {
        SDL_FRect r = { a.x, y, a.w, row };
        if (!row_visible(r)) continue;
        node *n = app.largest[i];
        char path[1024], relative[1024];
        node_path(n->parent, path, sizeof path);
        char base[1024];
        node_path(app.current, base, sizeof base);
        size_t base_length = strlen(base);
        const char *shown = strncmp(path, base, base_length) == 0 ? path + base_length : path;
        snprintf(relative, sizeof relative, "%s/", shown[0] == '/' ? shown + 1 : shown);
        draw_node_row(r, n, relative, app.largest[0]->size);
        add_hit(r, ACT_ROW, i, n);
    }
    return y;
}

static float draw_types(float y)
{
    float u = app.u, row = 50 * u;
    SDL_FRect a = app.list_area;
    int order[KIND_COUNT], count = 0;
    for (int k = 1; k < KIND_COUNT; k++)
        if (app.type_files[k] > 0) order[count++] = k;
    for (int i = 1; i < count; i++) /* a few kinds: insertion sort, largest first */
        for (int j = i; j > 0 && app.type_bytes[order[j]] > app.type_bytes[order[j - 1]]; j--) {
            int swap = order[j];
            order[j] = order[j - 1];
            order[j - 1] = swap;
        }
    uint64_t whole = app.current->size;
    for (int i = 0; i < count; i++, y += row) {
        SDL_FRect r = { a.x, y, a.w, row };
        if (!row_visible(r)) continue;
        int k = order[i];
        SDL_Color color = kind_color((file_kind)k);
        char size[32], files[32], detail[96];
        format_size(size, sizeof size, app.type_bytes[k]);
        format_count(files, sizeof files, app.type_files[k]);
        snprintf(detail, sizeof detail, "%s files, %.1f%%", files, percent_of(app.type_bytes[k], whole));
        float x = r.x + 14 * u;
        ui_rounded((SDL_FRect){ x, r.y + 12 * u, 12 * u, 12 * u }, 3 * u, color);
        ui_text(FONT_BODY, kind_name((file_kind)k), x + 20 * u, r.y + 7 * u, TEXT, ALIGN_LEFT, r.w * 0.5f);
        ui_text(FONT_BODY, size, r.x + r.w - 14 * u, r.y + 7 * u, TEXT, ALIGN_RIGHT, 0);
        ui_text(FONT_SMALL, detail, x + 20 * u, r.y + 9 * u + ui_line_height(FONT_BODY), DIM, ALIGN_LEFT, r.w - 50 * u);
        SDL_FRect track = { x + 20 * u, r.y + r.h - 8 * u, r.w - 48 * u, 4 * u };
        ui_rounded(track, 2 * u, RAISED);
        float share = whole > 0 ? (float)app.type_bytes[k] / (float)whole : 0;
        if (share > 0) ui_rounded((SDL_FRect){ track.x, track.y, SDL_max(track.w * share, 4 * u), track.h }, 2 * u, color);
    }
    return y;
}

static float draw_dupes(float y)
{
    float u = app.u;
    SDL_FRect a = app.list_area;
    float x = a.x + 14 * u, w = a.w - 28 * u;
    char text[256], size[32], name[300];
    if (app.dupes_job == NULL || app.dupes_root != app.current) {
        if (app.dupes_job != NULL) {
            snprintf(text, sizeof text, "Showing results for %s", display_name(app.dupes_root));
            ui_text(FONT_SMALL, text, x, y + 10 * u, DIM, ALIGN_LEFT, w);
            y += 28 * u;
        }
        snprintf(name, sizeof name, "Find duplicates in %s", display_name(app.current));
        button((SDL_FRect){ x, y + 10 * u, w, 40 * u }, name, ACCENT, BG, ACT_FIND_DUPES, 0, NULL);
        ui_text(FONT_SMALL, "Files of 1 MB or more with the same content, byte for byte", x, y + 58 * u, DIM, ALIGN_LEFT, w);
        y += 84 * u;
        if (app.dupes_job == NULL) return y;
    }
    dupe_progress p;
    dupes_get_progress(app.dupes_job, &p);
    if (!p.done) {
        char checked[32], candidates[32], read[32];
        format_count(checked, sizeof checked, p.checked);
        format_count(candidates, sizeof candidates, p.candidates);
        format_size(read, sizeof read, p.bytes_read);
        snprintf(text, sizeof text, "Comparing %s of %s files with a twin size (%s read)", checked, candidates, read);
        ui_text(FONT_BODY, text, x, y + 12 * u, TEXT, ALIGN_LEFT, w);
        button((SDL_FRect){ x, y + 40 * u, 100 * u, 34 * u }, "Stop", RAISED, TEXT, ACT_STOP_DUPES, 0, NULL);
        return y + 90 * u;
    }
    int count = 0;
    const dupe_group *groups = dupes_groups(app.dupes_job, &count);
    uint64_t waste = 0;
    for (int i = 0; i < count; i++) waste += groups[i].size * (uint64_t)(groups[i].count - 1);
    format_size(size, sizeof size, waste);
    if (count == 0) snprintf(text, sizeof text, p.cancelled ? "Stopped before any duplicate was confirmed" : "No duplicates of 1 MB or more");
    else snprintf(text, sizeof text, "%d %s of copies, %s could be freed%s", count, count == 1 ? "set" : "sets", size, p.cancelled ? " (stopped early)" : "");
    ui_text(FONT_BODY, text, x, y + 10 * u, count > 0 ? ACCENT : DIM, ALIGN_LEFT, w);
    y += 38 * u;
    float row = 44 * u, head = 30 * u;
    for (int g = 0; g < count; g++) {
        const dupe_group *group = &groups[g];
        SDL_FRect h = { a.x, y, a.w, head };
        if (row_visible(h)) {
            char each[32], wasted[32];
            format_size(each, sizeof each, group->size);
            format_size(wasted, sizeof wasted, group->size * (uint64_t)(group->count - 1));
            snprintf(text, sizeof text, "%d copies of %s, %s extra", group->count, each, wasted);
            ui_fill(h, RAISED);
            ui_text(FONT_SMALL, text, x, y + (head - ui_line_height(FONT_SMALL)) / 2, TEXT, ALIGN_LEFT, w);
        }
        y += head;
        for (int i = 0; i < group->count; i++, y += row) {
            SDL_FRect r = { a.x, y, a.w, row };
            if (!row_visible(r)) continue;
            node *n = group->files[i];
            char path[1024];
            node_path(n->parent, path, sizeof path);
            bool on = n == app.selected;
            if (on) ui_fill(r, mix(BG, ACCENT, 0.14f));
            ui_text(FONT_BODY, n->name, x, r.y + 4 * u, TEXT, ALIGN_LEFT, w);
            ui_text(FONT_SMALL, path, x, r.y + 4 * u + ui_line_height(FONT_BODY), DIM, ALIGN_LEFT, w);
            ui_fill((SDL_FRect){ r.x, r.y + r.h - 1, r.w, 1 }, LINE);
            add_hit(r, ACT_ROW, i, n);
        }
    }
    return y;
}

static void draw_panel(void)
{
    SDL_FRect a = app.list_area;
    ui_fill(a, BG);
    SDL_Rect clip = { (int)a.x, (int)a.y, (int)a.w, (int)a.h };
    SDL_SetRenderClipRect(app.renderer, &clip);
    float top = a.y - app.scroll, end = top;
    switch (app.panel) {
    case PANEL_CONTENTS: end = draw_contents(top); break;
    case PANEL_LARGEST: end = draw_largest(top); break;
    case PANEL_TYPES: end = draw_types(top); break;
    default: end = draw_dupes(top); break;
    }
    SDL_SetRenderClipRect(app.renderer, NULL);
    app.scroll_max = SDL_max(0.0f, end - top + 12 * app.u - a.h);
    if (app.scroll > app.scroll_max) app.scroll = app.scroll_max;
}

static void draw_map_screen(void)
{
    float u = app.u;
    SDL_FRect s = app.safe;
    update_stats();
    if (landscape()) {
        float left = s.w * 0.58f;
        draw_top_bar((SDL_FRect){ s.x, s.y, left, 52 * u });
        draw_crumbs((SDL_FRect){ s.x, s.y + 52 * u, left, 32 * u });
        draw_map((SDL_FRect){ s.x, s.y + 84 * u, left, s.h - 84 * u });
        float x = s.x + left, w = s.w - left;
        app.list_area = (SDL_FRect){ x, s.y + 64 * u + 40 * u, w, s.h - 104 * u };
        draw_panel();
        draw_selection((SDL_FRect){ x, s.y, w, 64 * u });
        draw_tabs((SDL_FRect){ x, s.y + 64 * u, w, 40 * u });
    } else {
        float top = s.y + 52 * u + 32 * u;
        float map_h = SDL_max(160 * u, (s.h - 84 * u) * 0.5f);
        draw_top_bar((SDL_FRect){ s.x, s.y, s.w, 52 * u });
        draw_crumbs((SDL_FRect){ s.x, s.y + 52 * u, s.w, 32 * u });
        draw_map((SDL_FRect){ s.x, top, s.w, map_h });
        float y = top + map_h;
        app.list_area = (SDL_FRect){ s.x, y + 64 * u + 40 * u, s.w, s.y + s.h - y - 104 * u };
        draw_panel();
        draw_selection((SDL_FRect){ s.x, y, s.w, 64 * u });
        draw_tabs((SDL_FRect){ s.x, y + 64 * u, s.w, 40 * u });
    }
}

/* ---------------------------------------------------------------- input */

static node *tile_at(float x, float y)
{
    for (int i = app.tile_count - 1; i >= 0; i--) /* children come after their folder */
        if (ui_inside(app.tiles[i].rect, x, y)) return app.tiles[i].item;
    return NULL;
}

static void tap(float x, float y)
{
    for (int i = app.hit_count - 1; i >= 0; i--) {
        hit *h = &app.hits[i];
        if (!ui_inside(h->rect, x, y)) continue;
        switch (h->act) {
        case ACT_PLACE: start_scan(app.places[h->index].path); break;
        case ACT_LAST_SCAN: app.screen = SCREEN_MAP; break;
        case ACT_GRANT: platform_request_access(); break;
        case ACT_CANCEL_SCAN: scan_cancel(app.job); break;
        case ACT_UP: go_back(); break;
        case ACT_CRUMB: open_folder(h->target, NULL); break;
        case ACT_RESCAN: {
            char path[1024];
            node_path(app.tree, path, sizeof path);
            start_scan(path);
            break;
        }
        case ACT_PANEL:
            app.panel = (panel_id)h->index;
            app.scroll = app.fling = 0;
            break;
        case ACT_ROW: select_node(h->target); break;
        case ACT_OPEN: open_selected(); break;
        case ACT_FIND_DUPES:
            forget_dupes();
            app.dupes_job = dupes_start(app.current, DUPES_MIN_SIZE);
            app.dupes_root = app.dupes_job != NULL ? app.current : NULL;
            break;
        case ACT_STOP_DUPES:
            /* The worker ends early and keeps the sets it confirmed so far. */
            dupes_cancel(app.dupes_job);
            break;
        default: break;
        }
        return;
    }
    if (app.screen == SCREEN_MAP && ui_inside(app.map_area, x, y)) {
        node *n = tile_at(x, y);
        if (n != NULL) select_node(n);
        else app.selected = NULL;
    }
}

static void handle(SDL_Event *event)
{
    SDL_ConvertEventToRenderCoordinates(app.renderer, event);
    Uint64 now = SDL_GetTicks();
    float slop = 9 * app.u;
    switch (event->type) {
    case SDL_EVENT_QUIT: app.running = false; break;
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        /* Back from the settings screen: the permission may have changed, and files too. */
        platform_refresh_access();
        if (app.screen == SCREEN_HOME) refresh_home();
        break;
    case SDL_EVENT_KEY_DOWN: {
        SDL_Keycode key = event->key.key;
        if (key == SDLK_AC_BACK || key == SDLK_ESCAPE || key == SDLK_BACKSPACE) {
            if (!go_back()) {
                if (now - app.last_back < 2000) app.running = false;
                else {
                    app.last_back = now;
                    toast("Press Back again to leave");
                }
            }
        } else if (key == SDLK_DELETE && app.screen == SCREEN_MAP) {
            toast("Hold the delete button for two seconds");
        }
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event->button.button != SDL_BUTTON_LEFT) break;
        app.pressed = true;
        app.dragging = false;
        app.press_x = event->button.x;
        app.press_y = app.last_y = event->button.y;
        app.press_ms = app.last_move_ms = now;
        app.velocity = app.fling = 0;
        if (app.screen == SCREEN_MAP && app.can_delete && app.selected != NULL && ui_inside(app.delete_button, app.press_x, app.press_y)) {
            app.holding = true;
            app.hold_start = now;
        }
        break;
    case SDL_EVENT_MOUSE_MOTION: {
        if (!app.pressed) break;
        float x = event->motion.x, y = event->motion.y;
        if (app.holding && !ui_inside(app.delete_button, x, y)) app.holding = false;
        if (!app.dragging && (SDL_fabsf(x - app.press_x) > slop || SDL_fabsf(y - app.press_y) > slop)) app.dragging = true;
        if (app.dragging && ui_inside(app.list_area, app.press_x, app.press_y) && app.screen == SCREEN_MAP) {
            float dy = y - app.last_y;
            app.scroll = SDL_clamp(app.scroll - dy, 0.0f, app.scroll_max);
            float dt = (float)(now - app.last_move_ms);
            if (dt > 0) app.velocity = app.velocity * 0.4f + (-dy / dt * 16.0f) * 0.6f;
            app.last_move_ms = now;
        }
        app.last_y = y;
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event->button.button != SDL_BUTTON_LEFT || !app.pressed) break;
        app.pressed = false;
        if (app.holding) {
            app.holding = false;  /* let go too early: nothing happens */
            if (app.can_delete) toast("Keep holding for two seconds to delete");
            break;
        }
        if (!app.dragging) tap(event->button.x, event->button.y);
        else if (now - app.last_move_ms < 80) app.fling = app.velocity;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (app.screen == SCREEN_MAP) app.scroll = SDL_clamp(app.scroll - event->wheel.y * 60 * app.u, 0.0f, app.scroll_max);
        break;
    default: break;
    }
}

static bool animating(void)
{
    return app.job != NULL || app.holding || app.fling != 0 || SDL_GetTicks() < app.toast_until ||
           platform_access() == ACCESS_ASKING || (app.dupes_job != NULL && app.screen == SCREEN_MAP);
}

static void update(void)
{
    if (app.job != NULL) finish_scan();
    if (app.holding && SDL_GetTicks() - app.hold_start >= HOLD_MS) {
        app.holding = false;
        app.pressed = false;  /* the release that follows is not a tap */
        delete_selected();
    }
    if (app.fling != 0) {
        app.scroll = SDL_clamp(app.scroll + app.fling, 0.0f, app.scroll_max);
        app.fling *= 0.94f;
        if (SDL_fabsf(app.fling) < 0.5f || app.scroll <= 0 || app.scroll >= app.scroll_max) app.fling = 0;
    }
}

static void draw(void)
{
    layout();
    ui_begin_frame();
    app.hit_count = 0;
    SDL_SetRenderDrawColor(app.renderer, BG.r, BG.g, BG.b, 255);
    SDL_RenderClear(app.renderer);
    switch (app.screen) {
    case SCREEN_HOME: draw_home(); break;
    case SCREEN_SCANNING: draw_scanning(); break;
    case SCREEN_MAP: draw_map_screen(); break;
    }
    if (SDL_GetTicks() < app.toast_until) {
        float u = app.u, w = SDL_min(app.safe.w - 32 * u, ui_text_width(FONT_BODY, app.toast) + 32 * u);
        SDL_FRect r = { app.safe.x + (app.safe.w - w) / 2, app.safe.y + app.safe.h - 64 * u, w, 40 * u };
        ui_rounded(r, 20 * u, (SDL_Color){ 0x2c, 0x35, 0x44, 245 });
        ui_text(FONT_BODY, app.toast, r.x + r.w / 2, r.y + (r.h - ui_line_height(FONT_BODY)) / 2, TEXT, ALIGN_CENTER, r.w - 24 * u);
    }
    SDL_RenderPresent(app.renderer);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    /* Back comes as SDLK_AC_BACK: it walks up the folders instead of closing the app. */
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    if (!TTF_Init()) SDL_Log("TTF_Init failed: %s", SDL_GetError());
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 420, 860, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE,
                                     &app.window, &app.renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(app.renderer, 1);
    app.running = true;
    platform_begin_access();
    go_home();

    while (app.running) {
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, animating() ? 16 : 1000)) {
            handle(&event);
            while (app.running && SDL_PollEvent(&event)) handle(&event);
        }
        update();
        draw();
    }

    if (app.job != NULL) scan_free(app.job);
    close_tree();
    ui_quit();
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
