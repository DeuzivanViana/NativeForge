/* lstat() and DT_DIR on desktop Linux with -std=c17; Android's C library always has them. */
#define _DEFAULT_SOURCE

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <jni.h>
#endif

/*
 * Mini file explorer: browse the phone's shared storage (Download, Documents, DCIM...), see
 * sizes and dates, preview text files (or the first bytes of any other file), create folders
 * and delete files.
 *
 * The files are read with the C functions you would use on any Linux: opendir(), readdir(),
 * stat(), fopen(), mkdir() and remove(). Android only decides what the app is allowed to see:
 *
 *  - Inside NativeForge, and on Android 10 and older, the app needs the "Files and media"
 *    permission (READ/WRITE_EXTERNAL_STORAGE). This program asks for it with
 *    SDL_RequestAndroidPermission().
 *  - An exported app on Android 11 and newer sees only its own files and the folders, unless
 *    the user turns on "All files access" (MANAGE_EXTERNAL_STORAGE) in the system settings.
 *    The program opens that settings page through JNI and checks
 *    Environment.isExternalStorageManager() when it comes back.
 *
 * Exported apps declare both permissions already: this project turns on Export > Permissions >
 * Shared storage and All files access.
 */

#define PATH_SIZE 1024
#define HISTORY_SIZE 32
#define PREVIEW_BYTES 4096

/* How this app gets to see shared storage. */
enum {
    MODE_NONE,     /* nothing to ask (not Android) */
    MODE_RUNTIME,  /* the "Files and media" runtime permission */
    MODE_ALL_FILES /* "All files access", a switch in the system settings */
};

enum {
    ACCESS_GRANTED,
    ACCESS_ASKING, /* the permission dialog is up */
    ACCESS_DENIED
};

typedef struct {
    char name[256];
    bool folder;
    long long size;
    time_t modified;
    mode_t mode;
} Entry;

/* A button that jumps to a well-known folder. */
typedef struct {
    char label[16];
    char path[PATH_SIZE];
} Shortcut;

typedef struct {
    char path[PATH_SIZE]; /* the folder on screen */
    Entry *entries;       /* its contents: folders first, then files, by name */
    int count, capacity;
    int folders, files;
    int open_error; /* errno of opendir(), 0 when the folder opened */
    bool show_hidden;

    char history[HISTORY_SIZE][PATH_SIZE]; /* folders to go back to with the Back key */
    int history_count;

    bool previewing;
    Entry preview;
    char preview_text[PREVIEW_BYTES * 5]; /* the start of the file, or a hex dump */

    char status[400];
    bool status_error;

    int mode, access;
    int asking_step; /* MODE_RUNTIME: 0 while asking for READ, 1 for WRITE */

    Shortcut shortcuts[6];
    int shortcut_count;
} Explorer;

/* ---------------------------------------------------------------- Android (JNI) */

#ifdef __ANDROID__

/* The answer to SDL_RequestAndroidPermission(). The callback may run on another thread, hence atomic. */
static SDL_AtomicInt permission_answer; /* 0 = none yet, 1 = granted, 2 = denied */

static void SDLCALL on_permission(void *userdata, const char *permission, bool granted)
{
    (void)userdata;
    SDL_Log("%s %s", permission, granted ? "granted" : "denied");
    SDL_SetAtomicInt(&permission_answer, granted ? 1 : 2);
}

/* SDL attaches this thread to the Java VM; local references live until a frame is popped. */
static JNIEnv *jni(void)
{
    return (JNIEnv *)SDL_GetAndroidJNIEnv();
}

/* A Java exception must be cleared before the next JNI call. Returns true if there was one. */
static bool failed(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionDescribe(env); /* prints it to the Android log */
    (*env)->ExceptionClear(env);
    return true;
}

/* The targetSdkVersion of the running app: 28 inside the NativeForge IDE, the one chosen in Export in exported apps. */
static int target_sdk(void)
{
    JNIEnv *env = jni();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == NULL || activity == NULL) return 0;
    (*env)->PushLocalFrame(env, 8);
    jmethodID get_info = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, activity), "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    jobject info = (*env)->CallObjectMethod(env, activity, get_info);
    int target = 0;
    if (!failed(env) && info != NULL) {
        jfieldID field = (*env)->GetFieldID(env, (*env)->GetObjectClass(env, info), "targetSdkVersion", "I");
        target = (*env)->GetIntField(env, info, field);
    }
    (*env)->PopLocalFrame(env, NULL);
    return target;
}

/* Environment.getExternalStorageDirectory().getAbsolutePath(): /storage/emulated/0 on most phones. */
static bool storage_root(char *out, size_t size)
{
    JNIEnv *env = jni();
    if (env == NULL) return false;
    (*env)->PushLocalFrame(env, 8);
    jclass environment = (*env)->FindClass(env, "android/os/Environment");
    jobject dir = (*env)->CallStaticObjectMethod(env, environment, (*env)->GetStaticMethodID(env, environment, "getExternalStorageDirectory", "()Ljava/io/File;"));
    bool ok = false;
    if (!failed(env) && dir != NULL) {
        jstring path = (jstring)(*env)->CallObjectMethod(env, dir, (*env)->GetMethodID(env, (*env)->GetObjectClass(env, dir), "getAbsolutePath", "()Ljava/lang/String;"));
        const char *utf = (!failed(env) && path != NULL) ? (*env)->GetStringUTFChars(env, path, NULL) : NULL;
        if (utf != NULL) {
            SDL_strlcpy(out, utf, size);
            (*env)->ReleaseStringUTFChars(env, path, utf);
            ok = true;
        }
    }
    (*env)->PopLocalFrame(env, NULL);
    return ok;
}

