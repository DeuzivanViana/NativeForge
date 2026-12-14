/*
 * The folder tree. A worker thread reads it with openat()/fstatat() relative to each folder's
 * descriptor: no path is built per file, symbolic links are never followed, and folders on
 * another file system (mount points) are not entered, like `du -x`.
 */
#define _GNU_SOURCE
#include "spacemap.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

struct scan {
    SDL_Thread *thread;
    SDL_Mutex *lock;            /* guards current */
    char root_path[1024];
    char current[512];
    char path[4096];            /* the folder being read, kept by the worker */
    _Atomic uint64_t files, folders, bytes, errors;
    atomic_bool cancel, done;
    uint64_t started_ns, finished_ns;
    node *tree;
};

/* ---------------------------------------------------------------- kinds */

static const struct {
    file_kind kind;
    const char *extensions;     /* ";jpg;png;" style, so a search for ";ext;" finds whole names */
} KINDS[] = {
    { KIND_IMAGE, ";jpg;jpeg;png;gif;webp;heic;heif;avif;bmp;tif;tiff;dng;raw;cr2;nef;arw;svg;ico;psd;" },
    { KIND_VIDEO, ";mp4;mkv;mov;webm;3gp;avi;m4v;ts;m2ts;wmv;flv;mpg;mpeg;" },
    { KIND_AUDIO, ";mp3;m4a;aac;flac;ogg;opus;wav;wma;amr;mid;midi;aiff;" },
    { KIND_DOCUMENT, ";pdf;doc;docx;xls;xlsx;ppt;pptx;odt;ods;odp;txt;md;rtf;epub;csv;html;htm;" },
    { KIND_ARCHIVE, ";zip;rar;7z;tar;gz;tgz;xz;zst;bz2;lz4;iso;img;bin;obb;" },
    { KIND_APP, ";apk;apks;xapk;aab;so;dex;odex;vdex;oat;jar;" },
    { KIND_CODE, ";c;h;cpp;hpp;cc;kt;java;py;js;ts;rs;go;json;xml;yml;yaml;toml;gradle;sh;o;a;" },
    { KIND_DATABASE, ";db;sqlite;sqlite3;db3;realm;wal;shm;ldb;log;" },
};

file_kind kind_of(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (dot == NULL || dot == name || strlen(dot + 1) > 8) return KIND_OTHER;
    char key[16];
    snprintf(key, sizeof key, ";%s;", dot + 1);
    for (char *p = key; *p; p++) *p = (char)(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p);
    for (size_t i = 0; i < SDL_arraysize(KINDS); i++) {
        if (strstr(KINDS[i].extensions, key) != NULL) return KINDS[i].kind;
    }
    return KIND_OTHER;
}

const char *kind_name(file_kind kind)
{
    static const char *const names[KIND_COUNT] = {
        "Folders", "Images", "Video", "Audio", "Documents", "Archives", "Apps & libraries", "Code", "Databases & logs", "Other",
    };
    return (unsigned)kind < KIND_COUNT ? names[kind] : "?";
}

SDL_Color kind_color(file_kind kind)
{
    static const SDL_Color colors[KIND_COUNT] = {
        { 0x55, 0x60, 0x70, 255 },  /* folder */
        { 0x38, 0xbd, 0xf8, 255 },  /* image: sky */
        { 0xa7, 0x8b, 0xfa, 255 },  /* video: violet */
        { 0xf4, 0x72, 0xb6, 255 },  /* audio: pink */
        { 0xfa, 0xcc, 0x15, 255 },  /* document: yellow */
        { 0xfb, 0x92, 0x3c, 255 },  /* archive: orange */
        { 0x4a, 0xde, 0x80, 255 },  /* app: green */
        { 0x2d, 0xd4, 0xbf, 255 },  /* code: teal */
        { 0xf8, 0x71, 0x71, 255 },  /* database: red */
        { 0x94, 0xa3, 0xb8, 255 },  /* other: slate */
    };
    return colors[(unsigned)kind < KIND_COUNT ? kind : KIND_OTHER];
}

/* ---------------------------------------------------------------- nodes */

