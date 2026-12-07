#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#ifdef __ANDROID__
#include <jni.h>
#endif

// NFC tag reader: hold a tag, card or sticker to the back of the phone and this program shows
// its ID, the technologies it speaks, and the NDEF records it carries (text, links, data).
//
// The screen is drawn with SDL3's 2D renderer. The tag is read with Android's own Java classes
// (android.nfc.Tag, android.nfc.tech.Ndef, NfcA...) called from C++ through JNI (<jni.h>).
//
// Android delivers tags to a Java callback, which C++ cannot implement, so the NativeForge host
// provides a tiny one: io.nativeforge.feature.runner.NfcReader. This program calls its static
// methods start(), status(), poll() and stop(); everything it shows comes from the Tag that
// poll() returns. Exported apps need the NFC permission: this project already turns it on in
// its export settings (Export > Permissions > NFC).

// What NfcReader.status() returns, plus one for when the host has no NfcReader.
enum class NfcStatus {
    Unsupported = 0,   // the phone has no NFC chip
    Disabled = 1,      // NFC is turned off in the settings
    Enabled = 2,       // ready: tags held to the phone arrive in poll()
    NoPermission = 3,  // an exported app without android.permission.NFC
    NoHost = 4,        // not running in NativeForge on Android
};

// One line of the result: a small grey label above its value.
struct Row {
    std::string label;
    std::string value;
};

struct TagInfo {
    std::vector<Row> rows;

    void add(std::string label, std::string value) {
        // Tags may carry any bytes: keep line breaks, blank out other control characters.
        for (char& c : value) {
            if (static_cast<unsigned char>(c) < 0x20 && c != '\n') c = ' ';
        }
        rows.push_back({std::move(label), std::move(value)});
    }
};

// ---------------------------------------------------------------- JNI

#ifdef __ANDROID__

// SDL attaches this thread to the Java VM; local references live until a frame is popped.
static JNIEnv* jni() { return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()); }

// Frees the local references made inside a scope.
struct LocalFrame {
    JNIEnv* env;
    LocalFrame(JNIEnv* e, int capacity) : env(e) { env->PushLocalFrame(capacity); }
    ~LocalFrame() { env->PopLocalFrame(nullptr); }
    LocalFrame(const LocalFrame&) = delete;
    LocalFrame& operator=(const LocalFrame&) = delete;
};

// A Java exception must be cleared before the next JNI call. Returns true if there was one.
static bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();  // prints it to the Android log
    env->ExceptionClear();
    return true;
}

static std::string toString(JNIEnv* env, jstring text) {
    if (!text) return {};
    const char* utf = env->GetStringUTFChars(text, nullptr);
    if (!utf) return {};
    std::string result(utf);
    env->ReleaseStringUTFChars(text, utf);
    return result;
}

// object.method() for a method returning a String, e.g. Uri.toString().
static std::string callString(JNIEnv* env, jobject object, const char* method) {
    jmethodID id = env->GetMethodID(env->GetObjectClass(object), method, "()Ljava/lang/String;");
    auto text = static_cast<jstring>(env->CallObjectMethod(object, id));
    return failed(env) ? std::string() : toString(env, text);
}

static std::vector<uint8_t> bytesOf(JNIEnv* env, jbyteArray array) {
    if (!array) return {};
    std::vector<uint8_t> bytes(static_cast<size_t>(env->GetArrayLength(array)));
    env->GetByteArrayRegion(array, 0, static_cast<jsize>(bytes.size()), reinterpret_cast<jbyte*>(bytes.data()));
    return bytes;
}

// Bytes as hex, "04:A1:5C" with separator ':' (at most `limit` bytes, then "...").
static std::string hex(const std::vector<uint8_t>& bytes, char separator, size_t limit = 32) {
    std::string out;
    for (size_t i = 0; i < std::min(bytes.size(), limit); i++) {
        char digits[3];
        SDL_snprintf(digits, sizeof digits, "%02X", bytes[i]);
        if (i > 0) out += separator;
        out += digits;
    }
    if (bytes.size() > limit) out += " ...";
    return out;
}