/* Environment.isExternalStorageManager() (Android 11+): true once "All files access" is on. */
static bool has_all_files_access(void)
{
    JNIEnv *env = jni();
    if (env == NULL) return false;
    jclass environment = (*env)->FindClass(env, "android/os/Environment");
    jboolean on = (*env)->CallStaticBooleanMethod(env, environment, (*env)->GetStaticMethodID(env, environment, "isExternalStorageManager", "()Z"));
    bool ok = !failed(env) && on;
    (*env)->DeleteLocalRef(env, environment);
    return ok;
}

/* Starts the settings screen `action` for this app (data "package:<name>"). Returns false if the phone has no such screen. */
static bool open_settings(const char *action)
{
    JNIEnv *env = jni();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == NULL || activity == NULL) return false;
    (*env)->PushLocalFrame(env, 16);
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    jstring package = (jstring)(*env)->CallObjectMethod(env, activity, (*env)->GetMethodID(env, activity_class, "getPackageName", "()Ljava/lang/String;"));
    jclass uri_class = (*env)->FindClass(env, "android/net/Uri");
    jmethodID from_parts = (*env)->GetStaticMethodID(env, uri_class, "fromParts", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
    jobject uri = (*env)->CallStaticObjectMethod(env, uri_class, from_parts, (*env)->NewStringUTF(env, "package"), package, NULL);
    jclass intent_class = (*env)->FindClass(env, "android/content/Intent");
    jmethodID init = (*env)->GetMethodID(env, intent_class, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
    jobject intent = (*env)->NewObject(env, intent_class, init, (*env)->NewStringUTF(env, action), uri);
    bool ok = !failed(env);
    if (ok) {
        /* Throws ActivityNotFoundException when the phone lacks the screen. */
        (*env)->CallVoidMethod(env, activity, (*env)->GetMethodID(env, activity_class, "startActivity", "(Landroid/content/Intent;)V"), intent);
        ok = !failed(env);
    }
    (*env)->PopLocalFrame(env, NULL);
    return ok;
}

static void ask_permission(Explorer *explorer, int step)
{
    explorer->access = ACCESS_ASKING;
    explorer->asking_step = step;
    SDL_SetAtomicInt(&permission_answer, 0);
    const char *name = step == 0 ? "android.permission.READ_EXTERNAL_STORAGE" : "android.permission.WRITE_EXTERNAL_STORAGE";
    if (!SDL_RequestAndroidPermission(name, on_permission, NULL)) explorer->access = ACCESS_DENIED;
}

static void find_access(Explorer *explorer)
{
    /* Apps that target Android 10 or older (the NativeForge IDE targets 28) keep the classic storage model. */
    if (SDL_GetAndroidSDKVersion() >= 30 && target_sdk() >= 30) {
        explorer->mode = MODE_ALL_FILES;
        explorer->access = has_all_files_access() ? ACCESS_GRANTED : ACCESS_DENIED;
    } else {
        explorer->mode = MODE_RUNTIME;
        ask_permission(explorer, 0);
    }
}

/* The button in the access card. */
static void request_access(Explorer *explorer)
{
    if (explorer->mode == MODE_ALL_FILES) {
        if (!open_settings("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION")) {
            open_settings("android.settings.APPLICATION_DETAILS_SETTINGS");
        }
    } else if (explorer->access == ACCESS_DENIED) {
        /* Asking again shows the dialog, unless the user chose "Don't ask again": then only the settings can. */
        ask_permission(explorer, 0);
    }
}

static void open_app_settings(void)
{
    open_settings("android.settings.APPLICATION_DETAILS_SETTINGS");
}

#else /* not Android: browse the computer's home folder */

static bool storage_root(char *out, size_t size)
{
    const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME);
    if (home == NULL) return false;
    SDL_strlcpy(out, home, size);
    size_t length = SDL_strlen(out);
    if (length > 1 && out[length - 1] == '/') out[length - 1] = '\0';
    return true;
}

static bool has_all_files_access(void) { return true; }
static void find_access(Explorer *explorer) { explorer->mode = MODE_NONE; explorer->access = ACCESS_GRANTED; }
static void request_access(Explorer *explorer) { (void)explorer; }
static void open_app_settings(void) {}

#endif

/* ---------------------------------------------------------------- folders and files (POSIX) */

