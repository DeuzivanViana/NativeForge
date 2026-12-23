/*
 * The photo folder: DSC00001.JPG, DSC00002.JPG... in the app's own folder on shared storage,
 * which needs no permission. A photo leaves it when you share it or copy it to the gallery.
 */
#include "pixelcam.h"

#include <SDL3/SDL.h>
#include <stdlib.h>

#ifdef __ANDROID__
#include <jni.h>
#include <unistd.h>
#endif

static char folder[512];
static char **names;  /* sorted, from SDL_GlobDirectory() */
static int count;

static int compare_names(const void *a, const void *b)
{
    return SDL_strcmp(*(char *const *)a, *(char *const *)b);
}

static void refresh(void)
{
    SDL_free(names);
    count = 0;
    names = SDL_GlobDirectory(folder, "DSC*.JPG", 0, &count);
    if (names == NULL) count = 0;
    else SDL_qsort(names, (size_t)count, sizeof *names, compare_names);
}

static void path_of(const char *name, char *path, size_t size) { SDL_snprintf(path, size, "%s/%s", folder, name); }

void photos_open(void)
{
    const char *base = ".";
#ifdef __ANDROID__
    base = SDL_GetAndroidExternalStoragePath();
    if (base == NULL) base = SDL_GetAndroidInternalStoragePath();
    if (base == NULL) base = ".";
#endif
    SDL_snprintf(folder, sizeof folder, "%s/pixelcam", base);
    if (!SDL_CreateDirectory(folder)) SDL_Log("Could not create %s: %s", folder, SDL_GetError());
    refresh();
}

void photos_close(void)
{
    SDL_free(names);
    names = NULL;
    count = 0;
}

int photos_count(void) { return count; }
const char *photos_name(int index) { return index >= 0 && index < count ? names[index] : ""; }

bool photos_save(const void *data, size_t size, char *name, size_t name_size)
{
    /* One more than the last, so a deleted photo's name is not used again for an older one. */
    int number = count > 0 ? SDL_atoi(names[count - 1] + 3) + 1 : 1;
    SDL_snprintf(name, name_size, "DSC%05d.JPG", number);
    char path[640];
    path_of(name, path, sizeof path);
    if (!SDL_SaveFile(path, data, size)) {
        SDL_Log("Could not save %s: %s", path, SDL_GetError());
        SDL_RemovePath(path);  /* half a photo, if the storage is full */
        return false;
    }
    refresh();
    return true;
}

bool photos_load(int index, picture *out, size_t *file_size)
{
    *out = (picture){ 0 };
    if (index < 0 || index >= count) return false;
    char path[640];
    path_of(names[index], path, sizeof path);
    void *data = SDL_LoadFile(path, file_size);
    if (data == NULL) return false;
    bool ok = jpeg_decode(data, *file_size, out);
    SDL_free(data);
    return ok;
}

bool photos_delete(int index)
{
    if (index < 0 || index >= count) return false;
    char path[640];
    path_of(names[index], path, sizeof path);
    bool ok = SDL_RemovePath(path);
    refresh();
    return ok;
}

#ifdef __ANDROID__

static bool failed(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionDescribe(env);  /* into the log */
    (*env)->ExceptionClear(env);
    return true;
}

static jobject call_object(JNIEnv *env, jobject self, const char *method, const char *signature)
{
    jmethodID id = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, self), method, signature);
    if (failed(env) || id == NULL) return NULL;
    jobject result = (*env)->CallObjectMethod(env, self, id);
    return failed(env) ? NULL : result;
}

/* FileOpener lives in NativeForge's runner and in exported apps. FindClass() on a native thread
 * sees only system classes, so it is loaded through the activity's class loader. */
static bool share_path(JNIEnv *env, jobject activity, const char *path)
{
    jclass activity_class = (*env)->GetObjectClass(env, activity);
    jobject loader = call_object(env, activity_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    if (loader == NULL) return false;
    jmethodID load = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, loader), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jstring name = (*env)->NewStringUTF(env, "io.nativeforge.feature.runner.FileOpener");
    jclass opener = (jclass)(*env)->CallObjectMethod(env, loader, load, name);
    if (failed(env) || opener == NULL) return false;
    jmethodID share = (*env)->GetStaticMethodID(env, opener, "share",
                                                "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I");
    if (failed(env) || share == NULL) return false;
    jint result = (*env)->CallStaticIntMethod(env, opener, share, activity, (*env)->NewStringUTF(env, path),
                                              (*env)->NewStringUTF(env, "image/jpeg"), (*env)->NewStringUTF(env, "Share photo"));
    return !failed(env) && result == 0;
}