// new String(bytes, offset, length, charset): lets Java decode UTF-8 and UTF-16 for us.
static std::string decode(JNIEnv* env, jbyteArray bytes, jint offset, jint length, const char* charset) {
    if (!bytes || length <= 0) return {};
    jclass stringClass = env->FindClass("java/lang/String");
    jmethodID init = env->GetMethodID(stringClass, "<init>", "([BIILjava/lang/String;)V");
    auto text = static_cast<jstring>(env->NewObject(stringClass, init, bytes, offset, length, env->NewStringUTF(charset)));
    return failed(env) ? std::string() : toString(env, text);
}

static jint lengthOf(JNIEnv* env, jarray array) { return array ? env->GetArrayLength(array) : 0; }

// The host's NfcReader: start(), status(), poll(), stop() and openSettings().
class NfcBridge {
public:
    // Finds NfcReader. FindClass() on a native thread only sees Android's own classes, so the
    // class is loaded through the activity's class loader: activity.getClass().getClassLoader().
    bool open() {
        JNIEnv* env = jni();
        if (!env) return false;
        LocalFrame frame(env, 16);
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) return false;
        jmethodID getLoader = env->GetMethodID(env->FindClass("java/lang/Class"), "getClassLoader", "()Ljava/lang/ClassLoader;");
        jobject loader = env->CallObjectMethod(env->GetObjectClass(activity), getLoader);
        jmethodID load = env->GetMethodID(env->FindClass("java/lang/ClassLoader"), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
        jobject found = loader ? env->CallObjectMethod(loader, load, env->NewStringUTF("io.nativeforge.feature.runner.NfcReader")) : nullptr;
        if (failed(env) || !found) {
            SDL_Log("NfcReader not found: this NativeForge is too old to read NFC tags");
            return false;
        }
        auto reader = static_cast<jclass>(found);
        start_ = env->GetStaticMethodID(reader, "start", "(Landroid/app/Activity;)I");
        stop_ = env->GetStaticMethodID(reader, "stop", "(Landroid/app/Activity;)V");
        status_ = env->GetStaticMethodID(reader, "status", "(Landroid/content/Context;)I");
        poll_ = env->GetStaticMethodID(reader, "poll", "()Landroid/nfc/Tag;");
        openSettings_ = env->GetStaticMethodID(reader, "openSettings", "(Landroid/app/Activity;)Z");
        if (failed(env)) return false;
        reader_ = static_cast<jclass>(env->NewGlobalRef(reader));
        activity_ = env->NewGlobalRef(activity);
        return true;
    }

    ~NfcBridge() {
        if (!reader_) return;
        JNIEnv* env = jni();
        env->CallStaticVoidMethod(reader_, stop_, activity_);
        failed(env);
        env->DeleteGlobalRef(reader_);
        env->DeleteGlobalRef(activity_);
    }

    NfcStatus start() { return callStatus(start_); }
    NfcStatus status() { return callStatus(status_); }

    void openSettings() {
        if (!reader_) return;
        JNIEnv* env = jni();
        env->CallStaticBooleanMethod(reader_, openSettings_, activity_);
        failed(env);
    }

    // Calls onTag with each tag collected since the last call. Returns how many there were.
    template <typename F>
    int poll(F onTag) {
        if (!reader_) return 0;
        JNIEnv* env = jni();
        for (int count = 0;; count++) {
            LocalFrame frame(env, 64);
            jobject tag = env->CallStaticObjectMethod(reader_, poll_);
            if (failed(env) || !tag) return count;
            onTag(env, tag);
        }
    }

private:
    NfcStatus callStatus(jmethodID method) {
        if (!reader_) return NfcStatus::NoHost;
        JNIEnv* env = jni();
        jint value = env->CallStaticIntMethod(reader_, method, activity_);
        return failed(env) ? NfcStatus::NoHost : static_cast<NfcStatus>(value);
    }

    jclass reader_ = nullptr;
    jobject activity_ = nullptr;
    jmethodID start_ = nullptr, stop_ = nullptr, status_ = nullptr, poll_ = nullptr, openSettings_ = nullptr;
};

