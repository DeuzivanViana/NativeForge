/*
 * Talking to tags.
 *
 * A thread of its own waits for tags and runs jobs, so the screen keeps moving while a tag is
 * read or written. With no job it reads every tag held to the phone; with a job armed (write,
 * erase, lock...) it runs the job on the next tag, or at once on a tag still held there.
 *
 * Two kinds of link carry the commands:
 *
 *   - Android: android.nfc.Tag and its technologies (NfcA, MifareUltralight, Ndef, IsoDep...),
 *     called from C through JNI. Android hands tags to a Java callback, which C cannot write,
 *     so the NativeForge host provides one: io.nativeforge.feature.runner.NfcReader. This file
 *     calls its static methods start(), status(), poll(), stop() and openSettings().
 *   - Virtual: an NTAG215 simulated in memory and saved to a file, for phones without NFC, the
 *     emulator and the desktop. It answers the same raw commands as the chip (READ, WRITE,
 *     PWD_AUTH, GET_VERSION...), so every job below runs on it unchanged.
 *
 * NFC Forum Type 2 tags (NTAG, MIFARE Ultralight) are handled here byte by byte with raw
 * commands, which shows every step in the trace and makes passwords possible. Other tags
 * (Type 4 cards, MIFARE Classic, ISO 15693, FeliCa) go through Android's Ndef class.
 */
#include "tagshell.h"

#ifdef __ANDROID__
#include <jni.h>
#endif

Shared shared;

static SDL_AtomicInt quitting;
static SDL_Thread *worker;
static int nfc_state = NFC_NO_HOST;

/* ================================================================ trace */

void trace(Uint8 ink, const char *key, const char *format, ...)
{
    char text[sizeof shared.log[0].text];
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(text, sizeof text, format, args);
    va_end(args);
    for (unsigned char *c = (unsigned char *)text; *c; c++) {
        if (*c < 0x20 || *c == 0x7F) *c = '.';
    }
    SDL_LockMutex(shared.lock);
    int index;
    if (shared.log_count < LOG_LINES) {
        index = (shared.log_first + shared.log_count++) % LOG_LINES;
    } else {
        index = shared.log_first;
        shared.log_first = (shared.log_first + 1) % LOG_LINES;
    }
    LogLine *line = &shared.log[index];
    line->ink = ink;
    SDL_strlcpy(line->key, key, sizeof line->key);
    SDL_strlcpy(line->text, text, sizeof line->text);
    line->time = SDL_GetTicks();
    shared.log_total++;
    SDL_UnlockMutex(shared.lock);
}

const char *hex_string(const Uint8 *bytes, int length, char separator, char *out, size_t size)
{
    static const char digits[] = "0123456789ABCDEF";
    size_t o = 0;
    if (size == 0) return out;
    for (int i = 0; i < length && o + 3 < size; i++) {
        if (i > 0 && separator) out[o++] = separator;
        out[o++] = digits[bytes[i] >> 4];
        out[o++] = digits[bytes[i] & 15];
    }
    out[o] = '\0';
    return out;
}

void trace_bytes(Uint8 ink, const char *key, const Uint8 *bytes, int length, const char *note)
{
    char hex[3 * 32 + 8];
    for (int i = 0; i < length || i == 0; i += 24) {
        int n = SDL_min(24, length - i);
        hex_string(bytes + i, SDL_max(n, 0), ' ', hex, sizeof hex);
        if (i == 0 && note && note[0]) trace(ink, key, "%s  %s", hex, note);
        else trace(ink, i == 0 ? key : "", "%s", hex);
        if (length == 0) break;
    }
}

int parse_hex(const char *text, Uint8 *out, int max)
{
    int count = 0, nibble = -1;
    for (const char *c = text; *c; c++) {
        if (*c == ' ' || *c == ':' || *c == '-' || *c == ',') continue;
        if (!SDL_isxdigit((unsigned char)*c)) return -1;
        int v = *c <= '9' ? *c - '0' : (*c | 0x20) - 'a' + 10;
        if (nibble < 0) {
            nibble = v;
        } else {
            if (count >= max) return -1;
            out[count++] = (Uint8)(nibble << 4 | v);
            nibble = -1;
        }
    }
    return nibble < 0 ? count : -1;
}

static void set_step(float progress, const char *format, ...) SDL_PRINTF_VARARG_FUNC(2);
static void set_step(float progress, const char *format, ...)
{
    char text[sizeof shared.step];
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(text, sizeof text, format, args);
    va_end(args);
    SDL_LockMutex(shared.lock);
    if (progress >= 0) shared.progress = progress;
    SDL_strlcpy(shared.step, text, sizeof shared.step);
    SDL_UnlockMutex(shared.lock);
}

const char *job_name(int kind)
{
    static const char *const names[JOB_KIND_COUNT] = {"read", "write", "erase", "format", "lock read-only", "set password",
                                                      "remove password", "unlock + read", "write page", "raw command", "copy: read source"};
    return kind >= 0 && kind < JOB_KIND_COUNT ? names[kind] : "?";
}

const char *tech_name(int tech)
{
    static const char *const names[TECH_COUNT] = {"NfcA", "NfcB", "NfcF", "NfcV", "IsoDep", "Ndef", "NdefFormatable", "MifareClassic", "MifareUltralight", "NfcBarcode"};
    return tech >= 0 && tech < TECH_COUNT ? names[tech] : "?";
}

const char *region_name(int region)
{
    static const char *const names[REGION_COUNT] = {"UID", "lock bytes", "capability container", "user data", "dynamic lock", "config", "password", "not readable"};
    return region >= 0 && region < REGION_COUNT ? names[region] : "?";
}

/* ================================================================ the link to the tag */

typedef struct {
    bool is_virtual;
    bool present;
    bool techs[TECH_COUNT];
    int connected; /* the technology connected now, or -1 */
    char error[160];
    bool lost; /* the tag left: stop talking to it */
#ifdef __ANDROID__
    JNIEnv *env;
    jobject tag;
    jobject tech[TECH_COUNT];
    jclass type[TECH_COUNT];
#endif
} Link;

static Link link = {.connected = -1};

static bool quit_requested(void) { return SDL_GetAtomicInt(&quitting) != 0; }

/* ---------------------------------------------------------------- the virtual NTAG215 */

#define V_PAGES 135
#define V_CFG0 0x83

static struct {
    Uint8 memory[V_PAGES * 4];
    bool authed;
    bool halted; /* after a NAK the chip goes idle until it is selected again */
    bool loaded;
    char path[512];
} vtag;

static void virtual_factory(void)
{
    Uint8 *m = vtag.memory;
    SDL_memset(m, 0, sizeof vtag.memory);
    Uint8 uid[7] = {0x04};
    for (int i = 1; i < 7; i++) uid[i] = (Uint8)SDL_rand(256);
    m[0] = uid[0], m[1] = uid[1], m[2] = uid[2], m[3] = 0x88 ^ uid[0] ^ uid[1] ^ uid[2];
    m[4] = uid[3], m[5] = uid[4], m[6] = uid[5], m[7] = uid[6];
    m[8] = uid[3] ^ uid[4] ^ uid[5] ^ uid[6], m[9] = 0x48;
    static const Uint8 cc[4] = {0xE1, 0x10, 0x3E, 0x00}; /* NDEF, version 1.0, 496 bytes, read/write */
    SDL_memcpy(m + 12, cc, 4);
    m[16] = 0x03, m[17] = 0x00, m[18] = 0xFE; /* an empty NDEF TLV and the terminator */
    m[0x82 * 4 + 3] = 0xBD;
    static const Uint8 cfg[16] = {0x04, 0x00, 0x00, 0xFF, 0x00, 0x05, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00};
    SDL_memcpy(m + V_CFG0 * 4, cfg, 16);
}

static void virtual_save(void)
{
    if (vtag.path[0]) SDL_SaveFile(vtag.path, vtag.memory, sizeof vtag.memory);
}

static void virtual_load(void)
{
    if (vtag.loaded) return;
    vtag.loaded = true;
    char *folder = SDL_GetPrefPath("NativeForge", "TagShell");
    if (folder) {
        SDL_snprintf(vtag.path, sizeof vtag.path, "%svirtual-ntag215.bin", folder);
        SDL_free(folder);
    }
    size_t size = 0;
    void *data = vtag.path[0] ? SDL_LoadFile(vtag.path, &size) : NULL;
    if (data && size == sizeof vtag.memory) {
        SDL_memcpy(vtag.memory, data, size);
    } else {
        virtual_factory();
        virtual_save();
    }
    SDL_free(data);
}

void tag_virtual_reset(void)
{
    SDL_LockMutex(shared.lock);
    virtual_load();
    virtual_factory();
    virtual_save();
    SDL_UnlockMutex(shared.lock);
}

/* The chip's answer to one command. -1 is a NAK (Android throws an IOException then). */
static int virtual_command(const Uint8 *c, int n, Uint8 *answer, int max)
{
    Uint8 *m = vtag.memory;
    int auth0 = m[V_CFG0 * 4 + 3];
    bool prot = (m[(V_CFG0 + 1) * 4] & 0x80) != 0;
    if (vtag.halted || n < 1) goto nak;
    switch (c[0]) {
        case 0x60: { /* GET_VERSION */
            if (max < 8) break;
            static const Uint8 version[8] = {0x00, 0x04, 0x04, 0x02, 0x01, 0x00, 0x11, 0x03};
            SDL_memcpy(answer, version, 8);
            return 8;
        }
        case 0x3C: /* READ_SIG: a virtual chip has no NXP signature */
            if (max < 32) break;
            SDL_memset(answer, 0, 32);
            return 32;
        case 0x30: { /* READ: four pages, rolling over at the end */
            if (n < 2 || c[1] >= V_PAGES || max < 16) break;
            for (int i = 0; i < 4; i++) {
                int page = (c[1] + i) % V_PAGES;
                if (prot && !vtag.authed && page >= auth0) goto nak;
                if (page >= V_CFG0 + 2) SDL_memset(answer + i * 4, 0, 4); /* PWD and PACK read as zeros */
                else SDL_memcpy(answer + i * 4, m + page * 4, 4);
            }
            return 16;
        }
        case 0xA2: { /* WRITE one page */
            if (n < 6) break;
            int page = c[1];
            if (page < 2 || page >= V_PAGES) break;
            if (page >= auth0 && !vtag.authed) break;
            bool locked = false;
            if (page >= 3 && page <= 15) locked = page < 8 ? (m[10] >> page) & 1 : (m[11] >> (page - 8)) & 1;
            if (page >= 16 && page <= 0x81) locked = (m[0x82 * 4 + (page - 16) / 64] >> (((page - 16) % 64) / 16)) & 1;
            if (m[15] == 0x0F && page >= 3 && page <= 0x81) locked = true;
            if (locked) break;
            if (page == 2) { /* only the lock bytes, and bits can only be set */
                m[10] |= c[4];
                m[11] |= c[5];
            } else if (page == 3) { /* the capability container is one-time programmable */
                for (int i = 0; i < 4; i++) m[12 + i] |= c[2 + i];
            } else {
                SDL_memcpy(m + page * 4, c + 2, 4);
            }
            virtual_save();
            answer[0] = 0x0A; /* ACK */
            return 1;
        }
        case 0x1B: /* PWD_AUTH */
            if (n < 5 || max < 2 || SDL_memcmp(c + 1, m + (V_CFG0 + 2) * 4, 4) != 0) break;
            vtag.authed = true;
            SDL_memcpy(answer, m + (V_CFG0 + 3) * 4, 2);
            return 2;
        case 0x39: /* READ_CNT */
            if (max < 3) break;
            SDL_memset(answer, 0, 3);
            return 3;
        default:
            break;
    }
nak:
    vtag.halted = true;
    vtag.authed = false;
    return -1;
}