static void set_status(Explorer *explorer, bool error, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(3);

static void set_status(Explorer *explorer, bool error, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(explorer->status, sizeof explorer->status, format, args);
    va_end(args);
    explorer->status_error = error;
    SDL_Log("%s", explorer->status);
}

/* Why Android may have said "Permission denied", and what to do. */
static const char *advice(const Explorer *explorer, int error)
{
    if (error != EACCES && error != EPERM) return "";
    if (explorer->access != ACCESS_GRANTED) {
        return explorer->mode == MODE_ALL_FILES ? " Turn on All files access." : " Allow the storage permission.";
    }
    return " Android keeps some folders private, like Android/data and other apps' own folders.";
}

static void join(char *out, size_t size, const char *folder, const char *name)
{
    if (SDL_strcmp(folder, "/") == 0) SDL_snprintf(out, size, "/%s", name);
    else SDL_snprintf(out, size, "%s/%s", folder, name);
}

static int compare_entries(const void *a, const void *b)
{
    const Entry *x = (const Entry *)a, *y = (const Entry *)b;
    if (x->folder != y->folder) return x->folder ? -1 : 1;
    int order = SDL_strcasecmp(x->name, y->name);
    return order != 0 ? order : SDL_strcmp(x->name, y->name);
}

/* Reads the folder on screen again with opendir(), readdir() and stat(). */
static void reload(Explorer *explorer)
{
    explorer->count = explorer->folders = explorer->files = 0;
    DIR *dir = opendir(explorer->path);
    explorer->open_error = dir == NULL ? errno : 0;
    if (dir == NULL) return;
    struct dirent *item;
    while ((item = readdir(dir)) != NULL) {
        if (SDL_strcmp(item->d_name, ".") == 0 || SDL_strcmp(item->d_name, "..") == 0) continue;
        if (item->d_name[0] == '.' && !explorer->show_hidden) continue;
        if (explorer->count == explorer->capacity) {
            int capacity = explorer->capacity ? explorer->capacity * 2 : 256;
            Entry *grown = (Entry *)SDL_realloc(explorer->entries, (size_t)capacity * sizeof(Entry));
            if (grown == NULL) break;
            explorer->entries = grown;
            explorer->capacity = capacity;
        }
        Entry *entry = &explorer->entries[explorer->count++];
        SDL_zerop(entry);
        SDL_strlcpy(entry->name, item->d_name, sizeof entry->name);
        char path[PATH_SIZE];
        join(path, sizeof path, explorer->path, item->d_name);
        struct stat info;
        /* stat() follows symbolic links; a broken link still has its own lstat(). */
        if (stat(path, &info) == 0 || lstat(path, &info) == 0) {
            entry->folder = S_ISDIR(info.st_mode);
            entry->size = (long long)info.st_size;
            entry->modified = info.st_mtime;
            entry->mode = info.st_mode;
        } else {
            entry->folder = item->d_type == DT_DIR;
            entry->size = -1;
        }
        if (entry->folder) explorer->folders++;
        else explorer->files++;
    }
    closedir(dir);
    SDL_qsort(explorer->entries, (size_t)explorer->count, sizeof(Entry), compare_entries);
}

/* Shows another folder; `remember` puts the current one on the Back history. */
static void go_to(Explorer *explorer, const char *path, bool remember)
{
    if (remember && SDL_strcmp(path, explorer->path) != 0) {
        if (explorer->history_count == HISTORY_SIZE) {
            SDL_memmove(explorer->history[0], explorer->history[1], sizeof explorer->history[0] * (HISTORY_SIZE - 1));
            explorer->history_count--;
        }
        SDL_strlcpy(explorer->history[explorer->history_count++], explorer->path, PATH_SIZE);
    }
    SDL_strlcpy(explorer->path, path, sizeof explorer->path);
    explorer->status[0] = '\0';
    reload(explorer);
}

static void go_up(Explorer *explorer)
{
    char parent[PATH_SIZE];
    SDL_strlcpy(parent, explorer->path, sizeof parent);
    char *slash = SDL_strrchr(parent, '/');
    if (slash == NULL) return;
    if (slash == parent) parent[1] = '\0'; /* the parent of /storage is / */
    else *slash = '\0';
    go_to(explorer, parent, true);
}

/* The Back key: closes the preview, then walks back through the folders. Returns false when there is nothing left. */
static bool go_back(Explorer *explorer)
{
    if (explorer->previewing) {
        explorer->previewing = false;
        return true;
    }
    if (explorer->history_count == 0) return false;
    char previous[PATH_SIZE];
    SDL_strlcpy(previous, explorer->history[--explorer->history_count], sizeof previous);
    go_to(explorer, previous, false);
    return true;
}

static void make_folder(Explorer *explorer)
{
    char name[64], path[PATH_SIZE];
    for (int number = 1; number < 100; number++) {
        if (number == 1) SDL_strlcpy(name, "New folder", sizeof name);
        else SDL_snprintf(name, sizeof name, "New folder %d", number);
        join(path, sizeof path, explorer->path, name);
        if (mkdir(path, 0775) == 0) {
            set_status(explorer, false, "Created \"%s\"", name);
            reload(explorer);
            return;
        }
        if (errno != EEXIST) break;
    }
    int error = errno;
    set_status(explorer, true, "Could not create a folder here: %s.%s", strerror(error), advice(explorer, error));
}

static void human_size(long long bytes, char *out, size_t size)
{
    static const char *const units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = (double)bytes;
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        unit++;
    }
    if (bytes < 0) SDL_strlcpy(out, "?", size);
    else if (unit == 0) SDL_snprintf(out, size, "%lld B", bytes);
    else SDL_snprintf(out, size, "%.1f %s", value, units[unit]);
}

static void date_text(time_t when, char *out, size_t size)
{
    struct tm *local = localtime(&when);
    if (when == 0 || local == NULL) SDL_strlcpy(out, "", size);
    else strftime(out, size, "%Y-%m-%d %H:%M", local);
}

/* "-rw-rw----": the file type and the owner, group and others permissions, as ls -l shows them. */
static void mode_text(mode_t mode, char *out)
{
    const char *letters = "rwxrwxrwx";
    out[0] = S_ISDIR(mode) ? 'd' : S_ISLNK(mode) ? 'l' : '-';
    for (int i = 0; i < 9; i++) out[i + 1] = (mode & (1u << (8 - i))) ? letters[i] : '-';
    out[10] = '\0';
}