// One NDEF record (android.nfc.NdefRecord) as text: a text record, a link, or its type and size.
static void describeRecord(JNIEnv* env, jobject record, int number, TagInfo& info) {
    jclass recordClass = env->FindClass("android/nfc/NdefRecord");
    jshort tnf = env->CallShortMethod(record, env->GetMethodID(recordClass, "getTnf", "()S"));
    auto type = static_cast<jbyteArray>(env->CallObjectMethod(record, env->GetMethodID(recordClass, "getType", "()[B")));
    auto payload = static_cast<jbyteArray>(env->CallObjectMethod(record, env->GetMethodID(recordClass, "getPayload", "()[B")));
    if (failed(env)) return;
    jint length = lengthOf(env, payload);
    std::string typeName = decode(env, type, 0, lengthOf(env, type), "US-ASCII");
    std::string label = "Record " + std::to_string(number);

    // Well-known "T": a status byte (bit 7 = UTF-16, bits 0-5 = length of the language code), the language, the text.
    if (tnf == 1 && typeName == "T" && length > 0) {
        jbyte status;
        env->GetByteArrayRegion(payload, 0, 1, &status);
        jint languageLength = status & 0x3F;
        if (1 + languageLength <= length) {
            std::string language = decode(env, payload, 1, languageLength, "US-ASCII");
            std::string text = decode(env, payload, 1 + languageLength, length - 1 - languageLength, (status & 0x80) ? "UTF-16" : "UTF-8");
            info.add(label, "Text (" + (language.empty() ? "?" : language) + "): " + text);
            return;
        }
    }
    // NdefRecord.toUri() understands well-known "U" (with its prefix codes), absolute URIs and smart posters.
    jobject uri = env->CallObjectMethod(record, env->GetMethodID(recordClass, "toUri", "()Landroid/net/Uri;"));
    if (!failed(env) && uri) {
        info.add(label, "Link: " + callString(env, uri, "toString"));
        return;
    }
    switch (tnf) {
        case 0:
            info.add(label, "Empty record");
            break;
        case 2:  // MIME type, e.g. text/plain or application/vnd.wfa.wsc (Wi-Fi)
            if (typeName.rfind("text/", 0) == 0 || typeName == "application/json")
                info.add(label, typeName + ": " + decode(env, payload, 0, length, "UTF-8"));
            else
                info.add(label, typeName + ", " + std::to_string(length) + " bytes");
            break;
        case 4:  // external type; "android.com:pkg" is an Android Application Record (a package name)
            info.add(label, typeName + ": " + decode(env, payload, 0, length, "UTF-8"));
            break;
        default:
            info.add(label, "TNF " + std::to_string(tnf) + ", type \"" + typeName + "\", " + std::to_string(length) +
                                " bytes: " + hex(bytesOf(env, payload), ' '));
            break;
    }
}

// A technology object for the tag (the static get(Tag) of NfcA, Ndef...), or null when the tag does not speak it.
struct Tech {
    jclass type = nullptr;
    jobject object = nullptr;
    explicit operator bool() const { return object != nullptr; }
    jmethodID method(JNIEnv* env, const char* name, const char* signature) const { return env->GetMethodID(type, name, signature); }
};

static Tech techOf(JNIEnv* env, jobject tag, const char* className) {
    Tech tech;
    tech.type = env->FindClass(className);
    if (failed(env) || !tech.type) return {};
    std::string signature = std::string("(Landroid/nfc/Tag;)L") + className + ";";
    tech.object = env->CallStaticObjectMethod(tech.type, env->GetStaticMethodID(tech.type, "get", signature.c_str()), tag);
    return failed(env) ? Tech{} : tech;
}

