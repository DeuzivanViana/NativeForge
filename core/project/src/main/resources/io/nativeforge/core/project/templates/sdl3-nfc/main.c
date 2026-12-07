#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#ifdef __ANDROID__
#include <jni.h>
#endif

/*
 * NFC tag reader: hold a tag, card or sticker to the back of the phone and this program shows
 * its ID, the technologies it speaks, and the NDEF records it carries (text, links, data).
 *
 * The screen is drawn with SDL3's 2D renderer. The tag is read with Android's own Java classes
 * (android.nfc.Tag, android.nfc.tech.Ndef, NfcA...) called from C through JNI (<jni.h>).
 *
 * Android delivers tags to a Java callback, which C cannot implement, so the NativeForge host
 * provides a tiny one: io.nativeforge.feature.runner.NfcReader. This program calls its static
 * methods start(), status(), poll() and stop(); everything it shows comes from the Tag that
 * poll() returns. Exported apps need the NFC permission: this project already turns it on in
 * its export settings (Export > Permissions > NFC).
 */

/* What NfcReader.status() returns, plus one for when the host has no NfcReader. */
enum {
    NFC_UNSUPPORTED = 0,   /* the phone has no NFC chip */
    NFC_DISABLED = 1,      /* NFC is turned off in the settings */
    NFC_ENABLED = 2,       /* ready: tags held to the phone arrive in poll() */
    NFC_NO_PERMISSION = 3, /* an exported app without android.permission.NFC */
    NFC_NO_HOST = 4        /* not running in NativeForge on Android */
};

#define MAX_ROWS 40

/* One line of the result: a small grey label above its value. */
typedef struct {
    char label[32];
    char value[480];
} Row;

typedef struct {
    int status;
    int tags_read;
    Uint64 read_at; /* SDL_GetTicks() of the last tag */
    Row rows[MAX_ROWS];
    int row_count;
} Reader;

/* ---------------------------------------------------------------- JNI */

#ifdef __ANDROID__

static void add_row(Reader *reader, const char *label, SDL_PRINTF_FORMAT_STRING const char *format, ...) SDL_PRINTF_VARARG_FUNC(3);

static void add_row(Reader *reader, const char *label, const char *format, ...)
{
    if (reader->row_count >= MAX_ROWS) return;
    Row *row = &reader->rows[reader->row_count++];
    SDL_strlcpy(row->label, label, sizeof row->label);
    va_list args;
    va_start(args, format);
    SDL_vsnprintf(row->value, sizeof row->value, format, args);
    va_end(args);
    /* Tags may carry any bytes: keep line breaks, blank out other control characters. */
    for (char *c = row->value; *c != '\0'; c++) {
        if ((unsigned char)*c < 0x20 && *c != '\n') *c = ' ';
    }
}

/* The host's NfcReader class and the activity, kept as global references for the whole run. */
static struct {
    jclass reader;
    jobject activity;
    jmethodID start, stop, status, poll, open_settings;
} nfc;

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

/* Copies a Java string into out (UTF-8, never cut inside a character). */
static void java_string(JNIEnv *env, jstring text, char *out, size_t size)
{
    out[0] = '\0';
    if (text == NULL) return;
    const char *utf = (*env)->GetStringUTFChars(env, text, NULL);
    if (utf == NULL) return;
    SDL_utf8strlcpy(out, utf, size);
    (*env)->ReleaseStringUTFChars(env, text, utf);
}

/* object.method() for a method returning a String, e.g. Uri.toString(). */
static void call_string(JNIEnv *env, jobject object, const char *method, char *out, size_t size)
{
    jmethodID id = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, object), method, "()Ljava/lang/String;");
    jstring text = (jstring)(*env)->CallObjectMethod(env, object, id);
    if (failed(env)) text = NULL;
    java_string(env, text, out, size);
}