/* Reads the first bytes with fopen() and fread(): as text when they look like text, else as a hex dump. */
static void open_preview(Explorer *explorer, const Entry *entry)
{
    explorer->previewing = true;
    explorer->preview = *entry;
    explorer->preview_text[0] = '\0';
    char path[PATH_SIZE];
    join(path, sizeof path, explorer->path, entry->name);
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        int error = errno;
        SDL_snprintf(explorer->preview_text, sizeof explorer->preview_text, "Cannot read this file: %s.%s", strerror(error), advice(explorer, error));
        return;
    }
    unsigned char bytes[PREVIEW_BYTES];
    size_t count = fread(bytes, 1, sizeof bytes, file);
    fclose(file);
    if (count == 0) {
        SDL_strlcpy(explorer->preview_text, "(empty file)", sizeof explorer->preview_text);
        return;
    }
    size_t odd = 0;
    bool zero = false;
    for (size_t i = 0; i < count; i++) {
        if (bytes[i] == 0) zero = true;
        else if (bytes[i] < 0x20 && bytes[i] != '\n' && bytes[i] != '\r' && bytes[i] != '\t') odd++;
    }
    char *out = explorer->preview_text;
    size_t used = 0, room = sizeof explorer->preview_text;
    if (!zero && odd * 20 < count) {
        /* Text: drop '\r', show tabs as spaces. Other bytes are kept, so UTF-8 stays intact. */
        for (size_t i = 0; i < count && used + 2 < room; i++) {
            if (bytes[i] == '\r') continue;
            out[used++] = (bytes[i] == '\t' || (bytes[i] < 0x20 && bytes[i] != '\n')) ? ' ' : (char)bytes[i];
        }
        out[used] = '\0';
        if (count == sizeof bytes) SDL_strlcat(out, "\n...", room);
        return;
    }
    /* Binary: offset, 8 bytes in hex, and the same bytes as ASCII. */
    size_t shown = SDL_min(count, (size_t)256);
    for (size_t row = 0; row < shown && used + 64 < room; row += 8) {
        used += (size_t)SDL_snprintf(out + used, room - used, "%04X ", (unsigned)row);
        for (size_t i = row; i < row + 8; i++) {
            if (i < shown) used += (size_t)SDL_snprintf(out + used, room - used, "%02X ", bytes[i]);
            else used += (size_t)SDL_snprintf(out + used, room - used, "   ");
        }
        for (size_t i = row; i < row + 8 && i < shown; i++) out[used++] = (bytes[i] >= 0x20 && bytes[i] < 0x7F) ? (char)bytes[i] : '.';
        out[used++] = '\n';
        out[used] = '\0';
    }
}

static bool confirm(SDL_Window *window, const char *title, const char *message, const char *yes)
{
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, yes},
    };
    const SDL_MessageBoxData data = {SDL_MESSAGEBOX_WARNING, window, title, message, SDL_arraysize(buttons), buttons, NULL};
    int pressed = 0;
    return SDL_ShowMessageBox(&data, &pressed) && pressed == 1;
}

/* Deletes the previewed file with remove(), after asking. */
static void delete_previewed(SDL_Window *window, Explorer *explorer)
{
    char path[PATH_SIZE], message[PATH_SIZE + 64];
    join(path, sizeof path, explorer->path, explorer->preview.name);
    SDL_snprintf(message, sizeof message, "Delete %s? This cannot be undone.", path);
    if (!confirm(window, "Delete file", message, "Delete")) return;
    if (remove(path) != 0) {
        int error = errno;
        set_status(explorer, true, "Could not delete %s: %s.%s", explorer->preview.name, strerror(error), advice(explorer, error));
    } else {
        set_status(explorer, false, "Deleted %s", explorer->preview.name);
    }
    explorer->previewing = false;
    reload(explorer);
}

/* Storage, Download, Documents, DCIM, and the app's own private folder. */
static void add_shortcut(Explorer *explorer, const char *label, const char *path)
{
    struct stat info;
    if (path == NULL || stat(path, &info) != 0 || !S_ISDIR(info.st_mode)) return;
    if (explorer->shortcut_count == (int)SDL_arraysize(explorer->shortcuts)) return;
    Shortcut *shortcut = &explorer->shortcuts[explorer->shortcut_count++];
    SDL_strlcpy(shortcut->label, label, sizeof shortcut->label);
    SDL_strlcpy(shortcut->path, path, sizeof shortcut->path);
}

/* ---------------------------------------------------------------- drawing */

enum { BUTTON_UP, BUTTON_NEW_FOLDER, BUTTON_HIDDEN, BUTTON_ACCESS, BUTTON_SETTINGS, BUTTON_CLOSE, BUTTON_DELETE, BUTTON_COUNT };

/* Sizes from the screen: unit is 1/360 of the short side (at most 480 dp, see layout); text uses SDL's 8x8 debug font at whole scales, so it stays sharp. */
typedef struct {
    SDL_Renderer *renderer;
    float width, height, unit, margin;
    float text_scale, small_scale, title_scale;
    float scroll;         /* how far the page is scrolled up, in pixels */
    float content_height; /* height of the whole page, for limiting the scroll */
    SDL_FRect buttons[BUTTON_COUNT];
    bool button_visible[BUTTON_COUNT];
    SDL_FRect shortcuts[6];
    float list_top;   /* where the first row is, in page coordinates (without the scroll) */
    float row_height;
} Screen;

