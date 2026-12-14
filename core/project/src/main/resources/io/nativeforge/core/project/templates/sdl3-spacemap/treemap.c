/*
 * Squarified treemap (Bruls, Huizing and van Wijk, "Squarified Treemaps", 2000): items, largest
 * first, are laid in rows along the shorter side of the free space; an item joins the current
 * row while that keeps the row's worst aspect ratio from getting worse. The result is boxes
 * close to squares, which are easier to compare and to tap than long slivers.
 */
#include "spacemap.h"

typedef struct {
    tile *out;
    int count, max;
    int max_depth;
    float header, min_side;
} layout_state;

/* Worst aspect ratio of a row of areas laid along a side of length `side`. */
static float worst_ratio(const float *areas, int count, float side)
{
    float sum = 0, largest = 0, smallest = 1e30f;
    for (int i = 0; i < count; i++) {
        sum += areas[i];
        if (areas[i] > largest) largest = areas[i];
        if (areas[i] < smallest) smallest = areas[i];
    }
    if (sum <= 0 || smallest <= 0) return 1e30f;
    float side2 = side * side, sum2 = sum * sum;
    float a = side2 * largest / sum2, b = sum2 / (side2 * smallest);
    return a > b ? a : b;
}

static void add_tile(layout_state *s, node *item, SDL_FRect rect, int depth);

static void layout_children(layout_state *s, node *parent, SDL_FRect area, int depth)
{
    if (parent->size == 0 || area.w < 1 || area.h < 1) return;
    /* Areas in pixels; items too small to see are left out (they are sorted, so all the rest are too). */
    int count = 0;
    float scale = (area.w * area.h) / (float)parent->size;
    while (count < parent->child_count && (float)parent->children[count]->size * scale >= 2.0f) count++;
    if (count == 0) return;
    float areas_buffer[256];
    float *areas = count <= 256 ? areas_buffer : SDL_malloc(sizeof(float) * (size_t)count);
    if (areas == NULL) return;
    /* Shown items fill the whole box: scale them up for the hidden crumbs. */
    float shown = 0;
    for (int i = 0; i < count; i++) shown += (float)parent->children[i]->size;
    for (int i = 0; i < count; i++) areas[i] = (float)parent->children[i]->size / shown * area.w * area.h;

    SDL_FRect free_space = area;
    int start = 0;
    while (start < count) {
        float side = free_space.w < free_space.h ? free_space.w : free_space.h;
        int end = start + 1;
        while (end < count && worst_ratio(areas + start, end + 1 - start, side) <= worst_ratio(areas + start, end - start, side)) end++;
        float row_area = 0;
        for (int i = start; i < end; i++) row_area += areas[i];
        /* The row takes a strip along the shorter side; its items split the strip. */
        if (free_space.w >= free_space.h) {
            float strip = row_area / free_space.h;
            float y = free_space.y;
            for (int i = start; i < end; i++) {
                float h = areas[i] / strip;
                add_tile(s, parent->children[i], (SDL_FRect){ free_space.x, y, strip, h }, depth);
                y += h;
            }
            free_space.x += strip;
            free_space.w -= strip;
        } else {
            float strip = row_area / free_space.w;
            float x = free_space.x;
            for (int i = start; i < end; i++) {
                float w = areas[i] / strip;
                add_tile(s, parent->children[i], (SDL_FRect){ x, free_space.y, w, strip }, depth);
                x += w;
            }
            free_space.y += strip;
            free_space.h -= strip;
        }
        start = end;
    }
    if (areas != areas_buffer) SDL_free(areas);
}

static void add_tile(layout_state *s, node *item, SDL_FRect rect, int depth)
{
    if (s->count >= s->max) return;
    tile *t = &s->out[s->count++];
    t->item = item;
    t->rect = rect;
    t->depth = depth;
    /* Big folders show what is inside them, under a strip with their name. */
    t->nested = item->folder && item->child_count > 0 && depth < s->max_depth &&
                rect.w >= s->min_side * 3 && rect.h >= s->header + s->min_side * 2;
    if (t->nested) {
        const float inset = 2;
        SDL_FRect inner = { rect.x + inset, rect.y + s->header, rect.w - inset * 2, rect.h - s->header - inset };
        layout_children(s, item, inner, depth + 1);
    }
}

int treemap_layout(node *root, SDL_FRect area, int max_depth, float header, float min_side, tile *out, int max_tiles)
{
    layout_state s = { out, 0, max_tiles, max_depth, header, min_side };
    layout_children(&s, root, area, 0);
    return s.count;
}