// Reads everything shown on screen from an android.nfc.Tag. No I/O: Android read it during discovery.
static TagInfo readTag(JNIEnv* env, jobject tag) {
    TagInfo info;
    jclass tagClass = env->FindClass("android/nfc/Tag");

    // The ID (UID). Many cards and phones make up a random one each time, for privacy.
    auto id = bytesOf(env, static_cast<jbyteArray>(env->CallObjectMethod(tag, env->GetMethodID(tagClass, "getId", "()[B"))));
    if (failed(env)) id.clear();
    info.add("ID", (id.empty() ? std::string("none") : hex(id, ':')) + "  (" + std::to_string(id.size()) + " bytes)");

    // getTechList(): "android.nfc.tech.NfcA", "android.nfc.tech.Ndef"... shown without the package.
    auto techs = static_cast<jobjectArray>(env->CallObjectMethod(tag, env->GetMethodID(tagClass, "getTechList", "()[Ljava/lang/String;")));
    if (failed(env)) techs = nullptr;
    std::string techList;
    bool formatable = false;
    for (jsize i = 0; i < lengthOf(env, techs); i++) {
        std::string name = toString(env, static_cast<jstring>(env->GetObjectArrayElement(techs, i)));
        if (name.rfind("android.nfc.tech.", 0) == 0) name.erase(0, 17);
        formatable = formatable || name == "NdefFormatable";
        techList += (i > 0 ? ", " : "") + name;
    }
    info.add("Technologies", techList);

    // ISO 14443-3A: ATQA and SAK identify the chip family (SAK 08 = MIFARE Classic 1K, 00 = Ultralight/NTAG, 20 = ISO-DEP).
    if (Tech nfca = techOf(env, tag, "android/nfc/tech/NfcA")) {
        auto atqa = bytesOf(env, static_cast<jbyteArray>(env->CallObjectMethod(nfca.object, nfca.method(env, "getAtqa", "()[B"))));
        jshort sak = env->CallShortMethod(nfca.object, nfca.method(env, "getSak", "()S"));
        if (!failed(env)) {
            char text[16];
            SDL_snprintf(text, sizeof text, "%02X", static_cast<unsigned>(sak & 0xFF));
            info.add("NfcA", "ATQA " + hex(atqa, ' ') + ", SAK " + text);
        }
    }
    // MIFARE Classic (most transport and access cards). Only phones with an NXP chip list it.
    if (Tech classic = techOf(env, tag, "android/nfc/tech/MifareClassic")) {
        jint size = env->CallIntMethod(classic.object, classic.method(env, "getSize", "()I"));
        jint sectors = env->CallIntMethod(classic.object, classic.method(env, "getSectorCount", "()I"));
        if (!failed(env))
            info.add("MIFARE Classic", std::to_string(size) + " bytes in " + std::to_string(sectors) + " sectors (reading them needs the keys)");
    }
    // ISO-DEP (ISO 14443-4): bank cards, passports, transit cards.
    if (Tech isoDep = techOf(env, tag, "android/nfc/tech/IsoDep")) {
        auto bytes = static_cast<jbyteArray>(env->CallObjectMethod(isoDep.object, isoDep.method(env, "getHistoricalBytes", "()[B")));
        if (failed(env)) bytes = nullptr;
        if (!bytes) bytes = static_cast<jbyteArray>(env->CallObjectMethod(isoDep.object, isoDep.method(env, "getHiLayerResponse", "()[B")));
        if (failed(env)) bytes = nullptr;
        std::string text = hex(bytesOf(env, bytes), ' ');
        info.add("IsoDep", "Smart card (APDU commands). Historical bytes: " + (text.empty() ? std::string("none") : text));
    }

    // NDEF: the standard format for data on tags. Android already read the message.
    Tech ndef = techOf(env, tag, "android/nfc/tech/Ndef");
    if (!ndef) {
        info.add("NDEF", formatable ? "Empty: the tag can be formatted for NDEF" : "No NDEF data");
        return info;
    }
    std::string type = callString(env, ndef.object, "getType");  // org.nfcforum.ndef.type2, com.nxp.ndef.mifareclassic...
    jint maxSize = env->CallIntMethod(ndef.object, ndef.method(env, "getMaxSize", "()I"));
    jboolean writable = env->CallBooleanMethod(ndef.object, ndef.method(env, "isWritable", "()Z"));
    jobject message = env->CallObjectMethod(ndef.object, ndef.method(env, "getCachedNdefMessage", "()Landroid/nfc/NdefMessage;"));
    if (failed(env)) message = nullptr;
    jclass messageClass = env->FindClass("android/nfc/NdefMessage");
    jint used = message ? env->CallIntMethod(message, env->GetMethodID(messageClass, "getByteArrayLength", "()I")) : 0;
    if (failed(env)) used = 0;
    if (type.rfind("org.nfcforum.ndef.type", 0) == 0) type = "NFC Forum Type " + type.substr(22);
    else if (type == "com.nxp.ndef.mifareclassic") type = "MIFARE Classic";
    info.add("NDEF", type + ", " + std::to_string(used) + " of " + std::to_string(maxSize) + " bytes used, " +
                         (writable ? "writable" : "read-only"));

    auto records = message
        ? static_cast<jobjectArray>(env->CallObjectMethod(message, env->GetMethodID(messageClass, "getRecords", "()[Landroid/nfc/NdefRecord;")))
        : nullptr;
    if (failed(env)) records = nullptr;
    jsize count = lengthOf(env, records);
    if (count == 0) info.add("Records", "None: the tag is formatted but empty");
    for (jsize i = 0; i < count && info.rows.size() < 40; i++) {
        LocalFrame frame(env, 32);  // each record makes a dozen local references
        describeRecord(env, env->GetObjectArrayElement(records, i), static_cast<int>(i) + 1, info);
    }
    return info;
}