static void layout(Screen *screen, int width, int height, float density)
{
    screen->width = (float)width;
    screen->height = (float)height;
    /* 1/360 of the short side. A tablet's short side counts as at most 480 dp (density is pixels
       per dp), so buttons and text keep a phone-like size and the extra room shows more content. */
    screen->unit = SDL_min((float)SDL_min(width, height), 480.0f * SDL_max(1.0f, density)) / 360.0f;
    /* The page is a column at most 540 units wide, centred: lines stay readable on a tablet or a phone on its side. */
    screen->margin = SDL_max(12.0f * screen->unit, (screen->width - 540.0f * screen->unit) / 2);
    screen->text_scale = SDL_max(1.0f, SDL_roundf(screen->unit));
    screen->small_scale = SDL_max(1.0f, SDL_roundf(screen->unit * 0.75f));
    screen->title_scale = SDL_max(2.0f, SDL_roundf(2.0f * screen->unit));
    screen->row_height = 48.0f * screen->unit;
}

static void set_colour(SDL_Renderer *renderer, Uint32 rgb)
{
    SDL_SetRenderDrawColor(renderer, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255);
}

static void fill(SDL_Renderer *renderer, float x, float y, float w, float h, Uint32 rgb)
{
    SDL_FRect rect = {x, y, w, h};
    set_colour(renderer, rgb);
    SDL_RenderFillRect(renderer, &rect);
}

/*
 * Draws text from (x, y) in lines of at most `columns` characters, breaking at spaces when it
 * can and at '\n'. Returns the height used. With draw false it only measures.
 */
static float draw_wrapped(SDL_Renderer *renderer, const char *text, float x, float y, float scale, int columns, bool draw)
{
    float line_height = 11.0f * scale;
    float top = y;
    const char *p = text;
    char line[512];
    columns = SDL_max(columns, 4);
    do {
        const char *end = p, *space = NULL;
        int count = 0;
        while (*end != '\0' && *end != '\n' && count < columns) {
            if (*end == ' ') space = end;
            do end++; while ((*end & 0xC0) == 0x80); /* skip the rest of a UTF-8 character */
            count++;
        }
        if (*end != '\0' && *end != '\n' && *end != ' ' && space != NULL && space > p) end = space;
        if (draw) {
            size_t length = SDL_min((size_t)(end - p), sizeof line - 1);
            SDL_memcpy(line, p, length);
            line[length] = '\0';
            SDL_SetRenderScale(renderer, scale, scale);
            SDL_RenderDebugText(renderer, x / scale, y / scale, line);
            SDL_SetRenderScale(renderer, 1.0f, 1.0f);
        }
        y += line_height;
        p = (*end == ' ' || *end == '\n') ? end + 1 : end;
    } while (*p != '\0');
    return y - top;
}

static int columns_for(float width, float scale)
{
    return (int)(width / (8.0f * scale));
}

/* One line, cut to fit `width` with "..." at the end. */
static void draw_line(SDL_Renderer *renderer, const char *text, float x, float y, float scale, float width)
{
    int columns = SDL_max(columns_for(width, scale), 4);
    char line[300];
    if ((int)SDL_utf8strlen(text) <= columns) {
        SDL_strlcpy(line, text, sizeof line);
    } else {
        SDL_utf8strlcpy(line, text, (size_t)SDL_min(columns - 2, (int)sizeof line - 4));
        SDL_strlcat(line, "...", sizeof line);
    }
    SDL_SetRenderScale(renderer, scale, scale);
    SDL_RenderDebugText(renderer, x / scale, y / scale, line);
    SDL_SetRenderScale(renderer, 1.0f, 1.0f);
}

/* A filled button with a centred label; remembers where it is for taps. Returns its rectangle. */
static SDL_FRect draw_button(Screen *screen, int id, float x, float y, float w, const char *label, Uint32 colour)
{
    float h = 36 * screen->unit;
    SDL_FRect rect = {x, y, w, h};
    if (id >= 0) {
        screen->buttons[id] = rect;
        screen->button_visible[id] = true;
    }
    fill(screen->renderer, x, y, w, h, colour);
    float scale = screen->text_scale;
    float label_width = SDL_min((float)SDL_utf8strlen(label) * 8 * scale, w - 8 * screen->unit);
    set_colour(screen->renderer, 0xffffff);
    draw_line(screen->renderer, label, x + (w - label_width) / 2, y + (h - 8 * scale) / 2, scale, w - 8 * screen->unit);
    return rect;
}

static float button_width(const Screen *screen, const char *label)
{
    return (float)SDL_utf8strlen(label) * 8 * screen->text_scale + 20 * screen->unit;
}

/* Icon colour from the file's extension. */
static Uint32 file_colour(const char *name)
{
    const char *dot = SDL_strrchr(name, '.');
    if (dot == NULL) return 0x8a94a6;
    static const struct { const char *extensions; Uint32 colour; } kinds[] = {
        {".jpg.jpeg.png.gif.webp.bmp.heic.svg.", 0x4caf50},  /* pictures */
        {".mp3.ogg.wav.flac.m4a.opus.aac.mid.", 0xab47bc},   /* sound */
        {".mp4.mkv.webm.3gp.avi.mov.", 0xe5534b},            /* video */
        {".txt.md.c.h.cpp.hpp.json.xml.csv.log.ini.html.", 0x5c9dff}, /* text */
        {".zip.tar.gz.xz.7z.rar.apk.aab.", 0xf0a030},        /* archives and apps */
        {".pdf.doc.docx.odt.xls.xlsx.ppt.pptx.", 0xef6c00},  /* documents */
    };
    char key[16];
    SDL_snprintf(key, sizeof key, "%s.", dot);
    for (char *c = key; *c != '\0'; c++) *c = (char)SDL_tolower((unsigned char)*c);
    for (size_t i = 0; i < SDL_arraysize(kinds); i++) {
        if (SDL_strstr(kinds[i].extensions, key) != NULL) return kinds[i].colour;
    }
    return 0x8a94a6;
}