static node *node_new(node *parent, const char *name, bool folder)
{
    node *n = calloc(1, sizeof *n);
    if (n == NULL) return NULL;
    n->name = strdup(name);
    n->parent = parent;
    n->folder = folder;
    n->kind = folder ? KIND_FOLDER : (uint8_t)kind_of(name);
    if (parent != NULL) {
        if (parent->child_count == parent->child_capacity) {
            int capacity = parent->child_capacity ? parent->child_capacity * 2 : 8;
            node **grown = realloc(parent->children, sizeof(node *) * (size_t)capacity);
            if (grown == NULL) {
                free(n->name);
                free(n);
                return NULL;
            }
            parent->children = grown;
            parent->child_capacity = capacity;
        }
        parent->children[parent->child_count++] = n;
    }
    return n;
}

void node_free(node *n)
{
    if (n == NULL) return;
    for (int i = 0; i < n->child_count; i++) node_free(n->children[i]);
    free(n->children);
    free(n->name);
    free(n);
}

void node_path(const node *n, char *out, size_t size)
{
    /* Walk up to the root, then write the names back down. */
    const node *chain[256];
    int depth = 0;
    for (const node *p = n; p != NULL && depth < 256; p = p->parent) chain[depth++] = p;
    size_t used = 0;
    out[0] = '\0';
    for (int i = depth - 1; i >= 0 && used < size; i--) {
        int written = snprintf(out + used, size - used, "%s%s", i == depth - 1 || out[used - 1] == '/' ? "" : "/", chain[i]->name);
        if (written < 0) break;
        used += (size_t)written;
    }
}

void node_detach(node *n)
{
    node *parent = n->parent;
    if (parent == NULL) return;
    for (int i = 0; i < parent->child_count; i++) {
        if (parent->children[i] == n) {
            memmove(parent->children + i, parent->children + i + 1, sizeof(node *) * (size_t)(parent->child_count - i - 1));
            parent->child_count--;
            break;
        }
    }
    for (node *p = parent; p != NULL; p = p->parent) {
        p->size -= n->size;
        p->files -= n->files;
    }
    n->parent = NULL;
}

static int by_size_descending(const void *a, const void *b)
{
    const node *x = *(node *const *)a, *y = *(node *const *)b;
    if (x->size != y->size) return x->size < y->size ? 1 : -1;
    return strcasecmp(x->name, y->name);
}

/* Folder kinds: the kind of file that takes most of the folder's space. */
static void dominant_kinds(node *n, uint64_t *sizes)
{
    if (!n->folder) {
        sizes[n->kind] += n->size;
        return;
    }
    uint64_t mine[KIND_COUNT] = { 0 };
    for (int i = 0; i < n->child_count; i++) dominant_kinds(n->children[i], mine);
    int best = KIND_OTHER;
    for (int k = 1; k < KIND_COUNT; k++) {
        if (mine[k] > mine[best]) best = k;
        sizes[k] += mine[k];
    }
    n->kind = mine[best] > 0 ? (uint8_t)best : KIND_FOLDER;
}

/* ---------------------------------------------------------------- the walk */

static void set_current(scan *job)
{
    SDL_LockMutex(job->lock);
    size_t length = strlen(job->path);
    /* Keep the end of long paths: that is where the interesting part is. */
    const char *shown = length >= sizeof job->current ? job->path + length - (sizeof job->current - 1) : job->path;
    SDL_strlcpy(job->current, shown, sizeof job->current);
    SDL_UnlockMutex(job->lock);
}

static void read_folder(scan *job, node *folder, int fd, dev_t device)
{
    DIR *dir = fdopendir(fd);  /* takes ownership of fd */
    if (dir == NULL) {
        close(fd);
        folder->unreadable = true;
        atomic_fetch_add(&job->errors, 1);
        return;
    }
    size_t path_length = strlen(job->path);
    set_current(job);
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && !atomic_load(&job->cancel)) {
        const char *name = entry->d_name;
        if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))) continue;
        struct stat info;
        if (fstatat(fd, name, &info, AT_SYMLINK_NOFOLLOW) != 0) {
            atomic_fetch_add(&job->errors, 1);
            continue;
        }
        if (S_ISDIR(info.st_mode)) {
            if (info.st_dev != device) continue;  /* another file system mounted here */
            node *child = node_new(folder, name, true);
            if (child == NULL) break;
            child->modified = info.st_mtime;
            atomic_fetch_add(&job->folders, 1);
            int child_fd = openat(fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (child_fd < 0) {
                child->unreadable = true;
                atomic_fetch_add(&job->errors, 1);
                continue;
            }
            snprintf(job->path + path_length, sizeof job->path - path_length, "/%s", name);
            read_folder(job, child, child_fd, device);
            job->path[path_length] = '\0';
            folder->size += child->size;
            folder->files += child->files;
        } else if (S_ISREG(info.st_mode)) {
            node *child = node_new(folder, name, false);
            if (child == NULL) break;
            child->size = (uint64_t)info.st_size;
            child->files = 1;
            child->modified = info.st_mtime;
            folder->size += child->size;
            folder->files++;
            atomic_fetch_add(&job->files, 1);
            atomic_fetch_add(&job->bytes, child->size);
        }
        /* Symbolic links, sockets and devices take no space worth showing. */
    }
    closedir(dir);
    if (folder->child_count > 1) qsort(folder->children, (size_t)folder->child_count, sizeof(node *), by_size_descending);
}

