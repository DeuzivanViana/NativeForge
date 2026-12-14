/*
 * Spacemap: where did the storage go? Scans a folder tree and shows it as a treemap.
 *
 * scan.c      the folder tree: a worker thread walks it with lstat() and never follows links
 * treemap.c   squarified treemap layout (Bruls, Huizing, van Wijk 2000)
 * dupes.c     duplicate finder: same size, then same first 64 KiB, then byte-by-byte equal
 * platform.c  storage folders, free space and the storage permission (JNI on Android)
 * ui.c        drawing: fonts, cached text, rectangles, touch helpers
 * main.c      screens, gestures and the event loop
 */
#ifndef SPACEMAP_H
#define SPACEMAP_H

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

/* ------------------------------------------------------------------ scan.c */

typedef enum {
    KIND_FOLDER, KIND_IMAGE, KIND_VIDEO, KIND_AUDIO, KIND_DOCUMENT, KIND_ARCHIVE, KIND_APP, KIND_CODE,
    KIND_DATABASE, KIND_OTHER, KIND_COUNT
} file_kind;

typedef struct node {
    char *name;                 /* the root holds the whole path it was scanned from */
    struct node *parent;
    struct node **children;
    int child_count, child_capacity;
    uint64_t size;              /* bytes: the file's size, or the sum of everything below a folder */
    uint64_t files;             /* regular files in the subtree */
    time_t modified;
    uint8_t kind;               /* file_kind; for folders the kind that takes most of their space */
    bool folder;
    bool unreadable;            /* a folder that could not be opened (Android/data on Android 11+) */
} node;

typedef struct {
    uint64_t files, folders, bytes, errors;
    char current[512];          /* the folder being read */
    bool done, cancelled;
    double seconds;
} scan_progress;

typedef struct scan scan;

scan *scan_start(const char *path);
void scan_get_progress(scan *job, scan_progress *out);
void scan_cancel(scan *job);
/* After done: hands over the tree (sorted largest first). The caller frees it with node_free. */
node *scan_take_tree(scan *job);
void scan_free(scan *job);

void node_free(node *n);
/* The node's full path, in a buffer of `size` bytes. */
void node_path(const node *n, char *out, size_t size);
/* Detaches the node from its parent and takes its size and files off every folder above. */
void node_detach(node *n);
file_kind kind_of(const char *name);
const char *kind_name(file_kind kind);
SDL_Color kind_color(file_kind kind);
/* Deletes a file, or a folder and everything in it, without following symbolic links. */
bool delete_path(const char *path, char *error, size_t error_size);

/* ------------------------------------------------------------------ treemap.c */

typedef struct {
    node *item;
    SDL_FRect rect;
    int depth;                  /* 0 for the children of the root, 1 for theirs... */
    bool nested;                /* a folder drawn with its own contents inside */
} tile;

/* Lays out root's children in `area`; folders larger than about 3 headers get their contents
 * inside, down to max_depth. Returns the number of tiles written (parents before children). */
int treemap_layout(node *root, SDL_FRect area, int max_depth, float header, float min_side, tile *out, int max_tiles);

/* ------------------------------------------------------------------ dupes.c */

typedef struct {
    uint64_t size;              /* of each copy */
    int count;
    node **files;
} dupe_group;

typedef struct {
    uint64_t candidates, checked, bytes_read;
    bool done, cancelled;
} dupe_progress;

typedef struct dupes dupes;

/* Looks for identical files of at least min_size bytes below root. The tree must not change
 * until the job is done or freed. */
dupes *dupes_start(node *root, uint64_t min_size);
void dupes_get_progress(dupes *job, dupe_progress *out);
/* Stops early; the sets confirmed so far stay available once done. */
void dupes_cancel(dupes *job);
/* After done: the groups, largest waste first. Valid until dupes_free. */
const dupe_group *dupes_groups(dupes *job, int *count);
void dupes_free(dupes *job);

/* ------------------------------------------------------------------ platform.c */

typedef struct {
    char label[64];
    char path[512];
} place;

int platform_places(place *out, int max);
const char *platform_storage_root(void);
/* Total and free bytes of the file system that holds path. */
bool platform_disk_space(const char *path, uint64_t *total, uint64_t *free_bytes);

typedef enum { ACCESS_GRANTED, ACCESS_ASKING, ACCESS_DENIED } storage_access;
void platform_begin_access(void);
storage_access platform_access(void);
void platform_request_access(void);
void platform_refresh_access(void);

/* ------------------------------------------------------------------ ui.c */

typedef enum { FONT_SMALL, FONT_BODY, FONT_TITLE, FONT_MONO, FONT_COUNT } font_id;
typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } text_align;

extern float dp;                /* pixels per density-independent pixel */

bool ui_init(SDL_Renderer *renderer, float density);
void ui_quit(void);
void ui_begin_frame(void);
float ui_text_width(font_id font, const char *text);
float ui_line_height(font_id font);
/* Draws text with its top at y; cuts it with an ellipsis to fit max_width (0: no limit). */
void ui_text(font_id font, const char *text, float x, float y, SDL_Color color, text_align align, float max_width);
void ui_fill(SDL_FRect r, SDL_Color color);
void ui_rounded(SDL_FRect r, float radius, SDL_Color color);
void ui_outline(SDL_FRect r, float width, SDL_Color color);
bool ui_inside(SDL_FRect r, float x, float y);
void format_size(char *out, size_t size, uint64_t bytes);
void format_count(char *out, size_t size, uint64_t value);

#endif