/* ---------------------------------------------------------------- Android */

#ifdef __ANDROID__

static struct {
    jclass reader;
    jobject activity;
    jmethodID start, stop, status, poll, open_settings;
} host;

static JNIEnv *jni(void) { return (JNIEnv *)SDL_GetAndroidJNIEnv(); }

static bool failed(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return false;
    (*env)->ExceptionDescribe(env);
    (*env)->ExceptionClear(env);
    return true;
}

static void java_string(JNIEnv *env, jstring text, char *out, size_t size)
{
    out[0] = '\0';
    if (text == NULL) return;
    const char *utf = (*env)->GetStringUTFChars(env, text, NULL);
    if (utf == NULL) return;
    SDL_utf8strlcpy(out, utf, size);
    (*env)->ReleaseStringUTFChars(env, text, utf);
}

/* FindClass() on a native thread only sees Android's own classes: load NfcReader through the activity's class loader. */
static bool host_open(void)
{
    JNIEnv *env = jni();
    if (env == NULL) return false;
    (*env)->PushLocalFrame(env, 16);
    jobject activity = (jobject)SDL_GetAndroidActivity();
    jclass class_class = (*env)->FindClass(env, "java/lang/Class");
    jmethodID get_loader = (*env)->GetMethodID(env, class_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = activity ? (*env)->CallObjectMethod(env, (*env)->GetObjectClass(env, activity), get_loader) : NULL;
    jclass loader_class = (*env)->FindClass(env, "java/lang/ClassLoader");
    jmethodID load = (*env)->GetMethodID(env, loader_class, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    jobject found = loader ? (*env)->CallObjectMethod(env, loader, load, (*env)->NewStringUTF(env, "io.nativeforge.feature.runner.NfcReader")) : NULL;
    if (failed(env) || found == NULL) {
        SDL_Log("NfcReader not found: this NativeForge is too old to use NFC");
        (*env)->PopLocalFrame(env, NULL);
        return false;
    }
    jclass reader = (jclass)found;
    host.start = (*env)->GetStaticMethodID(env, reader, "start", "(Landroid/app/Activity;)I");
    host.stop = (*env)->GetStaticMethodID(env, reader, "stop", "(Landroid/app/Activity;)V");
    host.status = (*env)->GetStaticMethodID(env, reader, "status", "(Landroid/content/Context;)I");
    host.poll = (*env)->GetStaticMethodID(env, reader, "poll", "()Landroid/nfc/Tag;");
    host.open_settings = (*env)->GetStaticMethodID(env, reader, "openSettings", "(Landroid/app/Activity;)Z");
    if (failed(env)) {
        (*env)->PopLocalFrame(env, NULL);
        return false;
    }
    host.reader = (jclass)(*env)->NewGlobalRef(env, reader);
    host.activity = (*env)->NewGlobalRef(env, activity);
    (*env)->PopLocalFrame(env, NULL);
    return true;
}

static int host_call_int(jmethodID method)
{
    if (host.reader == NULL) return NFC_NO_HOST;
    JNIEnv *env = jni();
    int value = (*env)->CallStaticIntMethod(env, host.reader, method, host.activity);
    return failed(env) ? NFC_NO_HOST : value;
}

/* Keeps a pending Java exception's text ("TagLostException: Tag was lost.") and clears it. */
static bool caught(void)
{
    JNIEnv *env = link.env;
    jthrowable error = (*env)->ExceptionOccurred(env);
    if (error == NULL) return false;
    (*env)->ExceptionClear(env);
    jclass type = (*env)->GetObjectClass(env, error);
    jstring text = (jstring)(*env)->CallObjectMethod(env, error, (*env)->GetMethodID(env, type, "toString", "()Ljava/lang/String;"));
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        text = NULL;
    }
    char full[200];
    java_string(env, text, full, sizeof full);
    const char *name = full;
    for (const char *c = full; *c != '\0' && *c != ':'; c++) {
        if (*c == '.') name = c + 1;
    }
    SDL_strlcpy(link.error, name[0] ? name : "Java exception", sizeof link.error);
    if (SDL_strstr(full, "TagLostException") != NULL || SDL_strstr(full, "out of date") != NULL) link.lost = true;
    if (text != NULL) (*env)->DeleteLocalRef(env, text);
    (*env)->DeleteLocalRef(env, type);
    (*env)->DeleteLocalRef(env, error);
    return true;
}

static jmethodID tech_method(int tech, const char *name, const char *signature)
{
    if (link.tech[tech] == NULL) return NULL;
    jmethodID id = (*link.env)->GetMethodID(link.env, link.type[tech], name, signature);
    return caught() ? NULL : id;
}

static int tech_int(int tech, const char *name, const char *signature)
{
    jmethodID id = tech_method(tech, name, signature);
    if (id == NULL) return -1;
    int value;
    if (signature[2] == 'B') value = (*link.env)->CallByteMethod(link.env, link.tech[tech], id) & 0xFF;
    else if (signature[2] == 'S') value = (*link.env)->CallShortMethod(link.env, link.tech[tech], id) & 0xFFFF;
    else if (signature[2] == 'Z') value = (*link.env)->CallBooleanMethod(link.env, link.tech[tech], id) ? 1 : 0;
    else value = (*link.env)->CallIntMethod(link.env, link.tech[tech], id);
    return caught() ? -1 : value;
}

static int copy_array(jbyteArray array, Uint8 *out, int max)
{
    if (array == NULL) return -1;
    jsize length = (*link.env)->GetArrayLength(link.env, array);
    jsize count = SDL_min(length, (jsize)max);
    (*link.env)->GetByteArrayRegion(link.env, array, 0, count, (jbyte *)out);
    (*link.env)->DeleteLocalRef(link.env, array);
    return (int)count;
}

static int tech_bytes(int tech, const char *name, Uint8 *out, int max)
{
    jmethodID id = tech_method(tech, name, "()[B");
    if (id == NULL) return -1;
    jbyteArray array = (jbyteArray)(*link.env)->CallObjectMethod(link.env, link.tech[tech], id);
    if (caught()) return -1;
    return copy_array(array, out, max);
}

static void android_forget(void)
{
    JNIEnv *env = link.env;
    if (env == NULL) return;
    for (int t = 0; t < TECH_COUNT; t++) {
        if (link.tech[t]) (*env)->DeleteGlobalRef(env, link.tech[t]);
        if (link.type[t]) (*env)->DeleteGlobalRef(env, link.type[t]);
        link.tech[t] = NULL;
        link.type[t] = NULL;
    }
    if (link.tag) (*env)->DeleteGlobalRef(env, link.tag);
    link.tag = NULL;
}

/* Takes a new tag from NfcReader.poll(): keeps it and each technology it speaks (NfcA.get(tag)...). */
static bool android_poll(void)
{
    if (host.reader == NULL) return false;
    JNIEnv *env = link.env;
    jobject tag = (*env)->CallStaticObjectMethod(env, host.reader, host.poll);
    if (failed(env) || tag == NULL) return false;
    android_forget();
    SDL_zero(link.techs);
    link.tag = (*env)->NewGlobalRef(env, tag);
    (*env)->DeleteLocalRef(env, tag);
    static const char *const classes[TECH_COUNT] = {"NfcA", "NfcB", "NfcF", "NfcV", "IsoDep", "Ndef", "NdefFormatable", "MifareClassic", "MifareUltralight", "NfcBarcode"};
    for (int t = 0; t < TECH_COUNT; t++) {
        char name[64], signature[128];
        SDL_snprintf(name, sizeof name, "android/nfc/tech/%s", classes[t]);
        SDL_snprintf(signature, sizeof signature, "(Landroid/nfc/Tag;)Landroid/nfc/tech/%s;", classes[t]);
        jclass type = (*env)->FindClass(env, name);
        if (caught() || type == NULL) continue;
        jmethodID get = (*env)->GetStaticMethodID(env, type, "get", signature);
        jobject object = get ? (*env)->CallStaticObjectMethod(env, type, get, link.tag) : NULL;
        if (!caught() && object != NULL) {
            link.tech[t] = (*env)->NewGlobalRef(env, object);
            link.type[t] = (jclass)(*env)->NewGlobalRef(env, type);
            link.techs[t] = true;
            (*env)->DeleteLocalRef(env, object);
        }
        (*env)->DeleteLocalRef(env, type);
    }
    return true;
}

/* A new android.nfc.NdefMessage(bytes), or NULL with link.error set (FormatException). */
static jobject ndef_message(const Uint8 *bytes, int length)
{
    JNIEnv *env = link.env;
    jclass type = (*env)->FindClass(env, "android/nfc/NdefMessage");
    if (caught()) return NULL;
    jmethodID create = (*env)->GetMethodID(env, type, "<init>", "([B)V");
    jbyteArray array = (*env)->NewByteArray(env, length);
    (*env)->SetByteArrayRegion(env, array, 0, length, (const jbyte *)bytes);
    jobject message = (*env)->NewObject(env, type, create, array);
    return caught() ? NULL : message;
}

/* NdefMessage.toByteArray() */
static int message_bytes(jobject message, Uint8 *out, int max)
{
    if (message == NULL) return -1;
    JNIEnv *env = link.env;
    jclass type = (*env)->GetObjectClass(env, message);
    jmethodID to_bytes = (*env)->GetMethodID(env, type, "toByteArray", "()[B");
    jbyteArray array = (jbyteArray)(*env)->CallObjectMethod(env, message, to_bytes);
    if (caught()) return -1;
    return copy_array(array, out, max);
}

#endif /* __ANDROID__ */

/* ---------------------------------------------------------------- link operations, both kinds */

static void link_forget(void)
{
#ifdef __ANDROID__
    android_forget();
#endif
    SDL_zero(link.techs);
    link.present = false;
    link.connected = -1;
    link.lost = false;
}

static void link_close(void)
{
    if (link.connected < 0) return;
#ifdef __ANDROID__
    if (!link.is_virtual) {
        jmethodID id = tech_method(link.connected, "close", "()V");
        if (id) (*link.env)->CallVoidMethod(link.env, link.tech[link.connected], id);
        caught();
    }
#endif
    link.connected = -1;
}

/* Only one technology of a tag can be connected at a time. */
static bool link_connect(int tech)
{
    if (link.lost || !link.techs[tech]) {
        if (!link.lost) SDL_snprintf(link.error, sizeof link.error, "the tag has no %s", tech_name(tech));
        return false;
    }
    if (link.connected == tech) return true;
    link_close();
    if (link.is_virtual) {
        if (!shared.virtual_present) {
            SDL_strlcpy(link.error, "TagLostException: Tag was lost.", sizeof link.error);
            link.lost = true;
            return false;
        }
        vtag.halted = false;
        vtag.authed = false;
        link.connected = tech;
        return true;
    }
#ifdef __ANDROID__
    jmethodID id = tech_method(tech, "connect", "()V");
    if (id == NULL) return false;
    (*link.env)->CallVoidMethod(link.env, link.tech[tech], id);
    if (caught()) {
        link.lost = true; /* connect() fails when the tag is gone */
        return false;
    }
    link.connected = tech;
    return true;
#else
    return false;
#endif
}

/* After a NAK the chip falls back to idle: select it again. Authentication is lost too. */
static bool link_reselect(void)
{
    int tech = link.connected;
    link_close();
    return tech >= 0 && link_connect(tech);
}

/* Raw bytes to the tag and its answer. Returns the answer's length, or -1. */
static int link_transceive(int tech, const Uint8 *command, int length, Uint8 *answer, int max)
{
    if (!link_connect(tech)) return -1;
    SDL_LockMutex(shared.lock);
    shared.commands++;
    shared.bytes_sent += length;
    SDL_UnlockMutex(shared.lock);
    int count = -1;
    if (link.is_virtual) {
        SDL_Delay(3 + (Uint32)length / 4); /* a radio is not instant: it makes the trace believable */
        count = virtual_command(command, length, answer, max);
        if (count < 0) SDL_strlcpy(link.error, "IOException: Transceive failed", sizeof link.error);
    }
#ifdef __ANDROID__
    else {
        JNIEnv *env = link.env;
        jmethodID id = tech_method(tech, "transceive", "([B)[B");
        if (id == NULL) return -1;
        jbyteArray bytes = (*env)->NewByteArray(env, length);
        (*env)->SetByteArrayRegion(env, bytes, 0, length, (const jbyte *)command);
        jbyteArray reply = (jbyteArray)(*env)->CallObjectMethod(env, link.tech[tech], id, bytes);
        (*env)->DeleteLocalRef(env, bytes);
        if (caught()) count = -1;
        else count = reply ? copy_array(reply, answer, max) : 0;
    }
#endif
    if (count > 0) {
        SDL_LockMutex(shared.lock);
        shared.bytes_received += count;
        SDL_UnlockMutex(shared.lock);
    }
    return count;
}

/* transceive() with a trace: ">>" sent, "<<" received and how long it took. */
static int exchange(int tech, const char *what, const Uint8 *command, int length, Uint8 *answer, int max)
{
    if (what && what[0]) trace(INK_DIM, "", "%s", what);
    trace_bytes(INK_TX, ">>", command, length, NULL);
    Uint64 start = SDL_GetTicksNS();
    int count = link_transceive(tech, command, length, answer, max);
    if (count < 0) {
        trace(INK_ERR, "!!", "%s", link.error);
        return -1;
    }
    char note[32];
    SDL_snprintf(note, sizeof note, "%.1f ms", (double)(SDL_GetTicksNS() - start) / 1e6);
    trace_bytes(INK_RX, "<<", answer, count, note);
    return count;
}

/* ================================================================ Type 2 tags (NTAG, Ultralight) */

/* GET_VERSION answers of NXP Type 2 chips, and where their configuration pages are. */
typedef struct {
    Uint8 type, storage;
    const char *name;
    int pages;      /* all pages */
    int user_last;  /* last user data page */
    int dynlock;    /* dynamic lock page, or 0 */
    int cfg;        /* CFG0 page (then CFG1, PWD, PACK), or 0 */
} Product;

static const Product products[] = {
    {0x03, 0x0B, "MIFARE Ultralight EV1 (MF0UL11)", 20, 0x0F, 0, 0x10},
    {0x03, 0x0E, "MIFARE Ultralight EV1 (MF0UL21)", 41, 0x23, 0x24, 0x25},
    {0x04, 0x0B, "NTAG210", 20, 0x0F, 0, 0x10},
    {0x04, 0x0E, "NTAG212", 41, 0x23, 0x24, 0x25},
    {0x04, 0x0F, "NTAG213", 45, 0x27, 0x28, 0x29},
    {0x04, 0x11, "NTAG215", 135, 0x81, 0x82, 0x83},
    {0x04, 0x13, "NTAG216", 231, 0xE1, 0xE2, 0xE3},
};

static const Product ultralight_plain = {0, 0, "MIFARE Ultralight / NTAG203 (no GET_VERSION)", 16, 0x0F, 0, 0};

static int t2_tech(void) { return link.techs[TECH_ULTRALIGHT] ? TECH_ULTRALIGHT : TECH_NFCA; }

static bool is_type2(void)
{
    if (link.techs[TECH_ULTRALIGHT]) return true;
    return false;
}

/* READ: 16 bytes from four pages. */
static bool t2_read(int page, Uint8 out[16], bool quiet)
{
    Uint8 command[2] = {0x30, (Uint8)page}, answer[32];
    int count = quiet ? link_transceive(t2_tech(), command, 2, answer, sizeof answer) : exchange(t2_tech(), NULL, command, 2, answer, sizeof answer);
    if (count != 16 && count != 18) return false; /* a 1-byte answer is a NAK */
    SDL_memcpy(out, answer, 16);
    return true;
}

/* WRITE: one page. The ACK is the 4-bit value A; some phones hand back nothing at all. */
static bool t2_write(int page, const Uint8 data[4])
{
    Uint8 command[6] = {0xA2, (Uint8)page, data[0], data[1], data[2], data[3]}, answer[8];
#ifdef __ANDROID__
    if (!link.is_virtual && link.techs[TECH_ULTRALIGHT]) {
        /* MifareUltralight.writePage(): Android's own WRITE, which handles the 4-bit ACK on every phone. */
        trace_bytes(INK_TX, ">>", command, 6, "writePage");
        jmethodID id = link_connect(TECH_ULTRALIGHT) ? tech_method(TECH_ULTRALIGHT, "writePage", "(I[B)V") : NULL;
        if (id == NULL) {
            trace(INK_ERR, "!!", "%s", link.error);
            return false;
        }
        jbyteArray bytes = (*link.env)->NewByteArray(link.env, 4);
        (*link.env)->SetByteArrayRegion(link.env, bytes, 0, 4, (const jbyte *)data);
        (*link.env)->CallVoidMethod(link.env, link.tech[TECH_ULTRALIGHT], id, page, bytes);
        (*link.env)->DeleteLocalRef(link.env, bytes);
        SDL_LockMutex(shared.lock);
        shared.commands++;
        shared.bytes_sent += 6;
        SDL_UnlockMutex(shared.lock);
        if (caught()) {
            trace(INK_ERR, "!!", "%s", link.error);
            return false;
        }
        trace(INK_RX, "<<", "ACK");
        return true;
    }
#endif
    int count = exchange(t2_tech(), NULL, command, 6, answer, sizeof answer);
    if (count < 0) return false;
    if (count >= 1 && (answer[0] & 0x0F) != 0x0A) {
        SDL_snprintf(link.error, sizeof link.error, "NAK %X on page %02X", answer[0] & 0x0F, page);
        trace(INK_ERR, "!!", "%s", link.error);
        return false;
    }
    return true;
}

static bool t2_auth(const Uint8 password[4], Uint8 pack[2])
{
    Uint8 command[5] = {0x1B, password[0], password[1], password[2], password[3]}, answer[8];
    int count = exchange(t2_tech(), "PWD_AUTH (password)", command, 5, answer, sizeof answer);
    if (count < 2) {
        SDL_strlcpy(link.error, "wrong password (or no password support)", sizeof link.error);
        return false;
    }
    if (pack) SDL_memcpy(pack, answer, 2);
    trace(INK_OK, "OK", "authenticated, PACK %02X %02X", answer[0], answer[1]);
    return true;
}

/* GET_VERSION; falls back to the plain Ultralight when the chip does not know it. */
static const Product *t2_identify(Uint8 version[8])
{
    static const Uint8 get_version[1] = {0x60};
    Uint8 answer[32];
    int count = exchange(t2_tech(), "GET_VERSION", get_version, 1, answer, sizeof answer);
    if (count == 8) {
        SDL_memcpy(version, answer, 8);
        for (size_t i = 0; i < SDL_arraysize(products); i++) {
            if (products[i].type == answer[2] && products[i].storage == answer[6]) return &products[i];
        }
        return &ultralight_plain;
    }
    SDL_memset(version, 0, 8);
    link_reselect(); /* older chips answer with a NAK and go idle */
    return &ultralight_plain;
}

/* Where the NDEF TLV starts in the data area (from page 4), skipping lock and memory control TLVs. */
static int tlv_find(const Uint8 *data, int size, int *message_start, int *message_length)
{
    *message_start = -1;
    *message_length = 0;
    for (int i = 0; i < size;) {
        Uint8 t = data[i];
        if (t == 0x00) { /* NULL TLV */
            i++;
            continue;
        }
        if (t == 0xFE) return i; /* terminator: a new NDEF TLV may go here */
        if (i + 1 >= size) return -1;
        int length = data[i + 1], header = 2;
        if (length == 0xFF) {
            if (i + 3 >= size) return -1;
            length = data[i + 2] << 8 | data[i + 3];
            header = 4;
        }
        if (t == 0x03) {
            *message_start = i + header;
            *message_length = SDL_min(length, size - i - header);
            return i;
        }
        i += header + length;
    }
    return -1;
}

/* ================================================================ reading a tag */

static TagInfo scratch; /* filled here, then copied into shared.info */

static void row(int icon, Uint8 ink, const char *key, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(4);
static void row(int icon, Uint8 ink, const char *key, const char *format, ...)
{
    if (scratch.row_count >= INFO_ROWS) return;
    InfoRow *r = &scratch.rows[scratch.row_count++];
    r->icon = icon;
    r->ink = ink;
    SDL_strlcpy(r->key, key, sizeof r->key);
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(r->value, sizeof r->value, format, args);
    va_end(args);
}

static const char *manufacturer(Uint8 code)
{
    switch (code) {
        case 0x02: return "STMicroelectronics";
        case 0x04: return "NXP";
        case 0x05: return "Infineon";
        case 0x07: return "Texas Instruments";
        case 0x08: return "Fujitsu";
        case 0x0C: return "Toshiba";
        case 0x16: return "EM Microelectronic";
        case 0x1F: return "Melexis";
        case 0x2B: return "Maxim";
        case 0x33: return "AMIC";
        case 0x44: return "GenTag";
        case 0x57: return "Shanghai Fudan";
        default: return NULL;
    }
}

/* Fills scratch from a Type 2 tag. */
static void read_type2(const Uint8 *password)
{
    TagInfo *in = &scratch;
    Uint8 version[8], answer[32];
    trace(INK_HEAD, "##", "Type 2 tag: raw commands over %s", tech_name(t2_tech()));
    const Product *product = t2_identify(version);
    if (link.lost) return;
    SDL_strlcpy(in->chip, product->name, sizeof in->chip);
    if (version[1]) trace(INK_DIM, "", "vendor %02X, type %02X, subtype %02X, v%d.%d, storage %02X", version[1], version[2], version[3], version[4], version[5], version[6]);

    /* The originality signature: ECDSA over the UID, made by NXP at the factory. */
    const char *signature = "not supported by this chip";
    Uint8 ink = INK_DIM;
    if (product->cfg) {
        static const Uint8 read_sig[2] = {0x3C, 0x00};
        int count = exchange(t2_tech(), "READ_SIG (originality signature)", read_sig, 2, answer, sizeof answer);
        if (count == 32) {
            static char text[96];
            const char *key = signature_check(in->uid_bytes, in->uid_length, answer);
            bool blank = true;
            for (int i = 0; i < 32; i++) blank = blank && answer[i] == 0;
            if (key) SDL_snprintf(text, sizeof text, "Valid (NXP %s public key)", key), ink = INK_OK;
            else if (blank) SDL_snprintf(text, sizeof text, "None: all zeros%s", in->is_virtual ? " (virtual tag)" : " (clone?)"), ink = INK_WARN;
            else SDL_snprintf(text, sizeof text, "INVALID: not signed by NXP (clone or other maker)"), ink = INK_ERR;
            signature = text;
            trace(ink, "SIG", "%s", text);
        } else {
            link_reselect();
        }
    }

    Uint8 pack[2];
    bool authed = false;
    if (password) {
        authed = t2_auth(password, pack);
        if (!authed) {
            row(ICON_LOCK, INK_ERR, "Password", "rejected: %s", link.error);
            link_reselect();
        }
    }

    /* Read every page, four at a time. Pages behind a password answer with a NAK. */
    int pages = product->pages, read = 0;
    set_step(0.1f, "dumping %d pages", pages);
    trace(INK_DIM, "READ", "30 nn: four pages per command");
    while (read < pages && !link.lost && !quit_requested()) {
        Uint8 block[16];
        if (!t2_read(read, block, read > 0)) {
            trace(INK_WARN, "!!", "page %02X does not answer: %s", read, read < 4 ? "not a Type 2 tag?" : "password protected or end of memory");
            link_reselect();
            if (authed && password) t2_auth(password, pack);
            break;
        }
        int take = SDL_min(4, pages - read);
        SDL_memcpy(in->memory + read * 4, block, (size_t)take * 4);
        read += take;
        set_step(0.1f + 0.8f * (float)read / (float)pages, "page %02X / %02X", read, pages);
    }
    if (read > 0) trace_bytes(INK_TEXT, "MEM", in->memory, SDL_min(read * 4, 16), "...");
    in->memory_kind = MEM_TYPE2;
    in->memory_units = read;
    in->unit_size = 4;
    in->total_units = pages;

    const Uint8 *m = in->memory, *cc = m + 12;
    int data_size = read >= 4 && cc[0] == 0xE1 ? cc[2] * 8 : 0;
    int user_last = product->user_last;
    if (product == &ultralight_plain && data_size > 0) user_last = SDL_min(3 + data_size / 4, 255);
    in->user_first = 4;
    in->user_last = user_last;
    for (int p = 0; p < pages && p < MEM_MAX / 4; p++) {
        Uint8 region = REGION_DATA;
        if (p < 2) region = REGION_UID;
        else if (p == 2) region = REGION_LOCK;
        else if (p == 3) region = REGION_CC;
        else if (product->dynlock && p == product->dynlock) region = REGION_DYNLOCK;
        else if (product->cfg && (p == product->cfg || p == product->cfg + 1)) region = REGION_CONFIG;
        else if (product->cfg && p >= product->cfg + 2) region = REGION_SECRET;
        else if (p > user_last) region = REGION_CONFIG;
        if (p >= read) region = REGION_UNREAD;
        in->region[p] = region;
    }

    int auth0 = 0xFF, access = 0;
    if (product->cfg && read > product->cfg + 1) {
        auth0 = m[product->cfg * 4 + 3];
        access = m[(product->cfg + 1) * 4];
    } else if (product->cfg && read <= product->cfg) {
        auth0 = read; /* could not reach the config pages: they are behind the password */
        access = 0x80;
    }
    in->protected_by_password = product->cfg && auth0 < pages;
    char memory_text[96];
    SDL_snprintf(memory_text, sizeof memory_text, "%d bytes: %d pages (4 bytes each)", pages * 4, pages);

    row(ICON_SIGN, ink, "Signature", "%s", signature);
    if (!product->cfg) row(ICON_LOCK, INK_DIM, "Protected by password", "No (no password support)");
    else if (!in->protected_by_password) row(ICON_UNLOCK, INK_OK, "Protected by password", "No");
    else row(ICON_LOCK, INK_WARN, "Protected by password", "Yes, from page %02X: %s%s", auth0, access & 0x80 ? "reads and writes" : "writes only",
             authed ? " (unlocked)" : "");
    row(ICON_MEMORY, INK_TEXT, "Memory information", "%s", memory_text);

    bool locked = read >= 3 && (m[10] != 0 || (m[11] & 0xF8) != 0);
    if (data_size == 0) {
        row(ICON_FORMAT, INK_WARN, "Data format", read >= 4 ? "Not formatted for NDEF (CC %02X %02X %02X %02X)" : "Unknown", cc[0], cc[1], cc[2], cc[3]);
        return;
    }
    row(ICON_FORMAT, INK_TEXT, "Data format", "NFC Forum Type 2 (NDEF %d.%d)", cc[1] >> 4, cc[1] & 15);
    in->writable = cc[3] == 0x00 && !locked;
    int available = SDL_min(data_size, SDL_max(0, read * 4 - 16));
    int message_start, message_length;
    int tlv = tlv_find(m + 16, available, &message_start, &message_length);
    int header = data_size - SDL_max(tlv, 0) > 257 ? 4 : 2;
    in->ndef_capacity = SDL_max(0, data_size - SDL_max(tlv, 0) - header);
    if (message_start >= 0) {
        in->ndef_length = SDL_min(message_length, NDEF_MAX);
        SDL_memcpy(in->ndef, m + 16 + message_start, (size_t)in->ndef_length);
        in->has_ndef = message_length > 0;
    }
    row(ICON_SIZE, INK_TEXT, "Size", "%d / %d bytes", in->ndef_length, in->ndef_capacity);
    row(ICON_PEN, in->writable ? INK_OK : INK_WARN, "Writable", "%s", in->writable ? "Yes" : cc[3] == 0x0F ? "No (read-only)" : "No (some pages locked)");
    row(ICON_SHIELD, INK_TEXT, "Can be made read-only", "%s", in->writable ? "Yes" : "No");
    trace(INK_DIM, "CC", "%02X %02X %02X %02X: %d data bytes, %s", cc[0], cc[1], cc[2], cc[3], data_size, cc[3] == 0 ? "read/write" : "read-only");
}

#ifdef __ANDROID__
/* emv.c talks to the card through this: every APDU shows in the trace. */
static int emv_send(void *user, const Uint8 *command, int length, Uint8 *answer, int max)
{
    (void)user;
    if (link.lost || quit_requested()) return -1;
    return exchange(TECH_ISODEP, NULL, command, length, answer, max);
}

/* Bank cards: the payment application's public data (emv.c), as rows. */
static void read_payment_card(void)
{
    TagInfo *in = &scratch;
    static EmvCard card;
    /* A card computes during GET PROCESSING OPTIONS: give it more than Android's default time. */
    jmethodID set_timeout = link_connect(TECH_ISODEP) ? tech_method(TECH_ISODEP, "setTimeout", "(I)V") : NULL;
    if (set_timeout) {
        (*link.env)->CallVoidMethod(link.env, link.tech[TECH_ISODEP], set_timeout, 3000);
        caught();
    }
    set_step(0.3f, "payment card? SELECT 2PAY.SYS.DDF01");
    trace(INK_HEAD, "##", "EMV: looking for a payment application");
    if (!emv_read(emv_send, NULL, &card)) {
        row(ICON_WARN, INK_WARN, "Payment card", "The card left before the end: hold it flat and still");
        return;
    }
    if (!card.answered) {
        trace(INK_DIM, "EMV", "%s", card.note);
        return;
    }
    set_step(0.9f, "payment card read");
    SDL_snprintf(in->chip, sizeof in->chip, "Payment card (%s)", card.brand);
    char apps[200] = "";
    for (int i = 0; i < card.app_count; i++) {
        char one[96];
        SDL_snprintf(one, sizeof one, "%s%s (%s)", i ? ", " : "", card.apps[i].label, card.apps[i].aid);
        SDL_strlcat(apps, one, sizeof apps);
    }
    row(ICON_CARD, INK_HEAD, "Payment application", "%s", apps);
    if (card.pan[0]) {
        emv_group_pan(card.pan, false, in->card_number, sizeof in->card_number);
        emv_group_pan(card.pan, true, in->card_masked, sizeof in->card_masked);
        in->card_row = in->row_count;
        row(ICON_CARD, INK_HEAD, "Card number", "%s", in->card_masked);
        trace(INK_OK, "PAN", "%s (tap the row in READ to show it)", in->card_masked);
    }
    if (SDL_strlen(card.expiry) == 4) {
        int yy = (card.expiry[0] - '0') * 10 + (card.expiry[1] - '0'), mm = (card.expiry[2] - '0') * 10 + (card.expiry[3] - '0');
        SDL_Time now_ns = 0;
        SDL_DateTime now;
        bool expired = false;
        if (SDL_GetCurrentTime(&now_ns) && SDL_TimeToDateTime(now_ns, &now, true)) expired = 2000 + yy < now.year || (2000 + yy == now.year && mm < now.month);
        row(ICON_INFO, expired ? INK_WARN : INK_TEXT, "Expires", "%02d/20%02d%s", mm, yy, expired ? " (expired)" : "");
    }
    if (SDL_strlen(card.effective) == 4) row(ICON_INFO, INK_DIM, "Valid from", "%.2s/20%.2s", card.effective + 2, card.effective);
    if (card.name[0]) row(ICON_CONTACT, INK_TEXT, "Cardholder", "%s", card.name);
    if (card.country >= 0) {
        const char *country = emv_country(card.country);
        row(ICON_GEO, INK_TEXT, "Issuer country", "%s (%03d)", country ? country : "code", card.country);
    }
    if (card.pin_tries >= 0) row(ICON_LOCK, card.pin_tries == 0 ? INK_ERR : INK_TEXT, "PIN tries left", "%d%s", card.pin_tries, card.pin_tries == 0 ? ": PIN blocked, ask the bank" : "");
    if (card.atc >= 0) row(ICON_INFO, INK_TEXT, "Transactions made", "%d (the card's own counter)", card.atc);
    if (card.log_offered > 0) row(ICON_MEMORY, INK_TEXT, "Transaction log", "%d recent of %d slots", card.log_count, card.log_offered);
    else row(ICON_MEMORY, INK_DIM, "Transaction log", "Not kept by this card");
    for (int i = 0; i < card.log_count; i++) {
        char key[24];
        SDL_snprintf(key, sizeof key, "Purchase %d", i + 1);
        row(ICON_RAW, INK_TEXT, key, "%s", card.log[i]);
        trace(INK_TEXT, "LOG", "%s", card.log[i]);
    }
    if (card.note[0]) row(ICON_INFO, INK_DIM, "Note", "%s", card.note);
    row(ICON_SHIELD, INK_DIM, "Safety", "No PIN, CVV or keys here: this data cannot pay");
}

/* Other tags: what Android's classes tell, NDEF through the Ndef class. */
static void read_android_other(void)
{
    TagInfo *in = &scratch;
    Uint8 bytes[64];
    char hex[200];
    if (link.techs[TECH_ISODEP]) {
        int n = tech_bytes(TECH_ISODEP, "getHistoricalBytes", bytes, sizeof bytes);
        if (n > 0) row(ICON_CHIP, INK_TEXT, "Historical bytes", "%s", hex_string(bytes, n, ' ', hex, sizeof hex));
        n = tech_bytes(TECH_ISODEP, "getHiLayerResponse", bytes, sizeof bytes);
        if (n > 0) row(ICON_CHIP, INK_TEXT, "Hi-layer response", "%s", hex_string(bytes, n, ' ', hex, sizeof hex));
        int max = tech_int(TECH_ISODEP, "getMaxTransceiveLength", "()I");
        if (max > 0) row(ICON_INFO, INK_DIM, "Max frame", "%d bytes%s", max, tech_int(TECH_ISODEP, "isExtendedLengthApduSupported", "()Z") == 1 ? ", extended APDUs" : "");
        if (in->chip[0] == '\0') SDL_strlcpy(in->chip, "ISO 14443-4 smart card", sizeof in->chip);
        read_payment_card();
    }
    if (link.techs[TECH_NFCV]) {
        row(ICON_INFO, INK_TEXT, "DSFID", "0x%02X", tech_int(TECH_NFCV, "getDsfId", "()B"));
        row(ICON_INFO, INK_TEXT, "Response flags", "0x%02X", tech_int(TECH_NFCV, "getResponseFlags", "()B"));
        if (in->chip[0] == '\0') SDL_strlcpy(in->chip, "ISO 15693 vicinity tag", sizeof in->chip);
    }
    if (link.techs[TECH_NFCB]) {
        int n = tech_bytes(TECH_NFCB, "getApplicationData", bytes, sizeof bytes);
        if (n > 0) row(ICON_INFO, INK_TEXT, "Application data", "%s", hex_string(bytes, n, ' ', hex, sizeof hex));
        n = tech_bytes(TECH_NFCB, "getProtocolInfo", bytes, sizeof bytes);
        if (n > 0) row(ICON_INFO, INK_TEXT, "Protocol info", "%s", hex_string(bytes, n, ' ', hex, sizeof hex));
    }
    if (link.techs[TECH_NFCF]) {
        int n = tech_bytes(TECH_NFCF, "getSystemCode", bytes, sizeof bytes);
        if (n > 0) row(ICON_INFO, INK_TEXT, "System code", "%s", hex_string(bytes, n, ' ', hex, sizeof hex));
        n = tech_bytes(TECH_NFCF, "getManufacturer", bytes, sizeof bytes);
        if (n > 0) row(ICON_INFO, INK_TEXT, "PMm", "%s", hex_string(bytes, n, ' ', hex, sizeof hex));
        if (in->chip[0] == '\0') SDL_strlcpy(in->chip, "FeliCa", sizeof in->chip);
    }
    if (link.techs[TECH_CLASSIC]) {
        int type = tech_int(TECH_CLASSIC, "getType", "()I"), size = tech_int(TECH_CLASSIC, "getSize", "()I");
        int sectors = tech_int(TECH_CLASSIC, "getSectorCount", "()I"), blocks = tech_int(TECH_CLASSIC, "getBlockCount", "()I");
        SDL_snprintf(in->chip, sizeof in->chip, "MIFARE %s %dK", type == 1 ? "Plus" : type == 2 ? "Pro" : "Classic", size / 1024);
        row(ICON_MEMORY, INK_TEXT, "Memory information", "%d bytes: %d sectors, %d blocks (16 bytes each)", size, sectors, blocks);
        row(ICON_LOCK, INK_DIM, "Protected by password", "Keys A/B per sector (Crypto1)");
        /* Sector dump with the public default keys: transport cards use secret keys and stay unread. */
        static const Uint8 keys[3][6] = {{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, {0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5}, {0xD3, 0xF7, 0xD3, 0xF7, 0xD3, 0xF7}};
        jmethodID auth = tech_method(TECH_CLASSIC, "authenticateSectorWithKeyA", "(I[B)Z");
        jmethodID read_block = tech_method(TECH_CLASSIC, "readBlock", "(I)[B");
        jmethodID first_block = tech_method(TECH_CLASSIC, "sectorToBlock", "(I)I");
        jmethodID count_blocks = tech_method(TECH_CLASSIC, "getBlockCountInSector", "(I)I");
        in->memory_kind = MEM_CLASSIC;
        in->unit_size = 16;
        in->total_units = SDL_min(blocks, MEM_MAX / 16);
        if (auth && read_block && first_block && count_blocks && link_connect(TECH_CLASSIC)) {
            JNIEnv *env = link.env;
            int opened = 0;
            for (int s = 0; s < sectors && !link.lost && !quit_requested(); s++) {
                set_step(0.2f + 0.7f * (float)s / (float)sectors, "sector %d / %d", s, sectors);
                /* No JNI call while an exception is pending: check after each one. */
                int first = (*env)->CallIntMethod(env, link.tech[TECH_CLASSIC], first_block, s);
                if (caught()) break;
                int count = (*env)->CallIntMethod(env, link.tech[TECH_CLASSIC], count_blocks, s);
                if (caught()) break;
                bool ok = false;
                for (int k = 0; k < 3 && !ok; k++) {
                    jbyteArray key = (*env)->NewByteArray(env, 6);
                    (*env)->SetByteArrayRegion(env, key, 0, 6, (const jbyte *)keys[k]);
                    ok = (*env)->CallBooleanMethod(env, link.tech[TECH_CLASSIC], auth, s, key);
                    (*env)->DeleteLocalRef(env, key);
                    if (caught()) ok = false;
                    if (link.lost) break;
                }
                trace(ok ? INK_OK : INK_DIM, "SEC", "%02d: %s", s, ok ? "opened with a default key" : "secret key: not read");
                for (int b = 0; b < count && first + b < in->total_units; b++) {
                    Uint8 *dest = in->memory + (first + b) * 16;
                    in->region[first + b] = REGION_UNREAD;
                    if (!ok) continue;
                    jbyteArray data = (jbyteArray)(*env)->CallObjectMethod(env, link.tech[TECH_CLASSIC], read_block, first + b);
                    if (caught() || data == NULL) continue;
                    copy_array(data, dest, 16);
                    in->region[first + b] = b == count - 1 ? REGION_SECRET : first + b == 0 ? REGION_UID : REGION_DATA;
                }
                if (ok) opened++;
            }
            in->memory_units = in->total_units;
            row(ICON_KEY, opened ? INK_OK : INK_DIM, "Default keys", "%d of %d sectors opened", opened, sectors);
        }
    }
    if (link.techs[TECH_NDEF]) {
        char type[96] = "";
        jmethodID get_type = tech_method(TECH_NDEF, "getType", "()Ljava/lang/String;");
        if (get_type) {
            jstring text = (jstring)(*link.env)->CallObjectMethod(link.env, link.tech[TECH_NDEF], get_type);
            if (!caught()) java_string(link.env, text, type, sizeof type);
        }
        static const struct {
            const char *android, *name;
        } formats[] = {{"org.nfcforum.ndef.type1", "NFC Forum Type 1"}, {"org.nfcforum.ndef.type2", "NFC Forum Type 2"},
                       {"org.nfcforum.ndef.type3", "NFC Forum Type 3"}, {"org.nfcforum.ndef.type4", "NFC Forum Type 4"},
                       {"com.nxp.ndef.mifareclassic", "MIFARE Classic (NXP)"}, {"android.ndef.unknown", "unknown"}};
        const char *format = type;
        for (size_t i = 0; i < SDL_arraysize(formats); i++) {
            if (SDL_strcmp(type, formats[i].android) == 0) format = formats[i].name;
        }
        row(ICON_FORMAT, INK_TEXT, "Data format", "%s", format);
        in->ndef_capacity = tech_int(TECH_NDEF, "getMaxSize", "()I");
        in->writable = tech_int(TECH_NDEF, "isWritable", "()Z") == 1;
        bool can_lock = tech_int(TECH_NDEF, "canMakeReadOnly", "()Z") == 1;
        /* The message as it is now (getNdefMessage needs a connection), else what Android cached at discovery. */
        int n = -1;
        if (link_connect(TECH_NDEF)) {
            jmethodID live = tech_method(TECH_NDEF, "getNdefMessage", "()Landroid/nfc/NdefMessage;");
            jobject message = live ? (*link.env)->CallObjectMethod(link.env, link.tech[TECH_NDEF], live) : NULL;
            if (!caught()) n = message ? message_bytes(message, in->ndef, NDEF_MAX) : 0;
        }
        if (n < 0) {
            jmethodID cached = tech_method(TECH_NDEF, "getCachedNdefMessage", "()Landroid/nfc/NdefMessage;");
            jobject message = cached ? (*link.env)->CallObjectMethod(link.env, link.tech[TECH_NDEF], cached) : NULL;
            if (!caught() && message) n = message_bytes(message, in->ndef, NDEF_MAX);
        }
        in->ndef_length = SDL_max(n, 0);
        in->has_ndef = n > 0;
        row(ICON_SIZE, INK_TEXT, "Size", "%d / %d bytes", in->ndef_length, SDL_max(in->ndef_capacity, 0));
        row(ICON_PEN, in->writable ? INK_OK : INK_WARN, "Writable", "%s", in->writable ? "Yes" : "No");
        row(ICON_SHIELD, INK_TEXT, "Can be made read-only", "%s", can_lock ? "Yes" : "No");
    } else if (link.techs[TECH_FORMATABLE]) {
        row(ICON_FORMAT, INK_WARN, "Data format", "Blank: can be formatted for NDEF");
        in->writable = true;
    } else {
        row(ICON_FORMAT, INK_DIM, "Data format", "No NDEF support");
    }
}
#endif

/* Reads everything about the tag held now into shared.info. */
static bool read_tag(const Uint8 *password)
{
    TagInfo *in = &scratch;
    SDL_zerop(in);
    in->card_row = -1;
    in->is_virtual = link.is_virtual;
    char hex[64];
    set_step(0.05f, "identifying the tag");
    trace(INK_HEAD, "##", "TAG DETECTED%s", link.is_virtual ? " (virtual NTAG215)" : "");

    if (link.is_virtual) {
        for (int i = 0; i < 3; i++) in->uid_bytes[i] = vtag.memory[i];
        for (int i = 0; i < 4; i++) in->uid_bytes[3 + i] = vtag.memory[4 + i];
        in->uid_length = 7;
    }
#ifdef __ANDROID__
    else {
        jclass tag_class = (*link.env)->GetObjectClass(link.env, link.tag);
        jmethodID get_id = (*link.env)->GetMethodID(link.env, tag_class, "getId", "()[B");
        jbyteArray id = (jbyteArray)(*link.env)->CallObjectMethod(link.env, link.tag, get_id);
        /* Never inside SDL_max: the macro evaluates its arguments twice, so copy_array would run
         * twice and the second run would use the array the first one deleted (a crash inside ART). */
        if (!caught()) {
            int copied = copy_array(id, in->uid_bytes, sizeof in->uid_bytes);
            in->uid_length = copied > 0 ? copied : 0;
        }
        (*link.env)->DeleteLocalRef(link.env, tag_class);
    }
#endif
    SDL_memcpy(in->techs, link.techs, sizeof in->techs);
    hex_string(in->uid_bytes, in->uid_length, ':', in->uid, sizeof in->uid);
    trace(INK_HEAD, "UID", "%s", in->uid[0] ? in->uid : "(random or none)");

    /* Tag type: the standard, and the maker from the first UID byte. */
    const char *standard = link.techs[TECH_NFCA] ? (link.techs[TECH_ISODEP] ? "ISO 14443-4A" : "ISO 14443-3A")
                         : link.techs[TECH_NFCB] ? "ISO 14443-3B"
                         : link.techs[TECH_NFCF] ? "JIS 6319-4 (FeliCa)"
                         : link.techs[TECH_NFCV] ? "ISO 15693"
                         : "unknown";
    const char *maker = in->uid_length >= 7 ? manufacturer(link.techs[TECH_NFCV] ? in->uid_bytes[1] : in->uid_bytes[0]) : NULL;

    char techs[160] = "";
    for (int t = 0; t < TECH_COUNT; t++) {
        if (!link.techs[t]) continue;
        if (techs[0]) SDL_strlcat(techs, ", ", sizeof techs);
        SDL_strlcat(techs, tech_name(t), sizeof techs);
    }
    int type_row = scratch.row_count;
    row(ICON_TAG, INK_HEAD, "Tag type", "%s", standard);
    row(ICON_CHIP, INK_TEXT, "Technologies available", "%s", techs);
    row(ICON_KEY, INK_HEAD, "Serial number", "%s", in->uid[0] ? in->uid : "(none)");

    if (link.techs[TECH_NFCA]) {
        int atqa_value = -1, sak = -1;
        if (link.is_virtual) {
            atqa_value = 0x0044;
            sak = 0x00;
        }
#ifdef __ANDROID__
        else {
            Uint8 atqa[4] = {0};
            if (tech_bytes(TECH_NFCA, "getAtqa", atqa, sizeof atqa) == 2) atqa_value = atqa[1] << 8 | atqa[0];
            sak = tech_int(TECH_NFCA, "getSak", "()S");
        }
#endif
        row(ICON_INFO, INK_TEXT, "ATQA", "0x%04X", atqa_value & 0xFFFF);
        row(ICON_INFO, INK_TEXT, "SAK", "0x%02X", sak & 0xFF);
        trace(INK_DIM, "ATQA", "%04X  SAK %02X", atqa_value & 0xFFFF, sak & 0xFF);
    }

    if (is_type2() || link.is_virtual) {
        read_type2(password);
    }
#ifdef __ANDROID__
    else {
        read_android_other();
    }
#endif
    link_close();

    if (in->chip[0]) {
        SDL_snprintf(in->rows[type_row].value, sizeof in->rows[type_row].value, "%s%s%s - %s", standard, maker ? " / " : "", maker ? maker : "", in->chip);
    }
    if (in->has_ndef) {
        in->record_count = ndef_decode(in->ndef, in->ndef_length, in->records, MAX_RECORDS);
        if (in->record_count < 0) {
            in->record_count = 0;
            row(ICON_WARN, INK_ERR, "NDEF", "malformed message (%d bytes)", in->ndef_length);
        }
        trace_bytes(INK_TEXT, "NDEF", in->ndef, SDL_min(in->ndef_length, 48), in->ndef_length > 48 ? "..." : "");
        trace(INK_OK, "OK", "%d record(s), %d bytes", in->record_count, in->ndef_length);
    } else {
        trace(INK_DIM, "NDEF", "no NDEF message");
    }
    (void)hex;
    SDL_LockMutex(shared.lock);
    int serial = shared.info.serial + 1;
    shared.info = scratch;
    shared.info.serial = serial;
    SDL_UnlockMutex(shared.lock);
    return !link.lost;
}

/* ================================================================ jobs */

static bool fail(char *result, size_t size, const char *format, ...) SDL_PRINTF_VARARG_FUNC(3);
static bool fail(char *result, size_t size, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(result, size, format, args);
    va_end(args);
    trace(INK_ERR, "!!", "%s", result);
    return false;
}

/* Writes an NDEF message into a Type 2 tag page by page; the first page (with the length) goes last. */
static bool write_type2(const Job *job, const Uint8 *message, int length, char *result, size_t size)
{
    Uint8 pack[2];
    if (job->has_password && !t2_auth(job->password, pack)) return fail(result, size, "password rejected");
    Uint8 head[16];
    if (!t2_read(0, head, false)) return fail(result, size, "cannot read the tag: %s", link.error);
    const Uint8 *cc = head + 12;
    if (cc[0] != 0xE1) return fail(result, size, "not formatted for NDEF (CC %02X): use FORMAT first", cc[0]);
    if (cc[3] != 0x00) return fail(result, size, "the tag is read-only (CC access %02X)", cc[3]);
    int data_size = cc[2] * 8;

    /* The current data area, to keep lock/memory control TLVs before the NDEF TLV. */
    static Uint8 area[MEM_MAX];
    int pages = data_size / 4;
    set_step(0.1f, "reading the data area");
    for (int p = 0; p < pages; p += 4) {
        Uint8 block[16];
        if (!t2_read(4 + p, block, true)) return fail(result, size, "cannot read page %02X: %s", 4 + p, link.error);
        SDL_memcpy(area + p * 4, block, (size_t)SDL_min(16, data_size - p * 4));
    }
    int message_start, message_length;
    int offset = tlv_find(area, data_size, &message_start, &message_length);
    if (offset < 0) offset = 0; /* garbage: start over at page 4 */

    int header = length > 254 ? 4 : 2;
    int total = header + length + 1;
    if (offset + header + length > data_size) {
        return fail(result, size, "too big: %d bytes, this tag holds %d", length, data_size - offset - header);
    }
    Uint8 *t = area + offset;
    t[0] = 0x03;
    if (header == 2) {
        t[1] = (Uint8)length;
    } else {
        t[1] = 0xFF;
        t[2] = (Uint8)(length >> 8);
        t[3] = (Uint8)length;
    }
    SDL_memcpy(t + header, message, (size_t)length);
    if (offset + total <= data_size) t[header + length] = 0xFE;
    else total--; /* exactly full: no room for the terminator */

    int first = offset / 4, last = (offset + total - 1) / 4;
    trace(INK_HEAD, "##", "writing %d bytes: pages %02X..%02X", total, 4 + first, 4 + last);
    int done = 0, count = last - first + 1;
    for (int p = first + 1; p <= last + 1 && !quit_requested(); p++) {
        int page = p <= last ? p : first; /* the first page last */
        set_step(0.15f + 0.7f * (float)done / (float)count, "page %02X <- %02X %02X %02X %02X", 4 + page, area[page * 4], area[page * 4 + 1],
                 area[page * 4 + 2], area[page * 4 + 3]);
        if (!t2_write(4 + page, area + page * 4)) return fail(result, size, "write failed at page %02X: %s", 4 + page, link.error);
        sfx(SFX_DATA);
        done++;
    }
    /* Read it back. */
    set_step(0.9f, "verifying");
    for (int p = first; p <= last; p += 4) {
        Uint8 block[16];
        if (!t2_read(4 + p, block, true)) return fail(result, size, "verify: cannot read page %02X", 4 + p);
        int n = SDL_min(16, (last - p + 1) * 4);
        if (SDL_memcmp(block, area + p * 4, (size_t)n) != 0) return fail(result, size, "verify: page %02X differs", 4 + p);
    }
    trace(INK_OK, "OK", "verified %d pages", count);
    return true;
}

static bool lock_tag(char *result, size_t size)
{
    if (link.is_virtual) {
        /* What Android's Ndef.makeReadOnly() does on an NTAG215: CC access byte, static and dynamic lock bits. */
        static const Uint8 cc_lock[4] = {0x00, 0x00, 0x00, 0x0F}, static_lock[4] = {0x00, 0x00, 0xFF, 0xFF}, dynamic_lock[4] = {0xFF, 0xFF, 0x3F, 0x00};
        if (!t2_write(3, cc_lock) || !t2_write(2, static_lock) || !t2_write(0x82, dynamic_lock)) return fail(result, size, "lock failed: %s", link.error);
        return true;
    }
#ifdef __ANDROID__
    if (!link.techs[TECH_NDEF]) return fail(result, size, "only NDEF tags can be made read-only here");
    if (tech_int(TECH_NDEF, "canMakeReadOnly", "()Z") != 1) return fail(result, size, "this tag cannot be made read-only");
    if (!link_connect(TECH_NDEF)) return fail(result, size, "%s", link.error);
    jmethodID id = tech_method(TECH_NDEF, "makeReadOnly", "()Z");
    trace(INK_WARN, ">>", "Ndef.makeReadOnly()");
    bool ok = id && (*link.env)->CallBooleanMethod(link.env, link.tech[TECH_NDEF], id);
    if (caught() || !ok) return fail(result, size, "makeReadOnly failed: %s", link.error[0] ? link.error : "refused");
    return true;
#else
    return fail(result, size, "no NFC here");
#endif
}

static bool write_message(const Job *job, const Uint8 *message, int length, char *result, size_t size)
{
    if (is_type2() || link.is_virtual) return write_type2(job, message, length, result, size);
#ifdef __ANDROID__
    if (link.techs[TECH_NDEF]) {
        if (!link_connect(TECH_NDEF)) return fail(result, size, "%s", link.error);
        set_step(0.4f, "Ndef.writeNdefMessage(%d bytes)", length);
        trace(INK_TX, ">>", "Ndef.writeNdefMessage(%d bytes)", length);
        jobject msg = ndef_message(message, length);
        jmethodID id = tech_method(TECH_NDEF, "writeNdefMessage", "(Landroid/nfc/NdefMessage;)V");
        if (msg == NULL || id == NULL) return fail(result, size, "%s", link.error);
        (*link.env)->CallVoidMethod(link.env, link.tech[TECH_NDEF], id, msg);
        if (caught()) return fail(result, size, "write failed: %s", link.error);
        sfx(SFX_DATA);
        return true;
    }
    if (link.techs[TECH_FORMATABLE]) {
        if (!link_connect(TECH_FORMATABLE)) return fail(result, size, "%s", link.error);
        trace(INK_TX, ">>", "NdefFormatable.format(%d bytes)", length);
        jobject msg = ndef_message(message, length);
        jmethodID id = tech_method(TECH_FORMATABLE, "format", "(Landroid/nfc/NdefMessage;)V");
        if (msg == NULL || id == NULL) return fail(result, size, "%s", link.error);
        (*link.env)->CallVoidMethod(link.env, link.tech[TECH_FORMATABLE], id, msg);
        if (caught()) return fail(result, size, "format failed: %s", link.error);
        return true;
    }
#endif
    (void)job;
    return fail(result, size, "this tag does not support NDEF");
}

/* Password jobs need the chip's configuration pages: NTAG21x and Ultralight EV1 only. */
static const Product *password_product(char *result, size_t size)
{
    if (!is_type2() && !link.is_virtual) {
        fail(result, size, "passwords work on NTAG21x and Ultralight EV1 tags");
        return NULL;
    }
    Uint8 version[8];
    const Product *product = t2_identify(version);
    if (!product->cfg) {
        fail(result, size, "%s has no password feature", product->name);
        return NULL;
    }
    trace(INK_DIM, "CHIP", "%s, config at page %02X", product->name, product->cfg);
    return product;
}

static bool set_password(const Job *job, bool remove, char *result, size_t size)
{
    const Product *product = password_product(result, size);
    if (product == NULL) return false;
    Uint8 pack[2];
    if (job->has_password && !t2_auth(job->password, pack)) return fail(result, size, "the current password was rejected");
    Uint8 cfg[16];
    if (!t2_read(product->cfg, cfg, false)) return fail(result, size, "cannot read the config pages (protected? give the current password)");
    if (cfg[4] & 0x40) return fail(result, size, "the configuration is locked for good (CFGLCK)");
    Uint8 page[4];
    if (remove) {
        SDL_memcpy(page, cfg, 4);
        page[3] = 0xFF; /* AUTH0 past the end: nothing protected */
        set_step(0.4f, "AUTH0 <- FF");
        if (!t2_write(product->cfg, page)) return fail(result, size, "cannot write CFG0: %s", link.error);
        SDL_memcpy(page, cfg + 4, 4);
        page[0] &= 0x7F; /* PROT off */
        if (!t2_write(product->cfg + 1, page)) return fail(result, size, "cannot write CFG1: %s", link.error);
        static const Uint8 blank_pwd[4] = {0xFF, 0xFF, 0xFF, 0xFF}, blank_pack[4] = {0};
        t2_write(product->cfg + 2, blank_pwd);
        t2_write(product->cfg + 3, blank_pack);
        return true;
    }
    /* Password and PACK first, then ACCESS (PROT), and AUTH0 last: until then nothing is protected. */
    set_step(0.3f, "PWD <- ********");
    if (!t2_write(product->cfg + 2, job->new_password)) return fail(result, size, "cannot write PWD: %s", link.error);
    Uint8 pack_page[4] = {job->pack[0], job->pack[1], 0, 0};
    set_step(0.45f, "PACK <- %02X %02X", job->pack[0], job->pack[1]);
    if (!t2_write(product->cfg + 3, pack_page)) return fail(result, size, "cannot write PACK: %s", link.error);
    SDL_memcpy(page, cfg + 4, 4);
    page[0] = (Uint8)((page[0] & 0x78) | (job->protect_reads ? 0x80 : 0)); /* AUTHLIM 0: unlimited tries, no self-destruct */
    set_step(0.6f, "ACCESS <- %02X", page[0]);
    if (!t2_write(product->cfg + 1, page)) return fail(result, size, "cannot write CFG1: %s", link.error);
    SDL_memcpy(page, cfg, 4);
    page[3] = 0x04; /* AUTH0: from page 4, all user memory */
    set_step(0.75f, "AUTH0 <- 04");
    if (!t2_write(product->cfg, page)) return fail(result, size, "cannot write CFG0: %s", link.error);
    /* Check: select again and log in with the new password. */
    set_step(0.9f, "testing the new password");
    link_reselect();
    Uint8 got[2];
    if (!t2_auth(job->new_password, got)) return fail(result, size, "the new password does not work: %s", link.error);
    if (SDL_memcmp(got, job->pack, 2) != 0) trace(INK_WARN, "!!", "PACK %02X %02X, expected %02X %02X", got[0], got[1], job->pack[0], job->pack[1]);
    return true;
}

static bool write_page(const Job *job, char *result, size_t size)
{
    if (!is_type2() && !link.is_virtual) return fail(result, size, "page writes are for Type 2 tags");
    Uint8 version[8];
    const Product *product = t2_identify(version);
    int last = product->cfg ? product->user_last : 0x0F;
    if (job->page < 4 || job->page > last) return fail(result, size, "page %02X is outside the user memory (04..%02X)", job->page, last);
    Uint8 pack[2];
    if (job->has_password && !t2_auth(job->password, pack)) return fail(result, size, "password rejected");
    set_step(0.5f, "page %02X <- %02X %02X %02X %02X", job->page, job->page_data[0], job->page_data[1], job->page_data[2], job->page_data[3]);
    if (!t2_write(job->page, job->page_data)) return fail(result, size, "write failed: %s", link.error);
    Uint8 block[16];
    if (!t2_read(job->page, block, false) || SDL_memcmp(block, job->page_data, 4) != 0) return fail(result, size, "verify failed");
    return true;
}

static bool raw_command(const Job *job, char *result, size_t size)
{
    static const int order[] = {TECH_ISODEP, TECH_ULTRALIGHT, TECH_NFCA, TECH_NFCV, TECH_NFCB, TECH_NFCF};
    static const int chosen[RAW_COUNT] = {-1, TECH_NFCA, TECH_ISODEP, TECH_NFCV, TECH_NFCB, TECH_NFCF};
    int tech = chosen[SDL_clamp(job->raw_tech, 0, RAW_COUNT - 1)];
    if (tech < 0) {
        for (size_t i = 0; i < SDL_arraysize(order) && tech < 0; i++) {
            if (link.techs[order[i]]) tech = order[i];
        }
    }
    if (tech == TECH_NFCA && link.techs[TECH_ULTRALIGHT]) tech = TECH_ULTRALIGHT;
    if (tech < 0 || !link.techs[tech]) return fail(result, size, "the tag does not speak that technology");
    Uint8 answer[512];
    int count = exchange(tech, tech_name(tech), job->raw, job->raw_length, answer, sizeof answer);
    if (count < 0) return fail(result, size, "%s", link.error);
    char hex[3 * 24 + 8];
    SDL_snprintf(result, size, "%d bytes back: %s%s", count, hex_string(answer, SDL_min(count, 24), ' ', hex, sizeof hex), count > 24 ? "..." : "");
    return true;
}

/* Runs a job on the tag held now. */
static bool run_job(const Job *job, char *result, size_t size)
{
    static const Uint8 empty[3] = {0xD0, 0x00, 0x00};
    result[0] = '\0';
    trace(INK_ACCENT, "$$", "job: %s", job_name(job->kind));
    bool ok = false;
    switch (job->kind) {
        case JOB_WRITE:
            ok = write_message(job, job->ndef, job->ndef_length, result, size);
            if (ok && job->lock_after) {
                set_step(0.95f, "making it read-only");
                ok = lock_tag(result, size);
            }
            if (ok) SDL_snprintf(result, size, "%d bytes written%s", job->ndef_length, job->lock_after ? ", tag locked" : "");
            break;
        case JOB_ERASE:
            ok = write_message(job, empty, 3, result, size);
            if (ok) SDL_strlcpy(result, "erased: empty NDEF message", size);
            break;
        case JOB_FORMAT:
            if (link.techs[TECH_NDEF] || link.is_virtual) {
                SDL_strlcpy(result, "already formatted for NDEF", size);
                ok = true;
            } else if (link.techs[TECH_FORMATABLE]) {
                ok = write_message(job, empty, 3, result, size);
                if (ok) SDL_strlcpy(result, "formatted: the tag holds NDEF now", size);
            } else {
                fail(result, size, "this tag cannot be formatted for NDEF");
            }
            break;
        case JOB_LOCK:
            ok = lock_tag(result, size);
            if (ok) SDL_strlcpy(result, "locked: the tag is read-only now", size);
            break;
        case JOB_SET_PASSWORD:
            ok = set_password(job, false, result, size);
            if (ok) SDL_strlcpy(result, job->protect_reads ? "password set: reads and writes protected" : "password set: writes protected", size);
            break;
        case JOB_REMOVE_PASSWORD:
            ok = set_password(job, true, result, size);
            if (ok) SDL_strlcpy(result, "password removed", size);
            break;
        case JOB_UNLOCK_READ:
            ok = true;
            break;
        case JOB_WRITE_PAGE:
            ok = write_page(job, result, size);
            if (ok) SDL_snprintf(result, size, "page %02X written and verified", job->page);
            break;
        case JOB_RAW:
            ok = raw_command(job, result, size);
            break;
        case JOB_COPY_SOURCE:
            ok = true;
            break;
        default:
            break;
    }
    link_close();
    /* Read the tag again to show what it holds now (and to read it with the password). */
    if (ok && job->kind != JOB_RAW && !link.lost) {
        link_reselect();
        read_tag(job->kind == JOB_UNLOCK_READ || job->has_password ? job->password : NULL);
        if (job->kind == JOB_UNLOCK_READ) {
            SDL_LockMutex(shared.lock);
            bool has = shared.info.has_ndef;
            int n = shared.info.ndef_length;
            SDL_UnlockMutex(shared.lock);
            SDL_snprintf(result, size, "unlocked: %d bytes of NDEF", has ? n : 0);
        }
        if (job->kind == JOB_COPY_SOURCE) {
            SDL_LockMutex(shared.lock);
            ok = shared.info.has_ndef;
            shared.copy_length = ok ? shared.info.ndef_length : 0;
            SDL_memcpy(shared.copy, shared.info.ndef, (size_t)shared.copy_length);
            SDL_UnlockMutex(shared.lock);
            if (ok) SDL_snprintf(result, size, "source captured: %d bytes", shared.copy_length);
            else fail(result, size, "the source tag holds no NDEF message");
        }
    }
    if (!ok && result[0] == '\0') SDL_strlcpy(result, link.error[0] ? link.error : "failed", size);
    return ok;
}

/* ================================================================ the tag thread */

static void finish(const Job *job, bool ok, const char *result)
{
    SDL_LockMutex(shared.lock);
    shared.ok = ok;
    SDL_strlcpy(shared.result, result, sizeof shared.result);
    shared.done_count++;
    shared.done_kind = job->kind;
    shared.progress = 1.0f;
    if (ok && job->repeat) {
        shared.repeat_count++;
        shared.state = STATE_ARMED; /* ready for the next tag */
    } else {
        shared.state = STATE_DONE;
    }
    SDL_UnlockMutex(shared.lock);
    sfx(ok ? SFX_OK : SFX_FAIL);
}

static int SDLCALL tag_thread(void *unused)
{
    (void)unused;
    static Job job;
    char result[160];
    bool fresh = false; /* a tag arrived that was not handled yet */
#ifdef __ANDROID__
    link.env = jni();
#endif
    while (!quit_requested()) {
        /* A new tag? */
        SDL_LockMutex(shared.lock);
        bool virtual_mode = shared.virtual_mode, tap = shared.virtual_tap;
        shared.virtual_tap = false;
        SDL_UnlockMutex(shared.lock);
        if (virtual_mode && tap) {
            link_forget();
            link.is_virtual = true;
            link.present = true;
            link.techs[TECH_NFCA] = link.techs[TECH_ULTRALIGHT] = link.techs[TECH_NDEF] = true;
            SDL_LockMutex(shared.lock);
            virtual_load();
            shared.virtual_present = true;
            SDL_UnlockMutex(shared.lock);
            fresh = true;
        }
#ifdef __ANDROID__
        else if (!virtual_mode && link.env && android_poll()) {
            link.is_virtual = false;
            link.present = true;
            link.connected = -1;
            link.lost = false;
            fresh = true;
        }
#endif
        if (fresh) sfx(SFX_DETECT);

        SDL_LockMutex(shared.lock);
        bool armed = shared.state == STATE_ARMED;
        if (armed && (fresh || link.present)) {
            job = shared.job;
            shared.state = STATE_RUNNING;
            shared.running_kind = job.kind;
            shared.progress = 0;
            shared.step[0] = '\0';
        } else {
            armed = false;
        }
        SDL_UnlockMutex(shared.lock);

        if (armed) {
            bool was_fresh = fresh;
            fresh = false;
            link.lost = false;
            link.error[0] = '\0';
#ifdef __ANDROID__
            if (!link.is_virtual) (*link.env)->PushLocalFrame(link.env, 256);
#endif
            bool ok = run_job(&job, result, sizeof result);
#ifdef __ANDROID__
            if (!link.is_virtual) (*link.env)->PopLocalFrame(link.env, NULL);
#endif
            if (!ok && link.lost && !was_fresh) {
                /* The tag held before has gone: wait for a new one. */
                link.present = false;
                SDL_LockMutex(shared.lock);
                shared.state = STATE_ARMED;
                SDL_UnlockMutex(shared.lock);
                trace(INK_DIM, "..", "tag gone: waiting for one");
            } else {
                finish(&job, ok, result);
                if (link.lost) link.present = false;
            }
        } else if (fresh) {
            fresh = false;
            link.lost = false;
            SDL_LockMutex(shared.lock);
            shared.state = STATE_RUNNING;
            shared.running_kind = JOB_NONE;
            shared.progress = 0;
            SDL_UnlockMutex(shared.lock);
#ifdef __ANDROID__
            if (!link.is_virtual) (*link.env)->PushLocalFrame(link.env, 256);
#endif
            read_tag(NULL);
#ifdef __ANDROID__
            if (!link.is_virtual) (*link.env)->PopLocalFrame(link.env, NULL);
#endif
            SDL_LockMutex(shared.lock);
            if (shared.state == STATE_RUNNING) shared.state = STATE_IDLE;
            SDL_UnlockMutex(shared.lock);
            if (link.lost) {
                link.present = false;
                trace(INK_WARN, "!!", "tag left before the end: hold it still");
            }
        }
        if (link.is_virtual && link.present) {
            /* The virtual tag only stays for one read or job, like a quick tap. */
            link.present = false;
            SDL_LockMutex(shared.lock);
            shared.virtual_present = false;
            SDL_UnlockMutex(shared.lock);
        }
        SDL_Delay(30);
    }
    link_close();
#ifdef __ANDROID__
    android_forget();
#endif
    return 0;
}

/* ================================================================ for the screen */

void tag_init(void)
{
    shared.lock = SDL_CreateMutex();
#ifdef __ANDROID__
    nfc_state = host_open() ? host_call_int(host.start) : NFC_NO_HOST;
#else
    nfc_state = NFC_NO_HOST;
#endif
    shared.virtual_mode = nfc_state == NFC_NO_HOST || nfc_state == NFC_UNSUPPORTED;
    trace(INK_HEAD, "##", "%s %s // NFC toolkit", APP_NAME, APP_VERSION);
    worker = SDL_CreateThread(tag_thread, "tags", NULL);
}

void tag_quit(void)
{
    SDL_SetAtomicInt(&quitting, 1);
    if (worker) SDL_WaitThread(worker, NULL);
#ifdef __ANDROID__
    if (host.reader) {
        JNIEnv *env = jni();
        (*env)->CallStaticVoidMethod(env, host.reader, host.stop, host.activity);
        failed(env);
        (*env)->DeleteGlobalRef(env, host.reader);
        (*env)->DeleteGlobalRef(env, host.activity);
        host.reader = NULL;
    }
#endif
    SDL_DestroyMutex(shared.lock);
}

int tag_status(void)
{
#ifdef __ANDROID__
    if (host.reader) nfc_state = host_call_int(host.status);
#endif
    return nfc_state;
}

int tag_restart(void)
{
#ifdef __ANDROID__
    if (host.reader) nfc_state = host_call_int(host.start);
#endif
    return nfc_state;
}

void tag_open_settings(void)
{
#ifdef __ANDROID__
    if (host.reader) {
        JNIEnv *env = jni();
        (*env)->CallStaticBooleanMethod(env, host.reader, host.open_settings, host.activity);
        failed(env);
    }
#endif
}

void tag_submit(const Job *job)
{
    SDL_LockMutex(shared.lock);
    shared.job = *job;
    shared.state = STATE_ARMED;
    shared.progress = 0;
    shared.repeat_count = 0;
    shared.step[0] = '\0';
    SDL_UnlockMutex(shared.lock);
    trace(INK_ACCENT, "$$", "armed: %s, hold a tag to the phone", job_name(job->kind));
}

void tag_cancel(void)
{
    SDL_LockMutex(shared.lock);
    if (shared.state == STATE_ARMED || shared.state == STATE_DONE) shared.state = STATE_IDLE;
    SDL_UnlockMutex(shared.lock);
}