/* Bytes as hex, "04:A1:5C" with separator ':' (at most 32 bytes). */
static void hex_bytes(JNIEnv *env, jbyteArray array, char separator, char *out, size_t size)
{
    out[0] = '\0';
    if (array == NULL) return;
    jbyte bytes[32];
    jsize count = SDL_min((*env)->GetArrayLength(env, array), (jsize)SDL_arraysize(bytes));
    (*env)->GetByteArrayRegion(env, array, 0, count, bytes);
    size_t used = 0;
    for (jsize i = 0; i < count && used + 4 < size; i++) {
        if (i > 0) out[used++] = separator;
        used += (size_t)SDL_snprintf(out + used, size - used, "%02X", (unsigned)(Uint8)bytes[i]);
    }
}

/* new String(bytes, offset, length, charset): lets Java decode UTF-8 and UTF-16 for us. */
static void decode_text(JNIEnv *env, jbyteArray bytes, jint offset, jint length, const char *charset, char *out, size_t size)
{
    out[0] = '\0';
    if (length <= 0) return;
    jclass string_class = (*env)->FindClass(env, "java/lang/String");
    jmethodID init = (*env)->GetMethodID(env, string_class, "<init>", "([BIILjava/lang/String;)V");
    jstring text = (jstring)(*env)->NewObject(env, string_class, init, bytes, offset, length, (*env)->NewStringUTF(env, charset));
    if (failed(env)) return;
    java_string(env, text, out, size);
}

/*
 * Finds NfcReader. FindClass() on a native thread only sees Android's own classes, so the
 * class is loaded through the activity's class loader: activity.getClass().getClassLoader().
 */
static bool nfc_open(void)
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
        SDL_Log("NfcReader not found: this NativeForge is too old to read NFC tags");
        (*env)->PopLocalFrame(env, NULL);
        return false;
    }
    jclass reader = (jclass)found;
    nfc.start = (*env)->GetStaticMethodID(env, reader, "start", "(Landroid/app/Activity;)I");
    nfc.stop = (*env)->GetStaticMethodID(env, reader, "stop", "(Landroid/app/Activity;)V");
    nfc.status = (*env)->GetStaticMethodID(env, reader, "status", "(Landroid/content/Context;)I");
    nfc.poll = (*env)->GetStaticMethodID(env, reader, "poll", "()Landroid/nfc/Tag;");
    nfc.open_settings = (*env)->GetStaticMethodID(env, reader, "openSettings", "(Landroid/app/Activity;)Z");
    if (failed(env)) {
        (*env)->PopLocalFrame(env, NULL);
        return false;
    }
    nfc.reader = (jclass)(*env)->NewGlobalRef(env, reader);
    nfc.activity = (*env)->NewGlobalRef(env, activity);
    (*env)->PopLocalFrame(env, NULL);
    return true;
}

static int nfc_start(void)
{
    if (nfc.reader == NULL) return NFC_NO_HOST;
    JNIEnv *env = jni();
    int status = (*env)->CallStaticIntMethod(env, nfc.reader, nfc.start, nfc.activity);
    return failed(env) ? NFC_NO_HOST : status;
}

static int nfc_status(void)
{
    if (nfc.reader == NULL) return NFC_NO_HOST;
    JNIEnv *env = jni();
    int status = (*env)->CallStaticIntMethod(env, nfc.reader, nfc.status, nfc.activity);
    return failed(env) ? NFC_NO_HOST : status;
}

static void nfc_open_settings(void)
{
    if (nfc.reader == NULL) return;
    JNIEnv *env = jni();
    (*env)->CallStaticBooleanMethod(env, nfc.reader, nfc.open_settings, nfc.activity);
    failed(env);
}

static void nfc_close(void)
{
    if (nfc.reader == NULL) return;
    JNIEnv *env = jni();
    (*env)->CallStaticVoidMethod(env, nfc.reader, nfc.stop, nfc.activity);
    failed(env);
    (*env)->DeleteGlobalRef(env, nfc.reader);
    (*env)->DeleteGlobalRef(env, nfc.activity);
    nfc.reader = NULL;
    nfc.activity = NULL;
}