static void put_text(JNIEnv *env, jobject values, const char *key, const char *value)
{
    jmethodID put = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, values), "put", "(Ljava/lang/String;Ljava/lang/String;)V");
    (*env)->CallVoidMethod(env, values, put, (*env)->NewStringUTF(env, key), (*env)->NewStringUTF(env, value));
}

static bool write_all(int fd, const uint8_t *data, size_t size)
{
    while (size > 0) {
        ssize_t written = write(fd, data, size);
        if (written <= 0) return false;
        data += written;
        size -= (size_t)written;
    }
    return true;
}

/* Android 10 and newer: an app may add pictures to the gallery (MediaStore) without permission. */
static bool insert_in_gallery(JNIEnv *env, jobject activity, const char *name, const uint8_t *data, size_t size)
{
    jobject resolver = call_object(env, activity, "getContentResolver", "()Landroid/content/ContentResolver;");
    jclass media = (*env)->FindClass(env, "android/provider/MediaStore$Images$Media");
    jclass values_class = (*env)->FindClass(env, "android/content/ContentValues");
    if (failed(env) || resolver == NULL || media == NULL || values_class == NULL) return false;
    jfieldID collection_id = (*env)->GetStaticFieldID(env, media, "EXTERNAL_CONTENT_URI", "Landroid/net/Uri;");
    jobject collection = (*env)->GetStaticObjectField(env, media, collection_id);
    jobject values = (*env)->NewObject(env, values_class, (*env)->GetMethodID(env, values_class, "<init>", "()V"));
    put_text(env, values, "_display_name", name);
    put_text(env, values, "mime_type", "image/jpeg");
    put_text(env, values, "relative_path", "Pictures/Pixelcam");
    if (failed(env)) return false;

    jclass resolver_class = (*env)->GetObjectClass(env, resolver);
    jmethodID insert = (*env)->GetMethodID(env, resolver_class, "insert",
                                           "(Landroid/net/Uri;Landroid/content/ContentValues;)Landroid/net/Uri;");
    jobject uri = (*env)->CallObjectMethod(env, resolver, insert, collection, values);
    if (failed(env) || uri == NULL) return false;

    jmethodID open = (*env)->GetMethodID(env, resolver_class, "openFileDescriptor",
                                         "(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;");
    jobject descriptor = (*env)->CallObjectMethod(env, resolver, open, uri, (*env)->NewStringUTF(env, "w"));
    bool ok = false;
    if (!failed(env) && descriptor != NULL) {
        jint fd = (*env)->CallIntMethod(env, descriptor, (*env)->GetMethodID(env, (*env)->GetObjectClass(env, descriptor), "detachFd", "()I"));
        if (!failed(env) && fd >= 0) {
            ok = write_all(fd, data, size);
            if (close(fd) != 0) ok = false;
        }
    }
    if (!ok) {  /* do not leave an empty picture behind */
        jmethodID remove = (*env)->GetMethodID(env, resolver_class, "delete", "(Landroid/net/Uri;Ljava/lang/String;[Ljava/lang/String;)I");
        (*env)->CallIntMethod(env, resolver, remove, uri, NULL, NULL);
        failed(env);
    }
    return ok;
}

/* Runs one of the two above with a frame, so their local references are freed. */
static bool with_android(int index, bool gallery)
{
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject activity = (jobject)SDL_GetAndroidActivity();
    if (env == NULL || activity == NULL || index < 0 || index >= count) return false;
    if ((*env)->PushLocalFrame(env, 32) != 0) return false;
    char path[640];
    path_of(names[index], path, sizeof path);
    bool ok = false;
    if (gallery) {
        size_t size = 0;
        void *data = SDL_LoadFile(path, &size);
        ok = data != NULL && insert_in_gallery(env, activity, names[index], data, size);
        SDL_free(data);
    } else {
        ok = share_path(env, activity, path);
    }
    (*env)->PopLocalFrame(env, NULL);
    (*env)->DeleteLocalRef(env, activity);
    return ok;
}

bool photos_share(int index) { return with_android(index, false); }
bool photos_copy_to_gallery(int index) { return SDL_GetAndroidSDKVersion() >= 29 && with_android(index, true); }

#else

bool photos_share(int index) { (void)index; return false; }
bool photos_copy_to_gallery(int index) { (void)index; return false; }

#endif