static int SDLCALL scan_thread(void *data)
{
    scan *job = data;
    struct stat info;
    int fd = open(job->root_path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd >= 0 && fstat(fd, &info) == 0) {
        snprintf(job->path, sizeof job->path, "%s", job->root_path);
        read_folder(job, job->tree, fd, info.st_dev);
        uint64_t sizes[KIND_COUNT] = { 0 };
        dominant_kinds(job->tree, sizes);
    } else {
        if (fd >= 0) close(fd);
        job->tree->unreadable = true;
        atomic_fetch_add(&job->errors, 1);
    }
    job->finished_ns = SDL_GetTicksNS();
    atomic_store(&job->done, true);
    return 0;
}

scan *scan_start(const char *path)
{
    scan *job = calloc(1, sizeof *job);
    if (job == NULL) return NULL;
    snprintf(job->root_path, sizeof job->root_path, "%s", path);
    size_t length = strlen(job->root_path);
    while (length > 1 && job->root_path[length - 1] == '/') job->root_path[--length] = '\0';
    job->tree = node_new(NULL, job->root_path, true);
    job->lock = SDL_CreateMutex();
    job->started_ns = SDL_GetTicksNS();
    job->thread = SDL_CreateThread(scan_thread, "spacemap-scan", job);
    if (job->thread == NULL) {
        atomic_store(&job->done, true);
        job->tree->unreadable = true;
    }
    return job;
}

void scan_get_progress(scan *job, scan_progress *out)
{
    out->files = atomic_load(&job->files);
    out->folders = atomic_load(&job->folders);
    out->bytes = atomic_load(&job->bytes);
    out->errors = atomic_load(&job->errors);
    out->done = atomic_load(&job->done);
    out->cancelled = atomic_load(&job->cancel);
    uint64_t end = out->done ? job->finished_ns : SDL_GetTicksNS();
    out->seconds = (double)(end - job->started_ns) / 1e9;
    SDL_LockMutex(job->lock);
    snprintf(out->current, sizeof out->current, "%s", job->current);
    SDL_UnlockMutex(job->lock);
}

void scan_cancel(scan *job) { atomic_store(&job->cancel, true); }

node *scan_take_tree(scan *job)
{
    if (!atomic_load(&job->done)) return NULL;
    node *tree = job->tree;
    job->tree = NULL;
    return tree;
}

void scan_free(scan *job)
{
    if (job == NULL) return;
    atomic_store(&job->cancel, true);
    if (job->thread != NULL) SDL_WaitThread(job->thread, NULL);
    node_free(job->tree);
    SDL_DestroyMutex(job->lock);
    free(job);
}

/* ---------------------------------------------------------------- deleting */

static int remove_entry(const char *path, const struct stat *info, int type, struct FTW *ftw)
{
    (void)info;
    (void)type;
    (void)ftw;
    return remove(path) == 0 ? 0 : -1;
}

bool delete_path(const char *path, char *error, size_t error_size)
{
    struct stat info;
    if (lstat(path, &info) != 0) {
        snprintf(error, error_size, "%s", strerror(errno));
        return false;
    }
    int result = S_ISDIR(info.st_mode)
                     ? nftw(path, remove_entry, 32, FTW_DEPTH | FTW_PHYS)  /* children first, links not followed */
                     : unlink(path);
    if (result != 0) snprintf(error, error_size, "%s", strerror(errno));
    return result == 0;
}
