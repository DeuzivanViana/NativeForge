/*
 * Duplicate finder, cheapest test first: files of the same size, then the same hash of their
 * first 64 KiB, then a byte-by-byte comparison of the whole files. Only that last step decides,
 * so a hash collision can never make two different files "identical".
 */
#include "spacemap.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEAD_BYTES (64 * 1024)

struct dupes {
    SDL_Thread *thread;
    node *root;
    uint64_t min_size;
    _Atomic uint64_t candidates, checked, bytes_read;
    atomic_bool cancel, done;
    dupe_group *groups;
    int group_count, group_capacity;
    unsigned char buffer_a[256 * 1024], buffer_b[256 * 1024];  /* used by the worker only */
};

typedef struct {
    node *file;
    uint64_t head_hash;
} candidate;

static void collect(node *n, uint64_t min_size, node ***files, size_t *count, size_t *capacity)
{
    if (!n->folder) {
        if (n->size < min_size) return;
        if (*count == *capacity) {
            *capacity = *capacity ? *capacity * 2 : 1024;
            node **grown = realloc(*files, sizeof(node *) * *capacity);
            if (grown == NULL) return;
            *files = grown;
        }
        (*files)[(*count)++] = n;
        return;
    }
    for (int i = 0; i < n->child_count; i++) collect(n->children[i], min_size, files, count, capacity);
}

static int by_size(const void *a, const void *b)
{
    const node *x = *(node *const *)a, *y = *(node *const *)b;
    return x->size < y->size ? -1 : x->size > y->size;
}

static int by_head_hash(const void *a, const void *b)
{
    const candidate *x = a, *y = b;
    return x->head_hash < y->head_hash ? -1 : x->head_hash > y->head_hash;
}

/* FNV-1a over the first 64 KiB: a cheap fingerprint to split same-sized files. */
static uint64_t head_hash(dupes *job, node *file)
{
    char path[4096];
    node_path(file, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (f == NULL) return 0;
    unsigned char *buffer = job->buffer_a;
    size_t got = fread(buffer, 1, HEAD_BYTES, f);
    fclose(f);
    atomic_fetch_add(&job->bytes_read, got);
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < got; i++) hash = (hash ^ buffer[i]) * 0x100000001b3ULL;
    return hash ^ got;
}

