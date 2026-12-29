/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
/*
 * libnfandroid.so: C functions over the Kotlin classes in the program host
 * (feature/runner/src/main/kotlin/io/nativeforge/feature/runner/bridge).
 *
 * The host loads this library with System.load before the program, which runs JNI_OnLoad with the
 * app's class loader: from there FindClass sees the host's classes, which it would not on a native
 * thread later. A host without them (or a console program, which never runs JNI_OnLoad) leaves
 * `ready` false and every function answers NF_UNAVAILABLE.
 */
#include <android/log.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nf/android.h"
#include "nf/jni.h"

#define PACKAGE "io/nativeforge/feature/runner/bridge/"
#define LOG(...) __android_log_print(ANDROID_LOG_WARN, "NativeForgeBridge", __VA_ARGS__)

enum { HOST, APP, DEVICE, HAPTICS, CLIPBOARD, DIALOG, FILES, SPEECH, NOTIFY, LOCATION, BIOMETRIC, STORAGE, PACKAGES, SECRET, NET, CLASS_COUNT };

static const char *const class_names[CLASS_COUNT] = {
    PACKAGE "HostBridge", PACKAGE "AppBridge", PACKAGE "DeviceBridge", PACKAGE "HapticsBridge",
    PACKAGE "ClipboardBridge", PACKAGE "DialogBridge", PACKAGE "FilesBridge", PACKAGE "SpeechBridge",
    PACKAGE "NotifyBridge", PACKAGE "LocationBridge", PACKAGE "BiometricBridge",
    PACKAGE "StorageBridge", PACKAGE "PackageBridge", PACKAGE "SecretBridge", PACKAGE "NetBridge",
};

static JavaVM *vm;
static jclass classes[CLASS_COUNT];
static bool ready;
static pthread_key_t attached_key;

/* Android aborts when a thread that is attached to the VM ends without detaching. */
static void detach_thread(void *value)
{
    (void)value;
    (*vm)->DetachCurrentThread(vm);
}

/* True when a Java exception was pending; it is logged and cleared, as JNI wants before the next call. */
static bool failed(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionDescribe(env);
    (*env)->ExceptionClear(env);
    return true;
}

NF_API JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *java_vm, void *reserved)
{
    (void)reserved;
    JNIEnv *env = NULL;
    vm = java_vm;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    if (pthread_key_create(&attached_key, detach_thread) != 0) return JNI_VERSION_1_6;
    for (int i = 0; i < CLASS_COUNT; i++) {
        jclass local = (*env)->FindClass(env, class_names[i]);
        if (local == NULL) {
            /* The library still loads: the program can run without these functions. */
            (*env)->ExceptionClear(env);
            LOG("The program host has no %s", class_names[i]);
            continue;
        }
        classes[i] = (*env)->NewGlobalRef(env, local);
        (*env)->DeleteLocalRef(env, local);
    }
    ready = classes[HOST] != NULL;
    return JNI_VERSION_1_6;
}

JNIEnv *nf_jni_env(void)
{
    if (vm == NULL) return NULL;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK) return env;
    if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return NULL;
    pthread_setspecific(attached_key, env);
    return env;
}

/* ------------------------------------------------------------------ calling the host */

/* A call in progress: local references made inside are freed by end(). */
typedef struct {
    JNIEnv *env;
    jclass type;
    jmethodID method;
} call;

static bool begin(call *c, int type, const char *name, const char *signature)
{
    if (!ready || classes[type] == NULL) return false;
    c->env = nf_jni_env();
    if (c->env == NULL) return false;
    /* A program's own JNI code may have left an exception behind; JNI allows no call then. */
    if ((*c->env)->ExceptionCheck(c->env)) failed(c->env);
    if ((*c->env)->PushLocalFrame(c->env, 16) != 0) {
        failed(c->env);
        return false;
    }
    c->type = classes[type];
    c->method = (*c->env)->GetStaticMethodID(c->env, c->type, name, signature);
    if (c->method != NULL) return true;
    failed(c->env);  /* an older host without this function */
    (*c->env)->PopLocalFrame(c->env, NULL);
    return false;
}

static void end(call *c) { (*c->env)->PopLocalFrame(c->env, NULL); }