static float draw_access_card(Screen *screen, const Explorer *explorer, float y)
{
    SDL_Renderer *renderer = screen->renderer;
    float unit = screen->unit, margin = screen->margin, inner = screen->width - 2 * margin;
    const char *message, *action = NULL;
    if (explorer->access == ACCESS_ASKING) {
        message = "Waiting for the storage permission...";
    } else if (explorer->mode == MODE_ALL_FILES) {
        message = "Android 11 and newer show this app only its own files and the folders. To see and change every file, "
                  "turn on All files access for it.";
        action = "Allow all files access";
    } else {
        message = "Reading the phone's storage needs the \"Files and media\" permission. If you turn it on in App settings, tap Ask again.";
        action = "Ask again";
    }
    int columns = columns_for(inner - 24 * unit, screen->text_scale);
    float text_height = draw_wrapped(renderer, message, 0, 0, screen->text_scale, columns, false);
    float height = text_height + 20 * unit + (action ? 46 * unit : 0);
    fill(renderer, margin, y, inner, height, 0x2a2416);
    fill(renderer, margin, y, 5 * unit, height, 0xe0a030);
    set_colour(renderer, 0xf2e8d8);
    draw_wrapped(renderer, message, margin + 14 * unit, y + 10 * unit, screen->text_scale, columns, true);
    if (action != NULL) {
        float x = margin + 14 * unit, button_y = y + text_height + 20 * unit;
        float w = SDL_min(button_width(screen, action), inner - 24 * unit);
        draw_button(screen, BUTTON_ACCESS, x, button_y, w, action, 0x3d7eff);
        if (explorer->mode == MODE_RUNTIME && x + w + 8 * unit + button_width(screen, "App settings") < margin + inner) {
            draw_button(screen, BUTTON_SETTINGS, x + w + 8 * unit, button_y, button_width(screen, "App settings"), "App settings", 0x4a5568);
        }
    }
    return height + 10 * unit;
}

static void draw_preview(Screen *screen, const Explorer *explorer)
{
    SDL_Renderer *renderer = screen->renderer;
    float unit = screen->unit, margin = screen->margin, scale = screen->text_scale;
    float inner = screen->width - 2 * margin;
    int columns = columns_for(inner, scale);
    float y = 12.0f * unit - screen->scroll; /* margin is the side margin: it grows on wide screens */
    const Entry *entry = &explorer->preview;

    float x = margin;
    x += draw_button(screen, BUTTON_CLOSE, x, y, button_width(screen, "< Back"), "< Back", 0x4a5568).w + 8 * unit;
    draw_button(screen, BUTTON_DELETE, x, y, button_width(screen, "Delete"), "Delete", 0xb03a3a);
    y += 36 * unit + 12 * unit;

    set_colour(renderer, 0xffffff);
    float heading = SDL_roundf(scale * 1.5f);
    y += draw_wrapped(renderer, entry->name, margin, y, heading, columns_for(inner, heading), true);
    y += 6 * unit;

    char size[32], date[32], mode[12], line[PATH_SIZE + 32];
    human_size(entry->size, size, sizeof size);
    date_text(entry->modified, date, sizeof date);
    mode_text(entry->mode, mode);
    set_colour(renderer, 0x8a94a6);
    SDL_snprintf(line, sizeof line, "%s (%lld bytes)\nModified %s\n%s\nIn %s", size, entry->size, date, mode, explorer->path);
    y += draw_wrapped(renderer, line, margin, y, screen->small_scale, columns_for(inner, screen->small_scale), true);
    y += 10 * unit;

    /* The contents, in a dark box. */
    float pad = 8 * unit;
    float text_height = draw_wrapped(renderer, explorer->preview_text, 0, 0, scale, columns_for(inner - 2 * pad, scale), false);
    fill(renderer, margin, y, inner, text_height + 2 * pad, 0x0a0d12);
    set_colour(renderer, 0xd8dee8);
    draw_wrapped(renderer, explorer->preview_text, margin + pad, y + pad, scale, columns_for(inner - 2 * pad, scale), true);
    y += text_height + 2 * pad;
    (void)columns;
    screen->content_height = y + screen->scroll + 12.0f * unit;
}