#else  // not Android: the program still builds and explains itself

class NfcBridge {
public:
    bool open() { return false; }
    NfcStatus start() { return NfcStatus::NoHost; }
    NfcStatus status() { return NfcStatus::NoHost; }
    void openSettings() {}
    template <typename F>
    int poll(F) { return 0; }
};

#endif

// ---------------------------------------------------------------- drawing

static void setColour(SDL_Renderer* renderer, Uint32 rgb) {
    SDL_SetRenderDrawColor(renderer, Uint8(rgb >> 16), Uint8(rgb >> 8), Uint8(rgb), 255);
}

// Sizes from the screen: unit is 1/360 of the short side; text uses SDL's 8x8 debug font at
// whole scales, so it stays sharp.
class Screen {
public:
    explicit Screen(SDL_Renderer* renderer) : renderer_(renderer) { resize(); }

    void resize() {
        int w = 0, h = 0;
        SDL_GetRenderOutputSize(renderer_, &w, &h);
        width_ = float(w);
        height_ = float(h);
        unit_ = float(std::min(w, h)) / 360.0f;
        margin_ = 16 * unit_;
        textScale_ = std::max(1.0f, std::round(unit_));
        titleScale_ = std::max(2.0f, std::round(2 * unit_));
        scrollBy(0);
    }

    float width() const { return width_; }
    float height() const { return height_; }
    float unit() const { return unit_; }

    void scrollBy(float pixels) { scroll_ = std::clamp(scroll_ + pixels, 0.0f, std::max(0.0f, contentHeight_ - height_)); }
    void scrollToTop() { scroll_ = 0; }

    // True if (x, y) is on the "Open NFC settings" button.
    bool onButton(float x, float y) const {
        SDL_FPoint point{x, y};
        return buttonVisible_ && SDL_PointInRectFloat(&point, &button_);
    }

