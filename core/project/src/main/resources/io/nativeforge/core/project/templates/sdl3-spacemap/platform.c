/*
 * Storage folders, free space and the storage permission. On Android through SDL and JNI;
 * on a computer the home folder stands in for the phone's storage.
 */
#include "spacemap.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

#ifdef __ANDROID__
#include <jni.h>
#endif

static storage_access access_state = ACCESS_GRANTED;

static bool is_folder(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

bool platform_disk_space(const char *path, uint64_t *total, uint64_t *free_bytes)
{
    struct statvfs info;
    if (statvfs(path, &info) != 0) return false;
    *total = (uint64_t)info.f_blocks * info.f_frsize;
    *free_bytes = (uint64_t)info.f_bavail * info.f_frsize;  /* what this app may still use */
    return true;
}

#ifdef __ANDROID__

static JNIEnv *jni(void) { return (JNIEnv *)SDL_GetAndroidJNIEnv(); }
static jobject activity(void) { return (jobject)SDL_GetAndroidActivity(); }

static bool failed(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionDescribe(env);
    (*env)->ExceptionClear(env);
    return true;
}

/* 28 inside NativeForge (classic permissions), 35 in an exported app (All files access). */
static int target_sdk(void)
{
    JNIEnv *env = jni();
    jobject self = activity();
    if (env == NULL || self == NULL) return 0;
    (*env)->PushLocalFrame(env, 8);
    jclass cls = (*env)->GetObjectClass(env, self);
    jobject info = (*env)->CallObjectMethod(env, self, (*env)->GetMethodID(env, cls, "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;"));
    int sdk = 0;
    if (!failed(env) && info != NULL) {
        sdk = (*env)->GetIntField(env, info, (*env)->GetFieldID(env, (*env)->GetObjectClass(env, info), "targetSdkVersion", "I"));
    }
    (*env)->PopLocalFrame(env, NULL);
    return sdk;
}

static bool uses_all_files_access(void) { return SDL_GetAndroidSDKVersion() >= 30 && target_sdk() >= 30; }

static bool has_all_files_access(void)
{
    JNIEnv *env = jni();
    if (env == NULL) return false;
    (*env)->PushLocalFrame(env, 4);
    jclass environment = (*env)->FindClass(env, "android/os/Environment");
    jboolean on = (*env)->CallStaticBooleanMethod(env, environment, (*env)->GetStaticMethodID(env, environment, "isExternalStorageManager", "()Z"));
    bool ok = !failed(env) && on;
    (*env)->PopLocalFrame(env, NULL);
    return ok;
}

/* Opens a settings page of this app, such as the All files access switch. */
static bool open_settings(const char *action)
{
    JNIEnv *env = jni();
    jobject self = activity();
    if (env == NULL || self == NULL) return false;
    (*env)->PushLocalFrame(env, 16);
    jclass cls = (*env)->GetObjectClass(env, self);
    jobject package = (*env)->CallObjectMethod(env, self, (*env)->GetMethodID(env, cls, "getPackageName", "()Ljava/lang/String;"));
    jclass uri_class = (*env)->FindClass(env, "android/net/Uri");
    jmethodID from_parts = (*env)->GetStaticMethodID(env, uri_class, "fromParts", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
    jobject uri = (*env)->CallStaticObjectMethod(env, uri_class, from_parts, (*env)->NewStringUTF(env, "package"), package, NULL);
    jclass intent_class = (*env)->FindClass(env, "android/content/Intent");
    jobject intent = (*env)->NewObject(env, intent_class, (*env)->GetMethodID(env, intent_class, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V"),
                                       (*env)->NewStringUTF(env, action), uri);
    bool ok = !failed(env);
    if (ok) {
        (*env)->CallVoidMethod(env, self, (*env)->GetMethodID(env, cls, "startActivity", "(Landroid/content/Intent;)V"), intent);
        ok = !failed(env);
    }
    (*env)->PopLocalFrame(env, NULL);
    return ok;
}

static SDL_AtomicInt answer;  /* 0 none yet, 1 granted, 2 denied: set on another thread */

static void SDLCALL on_permission(void *userdata, const char *permission, bool granted)
{
    (void)userdata;
    (void)permission;
    SDL_SetAtomicInt(&answer, granted ? 1 : 2);
}

static void ask_classic(void)
{
    SDL_SetAtomicInt(&answer, 0);
    access_state = ACCESS_ASKING;
    /* READ and WRITE are one group: a single dialog grants both. */
    if (!SDL_RequestAndroidPermission("android.permission.WRITE_EXTERNAL_STORAGE", on_permission, NULL)) access_state = ACCESS_DENIED;
}

const char *platform_storage_root(void)
{
    static char root[512];
    if (root[0] != '\0') return root;
    snprintf(root, sizeof root, "/sdcard");
    JNIEnv *env = jni();
    if (env == NULL) return root;
    (*env)->PushLocalFrame(env, 8);
    jclass environment = (*env)->FindClass(env, "android/os/Environment");
    jobject dir = (*env)->CallStaticObjectMethod(env, environment, (*env)->GetStaticMethodID(env, environment, "getExternalStorageDirectory", "()Ljava/io/File;"));
    if (!failed(env) && dir != NULL) {
        jstring path = (*env)->CallObjectMethod(env, dir, (*env)->GetMethodID(env, (*env)->GetObjectClass(env, dir), "getAbsolutePath", "()Ljava/lang/String;"));
        if (!failed(env) && path != NULL) {
            const char *utf = (*env)->GetStringUTFChars(env, path, NULL);
            if (utf != NULL) {
                snprintf(root, sizeof root, "%s", utf);
                (*env)->ReleaseStringUTFChars(env, path, utf);
            }
        }
    }
    (*env)->PopLocalFrame(env, NULL);
    return root;
}

void platform_begin_access(void)
{
    if (uses_all_files_access()) access_state = has_all_files_access() ? ACCESS_GRANTED : ACCESS_DENIED;
    else ask_classic();
}

storage_access platform_access(void)
{
    int got = SDL_GetAtomicInt(&answer);
    if (access_state == ACCESS_ASKING && got != 0) access_state = got == 1 ? ACCESS_GRANTED : ACCESS_DENIED;
    return access_state;
}

void platform_request_access(void)
{
    if (!uses_all_files_access()) ask_classic();
    else if (!open_settings("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION")) open_settings("android.settings.APPLICATION_DETAILS_SETTINGS");
}

void platform_refresh_access(void)
{
    if (uses_all_files_access()) access_state = has_all_files_access() ? ACCESS_GRANTED : ACCESS_DENIED;
}

#else  /* a computer */

const char *platform_storage_root(void)
{
    static char root[512];
    if (root[0] == '\0') {
        const char *home = SDL_GetUserFolder(SDL_FOLDER_HOME);
        snprintf(root, sizeof root, "%s", home != NULL ? home : "/");
        size_t length = strlen(root);
        if (length > 1 && root[length - 1] == '/') root[length - 1] = '\0';
    }
    return root;
}

void platform_begin_access(void) { access_state = ACCESS_GRANTED; }
storage_access platform_access(void) { return access_state; }
void platform_request_access(void) {}
void platform_refresh_access(void) {}

#endif

static void add_place(place *out, int *count, int max, const char *label, const char *path)
{
    if (*count >= max || !is_folder(path)) return;
    snprintf(out[*count].label, sizeof out[*count].label, "%s", label);
    snprintf(out[*count].path, sizeof out[*count].path, "%s", path);
    (*count)++;
}

int platform_places(place *out, int max)
{
    int count = 0;
    const char *root = platform_storage_root();
    char path[512];
    add_place(out, &count, max, "Whole storage", root);
    static const char *const folders[] = { "DCIM", "Download", "Pictures", "Movies", "Music", "Documents", "Android/media", "WhatsApp" };
    for (size_t i = 0; i < SDL_arraysize(folders); i++) {
        snprintf(path, sizeof path, "%s/%s", root, folders[i]);
        add_place(out, &count, max, folders[i], path);
    }
    /* SD cards and USB drives appear in /storage under their volume ID. */
    DIR *dir = opendir("/storage");
    if (dir != NULL) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            const char *name = entry->d_name;
            if (name[0] == '.' || strcmp(name, "emulated") == 0 || strcmp(name, "self") == 0) continue;
            char label[64];
            snprintf(label, sizeof label, "Card %s", name);
            snprintf(path, sizeof path, "/storage/%s", name);
            add_place(out, &count, max, label, path);
        }
        closedir(dir);
    }
#ifdef __ANDROID__
    const char *internal = SDL_GetAndroidInternalStoragePath();
    if (internal != NULL) {
        snprintf(path, sizeof path, "%s", internal);
        char *slash = strrchr(path, '/');
        if (slash != NULL) *slash = '\0';  /* the app's whole data folder, not only files/ */
        add_place(out, &count, max, "This app's data", path);
    }
#endif
    return count;
}