static void draw_folder(Screen *screen, const Explorer *explorer)
{
    SDL_Renderer *renderer = screen->renderer;
    float unit = screen->unit, margin = screen->margin, scale = screen->text_scale;
    float inner = screen->width - 2 * margin;
    float y = 12.0f * unit - screen->scroll; /* margin is the side margin: it grows on wide screens */

    set_colour(renderer, 0xffffff);
    y += draw_wrapped(renderer, "Files", margin, y, screen->title_scale, columns_for(inner, screen->title_scale), true);
    y += 4 * unit;

    /* Shortcuts, flowing onto more lines when they do not fit. */
    float x = margin;
    for (int i = 0; i < explorer->shortcut_count; i++) {
        const Shortcut *shortcut = &explorer->shortcuts[i];
        float w = button_width(screen, shortcut->label);
        if (x > margin && x + w > margin + inner) {
            x = margin;
            y += 36 * unit + 6 * unit;
        }
        bool here = SDL_strcmp(shortcut->path, explorer->path) == 0;
        screen->shortcuts[i] = draw_button(screen, -1, x, y, w, shortcut->label, here ? 0x3d7eff : 0x263042);
        x += w + 6 * unit;
    }
    y += 36 * unit + 10 * unit;

    if (explorer->access != ACCESS_GRANTED) y += draw_access_card(screen, explorer, y);

    /* Where we are, and the folder's own buttons. */
    set_colour(renderer, 0x7fb0ff);
    y += draw_wrapped(renderer, explorer->path, margin, y, scale, columns_for(inner, scale), true);
    y += 6 * unit;
    x = margin;
    x += draw_button(screen, BUTTON_UP, x, y, button_width(screen, "Up"), "Up", 0x263042).w + 6 * unit;
    x += draw_button(screen, BUTTON_NEW_FOLDER, x, y, button_width(screen, "New folder"), "New folder", 0x263042).w + 6 * unit;
    const char *hidden = explorer->show_hidden ? "Hidden: on" : "Hidden: off";
    draw_button(screen, BUTTON_HIDDEN, x, y, button_width(screen, hidden), hidden, 0x263042);
    y += 36 * unit + 8 * unit;

    char summary[512];
    if (explorer->open_error != 0) {
        SDL_snprintf(summary, sizeof summary, "Cannot open this folder: %s.%s", strerror(explorer->open_error), advice(explorer, explorer->open_error));
        set_colour(renderer, 0xff7a7a);
    } else {
        SDL_snprintf(summary, sizeof summary, "%d folder%s, %d file%s", explorer->folders, explorer->folders == 1 ? "" : "s",
                     explorer->files, explorer->files == 1 ? "" : "s");
        set_colour(renderer, 0x8a94a6);
    }
    y += draw_wrapped(renderer, summary, margin, y, screen->small_scale, columns_for(inner, screen->small_scale), true);
    if (explorer->status[0] != '\0') {
        set_colour(renderer, explorer->status_error ? 0xff7a7a : 0x8fe0a8);
        y += draw_wrapped(renderer, explorer->status, margin, y, screen->small_scale, columns_for(inner, screen->small_scale), true);
    }
    y += 6 * unit;

    /* The rows. Only the visible ones are drawn: a camera folder can hold thousands of files. */
    float row = screen->row_height;
    screen->list_top = y + screen->scroll;
    for (int i = 0; i < explorer->count; i++, y += row) {
        if (y + row < 0 || y > screen->height) continue;
        const Entry *entry = &explorer->entries[i];
        if (i % 2 == 1) fill(renderer, margin, y, inner, row, 0x141a24);
        float icon = 26 * unit, icon_x = margin + 8 * unit, icon_y = y + (row - icon) / 2;
        if (entry->folder) {
            fill(renderer, icon_x, icon_y, icon * 0.45f, icon * 0.2f, 0xd9a43a); /* the tab */
            fill(renderer, icon_x, icon_y + icon * 0.15f, icon, icon * 0.75f, 0xf0bf4c);
        } else {
            fill(renderer, icon_x + icon * 0.15f, icon_y, icon * 0.7f, icon, file_colour(entry->name));
        }
        float text_x = icon_x + icon + 12 * unit, text_width = margin + inner - text_x - 8 * unit;
        float name_y = y + row / 2 - 9 * scale;
        set_colour(renderer, 0xe8ecf2);
        draw_line(renderer, entry->name, text_x, name_y, scale, text_width);
        char detail[96], size[32], date[32];
        date_text(entry->modified, date, sizeof date);
        if (entry->folder) {
            SDL_snprintf(detail, sizeof detail, "Folder  %s", date);
        } else {
            human_size(entry->size, size, sizeof size);
            SDL_snprintf(detail, sizeof detail, "%s  %s", size, date);
        }
        set_colour(renderer, 0x8a94a6);
        draw_line(renderer, detail, text_x, name_y + 11 * scale, screen->small_scale, text_width);
    }
    if (explorer->count == 0 && explorer->open_error == 0) {
        set_colour(renderer, 0x8a94a6);
        y += draw_wrapped(renderer, "This folder is empty.", margin, y, scale, columns_for(inner, scale), true);
    }
    screen->content_height = y + screen->scroll + 12.0f * unit;
}

static void draw(Screen *screen, const Explorer *explorer)
{
    SDL_zeroa(screen->button_visible);
    set_colour(screen->renderer, 0x10141c);
    SDL_RenderClear(screen->renderer);
    if (explorer->previewing) draw_preview(screen, explorer);
    else draw_folder(screen, explorer);
    SDL_RenderPresent(screen->renderer);
}

static void scroll_by(Screen *screen, float pixels)
{
    float limit = SDL_max(0.0f, screen->content_height - screen->height);
    screen->scroll = SDL_clamp(screen->scroll + pixels, 0.0f, limit);
}

static bool hit(const Screen *screen, int id, SDL_FPoint point)
{
    return screen->button_visible[id] && SDL_PointInRectFloat(&point, &screen->buttons[id]);
}