    void draw(NfcStatus status, const TagInfo& tag, int tagsRead, Uint64 readAt) {
        float unit = unit_, margin = margin_, inner = width_ - 2 * margin;
        float y = margin - scroll_;
        setColour(renderer_, 0x10141c);
        SDL_RenderClear(renderer_);

        setColour(renderer_, 0xffffff);
        y += text("NFC tag reader", margin, y, titleScale_, inner);
        setColour(renderer_, 0x8a94a6);
        y += text("SDL3 draws; JNI reads android.nfc", margin, y, textScale_, inner);
        y += 12 * unit;

        // Status card: a coloured bar and what to do.
        float textX = margin + 14 * unit, textWidth = inner - 20 * unit;
        const char* message = statusText(status);
        float messageHeight = text(message, 0, 0, textScale_, textWidth, false);
        buttonVisible_ = status == NfcStatus::Disabled;
        float buttonHeight = buttonVisible_ ? 44 * unit : 0;
        SDL_FRect card{margin, y, inner, messageHeight + 20 * unit + (buttonVisible_ ? buttonHeight + 10 * unit : 0)};
        setColour(renderer_, 0x1b2230);
        SDL_RenderFillRect(renderer_, &card);
        SDL_FRect bar{margin, y, 5 * unit, card.h};
        Uint64 now = SDL_GetTicks();
        if (status == NfcStatus::Enabled) {
            // Pulses while waiting for a tag; flashes bright for a moment after one is read.
            bool fresh = tagsRead > 0 && now - readAt < 600;
            float pulse = 0.6f + 0.4f * std::sin(float(now) / 300.0f);
            SDL_SetRenderDrawColor(renderer_, fresh ? 160 : 60, Uint8(fresh ? 255 : 200 * pulse), fresh ? 160 : 110, 255);
        } else {
            setColour(renderer_, status == NfcStatus::Disabled ? 0xe0a030 : 0xe05050);
        }
        SDL_RenderFillRect(renderer_, &bar);
        setColour(renderer_, 0xe8ecf2);
        text(message, textX, y + 10 * unit, textScale_, textWidth);
        if (buttonVisible_) {
            button_ = {textX, y + 20 * unit + messageHeight, std::min(textWidth, 220 * unit), buttonHeight};
            setColour(renderer_, 0x3d7eff);
            SDL_RenderFillRect(renderer_, &button_);
            const std::string label = "Open NFC settings";
            float labelWidth = float(label.size()) * 8 * textScale_;
            setColour(renderer_, 0xffffff);
            text(label, button_.x + (button_.w - labelWidth) / 2, button_.y + (buttonHeight - 8 * textScale_) / 2, textScale_, button_.w);
        }
        y += card.h + 16 * unit;

        // The last tag.
        if (tagsRead == 0) {
            if (status == NfcStatus::Enabled) {
                setColour(renderer_, 0x8a94a6);
                y += text("Waiting for a tag... Try a bank or transport card, an NFC sticker, or another phone.", margin, y, textScale_, inner);
            }
        } else {
            int seconds = int(std::min<Uint64>((now - readAt) / 1000, 99999));
            std::string heading = "Tag " + std::to_string(tagsRead) + ", read " +
                                  (seconds == 0 ? std::string("just now") : std::to_string(seconds) + " s ago");
            setColour(renderer_, 0xffffff);
            y += text(heading, margin, y, std::round(textScale_ * 1.5f), inner);
            y += 8 * unit;
            float labelScale = std::max(1.0f, std::round(textScale_ * 0.75f));
            for (const Row& row : tag.rows) {
                setColour(renderer_, 0x7fb0ff);
                y += text(row.label, margin, y, labelScale, inner);
                setColour(renderer_, 0xe8ecf2);
                y += text(row.value, margin, y, textScale_, inner);
                y += 8 * unit;
            }
        }
        contentHeight_ = y + scroll_ + margin;
        SDL_RenderPresent(renderer_);
    }

private:
    static const char* statusText(NfcStatus status) {
        switch (status) {
            case NfcStatus::Enabled: return "NFC is on. Hold a tag, card or sticker to the back of the phone.";
            case NfcStatus::Disabled: return "NFC is turned off. Turn it on in the settings, then come back.";
            case NfcStatus::Unsupported: return "This phone has no NFC.";
            case NfcStatus::NoPermission: return "This app lacks the NFC permission. Turn on Export > Permissions > NFC and export it again.";
            default: return "NFC needs Android: run this program in NativeForge on a phone.";
        }
    }

