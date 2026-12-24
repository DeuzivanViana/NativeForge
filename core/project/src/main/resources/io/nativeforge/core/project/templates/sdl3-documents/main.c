#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef __ANDROID__
#include <jni.h>
#endif

/*
 * Save text to Documents: type a note and save it as a .txt file in the phone's shared
 * Documents folder, where the Files app, a PC over USB and other apps can see it. The files
 * stay there when this app is uninstalled.
 *
 * Saving is plain C: mkdir(), fopen(), fputs(), opendir() and readdir() on an ordinary path such
 * as /storage/emulated/0/Documents/@PROJECT_NAME@. The only Android-specific parts are:
 *
 *  - Finding the folder: Environment.getExternalStoragePublicDirectory("Documents"), called
 *    through JNI (<jni.h>).
 *  - The permission. On Android 11 and newer an app may create files in Documents without any
 *    permission, but it cannot change files other apps made. Older phones, and programs run
 *    inside NativeForge (the IDE uses Android's classic storage model), need the "Files and
 *    media" permission (WRITE_EXTERNAL_STORAGE), which this program asks for with
 *    SDL_RequestAndroidPermission(). Exported apps declare it already: this project turns on
 *    Export > Permissions > Shared storage.
 */

#define TEXT_SIZE 4096
#define MAX_FILES 64

/* Whether the program may write to shared storage. */
enum {
    ACCESS_GRANTED, /* allowed, or no permission needed */
    ACCESS_ASKING,  /* the system dialog is up */
    ACCESS_DENIED   /* the user said no */
};

typedef struct {
    char name[128];
    long long size;
} SavedFile;

typedef struct {
    char folder[512];      /* Documents/<project name>, where the files go */
    int access;
    char text[TEXT_SIZE];  /* what the user typed */
    bool typing;           /* the on-screen keyboard is up */
    char status[600];      /* the result of the last action */
    bool status_error;
    SavedFile files[MAX_FILES];
    int file_count;
} App;

/* ---------------------------------------------------------------- Android (JNI) */

/* The answer to SDL_RequestAndroidPermission(). The callback may run on another thread, hence atomic. */
static SDL_AtomicInt permission_answer; /* 0 = none yet, 1 = granted, 2 = denied */

#ifdef __ANDROID__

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

/* Environment.getExternalStoragePublicDirectory("Documents").getAbsolutePath(), e.g. /storage/emulated/0/Documents. */
static bool documents_folder(char *out, size_t size)
{
    JNIEnv *env = jni();
    if (env == NULL) return false;
    (*env)->PushLocalFrame(env, 8);
    jclass environment = (*env)->FindClass(env, "android/os/Environment");
    jmethodID get_dir = (*env)->GetStaticMethodID(env, environment, "getExternalStoragePublicDirectory", "(Ljava/lang/String;)Ljava/io/File;");
    jobject dir = (*env)->CallStaticObjectMethod(env, environment, get_dir, (*env)->NewStringUTF(env, "Documents"));
    bool ok = false;
    if (!failed(env) && dir != NULL) {
        jmethodID get_path = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, dir), "getAbsolutePath", "()Ljava/lang/String;");
        jstring path = (jstring)(*env)->CallObjectMethod(env, dir, get_path);
        if (!failed(env) && path != NULL) {
            const char *utf = (*env)->GetStringUTFChars(env, path, NULL);
            if (utf != NULL) {
                SDL_strlcpy(out, utf, size);
                (*env)->ReleaseStringUTFChars(env, path, utf);
                ok = true;
            }
        }
    }
    (*env)->PopLocalFrame(env, NULL);
    return ok;
}