/* One NDEF record (android.nfc.NdefRecord) as text: a text record, a link, or its type and size. */
static void describe_record(JNIEnv *env, jobject record, int number, Reader *reader)
{
    jclass record_class = (*env)->FindClass(env, "android/nfc/NdefRecord");
    jshort tnf = (*env)->CallShortMethod(env, record, (*env)->GetMethodID(env, record_class, "getTnf", "()S"));
    jbyteArray type = (jbyteArray)(*env)->CallObjectMethod(env, record, (*env)->GetMethodID(env, record_class, "getType", "()[B"));
    jbyteArray payload = (jbyteArray)(*env)->CallObjectMethod(env, record, (*env)->GetMethodID(env, record_class, "getPayload", "()[B"));
    if (failed(env)) return;
    jint length = payload ? (*env)->GetArrayLength(env, payload) : 0;
    char type_name[64];
    decode_text(env, type, 0, type ? (*env)->GetArrayLength(env, type) : 0, "US-ASCII", type_name, sizeof type_name);
    char label[32], text[400];
    SDL_snprintf(label, sizeof label, "Record %d", number);

    /* Well-known "T": a status byte (bit 7 = UTF-16, bits 0-5 = length of the language code), the language, the text. */
    if (tnf == 1 && SDL_strcmp(type_name, "T") == 0 && length > 0) {
        jbyte status;
        (*env)->GetByteArrayRegion(env, payload, 0, 1, &status);
        jint language_length = status & 0x3F;
        if (1 + language_length <= length) {
            char language[16];
            decode_text(env, payload, 1, language_length, "US-ASCII", language, sizeof language);
            decode_text(env, payload, 1 + language_length, length - 1 - language_length, (status & 0x80) ? "UTF-16" : "UTF-8", text, sizeof text);
            add_row(reader, label, "Text (%s): %s", language[0] ? language : "?", text);
            return;
        }
    }
    /* NdefRecord.toUri() understands well-known "U" (with its prefix codes), absolute URIs and smart posters. */
    jobject uri = (*env)->CallObjectMethod(env, record, (*env)->GetMethodID(env, record_class, "toUri", "()Landroid/net/Uri;"));
    if (!failed(env) && uri != NULL) {
        call_string(env, uri, "toString", text, sizeof text);
        add_row(reader, label, "Link: %s", text);
        return;
    }
    switch (tnf) {
        case 0:
            add_row(reader, label, "Empty record");
            return;
        case 2: /* MIME type, e.g. text/plain or application/vnd.wfa.wsc (Wi-Fi) */
            if (SDL_strncmp(type_name, "text/", 5) == 0 || SDL_strcmp(type_name, "application/json") == 0) {
                decode_text(env, payload, 0, length, "UTF-8", text, sizeof text);
                add_row(reader, label, "%s: %s", type_name, text);
            } else {
                add_row(reader, label, "%s, %d bytes", type_name, (int)length);
            }
            return;
        case 4: /* external type; "android.com:pkg" is an Android Application Record (a package name) */
            decode_text(env, payload, 0, length, "UTF-8", text, sizeof text);
            add_row(reader, label, "%s: %s", type_name, text);
            return;
        default: {
            char hex[100];
            hex_bytes(env, payload, ' ', hex, sizeof hex);
            add_row(reader, label, "TNF %d, type \"%s\", %d bytes: %s%s", (int)tnf, type_name, (int)length, hex, length > 32 ? " ..." : "");
            return;
        }
    }
}

/* Calls the static get(Tag) of a technology class: returns null when the tag does not speak it. */
static jobject tech_get(JNIEnv *env, const char *class_name, const char *signature, jobject tag, jclass *out_class)
{
    jclass tech = (*env)->FindClass(env, class_name);
    if (failed(env) || tech == NULL) return NULL;
    jobject object = (*env)->CallStaticObjectMethod(env, tech, (*env)->GetStaticMethodID(env, tech, "get", signature), tag);
    if (failed(env)) return NULL;
    *out_class = tech;
    return object;
}