    // Draws text from (x, y) wrapped to `width` pixels, breaking at spaces when it can and at
    // '\n'. Returns the height used. With draw false it only measures.
    float text(const std::string& value, float x, float y, float scale, float width, bool draw = true) const {
        size_t columns = std::max<size_t>(4, size_t(width / (8 * scale)));
        float top = y;
        size_t p = 0;
        do {
            size_t end = p, space = std::string::npos, count = 0;
            while (end < value.size() && value[end] != '\n' && count < columns) {
                if (value[end] == ' ') space = end;
                do end++; while (end < value.size() && (value[end] & 0xC0) == 0x80);  // the rest of a UTF-8 character
                count++;
            }
            bool cut = end < value.size() && value[end] != '\n' && value[end] != ' ';
            if (cut && space != std::string::npos && space > p) end = space;
            if (draw) {
                SDL_SetRenderScale(renderer_, scale, scale);
                SDL_RenderDebugText(renderer_, x / scale, y / scale, value.substr(p, end - p).c_str());
                SDL_SetRenderScale(renderer_, 1, 1);
            }
            y += 11 * scale;
            p = end < value.size() && (value[end] == ' ' || value[end] == '\n') ? end + 1 : end;
        } while (p < value.size());
        return y - top;
    }

    SDL_Renderer* renderer_;
    float width_ = 0, height_ = 0, unit_ = 1, margin_ = 0, textScale_ = 1, titleScale_ = 2;
    float scroll_ = 0, contentHeight_ = 0;
    SDL_FRect button_{};
    bool buttonVisible_ = false;
};

int main(int, char*[]) {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("@PROJECT_NAME@", 0, 0, SDL_WINDOW_FULLSCREEN, &window, &renderer)) {
        SDL_Log("Could not create the window: %s", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    {
        Screen screen(renderer);
        NfcBridge nfc;  // stops reader mode when it goes out of scope
        NfcStatus status = nfc.open() ? nfc.start() : NfcStatus::NoHost;
        TagInfo tag;
        int tagsRead = 0;
        Uint64 readAt = 0, lastStatusCheck = SDL_GetTicks();

        bool running = true, dragging = false;
        float dragY = 0, dragDistance = 0;
        while (running) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                switch (event.type) {
                    case SDL_EVENT_QUIT:
                        running = false;
                        break;
                    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                        screen.resize();
                        break;
                    case SDL_EVENT_KEY_DOWN:
                        if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) running = false;
                        else if (event.key.key == SDLK_DOWN) screen.scrollBy(40 * screen.unit());
                        else if (event.key.key == SDLK_UP) screen.scrollBy(-40 * screen.unit());
                        break;
                    case SDL_EVENT_FINGER_DOWN:
                        dragging = true;
                        dragY = event.tfinger.y * screen.height();
                        dragDistance = 0;
                        break;
                    case SDL_EVENT_FINGER_MOTION:
                        if (dragging) {
                            float y = event.tfinger.y * screen.height();
                            screen.scrollBy(dragY - y);
                            dragDistance += std::fabs(dragY - y);
                            dragY = y;
                        }
                        break;
                    case SDL_EVENT_FINGER_UP:
                        dragging = false;
                        if (dragDistance < 12 * screen.unit() &&
                            screen.onButton(event.tfinger.x * screen.width(), event.tfinger.y * screen.height()))
                            nfc.openSettings();
                        break;
                    case SDL_EVENT_DID_ENTER_FOREGROUND:  // back from the settings: NFC may be on now
                        lastStatusCheck = 0;
                        break;
                    default:
                        break;
                }
            }

            // NFC can be switched on and off at any time: check twice a second.
            Uint64 now = SDL_GetTicks();
            if (now - lastStatusCheck >= 500) {
                lastStatusCheck = now;
                NfcStatus current = nfc.status();
                // Turned on since the start: start reader mode again so tags come to this app.
                if (current == NfcStatus::Enabled && status != NfcStatus::Enabled) current = nfc.start();
                status = current;
            }
#ifdef __ANDROID__
            int read = nfc.poll([&](JNIEnv* env, jobject found) {
                tag = readTag(env, found);
                SDL_Log("Tag %d: %s", tagsRead + 1, tag.rows.empty() ? "" : tag.rows.front().value.c_str());
                tagsRead++;
            });
            if (read > 0) {
                readAt = SDL_GetTicks();
                screen.scrollToTop();
            }
#endif
            screen.draw(status, tag, tagsRead, readAt);
        }
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