/* Opens this app's page in the system settings, where a permission refused for good can be turned on. */
static void open_app_settings(void)
{
    JNIEnv *env = jni();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == NULL || activity == NULL) return;
    (*env)->PushLocalFrame(env, 16);
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    jstring package = (jstring)(*env)->CallObjectMethod(env, activity, (*env)->GetMethodID(env, activity_class, "getPackageName", "()Ljava/lang/String;"));
    jclass uri_class = (*env)->FindClass(env, "android/net/Uri");
    jmethodID from_parts = (*env)->GetStaticMethodID(env, uri_class, "fromParts", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
    jobject uri = (*env)->CallStaticObjectMethod(env, uri_class, from_parts, (*env)->NewStringUTF(env, "package"), package, NULL);
    jclass intent_class = (*env)->FindClass(env, "android/content/Intent");
    jmethodID init = (*env)->GetMethodID(env, intent_class, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
    jobject intent = (*env)->NewObject(env, intent_class, init, (*env)->NewStringUTF(env, "android.settings.APPLICATION_DETAILS_SETTINGS"), uri);
    if (!failed(env)) {
        (*env)->CallVoidMethod(env, activity, (*env)->GetMethodID(env, activity_class, "startActivity", "(Landroid/content/Intent;)V"), intent);
        failed(env);
    }
    (*env)->PopLocalFrame(env, NULL);
}

/* Android 10 and older, and apps that target them (the IDE), need WRITE_EXTERNAL_STORAGE to write here. */
static bool needs_permission(void)
{
    return SDL_GetAndroidSDKVersion() < 30 || target_sdk() < 30;
}

static void ask_permission(App *app)
{
    app->access = ACCESS_ASKING;
    SDL_SetAtomicInt(&permission_answer, 0);
    if (!SDL_RequestAndroidPermission("android.permission.WRITE_EXTERNAL_STORAGE", on_permission, NULL)) app->access = ACCESS_DENIED;
}

#else /* not Android: use the computer's Documents folder */

static bool documents_folder(char *out, size_t size)
{
    const char *path = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME); /* when the desktop names no Documents folder */
    if (path != NULL) SDL_strlcpy(out, path, size);
    else if (home != NULL) SDL_snprintf(out, size, "%sDocuments", home);
    else return false;
    size_t length = SDL_strlen(out);
    if (length > 1 && out[length - 1] == '/') out[length - 1] = '\0';
    return true;
}

static void open_app_settings(void) {}
static bool needs_permission(void) { return false; }
static void ask_permission(App *app) { app->access = ACCESS_GRANTED; }

#endif

/* ---------------------------------------------------------------- files (standard C) */

static void set_status(App *app, bool error, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(3);

static void set_status(App *app, bool error, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(app->status, sizeof app->status, format, args);
    va_end(args);
    app->status_error = error;
    SDL_Log("%s", app->status);
}

/* Adds advice to an error from errno: what usually causes it in shared storage. */
static const char *advice(App *app, int error)
{
    if (error != EACCES && error != EPERM) return "";
    if (app->access != ACCESS_GRANTED) return " Allow the storage permission first.";
    return " Android lets an app write its own files in Documents, not files that other apps (or an earlier install of this one) made.";
}

/* mkdir -p for the last two levels: Documents itself may not exist on a new phone. */
static bool make_folder(App *app)
{
    char parent[512];
    SDL_strlcpy(parent, app->folder, sizeof parent);
    char *slash = SDL_strrchr(parent, '/');
    if (slash != NULL && slash != parent) {
        *slash = '\0';
        mkdir(parent, 0775); /* fails harmlessly when it exists */
    }
    if (mkdir(app->folder, 0775) == 0 || errno == EEXIST) return true;
    int error = errno;
    set_status(app, true, "Could not create %s: %s.%s", app->folder, strerror(error), advice(app, error));
    return false;
}

static int newest_first(const void *a, const void *b)
{
    return SDL_strcmp(((const SavedFile *)b)->name, ((const SavedFile *)a)->name);
}

/* Lists the .txt files in the folder with opendir() and readdir(). */
static void list_files(App *app)
{
    app->file_count = 0;
    DIR *dir = opendir(app->folder);
    if (dir == NULL) return; /* not created yet, or no permission */
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL && app->file_count < MAX_FILES) {
        size_t length = SDL_strlen(entry->d_name);
        if (length < 5 || SDL_strcmp(entry->d_name + length - 4, ".txt") != 0) continue;
        char path[768];
        SDL_snprintf(path, sizeof path, "%s/%s", app->folder, entry->d_name);
        struct stat info;
        if (stat(path, &info) != 0 || !S_ISREG(info.st_mode)) continue;
        SavedFile *file = &app->files[app->file_count++];
        SDL_strlcpy(file->name, entry->d_name, sizeof file->name);
        file->size = (long long)info.st_size;
    }
    closedir(dir);
    /* Names start with the date, so reverse name order puts the newest first. */
    SDL_qsort(app->files, (size_t)app->file_count, sizeof app->files[0], newest_first);
}