/* Reads everything shown on screen from an android.nfc.Tag. No I/O: Android read it during discovery. */
static void read_tag(JNIEnv *env, jobject tag, Reader *reader)
{
    char text[400], extra[128];
    reader->row_count = 0;
    jclass tag_class = (*env)->FindClass(env, "android/nfc/Tag");

    /* The ID (UID). Many cards and phones make up a random one each time, for privacy. */
    jbyteArray id = (jbyteArray)(*env)->CallObjectMethod(env, tag, (*env)->GetMethodID(env, tag_class, "getId", "()[B"));
    if (failed(env)) id = NULL;
    hex_bytes(env, id, ':', text, sizeof text);
    jint id_length = id ? (*env)->GetArrayLength(env, id) : 0;
    add_row(reader, "ID", "%s  (%d bytes)", id_length ? text : "none", (int)id_length);

    /* getTechList(): "android.nfc.tech.NfcA", "android.nfc.tech.Ndef"... shown without the package. */
    jobjectArray techs = (jobjectArray)(*env)->CallObjectMethod(env, tag, (*env)->GetMethodID(env, tag_class, "getTechList", "()[Ljava/lang/String;"));
    if (failed(env)) techs = NULL;
    text[0] = '\0';
    bool formatable = false;
    jsize tech_count = techs ? (*env)->GetArrayLength(env, techs) : 0;
    for (jsize i = 0; i < tech_count; i++) {
        java_string(env, (jstring)(*env)->GetObjectArrayElement(env, techs, i), extra, sizeof extra);
        const char *name = SDL_strncmp(extra, "android.nfc.tech.", 17) == 0 ? extra + 17 : extra;
        if (SDL_strcmp(name, "NdefFormatable") == 0) formatable = true;
        if (i > 0) SDL_strlcat(text, ", ", sizeof text);
        SDL_strlcat(text, name, sizeof text);
    }
    add_row(reader, "Technologies", "%s", text);

    jclass tech;
    /* ISO 14443-3A: ATQA and SAK identify the chip family (SAK 08 = MIFARE Classic 1K, 00 = Ultralight/NTAG, 20 = ISO-DEP). */
    jobject nfca = tech_get(env, "android/nfc/tech/NfcA", "(Landroid/nfc/Tag;)Landroid/nfc/tech/NfcA;", tag, &tech);
    if (nfca != NULL) {
        jbyteArray atqa = (jbyteArray)(*env)->CallObjectMethod(env, nfca, (*env)->GetMethodID(env, tech, "getAtqa", "()[B"));
        jshort sak = (*env)->CallShortMethod(env, nfca, (*env)->GetMethodID(env, tech, "getSak", "()S"));
        if (!failed(env)) {
            hex_bytes(env, atqa, ' ', extra, sizeof extra);
            add_row(reader, "NfcA", "ATQA %s, SAK %02X", extra, (unsigned)(sak & 0xFF));
        }
    }
    /* MIFARE Classic (most transport and access cards). Only phones with an NXP chip list it. */
    jobject classic = tech_get(env, "android/nfc/tech/MifareClassic", "(Landroid/nfc/Tag;)Landroid/nfc/tech/MifareClassic;", tag, &tech);
    if (classic != NULL) {
        jint size = (*env)->CallIntMethod(env, classic, (*env)->GetMethodID(env, tech, "getSize", "()I"));
        jint sectors = (*env)->CallIntMethod(env, classic, (*env)->GetMethodID(env, tech, "getSectorCount", "()I"));
        if (!failed(env)) add_row(reader, "MIFARE Classic", "%d bytes in %d sectors (reading them needs the keys)", (int)size, (int)sectors);
    }
    /* ISO-DEP (ISO 14443-4): bank cards, passports, transit cards. */
    jobject isodep = tech_get(env, "android/nfc/tech/IsoDep", "(Landroid/nfc/Tag;)Landroid/nfc/tech/IsoDep;", tag, &tech);
    if (isodep != NULL) {
        jbyteArray bytes = (jbyteArray)(*env)->CallObjectMethod(env, isodep, (*env)->GetMethodID(env, tech, "getHistoricalBytes", "()[B"));
        if (failed(env)) bytes = NULL;
        if (bytes == NULL) bytes = (jbyteArray)(*env)->CallObjectMethod(env, isodep, (*env)->GetMethodID(env, tech, "getHiLayerResponse", "()[B"));
        if (failed(env)) bytes = NULL;
        hex_bytes(env, bytes, ' ', text, sizeof text);
        add_row(reader, "IsoDep", "Smart card (APDU commands). Historical bytes: %s", text[0] ? text : "none");
    }

    /* NDEF: the standard format for data on tags. Android already read the message. */
    jobject ndef = tech_get(env, "android/nfc/tech/Ndef", "(Landroid/nfc/Tag;)Landroid/nfc/tech/Ndef;", tag, &tech);
    if (ndef == NULL) {
        add_row(reader, "NDEF", "%s", formatable ? "Empty: the tag can be formatted for NDEF" : "No NDEF data");
        return;
    }
    call_string(env, ndef, "getType", extra, sizeof extra); /* org.nfcforum.ndef.type2, com.nxp.ndef.mifareclassic... */
    jint max_size = (*env)->CallIntMethod(env, ndef, (*env)->GetMethodID(env, tech, "getMaxSize", "()I"));
    jboolean writable = (*env)->CallBooleanMethod(env, ndef, (*env)->GetMethodID(env, tech, "isWritable", "()Z"));
    jobject message = (*env)->CallObjectMethod(env, ndef, (*env)->GetMethodID(env, tech, "getCachedNdefMessage", "()Landroid/nfc/NdefMessage;"));
    if (failed(env)) message = NULL;
    jclass message_class = (*env)->FindClass(env, "android/nfc/NdefMessage");
    jint used = message ? (*env)->CallIntMethod(env, message, (*env)->GetMethodID(env, message_class, "getByteArrayLength", "()I")) : 0;
    if (failed(env)) used = 0;
    const char *kind = SDL_strncmp(extra, "org.nfcforum.ndef.type", 22) == 0 ? extra + 22 : NULL;
    if (kind != NULL) SDL_snprintf(text, sizeof text, "NFC Forum Type %s", kind);
    else SDL_strlcpy(text, SDL_strcmp(extra, "com.nxp.ndef.mifareclassic") == 0 ? "MIFARE Classic" : extra, sizeof text);
    add_row(reader, "NDEF", "%s, %d of %d bytes used, %s", text, (int)used, (int)max_size, writable ? "writable" : "read-only");

    jobjectArray records = message
        ? (jobjectArray)(*env)->CallObjectMethod(env, message, (*env)->GetMethodID(env, message_class, "getRecords", "()[Landroid/nfc/NdefRecord;"))
        : NULL;
    if (failed(env)) records = NULL;
    jsize record_count = records ? (*env)->GetArrayLength(env, records) : 0;
    if (record_count == 0) add_row(reader, "Records", "None: the tag is formatted but empty");
    for (jsize i = 0; i < record_count && reader->row_count < MAX_ROWS; i++) {
        (*env)->PushLocalFrame(env, 32); /* each record makes a dozen local references */
        describe_record(env, (*env)->GetObjectArrayElement(env, records, i), (int)i + 1, reader);
        (*env)->PopLocalFrame(env, NULL);
    }
}