/* Text goes to Java as UTF-8 bytes: NewStringUTF aborts on emoji and other 4-byte characters. */
static jbyteArray bytes(call *c, const char *text)
{
    if (text == NULL) return NULL;
    jsize length = (jsize)strlen(text);
    jbyteArray array = (*c->env)->NewByteArray(c->env, length);
    if (array == NULL) {
        failed(c->env);
        return NULL;
    }
    (*c->env)->SetByteArrayRegion(c->env, array, 0, length, (const jbyte *)text);
    return array;
}

static jintArray ints(call *c, const int *values, int count)
{
    if (values == NULL) return NULL;
    jintArray array = (*c->env)->NewIntArray(c->env, count);
    if (array == NULL) {
        failed(c->env);
        return NULL;
    }
    (*c->env)->SetIntArrayRegion(c->env, array, 0, count, (const jint *)values);
    return array;
}

/* Copies bytes into a buffer with a final zero, never cutting a UTF-8 character in half. */
static void copy_text(JNIEnv *env, jbyteArray from, char *to, size_t size)
{
    size_t length = (size_t)(*env)->GetArrayLength(env, from);
    size_t room = size - 1;
    if (length > room) {
        jbyte next = 0;
        length = room;
        while (length > 0) {
            (*env)->GetByteArrayRegion(env, from, (jsize)length, 1, &next);
            if (((unsigned char)next & 0xc0) != 0x80) break;
            length--;
        }
    }
    (*env)->GetByteArrayRegion(env, from, 0, (jsize)length, (jbyte *)to);
    to[length] = '\0';
}

/* Finishes a call to a method that returns a result code. */
static nf_result finish_result(call *c, ...)
{
    va_list arguments;
    va_start(arguments, c);
    jint result = (*c->env)->CallStaticIntMethodV(c->env, c->type, c->method, arguments);
    va_end(arguments);
    if (failed(c->env)) result = NF_FAILED;
    end(c);
    return (nf_result)result;
}

static bool finish_bool(call *c, ...)
{
    va_list arguments;
    va_start(arguments, c);
    jboolean result = (*c->env)->CallStaticBooleanMethodV(c->env, c->type, c->method, arguments);
    va_end(arguments);
    if (failed(c->env)) result = JNI_FALSE;
    end(c);
    return result == JNI_TRUE;
}

/* ------------------------------------------------------------------ nf/types.h, nf/jni.h */

bool nf_available(void)
{
    jobject activity = nf_jni_activity();
    if (activity == NULL) return false;
    JNIEnv *env = nf_jni_env();
    (*env)->DeleteLocalRef(env, activity);
    return true;
}

jobject nf_jni_activity(void)
{
    call c;
    if (!begin(&c, HOST, "activity", "()Landroid/app/Activity;")) return NULL;
    jobject activity = (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method);
    if (failed(c.env)) activity = NULL;
    return (*c.env)->PopLocalFrame(c.env, activity);
}

bool nf_poll_event(nf_event *event)
{
    enum { TYPE, ID, RESULT, VALUES, COUNT = VALUES + 5 };
    call c;
    if (event == NULL || !begin(&c, HOST, "nextEvent", "([I)[B")) return false;
    jintArray numbers = (*c.env)->NewIntArray(c.env, COUNT);
    jbyteArray text = numbers == NULL ? NULL : (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method, numbers);
    if (failed(c.env) || text == NULL) {
        end(&c);
        return false;
    }
    jint values[COUNT];
    (*c.env)->GetIntArrayRegion(c.env, numbers, 0, COUNT, values);
    event->type = (nf_event_type)values[TYPE];
    event->id = values[ID];
    event->result = (nf_result)values[RESULT];
    for (int i = 0; i < 5; i++) event->value[i] = values[VALUES + i];
    copy_text(c.env, text, event->text, sizeof event->text);
    end(&c);
    return true;
}

const char *nf_result_name(nf_result result)
{
    switch (result) {
        case NF_OK: return "ok";
        case NF_CANCELLED: return "cancelled";
        case NF_FAILED: return "failed";
        case NF_UNAVAILABLE: return "unavailable";
        case NF_NO_PERMISSION: return "no permission";
        case NF_DISABLED: return "disabled";
    }
    return "unknown";
}