/* True when the two files have the same bytes. */
static bool same_content(dupes *job, node *a, node *b)
{
    char path_a[4096], path_b[4096];
    node_path(a, path_a, sizeof path_a);
    node_path(b, path_b, sizeof path_b);
    FILE *fa = fopen(path_a, "rb"), *fb = fopen(path_b, "rb");
    bool same = fa != NULL && fb != NULL;
    unsigned char *buffer_a = job->buffer_a, *buffer_b = job->buffer_b;
    const size_t chunk = sizeof job->buffer_a;
    while (same && !atomic_load(&job->cancel)) {
        size_t got_a = fread(buffer_a, 1, chunk, fa);
        size_t got_b = fread(buffer_b, 1, chunk, fb);
        atomic_fetch_add(&job->bytes_read, got_a + got_b);
        if (got_a != got_b || memcmp(buffer_a, buffer_b, got_a) != 0) same = false;
        if (got_a < chunk) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return same && !atomic_load(&job->cancel);
}

static void add_group(dupes *job, node **files, int count)
{
    if (job->group_count == job->group_capacity) {
        job->group_capacity = job->group_capacity ? job->group_capacity * 2 : 32;
        dupe_group *grown = realloc(job->groups, sizeof(dupe_group) * (size_t)job->group_capacity);
        if (grown == NULL) return;
        job->groups = grown;
    }
    dupe_group *g = &job->groups[job->group_count++];
    g->size = files[0]->size;
    g->count = count;
    g->files = malloc(sizeof(node *) * (size_t)count);
    if (g->files != NULL) memcpy(g->files, files, sizeof(node *) * (size_t)count);
    else job->group_count--;
}

/* Files with the same size and head hash: split them into sets of identical files. */
static void confirm(dupes *job, candidate *same_head, int count)
{
    node **left = malloc(sizeof(node *) * (size_t)count), **match = malloc(sizeof(node *) * (size_t)count);
    if (left == NULL || match == NULL) {
        free(left);
        free(match);
        return;
    }
    int remaining = count;
    for (int i = 0; i < count; i++) left[i] = same_head[i].file;
    while (remaining >= 2 && !atomic_load(&job->cancel)) {
        int matches = 0, kept = 0;
        match[matches++] = left[0];
        for (int i = 1; i < remaining; i++) {
            if (same_content(job, left[0], left[i])) match[matches++] = left[i];
            else left[kept++] = left[i];  /* compact the ones that differ for the next round */
        }
        if (matches >= 2) add_group(job, match, matches);
        remaining = kept;
    }
    free(left);
    free(match);
}

static int by_waste(const void *a, const void *b)
{
    const dupe_group *x = a, *y = b;
    uint64_t wx = x->size * (uint64_t)(x->count - 1), wy = y->size * (uint64_t)(y->count - 1);
    return wx < wy ? 1 : wx > wy ? -1 : 0;
}

static int SDLCALL dupes_thread(void *data)
{
    dupes *job = data;
    node **files = NULL;
    size_t count = 0, capacity = 0;
    collect(job->root, job->min_size, &files, &count, &capacity);
    qsort(files, count, sizeof(node *), by_size);
    for (size_t i = 0; i < count;) {
        size_t j = i + 1;
        while (j < count && files[j]->size == files[i]->size) j++;
        if (j - i >= 2) atomic_fetch_add(&job->candidates, j - i);
        i = j;
    }
    for (size_t i = 0; i < count && !atomic_load(&job->cancel);) {
        size_t j = i + 1;
        while (j < count && files[j]->size == files[i]->size) j++;
        if (j - i >= 2) {
            int n = (int)(j - i);
            candidate *c = malloc(sizeof(candidate) * (size_t)n);
            if (c == NULL) break;
            for (int k = 0; k < n && !atomic_load(&job->cancel); k++) {
                c[k].file = files[i + (size_t)k];
                c[k].head_hash = head_hash(job, c[k].file);
                atomic_fetch_add(&job->checked, 1);
            }
            qsort(c, (size_t)n, sizeof(candidate), by_head_hash);
            for (int a = 0; a < n;) {
                int b = a + 1;
                while (b < n && c[b].head_hash == c[a].head_hash) b++;
                if (b - a >= 2) confirm(job, c + a, b - a);
                a = b;
            }
            free(c);
        }
        i = j;
    }
    free(files);
    if (job->group_count > 1) qsort(job->groups, (size_t)job->group_count, sizeof(dupe_group), by_waste);
    atomic_store(&job->done, true);
    return 0;
}

dupes *dupes_start(node *root, uint64_t min_size)
{
    dupes *job = calloc(1, sizeof *job);
    if (job == NULL) return NULL;
    job->root = root;
    job->min_size = min_size;
    job->thread = SDL_CreateThread(dupes_thread, "spacemap-dupes", job);
    if (job->thread == NULL) atomic_store(&job->done, true);
    return job;
}

void dupes_get_progress(dupes *job, dupe_progress *out)
{
    out->candidates = atomic_load(&job->candidates);
    out->checked = atomic_load(&job->checked);
    out->bytes_read = atomic_load(&job->bytes_read);
    out->done = atomic_load(&job->done);
    out->cancelled = atomic_load(&job->cancel);
}

void dupes_cancel(dupes *job) { atomic_store(&job->cancel, true); }

const dupe_group *dupes_groups(dupes *job, int *count)
{
    if (!atomic_load(&job->done)) {
        *count = 0;
        return NULL;
    }
    *count = job->group_count;
    return job->groups;
}

void dupes_free(dupes *job)
{
    if (job == NULL) return;
    atomic_store(&job->cancel, true);
    if (job->thread != NULL) SDL_WaitThread(job->thread, NULL);
    for (int i = 0; i < job->group_count; i++) free(job->groups[i].files);
    free(job->groups);
    free(job);
}