/* Takes the tags NfcReader collected since the last frame and shows the newest. Returns true if there was one. */
static bool poll_tags(Reader *reader)
{
    if (nfc.reader == NULL) return false;
    JNIEnv *env = jni();
    bool got = false;
    for (;;) {
        (*env)->PushLocalFrame(env, 64);
        jobject tag = (*env)->CallStaticObjectMethod(env, nfc.reader, nfc.poll);
        if (failed(env) || tag == NULL) {
            (*env)->PopLocalFrame(env, NULL);
            return got;
        }
        read_tag(env, tag, reader);
        (*env)->PopLocalFrame(env, NULL);
        reader->tags_read++;
        reader->read_at = SDL_GetTicks();
        got = true;
        SDL_Log("Tag %d: %s", reader->tags_read, reader->rows[0].value);
    }
}

#else /* not Android: the program still builds and explains itself */

static bool nfc_open(void) { return false; }
static int nfc_start(void) { return NFC_NO_HOST; }
static int nfc_status(void) { return NFC_NO_HOST; }
static void nfc_open_settings(void) {}
static void nfc_close(void) {}
static bool poll_tags(Reader *reader) { (void)reader; return false; }

#endif

/* ---------------------------------------------------------------- drawing */

/* Sizes from the screen: unit is 1/360 of the short side; text uses SDL's 8x8 debug font at whole scales, so it stays sharp. */
typedef struct {
    SDL_Renderer *renderer;
    float width, height, unit, margin;
    float text_scale, title_scale;
    float scroll;         /* how far the page is scrolled up, in pixels */
    float content_height; /* height of the whole page, for limiting the scroll */
    SDL_FRect button;     /* the "Open NFC settings" button, when shown */
    bool button_visible;
} Screen;