/* A tap at `point` (screen pixels). */
static void tap(SDL_Window *window, Screen *screen, Explorer *explorer, SDL_FPoint point)
{
    if (explorer->previewing) {
        if (hit(screen, BUTTON_CLOSE, point)) explorer->previewing = false;
        else if (hit(screen, BUTTON_DELETE, point)) delete_previewed(window, explorer);
        if (!explorer->previewing) screen->scroll = 0;
        return;
    }
    if (hit(screen, BUTTON_UP, point)) go_up(explorer);
    else if (hit(screen, BUTTON_NEW_FOLDER, point)) make_folder(explorer);
    else if (hit(screen, BUTTON_HIDDEN, point)) {
        explorer->show_hidden = !explorer->show_hidden;
        reload(explorer);
        return;
    } else if (hit(screen, BUTTON_ACCESS, point)) {
        request_access(explorer);
        return;
    } else if (hit(screen, BUTTON_SETTINGS, point)) {
        open_app_settings();
        return;
    } else {
        for (int i = 0; i < explorer->shortcut_count; i++) {
            if (SDL_PointInRectFloat(&point, &screen->shortcuts[i])) {
                go_to(explorer, explorer->shortcuts[i].path, true);
                screen->scroll = 0;
                return;
            }
        }
        /* A row: its index from the position, since rows are all the same height. */
        float offset = point.y + screen->scroll - screen->list_top;
        int index = offset >= 0 ? (int)(offset / screen->row_height) : -1;
        if (index < 0 || index >= explorer->count) return;
        Entry entry = explorer->entries[index]; /* a copy: go_to() reloads the list */
        if (entry.folder) {
            char path[PATH_SIZE];
            join(path, sizeof path, explorer->path, entry.name);
            go_to(explorer, path, true);
        } else {
            open_preview(explorer, &entry);
        }
    }
    screen->scroll = 0;
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 0, 0, SDL_WINDOW_FULLSCREEN, &window, &renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    Screen screen;
    SDL_zero(screen);
    screen.renderer = renderer;
    int width = 0, height = 0;
    SDL_GetRenderOutputSize(renderer, &width, &height);
    layout(&screen, width, height, SDL_GetWindowDisplayScale(window));

    static Explorer explorer; /* static: the history and preview take about 50 KB */
    char root[PATH_SIZE], path[PATH_SIZE];
    if (!storage_root(root, sizeof root)) SDL_strlcpy(root, "/", sizeof root);
    add_shortcut(&explorer, "Storage", root);
    const char *folders[] = {"Download", "Documents", "DCIM"};
    for (size_t i = 0; i < SDL_arraysize(folders); i++) {
        join(path, sizeof path, root, folders[i]);
        add_shortcut(&explorer, folders[i], path);
    }
#ifdef __ANDROID__
    add_shortcut(&explorer, "App files", SDL_GetAndroidInternalStoragePath()); /* private: /data/user/0/<package>/files */
#endif
    find_access(&explorer);
    go_to(&explorer, root, false);

    bool running = true, dragging = false;
    float drag_y = 0, drag_distance = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_EVENT_QUIT:
                    running = false;
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                    SDL_GetRenderOutputSize(renderer, &width, &height);
                    layout(&screen, width, height, SDL_GetWindowDisplayScale(window));
                    scroll_by(&screen, 0);
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) {
                        if (go_back(&explorer)) screen.scroll = 0;
                        else running = false;
                    } else if (event.key.key == SDLK_DOWN) {
                        scroll_by(&screen, screen.row_height);
                    } else if (event.key.key == SDLK_UP) {
                        scroll_by(&screen, -screen.row_height);
                    }
                    break;
                case SDL_EVENT_FINGER_DOWN:
                    dragging = true;
                    drag_y = event.tfinger.y * height;
                    drag_distance = 0;
                    break;
                case SDL_EVENT_FINGER_MOTION:
                    if (dragging) {
                        float y = event.tfinger.y * height;
                        scroll_by(&screen, drag_y - y);
                        drag_distance += SDL_fabsf(drag_y - y);
                        drag_y = y;
                    }
                    break;
                case SDL_EVENT_FINGER_UP: {
                    dragging = false;
                    SDL_FPoint point = {event.tfinger.x * width, event.tfinger.y * height};
                    if (drag_distance < 12 * screen.unit) tap(window, &screen, &explorer, point);
                    break;
                }
                case SDL_EVENT_DID_ENTER_FOREGROUND:
                    /* Back from the settings: All files access may be on now. */
                    if (explorer.mode == MODE_ALL_FILES) explorer.access = has_all_files_access() ? ACCESS_GRANTED : ACCESS_DENIED;
                    reload(&explorer);
                    break;
                default:
                    break;
            }
        }

#ifdef __ANDROID__
        /* The permission answer arrives from another thread; act on it here. */
        int answer = SDL_GetAtomicInt(&permission_answer);
        if (explorer.access == ACCESS_ASKING && answer != 0) {
            if (answer == 1 && explorer.asking_step == 0) {
                ask_permission(&explorer, 1); /* READ granted: WRITE (same group) is granted without a dialog */
            } else {
                /* READ is what browsing needs; without WRITE only creating and deleting fail. */
                explorer.access = (answer == 1 || explorer.asking_step == 1) ? ACCESS_GRANTED : ACCESS_DENIED;
                reload(&explorer);
            }
        }
#endif
        draw(&screen, &explorer);
    }

    SDL_free(explorer.entries);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