/* ------------------------------------------------------------------ nf/app.h */

nf_result nf_toast(const char *text, bool long_time)
{
    call c;
    if (!begin(&c, APP, "toast", "([BZ)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, text), (jboolean)long_time);
}

nf_result nf_open_url(const char *url)
{
    call c;
    if (!begin(&c, APP, "openUrl", "([B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, url));
}

nf_result nf_share_text(const char *title, const char *text)
{
    call c;
    if (!begin(&c, APP, "shareText", "([B[B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, title), bytes(&c, text));
}

static nf_result hand_over(const char *path, const char *mime_type, jboolean share)
{
    call c;
    if (!begin(&c, APP, "handOverFile", "([B[BZ)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, path), bytes(&c, mime_type), share);
}

nf_result nf_share_file(const char *path, const char *mime_type) { return hand_over(path, mime_type, JNI_TRUE); }
nf_result nf_open_file(const char *path, const char *mime_type) { return hand_over(path, mime_type, JNI_FALSE); }

nf_result nf_permission_status(const char *name)
{
    call c;
    if (!begin(&c, APP, "permissionStatus", "([B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, name));
}

nf_result nf_permission_request(int id, const char *names)
{
    call c;
    if (!begin(&c, APP, "requestPermissions", "(I[B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, names));
}

nf_result nf_open_app_settings(void)
{
    call c;
    if (!begin(&c, APP, "openSettings", "()I")) return NF_UNAVAILABLE;
    return finish_result(&c);
}

/* ------------------------------------------------------------------ nf/device.h */

/* Calls a method that writes integers into an array and returns a result code. */
static nf_result read_ints(const char *name, jint *out, int count)
{
    call c;
    if (!begin(&c, DEVICE, name, "([I)I")) return NF_UNAVAILABLE;
    jintArray array = (*c.env)->NewIntArray(c.env, count);
    jint result = array == NULL ? NF_FAILED : (*c.env)->CallStaticIntMethod(c.env, c.type, c.method, array);
    if (failed(c.env)) result = NF_FAILED;
    if (result == NF_OK) (*c.env)->GetIntArrayRegion(c.env, array, 0, count, out);
    end(&c);
    return (nf_result)result;
}

nf_result nf_battery_read(nf_battery *battery)
{
    jint values[3] = { 0 };
    nf_result result = read_ints("battery", values, 3);
    if (result != NF_OK) return result;
    battery->percent = values[0];
    battery->charging = values[1] != 0;
    battery->temperature = (float)values[2] / 10.0f;
    return NF_OK;
}

nf_result nf_network_read(nf_network *network, bool *metered)
{
    jint values[2] = { 0 };
    nf_result result = read_ints("network", values, 2);
    if (result != NF_OK) return result;
    *network = (nf_network)values[0];
    if (metered != NULL) *metered = values[1] != 0;
    return NF_OK;
}

nf_result nf_torch(bool on)
{
    call c;
    if (!begin(&c, DEVICE, "torch", "(Z)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jboolean)on);
}

nf_result nf_brightness(float level)
{
    call c;
    if (!begin(&c, DEVICE, "brightness", "(F)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jfloat)level);
}

nf_result nf_keep_screen_on(bool on)
{
    call c;
    if (!begin(&c, DEVICE, "keepScreenOn", "(Z)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jboolean)on);
}

bool nf_dark_theme(void)
{
    call c;
    return begin(&c, DEVICE, "darkTheme", "()Z") && finish_bool(&c);
}

nf_result nf_system_bars(bool shown, uint32_t color)
{
    call c;
    if (!begin(&c, DEVICE, "systemBars", "(ZI)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jboolean)shown, (jint)(color & 0xFFFFFF));
}

int nf_keyboard_height(void)
{
    call c;
    if (!begin(&c, DEVICE, "keyboardHeight", "()I")) return 0;
    jint height = (*c.env)->CallStaticIntMethod(c.env, c.type, c.method);
    if (failed(c.env)) height = 0;
    end(&c);
    return height;
}

nf_result nf_device_info(nf_info what, char *out, size_t size)
{
    call c;
    if (out == NULL || size == 0) return NF_FAILED;
    out[0] = '\0';
    if (!begin(&c, DEVICE, "info", "(I)[B")) return NF_UNAVAILABLE;
    jbyteArray text = (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method, (jint)what);
    bool found = !failed(c.env) && text != NULL;
    if (found) copy_text(c.env, text, out, size);
    end(&c);
    return found ? NF_OK : NF_FAILED;
}

/* ------------------------------------------------------------------ nf/haptics.h */

nf_result nf_haptic_play(nf_haptic effect)
{
    call c;
    if (!begin(&c, HAPTICS, "effect", "(I)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)effect);
}

nf_result nf_vibrate(int milliseconds, int strength)
{
    call c;
    if (!begin(&c, HAPTICS, "vibrate", "(II)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)milliseconds, (jint)strength);
}

nf_result nf_vibrate_pattern(const int *timings, const int *strengths, int count, int repeat)
{
    call c;
    if (timings == NULL || count <= 0) return NF_FAILED;
    if (!begin(&c, HAPTICS, "pattern", "([I[II)I")) return NF_UNAVAILABLE;
    return finish_result(&c, ints(&c, timings, count), ints(&c, strengths, count), (jint)repeat);
}

nf_result nf_vibrate_stop(void)
{
    call c;
    if (!begin(&c, HAPTICS, "cancel", "()I")) return NF_UNAVAILABLE;
    return finish_result(&c);
}

/* ------------------------------------------------------------------ nf/clipboard.h */

nf_result nf_clipboard_set(const char *text)
{
    call c;
    if (!begin(&c, CLIPBOARD, "set", "([B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, text));
}

char *nf_clipboard_get(void)
{
    call c;
    if (!begin(&c, CLIPBOARD, "get", "()[B")) return NULL;
    jbyteArray text = (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method);
    char *copy = NULL;
    if (!failed(c.env) && text != NULL) {
        size_t size = (size_t)(*c.env)->GetArrayLength(c.env, text) + 1;
        copy = malloc(size);
        if (copy != NULL) copy_text(c.env, text, copy, size);
    }
    end(&c);
    return copy;
}

/* ------------------------------------------------------------------ nf/dialog.h */

nf_result nf_dialog_message(int id, const char *title, const char *text, const char *ok, const char *cancel)
{
    call c;
    if (!begin(&c, DIALOG, "message", "(I[B[B[B[B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, title), bytes(&c, text), bytes(&c, ok), bytes(&c, cancel));
}

nf_result nf_dialog_input(int id, const char *title, const char *hint, const char *initial, nf_input kind)
{
    call c;
    if (!begin(&c, DIALOG, "input", "(I[B[B[BI)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, title), bytes(&c, hint), bytes(&c, initial), (jint)kind);
}

/* The items travel as one text with a line each; a line break inside an item becomes a space. */
nf_result nf_dialog_choose(int id, const char *title, const char *const *items, int count)
{
    if (items == NULL || count <= 0) return NF_FAILED;
    size_t size = 1;
    for (int i = 0; i < count; i++) {
        /* An empty item would shift the indexes of the ones after it. */
        if (items[i] == NULL || items[i][0] == '\0') return NF_FAILED;
        size += strlen(items[i]) + 1;
    }
    char *joined = malloc(size);
    if (joined == NULL) return NF_FAILED;
    char *end_of_text = joined;
    for (int i = 0; i < count; i++) {
        if (i > 0) *end_of_text++ = '\n';
        for (const char *p = items[i]; *p != '\0'; p++) *end_of_text++ = *p == '\n' ? ' ' : *p;
    }
    *end_of_text = '\0';
    call c;
    nf_result result = NF_UNAVAILABLE;
    if (begin(&c, DIALOG, "choose", "(I[B[B)I")) result = finish_result(&c, (jint)id, bytes(&c, title), bytes(&c, joined));
    free(joined);
    return result;
}

nf_result nf_dialog_date(int id, int year, int month, int day)
{
    call c;
    if (!begin(&c, DIALOG, "date", "(IIII)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, (jint)year, (jint)month, (jint)day);
}

nf_result nf_dialog_time(int id, int hour, int minute)
{
    call c;
    if (!begin(&c, DIALOG, "time", "(III)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, (jint)hour, (jint)minute);
}

/* ------------------------------------------------------------------ nf/files.h */

nf_result nf_file_pick(int id, const char *mime_type)
{
    call c;
    if (!begin(&c, FILES, "pick", "(I[B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, mime_type));
}

nf_result nf_file_save(int id, const char *path, const char *mime_type, const char *name)
{
    call c;
    if (!begin(&c, FILES, "save", "(I[B[B[B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, path), bytes(&c, mime_type), bytes(&c, name));
}

/* ------------------------------------------------------------------ nf/speech.h */

nf_result nf_speak(int id, const char *text, bool interrupt)
{
    call c;
    if (!begin(&c, SPEECH, "speak", "(I[BZ)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, text), (jboolean)interrupt);
}

nf_result nf_speech_voice(const char *language, float rate, float pitch)
{
    call c;
    if (!begin(&c, SPEECH, "voice", "([BFF)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, language), (jfloat)rate, (jfloat)pitch);
}

nf_result nf_speech_stop(void)
{
    call c;
    if (!begin(&c, SPEECH, "stop", "()I")) return NF_UNAVAILABLE;
    return finish_result(&c);
}

bool nf_speaking(void)
{
    call c;
    return begin(&c, SPEECH, "isSpeaking", "()Z") && finish_bool(&c);
}

nf_result nf_listen(int id, const char *prompt, const char *language)
{
    call c;
    if (!begin(&c, SPEECH, "listen", "(I[B[B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, prompt), bytes(&c, language));
}

/* ------------------------------------------------------------------ nf/notify.h */

nf_result nf_notify_status(void)
{
    call c;
    if (!begin(&c, NOTIFY, "status", "()I")) return NF_UNAVAILABLE;
    return finish_result(&c);
}

nf_result nf_notify_request(int id)
{
    call c;
    if (!begin(&c, NOTIFY, "request", "(I)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id);
}

/* `progress`: a percentage, -1 for no bar, -2 for a bar without an end. */
static nf_result notify(int id, const char *title, const char *text, int progress, bool ongoing)
{
    call c;
    if (!begin(&c, NOTIFY, "show", "(I[B[BIZ)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, title), bytes(&c, text), (jint)progress, (jboolean)ongoing);
}

nf_result nf_notify(int id, const char *title, const char *text) { return notify(id, title, text, -1, false); }

nf_result nf_notify_progress(int id, const char *title, const char *text, int percent)
{
    return notify(id, title, text, percent < 0 ? -2 : percent, true);
}

nf_result nf_notify_cancel(int id)
{
    call c;
    if (!begin(&c, NOTIFY, "cancel", "(I)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id);
}

/* ------------------------------------------------------------------ nf/location.h */

nf_result nf_location_status(void)
{
    call c;
    if (!begin(&c, LOCATION, "status", "()I")) return NF_UNAVAILABLE;
    return finish_result(&c);
}

nf_result nf_location_start(int interval_ms)
{
    call c;
    if (!begin(&c, LOCATION, "start", "(I)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)interval_ms);
}

nf_result nf_location_stop(void)
{
    call c;
    if (!begin(&c, LOCATION, "stop", "()I")) return NF_UNAVAILABLE;
    return finish_result(&c);
}

bool nf_location_get(nf_position *position)
{
    call c;
    if (position == NULL || !begin(&c, LOCATION, "last", "([D)Z")) return false;
    jdoubleArray array = (*c.env)->NewDoubleArray(c.env, 7);
    bool found = array != NULL && (*c.env)->CallStaticBooleanMethod(c.env, c.type, c.method, array) == JNI_TRUE;
    if (failed(c.env)) found = false;
    if (found) {
        jdouble values[7];
        (*c.env)->GetDoubleArrayRegion(c.env, array, 0, 7, values);
        position->latitude = values[0];
        position->longitude = values[1];
        position->accuracy = (float)values[2];
        position->altitude = (float)values[3];
        position->speed = (float)values[4];
        position->bearing = (float)values[5];
        position->time = (int64_t)values[6];
    }
    end(&c);
    return found;
}

/* ------------------------------------------------------------------ nf/biometric.h */

nf_result nf_biometric_status(bool allow_screen_lock)
{
    call c;
    if (!begin(&c, BIOMETRIC, "status", "(Z)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jboolean)allow_screen_lock);
}

nf_result nf_biometric_ask(int id, const char *title, const char *text, bool allow_screen_lock)
{
    call c;
    if (!begin(&c, BIOMETRIC, "ask", "(I[B[BZ)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id, bytes(&c, title), bytes(&c, text), (jboolean)allow_screen_lock);
}

/* ------------------------------------------------------------------ records of zero-terminated fields */

/* The whole answer of a method that returns fields, each with a final zero; NULL when there is none. free() it. */
static char *read_fields(call *c, jbyteArray fields, size_t *size)
{
    if (failed(c->env) || fields == NULL) return NULL;
    *size = (size_t)(*c->env)->GetArrayLength(c->env, fields);
    char *copy = malloc(*size + 1);
    if (copy == NULL) return NULL;
    (*c->env)->GetByteArrayRegion(c->env, fields, 0, (jsize)*size, (jbyte *)copy);
    copy[*size] = '\0';
    return copy;
}

/* The field at `*at`, moving `*at` to the next one; NULL after the last. */
static const char *next_field(const char **at, const char *end)
{
    if (*at >= end) return NULL;
    const char *field = *at;
    *at += strlen(field) + 1;
    return field;
}

/* Copies text into a buffer, never cutting a UTF-8 character in half. */
static void copy_field(const char *from, char *to, size_t size)
{
    size_t length = strlen(from);
    if (length > size - 1) {
        length = size - 1;
        while (length > 0 && ((unsigned char)from[length] & 0xc0) == 0x80) length--;
    }
    memcpy(to, from, length);
    to[length] = '\0';
}

/* ------------------------------------------------------------------ nf/storage.h */

nf_result nf_storage_access(void)
{
    call c;
    if (!begin(&c, STORAGE, "access", "()I")) return NF_UNAVAILABLE;
    return finish_result(&c);
}

nf_result nf_storage_request_access(int id)
{
    call c;
    if (!begin(&c, STORAGE, "requestAccess", "(I)I")) return NF_UNAVAILABLE;
    return finish_result(&c, (jint)id);
}

int nf_storage_volumes(nf_volume *out, int capacity)
{
    call c;
    if (!begin(&c, STORAGE, "volumes", "()[B")) return 0;
    size_t size = 0;
    char *text = read_fields(&c, (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method), &size);
    end(&c);
    if (text == NULL) return 0;
    const char *at = text, *name, *path, *flags;
    int count = 0;
    while ((name = next_field(&at, text + size)) != NULL && (path = next_field(&at, text + size)) != NULL &&
           (flags = next_field(&at, text + size)) != NULL) {
        if (out != NULL && count < capacity) {
            nf_volume *volume = &out[count];
            copy_field(name, volume->name, sizeof volume->name);
            copy_field(path, volume->path, sizeof volume->path);
            volume->primary = strchr(flags, 'p') != NULL;
            volume->removable = strchr(flags, 'r') != NULL;
            volume->read_only = strchr(flags, 'o') != NULL;
        }
        count++;
    }
    free(text);
    return count;
}

nf_result nf_storage_scan(const char *path)
{
    call c;
    if (!begin(&c, STORAGE, "scan", "([B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, path));
}

/* ------------------------------------------------------------------ nf/package.h */

enum { LABEL, ID, VERSION, VERSION_CODE, MIN_SDK, TARGET_SDK, PACKAGE_FIELDS };

/* Reads `count` fields; false when the text ends before. */
static bool take_fields(const char **at, const char *end, const char **field, int count)
{
    for (int i = 0; i < count; i++) {
        if ((field[i] = next_field(at, end)) == NULL) return false;
    }
    return true;
}

static void copy_package(const char *const *field, nf_package *package)
{
    copy_field(field[LABEL], package->label, sizeof package->label);
    copy_field(field[ID], package->id, sizeof package->id);
    copy_field(field[VERSION], package->version, sizeof package->version);
    package->version_code = strtoll(field[VERSION_CODE], NULL, 10);
    package->min_sdk = atoi(field[MIN_SDK]);
    package->target_sdk = atoi(field[TARGET_SDK]);
}

nf_result nf_package_read(const char *path, nf_package *package)
{
    call c;
    if (package == NULL) return NF_FAILED;
    memset(package, 0, sizeof *package);
    if (!begin(&c, PACKAGES, "read", "([B)[B")) return NF_UNAVAILABLE;
    size_t size = 0;
    char *text = read_fields(&c, (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method, bytes(&c, path)), &size);
    end(&c);
    if (text == NULL) return NF_FAILED;
    const char *at = text, *field[PACKAGE_FIELDS];
    const bool whole = take_fields(&at, text + size, field, PACKAGE_FIELDS);
    if (whole) copy_package(field, package);
    free(text);
    return whole ? NF_OK : NF_FAILED;
}

int nf_package_installed(nf_installed *out, int capacity)
{
    enum { PATH = PACKAGE_FIELDS, PARTS, SYSTEM, UPDATED, FIELDS };
    call c;
    if (!begin(&c, PACKAGES, "installed", "()[B")) return 0;
    size_t size = 0;
    char *text = read_fields(&c, (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method), &size);
    end(&c);
    if (text == NULL) return 0;
    const char *at = text, *field[FIELDS];
    int count = 0;
    while (take_fields(&at, text + size, field, FIELDS)) {
        if (out != NULL && count < capacity) {
            nf_installed *app = &out[count];
            copy_package(field, &app->package);
            copy_field(field[PATH], app->path, sizeof app->path);
            app->parts = atoi(field[PARTS]);
            app->system = field[SYSTEM][0] == '1';
            app->updated = strtoll(field[UPDATED], NULL, 10);
        }
        count++;
    }
    free(text);
    return count;
}

nf_result nf_package_part(const char *id, int index, char *path, size_t size)
{
    call c;
    if (path == NULL || size == 0 || index < 0) return NF_FAILED;
    path[0] = '\0';
    if (!begin(&c, PACKAGES, "parts", "([B)[B")) return NF_UNAVAILABLE;
    size_t length = 0;
    char *text = read_fields(&c, (*c.env)->CallStaticObjectMethod(c.env, c.type, c.method, bytes(&c, id)), &length);
    end(&c);
    if (text == NULL) return NF_FAILED;
    const char *at = text, *part = next_field(&at, text + length);
    while (part != NULL && index-- > 0) part = next_field(&at, text + length);
    const bool fits = part != NULL && strlen(part) < size;
    if (fits) copy_field(part, path, size);
    free(text);
    return fits ? NF_OK : NF_FAILED;
}

nf_result nf_package_installed_icon(const char *id, const char *png, int size)
{
    call c;
    if (!begin(&c, PACKAGES, "saveInstalledIcon", "([B[BI)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, id), bytes(&c, png), (jint)size);
}

/* The calls that only take a package name. */
static nf_result package_call(const char *method, const char *id)
{
    call c;
    if (!begin(&c, PACKAGES, method, "([B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, id));
}

nf_result nf_package_open(const char *id) { return package_call("open", id); }

nf_result nf_package_details(const char *id) { return package_call("details", id); }

nf_result nf_package_uninstall(const char *id) { return package_call("uninstall", id); }

nf_result nf_package_icon(const char *path, const char *png, int size)
{
    call c;
    if (!begin(&c, PACKAGES, "saveIcon", "([B[BI)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, path), bytes(&c, png), (jint)size);
}

nf_result nf_package_install(const char *path)
{
    call c;
    if (!begin(&c, PACKAGES, "install", "([B)I")) return NF_UNAVAILABLE;
    return finish_result(&c, bytes(&c, path));
}

/* ------------------------------------------------------------------ nf/secret.h */

/* Both directions: bytes in, and bytes out or NULL when the keystore refuses. */
static nf_result finish_secret(call *c, const char *name, const void *data, size_t size, void *out, size_t capacity, size_t *written)
{
    nf_result result = NF_FAILED;
    jbyteArray output = NULL;
    jbyteArray input = (*c->env)->NewByteArray(c->env, (jsize)size);
    if (input != NULL) {
        (*c->env)->SetByteArrayRegion(c->env, input, 0, (jsize)size, (const jbyte *)data);
        output = (*c->env)->CallStaticObjectMethod(c->env, c->type, c->method, bytes(c, name), input);
    }
    if (!failed(c->env) && output != NULL) {
        size_t length = (size_t)(*c->env)->GetArrayLength(c->env, output);
        if (length <= capacity) {
            (*c->env)->GetByteArrayRegion(c->env, output, 0, (jsize)length, (jbyte *)out);
            *written = length;
            result = NF_OK;
        }
    }
    end(c);
    return result;
}

static bool secret_arguments_ok(const char *name, const void *data, size_t size, const void *out, const size_t *written)
{
    return name != NULL && data != NULL && out != NULL && written != NULL && size <= NF_SECRET_MAX_SIZE + NF_SECRET_OVERHEAD;
}

nf_result nf_secret_seal(const char *name, const void *data, size_t size, void *out, size_t capacity, size_t *written)
{
    call c;
    if (!secret_arguments_ok(name, data, size, out, written) || size > NF_SECRET_MAX_SIZE) return NF_FAILED;
    if (!begin(&c, SECRET, "seal", "([B[B)[B")) return NF_UNAVAILABLE;
    return finish_secret(&c, name, data, size, out, capacity, written);
}

nf_result nf_secret_open(const char *name, const void *sealed, size_t size, void *out, size_t capacity, size_t *written)
{
    call c;
    if (!secret_arguments_ok(name, sealed, size, out, written)) return NF_FAILED;
    if (!begin(&c, SECRET, "open", "([B[B)[B")) return NF_UNAVAILABLE;
    return finish_secret(&c, name, sealed, size, out, capacity, written);
}

/* ------------------------------------------------------------------ nf/net.h */

#define DOWNLOAD_PIECE 65536

/* Writes all of download `id` to `file`. */
static nf_result receive(jint id, int64_t total, FILE *file, nf_download_progress progress, void *user)
{
    call c;
    if (!begin(&c, NET, "read", "(I[B)I")) return NF_UNAVAILABLE;
    nf_result result = NF_FAILED;
    int64_t done = 0;
    char *piece = malloc(DOWNLOAD_PIECE);
    jbyteArray buffer = piece == NULL ? NULL : (*c.env)->NewByteArray(c.env, DOWNLOAD_PIECE);
    while (buffer != NULL) {
        jint count = (*c.env)->CallStaticIntMethod(c.env, c.type, c.method, id, buffer);
        if (failed(c.env) || count < -1 || count > DOWNLOAD_PIECE) break;
        if (count == -1) {
            /* A connection that broke may look like the end. */
            if (total < 0 || done == total) result = NF_OK;
            break;
        }
        (*c.env)->GetByteArrayRegion(c.env, buffer, 0, count, (jbyte *)piece);
        if (failed(c.env) || fwrite(piece, 1, (size_t)count, file) != (size_t)count) break;
        done += count;
        if (progress != NULL && !progress(done, total, user)) {
            result = NF_CANCELLED;
            break;
        }
    }
    failed(c.env);
    free(piece);
    end(&c);
    return result;
}

nf_result nf_download(const char *url, const char *path, nf_download_progress progress, void *user)
{
    call c;
    if (url == NULL || path == NULL) return NF_FAILED;
    if (!begin(&c, NET, "open", "([B[J)I")) return NF_UNAVAILABLE;
    jlong about[2] = {0, -1};
    jlongArray out = (*c.env)->NewLongArray(c.env, 2);
    jint result = NF_FAILED;
    if (!failed(c.env) && out != NULL) {
        result = (*c.env)->CallStaticIntMethod(c.env, c.type, c.method, bytes(&c, url), out);
        if (failed(c.env)) result = NF_FAILED;
        if (result == NF_OK) (*c.env)->GetLongArrayRegion(c.env, out, 0, 2, about);
    }
    end(&c);
    if (result != NF_OK) return (nf_result)result;

    FILE *file = fopen(path, "wb");
    nf_result received = NF_FAILED;
    if (file != NULL) {
        received = receive((jint)about[0], about[1], file, progress, user);
        if (fclose(file) != 0 && received == NF_OK) received = NF_FAILED;
        if (received != NF_OK) remove(path);
    }
    if (begin(&c, NET, "close", "(I)V")) {
        (*c.env)->CallStaticVoidMethod(c.env, c.type, c.method, (jint)about[0]);
        failed(c.env);
        end(&c);
    }
    return received;
}