/* Writes the text to a new file named after the current time: note-2026-01-31_14-05-09.txt. */
static void save_new_file(App *app)
{
    if (!make_folder(app)) return;
    char name[64], path[768];
    time_t now = time(NULL);
    strftime(name, sizeof name, "note-%Y-%m-%d_%H-%M-%S.txt", localtime(&now));
    SDL_snprintf(path, sizeof path, "%s/%s", app->folder, name);
    FILE *file = fopen(path, "w");
    if (file == NULL) {
        int error = errno;
        set_status(app, true, "Could not save %s: %s.%s", path, strerror(error), advice(app, error));
        return;
    }
    fputs(app->text, file);
    fputc('\n', file);
    /* fclose() writes what is still buffered: check it too, a full disk shows up here. */
    if (fclose(file) != 0) {
        set_status(app, true, "Could not finish %s: %s", path, strerror(errno));
        return;
    }
    set_status(app, false, "Saved %d bytes to %s", (int)SDL_strlen(app->text) + 1, path);
    list_files(app);
}

/* Adds the text with a time stamp to the end of journal.txt ("a" mode creates it the first time). */
static void append_to_journal(App *app)
{
    if (!make_folder(app)) return;
    char path[768], stamp[32];
    SDL_snprintf(path, sizeof path, "%s/journal.txt", app->folder);
    FILE *file = fopen(path, "a");
    if (file == NULL) {
        int error = errno;
        set_status(app, true, "Could not open %s: %s.%s", path, strerror(error), advice(app, error));
        return;
    }
    time_t now = time(NULL);
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(file, "[%s]\n%s\n\n", stamp, app->text);
    long size = ftell(file);
    if (fclose(file) != 0) {
        set_status(app, true, "Could not finish %s: %s", path, strerror(errno));
        return;
    }
    set_status(app, false, "Added to %s (now %ld bytes)", path, size);
    list_files(app);
}

/* Reads a saved file back into the editor with fread(). */
static void open_file(App *app, const char *name)
{
    char path[768];
    SDL_snprintf(path, sizeof path, "%s/%s", app->folder, name);
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        int error = errno;
        set_status(app, true, "Could not open %s: %s.%s", path, strerror(error), advice(app, error));
        return;
    }
    size_t length = fread(app->text, 1, sizeof app->text - 1, file);
    bool more = fgetc(file) != EOF;
    fclose(file);
    app->text[length] = '\0';
    while (length > 0 && app->text[length - 1] == '\n') app->text[--length] = '\0';
    set_status(app, false, more ? "Opened the start of %s (it is longer than %d bytes)" : "Opened %s", path, TEXT_SIZE - 1);
}

/* Removes the last character, which may take several bytes in UTF-8. */
static void delete_last_character(char *text)
{
    size_t length = SDL_strlen(text);
    while (length > 0) {
        length--;
        bool first_byte = ((unsigned char)text[length] & 0xC0) != 0x80;
        text[length] = '\0';
        if (first_byte) break;
    }
}

static void type_text(App *app, const char *typed)
{
    SDL_strlcat(app->text, typed, sizeof app->text);
}

/* ---------------------------------------------------------------- drawing */

enum { BUTTON_SAVE, BUTTON_JOURNAL, BUTTON_CLEAR, BUTTON_ASK, BUTTON_SETTINGS, BUTTON_COUNT };

/* Sizes from the screen: unit is 1/360 of the short side (at most 480 dp, see layout); text uses SDL's 8x8 debug font at whole scales, so it stays sharp. */
typedef struct {
    SDL_Renderer *renderer;
    float width, height, unit, margin;
    float text_scale, title_scale;
    float scroll;         /* how far the page is scrolled up, in pixels */
    float content_height; /* height of the whole page, for limiting the scroll */
    SDL_FRect editor;     /* where to tap to type */
    SDL_FRect buttons[BUTTON_COUNT];
    bool button_visible[BUTTON_COUNT];
    SDL_FRect file_rows[MAX_FILES];
} Screen;