static void layout(Screen *screen, int width, int height)
{
    screen->width = (float)width;
    screen->height = (float)height;
    screen->unit = (float)SDL_min(width, height) / 360.0f;
    screen->margin = 16.0f * screen->unit;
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

static const char *status_text(int status)
{
    switch (status) {
        case NFC_ENABLED: return "NFC is on. Hold a tag, card or sticker to the back of the phone.";
        case NFC_DISABLED: return "NFC is turned off. Turn it on in the settings, then come back.";
        case NFC_UNSUPPORTED: return "This phone has no NFC.";
        case NFC_NO_PERMISSION: return "This app lacks the NFC permission. Turn on Export > Permissions > NFC and export it again.";
        default: return "NFC needs Android: run this program in NativeForge on a phone.";
    }
}

static void draw(Screen *screen, const Reader *reader)
{
    SDL_Renderer *renderer = screen->renderer;
    float unit = screen->unit, margin = screen->margin;
    float inner = screen->width - 2 * margin;
    float y = margin - screen->scroll;
    set_colour(renderer, 0x10141c);
    SDL_RenderClear(renderer);

    set_colour(renderer, 0xffffff);
    y += draw_wrapped(renderer, "NFC tag reader", margin, y, screen->title_scale, columns_for(inner, screen->title_scale), true);
    set_colour(renderer, 0x8a94a6);
    y += draw_wrapped(renderer, "SDL3 draws; JNI reads android.nfc", margin, y, screen->text_scale, columns_for(inner, screen->text_scale), true);
    y += 12 * unit;

    /* Status card: a coloured bar and what to do. */
    float text_x = margin + 14 * unit, text_width = inner - 20 * unit;
    int columns = columns_for(text_width, screen->text_scale);
    const char *message = status_text(reader->status);
    float message_height = draw_wrapped(renderer, message, 0, 0, screen->text_scale, columns, false);
    screen->button_visible = reader->status == NFC_DISABLED;
    float button_height = screen->button_visible ? 44 * unit : 0;
    SDL_FRect card = {margin, y, inner, message_height + 20 * unit + (button_height > 0 ? button_height + 10 * unit : 0)};
    set_colour(renderer, 0x1b2230);
    SDL_RenderFillRect(renderer, &card);
    SDL_FRect bar = {margin, y, 5 * unit, card.h};
    Uint64 now = SDL_GetTicks();
    if (reader->status == NFC_ENABLED) {
        /* Pulses while waiting for a tag; flashes bright for a moment after one is read. */
        bool fresh = reader->tags_read > 0 && now - reader->read_at < 600;
        float pulse = 0.6f + 0.4f * SDL_sinf((float)now / 300.0f);
        Uint8 g = (Uint8)(fresh ? 255 : 200 * pulse);
        SDL_SetRenderDrawColor(renderer, fresh ? 160 : 60, g, fresh ? 160 : 110, 255);
    } else {
        set_colour(renderer, reader->status == NFC_DISABLED ? 0xe0a030 : 0xe05050);
    }
    SDL_RenderFillRect(renderer, &bar);
    set_colour(renderer, 0xe8ecf2);
    draw_wrapped(renderer, message, text_x, y + 10 * unit, screen->text_scale, columns, true);
    if (screen->button_visible) {
        screen->button.x = text_x;
        screen->button.y = y + 10 * unit + message_height + 10 * unit;
        screen->button.w = SDL_min(text_width, 220 * unit);
        screen->button.h = button_height;
        set_colour(renderer, 0x3d7eff);
        SDL_RenderFillRect(renderer, &screen->button);
        const char *label = "Open NFC settings";
        float label_width = (float)SDL_strlen(label) * 8 * screen->text_scale;
        set_colour(renderer, 0xffffff);
        draw_wrapped(renderer, label, screen->button.x + (screen->button.w - label_width) / 2,
                     screen->button.y + (button_height - 8 * screen->text_scale) / 2, screen->text_scale, 64, true);
    }
    y += card.h + 16 * unit;

    /* The last tag. */
    if (reader->tags_read == 0) {
        if (reader->status == NFC_ENABLED) {
            set_colour(renderer, 0x8a94a6);
            y += draw_wrapped(renderer, "Waiting for a tag... Try a bank or transport card, an NFC sticker, or another phone.",
                              margin, y, screen->text_scale, columns_for(inner, screen->text_scale), true);
        }
    } else {
        char heading[64];
        int seconds = (int)SDL_min((now - reader->read_at) / 1000, 99999);
        if (seconds == 0) SDL_snprintf(heading, sizeof heading, "Tag %d, read just now", reader->tags_read);
        else SDL_snprintf(heading, sizeof heading, "Tag %d, read %d s ago", reader->tags_read, seconds);
        float heading_scale = SDL_roundf(screen->text_scale * 1.5f);
        set_colour(renderer, 0xffffff);
        y += draw_wrapped(renderer, heading, margin, y, heading_scale, columns_for(inner, heading_scale), true);
        y += 8 * unit;
        int value_columns = columns_for(inner, screen->text_scale);
        float label_scale = SDL_max(1.0f, SDL_roundf(screen->text_scale * 0.75f));
        for (int i = 0; i < reader->row_count; i++) {
            set_colour(renderer, 0x7fb0ff);
            y += draw_wrapped(renderer, reader->rows[i].label, margin, y, label_scale, columns_for(inner, label_scale), true);
            set_colour(renderer, 0xe8ecf2);
            y += draw_wrapped(renderer, reader->rows[i].value, margin, y, screen->text_scale, value_columns, true);
            y += 8 * unit;
        }
    }
    screen->content_height = y + screen->scroll + margin;
    SDL_RenderPresent(renderer);
}

static void scroll_by(Screen *screen, float pixels)
{
    float limit = SDL_max(0.0f, screen->content_height - screen->height);
    screen->scroll = SDL_clamp(screen->scroll + pixels, 0.0f, limit);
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
    layout(&screen, width, height);

    static Reader reader; /* static: about 20 KB of text */
    reader.status = nfc_open() ? nfc_start() : NFC_NO_HOST;
    Uint64 last_status_check = SDL_GetTicks();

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
                    layout(&screen, width, height);
                    scroll_by(&screen, 0);
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) running = false;
                    else if (event.key.key == SDLK_DOWN) scroll_by(&screen, 40 * screen.unit);
                    else if (event.key.key == SDLK_UP) scroll_by(&screen, -40 * screen.unit);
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
                    bool tap = drag_distance < 12 * screen.unit;
                    if (tap && screen.button_visible && SDL_PointInRectFloat(&point, &screen.button)) nfc_open_settings();
                    break;
                }
                case SDL_EVENT_DID_ENTER_FOREGROUND: /* back from the settings: NFC may be on now */
                    last_status_check = 0;
                    break;
                default:
                    break;
            }
        }

        /* NFC can be switched on and off at any time: check twice a second. */
        Uint64 now = SDL_GetTicks();
        if (now - last_status_check >= 500) {
            last_status_check = now;
            int status = nfc_status();
            /* Turned on since the start: start reader mode again so tags come to this app. */
            if (status == NFC_ENABLED && reader.status != NFC_ENABLED) status = nfc_start();
            reader.status = status;
        }
        if (poll_tags(&reader)) screen.scroll = 0;
        draw(&screen, &reader);
    }

    nfc_close();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