static void layout(Screen *screen, int width, int height, float density)
{
    screen->width = (float)width;
    screen->height = (float)height;
    /* 1/360 of the short side. A tablet's short side counts as at most 480 dp (density is pixels
       per dp), so buttons and text keep a phone-like size and the extra room shows more content. */
    screen->unit = SDL_min((float)SDL_min(width, height), 480.0f * SDL_max(1.0f, density)) / 360.0f;
    /* The page is a column at most 540 units wide, centred: lines stay readable on a tablet or a phone on its side. */
    screen->margin = SDL_max(16.0f * screen->unit, (screen->width - 540.0f * screen->unit) / 2);
    screen->text_scale = SDL_max(1.0f, SDL_roundf(screen->unit));
    screen->title_scale = SDL_max(2.0f, SDL_roundf(2.0f * screen->unit));
}

static void set_colour(SDL_Renderer *renderer, Uint32 rgb)
{
    SDL_SetRenderDrawColor(renderer, (Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255);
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

/* A filled button with a centred label; remembers where it is for taps. */
static void draw_button(Screen *screen, int id, float x, float y, float w, const char *label, Uint32 colour)
{
    float h = 40 * screen->unit;
    screen->buttons[id] = (SDL_FRect){x, y, w, h};
    screen->button_visible[id] = true;
    set_colour(screen->renderer, colour);
    SDL_RenderFillRect(screen->renderer, &screen->buttons[id]);
    float scale = screen->text_scale;
    int columns = columns_for(w - 8 * screen->unit, scale);
    char text[64];
    SDL_utf8strlcpy(text, label, (size_t)SDL_clamp(columns + 1, 2, (int)sizeof text));
    float label_width = (float)SDL_utf8strlen(text) * 8 * scale;
    set_colour(screen->renderer, 0xffffff);
    draw_wrapped(screen->renderer, text, x + (w - label_width) / 2, y + (h - 8 * scale) / 2, scale, 64, true);
}

static void draw(Screen *screen, const App *app)
{
    SDL_Renderer *renderer = screen->renderer;
    float unit = screen->unit, margin = screen->margin, scale = screen->text_scale;
    float inner = screen->width - 2 * margin;
    int columns = columns_for(inner, scale);
    float y = 16.0f * unit - screen->scroll; /* margin is the side margin: it grows on wide screens */
    SDL_zeroa(screen->button_visible);
    set_colour(renderer, 0x10141c);
    SDL_RenderClear(renderer);

    set_colour(renderer, 0xffffff);
    y += draw_wrapped(renderer, "Save text to Documents", margin, y, screen->title_scale, columns_for(inner, screen->title_scale), true);
    set_colour(renderer, 0x8a94a6);
    y += draw_wrapped(renderer, "fopen() and fputs() into the phone's shared storage", margin, y, scale, columns, true);
    y += 10 * unit;
    set_colour(renderer, 0x7fb0ff);
    y += draw_wrapped(renderer, "Folder", margin, y, scale, columns, true);
    set_colour(renderer, 0xe8ecf2);
    y += draw_wrapped(renderer, app->folder[0] ? app->folder : "(no Documents folder found)", margin, y, scale, columns, true);
    y += 12 * unit;

    /* Permission card, only while access is missing. */
    if (app->access != ACCESS_GRANTED) {
        const char *message = app->access == ACCESS_ASKING
            ? "Waiting for the storage permission..."
            : "Writing to Documents needs the \"Files and media\" permission on this phone. Without it saving fails with \"Permission denied\". If you turn it on in App settings, tap Ask again.";
        float text_height = draw_wrapped(renderer, message, 0, 0, scale, columns_for(inner - 24 * unit, scale), false);
        float card_height = text_height + 20 * unit + (app->access == ACCESS_DENIED ? 50 * unit : 0);
        SDL_FRect card = {margin, y, inner, card_height};
        set_colour(renderer, 0x2a2416);
        SDL_RenderFillRect(renderer, &card);
        SDL_FRect bar = {margin, y, 5 * unit, card_height};
        set_colour(renderer, 0xe0a030);
        SDL_RenderFillRect(renderer, &bar);
        set_colour(renderer, 0xf2e8d8);
        draw_wrapped(renderer, message, margin + 14 * unit, y + 10 * unit, scale, columns_for(inner - 24 * unit, scale), true);
        if (app->access == ACCESS_DENIED) {
            float button_y = y + text_height + 20 * unit;
            float w = (inner - 34 * unit) / 2;
            draw_button(screen, BUTTON_ASK, margin + 14 * unit, button_y, w, "Ask again", 0x3d7eff);
            draw_button(screen, BUTTON_SETTINGS, margin + 24 * unit + w, button_y, w, "App settings", 0x4a5568);
        }
        y += card_height + 12 * unit;
    }

    /* The editor: a box with the text and, while typing, a blinking cursor. */
    set_colour(renderer, 0x7fb0ff);
    y += draw_wrapped(renderer, app->typing ? "Your text (typing)" : "Your text (tap to type)", margin, y, scale, columns, true);
    y += 4 * unit;
    char shown[TEXT_SIZE + 2];
    bool cursor = app->typing && (SDL_GetTicks() / 500) % 2 == 0;
    SDL_snprintf(shown, sizeof shown, "%s%s", app->text, cursor ? "_" : "");
    if (shown[0] == '\0') SDL_strlcpy(shown, " ", sizeof shown);
    float pad = 10 * unit;
    float text_height = draw_wrapped(renderer, shown, 0, 0, scale, columns_for(inner - 2 * pad, scale), false);
    screen->editor = (SDL_FRect){margin, y, inner, SDL_max(text_height, 6 * 11 * scale) + 2 * pad};
    set_colour(renderer, app->typing ? 0x23304a : 0x1b2230);
    SDL_RenderFillRect(renderer, &screen->editor);
    set_colour(renderer, app->typing ? 0x3d7eff : 0x2c3648);
    SDL_RenderRect(renderer, &screen->editor);
    set_colour(renderer, 0xe8ecf2);
    draw_wrapped(renderer, shown, margin + pad, y + pad, scale, columns_for(inner - 2 * pad, scale), true);
    y += screen->editor.h + 10 * unit;

    /* Actions. */
    float gap = 8 * unit, w = (inner - gap) / 2;
    draw_button(screen, BUTTON_SAVE, margin, y, w, "Save as new file", 0x2f9e5b);
    draw_button(screen, BUTTON_JOURNAL, margin + w + gap, y, w, "Add to journal", 0x3d7eff);
    y += 40 * unit + gap;
    draw_button(screen, BUTTON_CLEAR, margin, y, w, "Clear text", 0x4a5568);
    y += 40 * unit + 12 * unit;

    if (app->status[0] != '\0') {
        set_colour(renderer, app->status_error ? 0xff7a7a : 0x8fe0a8);
        y += draw_wrapped(renderer, app->status, margin, y, scale, columns, true);
        y += 12 * unit;
    }

    /* The files already in the folder; tap one to open it. */
    set_colour(renderer, 0xffffff);
    float heading_scale = SDL_roundf(scale * 1.5f);
    y += draw_wrapped(renderer, "Files in the folder", margin, y, heading_scale, columns_for(inner, heading_scale), true);
    y += 6 * unit;
    if (app->file_count == 0) {
        set_colour(renderer, 0x8a94a6);
        y += draw_wrapped(renderer, "None yet. Saved files show up here and in the Files app, under Documents.", margin, y, scale, columns, true);
    }
    for (int i = 0; i < app->file_count; i++) {
        float row_height = 36 * unit;
        screen->file_rows[i] = (SDL_FRect){margin, y, inner, row_height - 4 * unit};
        set_colour(renderer, 0x1b2230);
        SDL_RenderFillRect(renderer, &screen->file_rows[i]);
        char size[32];
        SDL_snprintf(size, sizeof size, "%lld B", app->files[i].size);
        float size_width = (float)SDL_strlen(size) * 8 * scale;
        char name[128];
        SDL_utf8strlcpy(name, app->files[i].name, (size_t)SDL_clamp(columns_for(inner - size_width - 30 * unit, scale) + 1, 2, (int)sizeof name));
        float text_y = y + (row_height - 4 * unit - 8 * scale) / 2;
        set_colour(renderer, 0xe8ecf2);
        draw_wrapped(renderer, name, margin + 10 * unit, text_y, scale, 200, true);
        set_colour(renderer, 0x8a94a6);
        draw_wrapped(renderer, size, margin + inner - 10 * unit - size_width, text_y, scale, 64, true);
        y += row_height;
    }
    screen->content_height = y + screen->scroll + 16.0f * unit;
    SDL_RenderPresent(renderer);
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

static void set_typing(SDL_Window *window, App *app, bool typing)
{
    if (typing == app->typing) return;
    app->typing = typing;
    if (typing) SDL_StartTextInput(window); /* shows the on-screen keyboard */
    else SDL_StopTextInput(window);
}

/* A tap at `point` (screen pixels). */
static void tap(SDL_Window *window, Screen *screen, App *app, SDL_FPoint point)
{
    if (SDL_PointInRectFloat(&point, &screen->editor)) {
        set_typing(window, app, true);
        return;
    }
    set_typing(window, app, false);
    if (hit(screen, BUTTON_SAVE, point)) save_new_file(app);
    else if (hit(screen, BUTTON_JOURNAL, point)) append_to_journal(app);
    else if (hit(screen, BUTTON_CLEAR, point)) app->text[0] = '\0';
    else if (hit(screen, BUTTON_ASK, point)) ask_permission(app);
    else if (hit(screen, BUTTON_SETTINGS, point)) open_app_settings();
    else {
        for (int i = 0; i < app->file_count; i++) {
            if (SDL_PointInRectFloat(&point, &screen->file_rows[i])) {
                open_file(app, app->files[i].name);
                break;
            }
        }
    }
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

    static App app; /* static: about 25 KB */
    SDL_strlcpy(app.text, "Hello from @PROJECT_NAME@!\nThis text was written with fopen() and fputs().", sizeof app.text);
    char documents[400];
    if (documents_folder(documents, sizeof documents)) {
        /* A folder of our own inside Documents, named after the project ('/' would make a subfolder). */
        char name[128];
        SDL_strlcpy(name, "@PROJECT_NAME@", sizeof name);
        for (char *c = name; *c != '\0'; c++) {
            if (*c == '/') *c = '_';
        }
        SDL_snprintf(app.folder, sizeof app.folder, "%s/%s", documents, name);
    }
    if (needs_permission()) ask_permission(&app);
    else app.access = ACCESS_GRANTED;
    list_files(&app);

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
                case SDL_EVENT_TEXT_INPUT: /* typed characters, already in UTF-8 */
                    type_text(&app, event.text.text);
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) {
                        if (app.typing) set_typing(window, &app, false);
                        else running = false;
                    } else if (app.typing && event.key.key == SDLK_BACKSPACE) {
                        delete_last_character(app.text);
                    } else if (app.typing && (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER)) {
                        type_text(&app, "\n");
                    } else if (event.key.key == SDLK_DOWN) {
                        scroll_by(&screen, 40 * screen.unit);
                    } else if (event.key.key == SDLK_UP) {
                        scroll_by(&screen, -40 * screen.unit);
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
                    if (drag_distance < 12 * screen.unit) tap(window, &screen, &app, point);
                    break;
                }
                case SDL_EVENT_DID_ENTER_FOREGROUND: /* other apps may have changed the folder */
                    list_files(&app);
                    break;
                default:
                    break;
            }
        }

        /* The permission answer arrives from another thread; act on it here. */
        int answer = SDL_GetAtomicInt(&permission_answer);
        if (app.access == ACCESS_ASKING && answer != 0) {
            app.access = answer == 1 ? ACCESS_GRANTED : ACCESS_DENIED;
            list_files(&app);
        }
        draw(&screen, &app);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
