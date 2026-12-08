#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#ifdef __ANDROID__
#include <jni.h>
#endif

// Mini file explorer: browse the phone's shared storage (Download, Documents, DCIM...), see
// sizes and dates, preview text files (or the first bytes of any other file), create folders
// and delete files.
//
// The files are read with std::filesystem (directory_iterator, file_size, last_write_time,
// create_directory, remove) and std::ifstream, as on any desktop. Android only decides what the
// app is allowed to see:
//
//  - Inside NativeForge, and on Android 10 and older, the app needs the "Files and media"
//    permission (READ/WRITE_EXTERNAL_STORAGE). This program asks for it with
//    SDL_RequestAndroidPermission().
//  - An exported app on Android 11 and newer sees only its own files and the folders, unless
//    the user turns on "All files access" (MANAGE_EXTERNAL_STORAGE) in the system settings.
//    The program opens that settings page through JNI and checks
//    Environment.isExternalStorageManager() when it comes back.
//
// Exported apps declare both permissions already: this project turns on Export > Permissions >
// Shared storage and All files access.

namespace fs = std::filesystem;

// How this app gets to see shared storage.
enum class Mode {
    None,      // nothing to ask (not Android)
    Runtime,   // the "Files and media" runtime permission
    AllFiles,  // "All files access", a switch in the system settings
};

enum class Access { Granted, Asking, Denied };

struct Entry {
    std::string name;
    bool folder = false;
    std::uintmax_t size = 0;
    bool sizeKnown = false;
    std::time_t modified = 0;
    fs::perms permissions = fs::perms::none;
};

// A button that jumps to a well-known folder.
struct Shortcut {
    std::string label;
    fs::path path;
};

// ---------------------------------------------------------------- Android (JNI)

#ifdef __ANDROID__

// The answer to SDL_RequestAndroidPermission(). The callback may run on another thread, hence atomic.
static std::atomic<int> permissionAnswer{0};  // 0 = none yet, 1 = granted, 2 = denied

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

// The targetSdkVersion of the running app: 28 inside the NativeForge IDE, 35 in exported apps.
static int targetSdk() {
    JNIEnv* env = jni();
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return 0;
    LocalFrame frame(env, 8);
    jmethodID getInfo = env->GetMethodID(env->GetObjectClass(activity), "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    jobject info = env->CallObjectMethod(activity, getInfo);
    if (failed(env) || !info) return 0;
    return env->GetIntField(info, env->GetFieldID(env->GetObjectClass(info), "targetSdkVersion", "I"));
}

// Environment.getExternalStorageDirectory().getAbsolutePath(): /storage/emulated/0 on most phones.
static fs::path storageRoot() {
    JNIEnv* env = jni();
    if (!env) return "/";
    LocalFrame frame(env, 8);
    jclass environment = env->FindClass("android/os/Environment");
    jobject dir = env->CallStaticObjectMethod(environment, env->GetStaticMethodID(environment, "getExternalStorageDirectory", "()Ljava/io/File;"));
    if (failed(env) || !dir) return "/";
    auto path = static_cast<jstring>(env->CallObjectMethod(dir, env->GetMethodID(env->GetObjectClass(dir), "getAbsolutePath", "()Ljava/lang/String;")));
    std::string text = failed(env) ? std::string() : toString(env, path);
    return text.empty() ? fs::path("/") : fs::path(text);
}

// Environment.isExternalStorageManager() (Android 11+): true once "All files access" is on.
static bool hasAllFilesAccess() {
    JNIEnv* env = jni();
    if (!env) return false;
    LocalFrame frame(env, 4);
    jclass environment = env->FindClass("android/os/Environment");
    jboolean on = env->CallStaticBooleanMethod(environment, env->GetStaticMethodID(environment, "isExternalStorageManager", "()Z"));
    return !failed(env) && on;
}

// Starts the settings screen `action` for this app (data "package:<name>"). Returns false if the phone has no such screen.
static bool openSettings(const char* action) {
    JNIEnv* env = jni();
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return false;
    LocalFrame frame(env, 16);
    jclass activityClass = env->GetObjectClass(activity);
    jobject package = env->CallObjectMethod(activity, env->GetMethodID(activityClass, "getPackageName", "()Ljava/lang/String;"));
    jclass uriClass = env->FindClass("android/net/Uri");
    jmethodID fromParts = env->GetStaticMethodID(uriClass, "fromParts", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
    jobject uri = env->CallStaticObjectMethod(uriClass, fromParts, env->NewStringUTF("package"), package, nullptr);
    jclass intentClass = env->FindClass("android/content/Intent");
    jmethodID init = env->GetMethodID(intentClass, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
    jobject intent = env->NewObject(intentClass, init, env->NewStringUTF(action), uri);
    if (failed(env)) return false;
    // Throws ActivityNotFoundException when the phone lacks the screen.
    env->CallVoidMethod(activity, env->GetMethodID(activityClass, "startActivity", "(Landroid/content/Intent;)V"), intent);
    return !failed(env);
}

static void requestPermission(const char* name) {
    permissionAnswer = 0;
    auto callback = [](void*, const char* permission, bool granted) {
        SDL_Log("%s %s", permission, granted ? "granted" : "denied");
        permissionAnswer = granted ? 1 : 2;
    };
    if (!SDL_RequestAndroidPermission(name, callback, nullptr)) permissionAnswer = 2;
}

#else  // not Android: browse the computer's home folder

static fs::path storageRoot() {
    const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);
    return home ? fs::path(home).parent_path() : fs::path("/");  // parent_path() drops the trailing '/'
}

static bool hasAllFilesAccess() { return true; }

#endif

// ---------------------------------------------------------------- folders and files (std::filesystem)

static std::string humanSize(std::uintmax_t bytes) {
    static const char* const units[] = {"B", "KB", "MB", "GB", "TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        unit++;
    }
    char text[32];
    if (unit == 0) SDL_snprintf(text, sizeof text, "%llu B", static_cast<unsigned long long>(bytes));
    else SDL_snprintf(text, sizeof text, "%.1f %s", value, units[unit]);
    return text;
}

static std::string dateText(std::time_t when) {
    if (when == 0) return {};
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", std::localtime(&when));
    return text;
}

// "rw-rw----": the owner, group and others permissions, as ls -l shows them.
static std::string permissionText(fs::perms perms) {
    const char* letters = "rwxrwxrwx";
    std::string text(9, '-');
    for (int i = 0; i < 9; i++) {
        if ((static_cast<unsigned>(perms) >> (8 - i)) & 1u) text[static_cast<size_t>(i)] = letters[i];
    }
    return text;
}

// file_time_type has its own clock: convert through the difference to now (works in C++17).
static std::time_t toTimeT(fs::file_time_type when) {
    auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        when - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::system_clock::to_time_t(system);
}

class Explorer {
public:
    fs::path path;                // the folder on screen
    std::vector<Entry> entries;   // its contents: folders first, then files, by name
    int folders = 0, files = 0;
    std::error_code openError;    // why the folder did not open
    bool showHidden = false;
    std::vector<Shortcut> shortcuts;

    bool previewing = false;
    Entry preview;
    std::string previewText;  // the start of the file, or a hex dump

    std::string status;
    bool statusError = false;

    Mode mode = Mode::None;
    Access access = Access::Granted;

    // Reads the folder on screen again.
    void reload() {
        entries.clear();
        folders = files = 0;
        openError.clear();
        fs::directory_iterator it(path, openError), end;
        for (std::error_code error; !openError && it != end; it.increment(error)) {
            if (error) break;
            Entry entry;
            entry.name = it->path().filename().string();
            if (entry.name[0] == '.' && !showHidden) continue;
            std::error_code ignored;  // a file can vanish or be unreadable: show what is known
            entry.folder = it->is_directory(ignored);
            if (!entry.folder) {
                entry.size = it->file_size(ignored);
                entry.sizeKnown = !ignored;
            }
            auto written = it->last_write_time(ignored);
            if (!ignored) entry.modified = toTimeT(written);
            entry.permissions = it->status(ignored).permissions();
            (entry.folder ? folders : files)++;
            entries.push_back(std::move(entry));
        }
        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
            if (a.folder != b.folder) return a.folder;
            int order = SDL_strcasecmp(a.name.c_str(), b.name.c_str());
            return order != 0 ? order < 0 : a.name < b.name;
        });
    }

    // Shows another folder; `remember` puts the current one on the Back history.
    void goTo(const fs::path& folder, bool remember = true) {
        if (remember && folder != path) {
            history_.push_back(path);
            if (history_.size() > 32) history_.erase(history_.begin());
        }
        path = folder;
        status.clear();
        reload();
    }

    void goUp() {
        if (path.has_relative_path()) goTo(path.parent_path());
    }

    // The Back key: closes the preview, then walks back through the folders. Returns false when there is nothing left.
    bool goBack() {
        if (previewing) {
            previewing = false;
            return true;
        }
        if (history_.empty()) return false;
        fs::path previous = history_.back();
        history_.pop_back();
        goTo(previous, false);
        return true;
    }

    void makeFolder() {
        std::error_code error;
        for (int number = 1; number < 100; number++) {
            std::string name = number == 1 ? "New folder" : "New folder " + std::to_string(number);
            if (fs::exists(path / name, error)) continue;
            if (fs::create_directory(path / name, error)) {
                report(false, "Created \"" + name + "\"");
                reload();
                return;
            }
            break;
        }
        report(true, "Could not create a folder here: " + error.message() + "." + advice(error));
    }

    // Reads the first bytes: as text when they look like text, else as a hex dump.
    void openPreview(const Entry& entry) {
        previewing = true;
        preview = entry;
        std::ifstream in(path / entry.name, std::ios::binary);
        if (!in) {
            std::error_code error(errno, std::generic_category());
            previewText = "Cannot read this file: " + error.message() + "." + advice(error);
            return;
        }
        std::vector<unsigned char> bytes(4096);
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        bytes.resize(static_cast<size_t>(in.gcount()));
        bool full = bytes.size() == 4096;
        if (bytes.empty()) {
            previewText = "(empty file)";
            return;
        }
        bool zero = std::find(bytes.begin(), bytes.end(), 0) != bytes.end();
        auto odd = std::count_if(bytes.begin(), bytes.end(), [](unsigned char c) { return c < 0x20 && c != '\n' && c != '\r' && c != '\t'; });
        previewText.clear();
        if (!zero && static_cast<size_t>(odd) * 20 < bytes.size()) {
            // Text: drop '\r', show tabs as spaces. Other bytes are kept, so UTF-8 stays intact.
            for (unsigned char c : bytes) {
                if (c == '\r') continue;
                previewText += (c == '\t' || (c < 0x20 && c != '\n')) ? ' ' : static_cast<char>(c);
            }
            if (full) previewText += "\n...";
            return;
        }
        // Binary: offset, 8 bytes in hex, and the same bytes as ASCII.
        size_t shown = std::min(bytes.size(), size_t{256});
        for (size_t row = 0; row < shown; row += 8) {
            char cell[8];
            SDL_snprintf(cell, sizeof cell, "%04X ", static_cast<unsigned>(row));
            previewText += cell;
            std::string ascii;
            for (size_t i = row; i < row + 8; i++) {
                if (i < shown) {
                    SDL_snprintf(cell, sizeof cell, "%02X ", bytes[i]);
                    previewText += cell;
                    ascii += (bytes[i] >= 0x20 && bytes[i] < 0x7F) ? static_cast<char>(bytes[i]) : '.';
                } else {
                    previewText += "   ";
                }
            }
            previewText += ascii + "\n";
        }
    }

    // Deletes the previewed file, after asking.
    void deletePreviewed(SDL_Window* window) {
        fs::path file = path / preview.name;
        std::string message = "Delete " + file.string() + "? This cannot be undone.";
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Delete"},
        };
        const SDL_MessageBoxData data = {SDL_MESSAGEBOX_WARNING, window, "Delete file", message.c_str(), SDL_arraysize(buttons), buttons, nullptr};
        int pressed = 0;
        if (!SDL_ShowMessageBox(&data, &pressed) || pressed != 1) return;
        std::error_code error;
        if (fs::remove(file, error)) report(false, "Deleted " + preview.name);
        else report(true, "Could not delete " + preview.name + ": " + error.message() + "." + advice(error));
        previewing = false;
        reload();
    }

    // Storage, Download, Documents, DCIM, and the app's own private folder.
    void addShortcut(std::string label, const fs::path& folder) {
        std::error_code error;
        if (fs::is_directory(folder, error)) shortcuts.push_back({std::move(label), folder});
    }

    // Why Android may have said "Permission denied", and what to do.
    std::string advice(std::error_code error) const {
        if (error != std::errc::permission_denied && error != std::errc::operation_not_permitted) return "";
        if (access != Access::Granted) return mode == Mode::AllFiles ? " Turn on All files access." : " Allow the storage permission.";
        return " Android keeps some folders private, like Android/data and other apps' own folders.";
    }

#ifdef __ANDROID__
    void findAccess() {
        // Apps that target Android 10 or older (the NativeForge IDE targets 28) keep the classic storage model.
        if (SDL_GetAndroidSDKVersion() >= 30 && targetSdk() >= 30) {
            mode = Mode::AllFiles;
            access = hasAllFilesAccess() ? Access::Granted : Access::Denied;
        } else {
            mode = Mode::Runtime;
            askStep(0);
        }
    }

    // The button in the access card.
    void requestAccess() {
        if (mode == Mode::AllFiles) {
            if (!openSettings("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION")) openSettings("android.settings.APPLICATION_DETAILS_SETTINGS");
        } else {
            // Asking again shows the dialog, unless the user chose "Don't ask again": then only the settings can.
            askStep(0);
        }
    }

    // The permission answer arrives from another thread; act on it from the main loop.
    void checkAnswer() {
        int answer = permissionAnswer;
        if (access != Access::Asking || answer == 0) return;
        if (answer == 1 && step_ == 0) {
            askStep(1);  // READ granted: WRITE (same group) is granted without a dialog
            return;
        }
        // READ is what browsing needs; without WRITE only creating and deleting fail.
        access = (answer == 1 || step_ == 1) ? Access::Granted : Access::Denied;
        reload();
    }
#else
    void findAccess() {}
    void requestAccess() {}
    void checkAnswer() {}
#endif

private:
    std::vector<fs::path> history_;  // folders to go back to with the Back key
#ifdef __ANDROID__
    int step_ = 0;  // Mode::Runtime: 0 while asking for READ, 1 for WRITE
#endif

    void report(bool error, std::string message) {
        status = std::move(message);
        statusError = error;
        SDL_Log("%s", status.c_str());
    }

#ifdef __ANDROID__
    void askStep(int step) {
        access = Access::Asking;
        step_ = step;
        requestPermission(step == 0 ? "android.permission.READ_EXTERNAL_STORAGE" : "android.permission.WRITE_EXTERNAL_STORAGE");
    }
#endif
};

#ifdef __ANDROID__
static void openAppSettings() { openSettings("android.settings.APPLICATION_DETAILS_SETTINGS"); }
#else
static void openAppSettings() {}
#endif

// ---------------------------------------------------------------- drawing

enum Button { Up, NewFolder, Hidden, AccessButton, Settings, Close, Delete, ButtonCount };

static void setColour(SDL_Renderer* renderer, Uint32 rgb) {
    SDL_SetRenderDrawColor(renderer, static_cast<Uint8>(rgb >> 16), static_cast<Uint8>(rgb >> 8), static_cast<Uint8>(rgb), 255);
}

// Splits text into lines of at most `columns` characters, breaking at spaces when it can and at '\n'.
static std::vector<std::string> wrap(const std::string& text, int columns) {
    std::vector<std::string> lines;
    columns = std::max(columns, 4);
    size_t p = 0;
    do {
        size_t end = p, space = std::string::npos;
        int count = 0;
        while (end < text.size() && text[end] != '\n' && count < columns) {
            if (text[end] == ' ') space = end;
            do end++; while (end < text.size() && (text[end] & 0xC0) == 0x80);  // the rest of a UTF-8 character
            count++;
        }
        if (end < text.size() && text[end] != '\n' && text[end] != ' ' && space != std::string::npos && space > p) end = space;
        lines.push_back(text.substr(p, end - p));
        p = (end < text.size() && (text[end] == ' ' || text[end] == '\n')) ? end + 1 : end;
    } while (p < text.size());
    return lines;
}

// Number of characters (not bytes) in UTF-8 text.
static int characters(const std::string& text) { return static_cast<int>(SDL_utf8strlen(text.c_str())); }

// Cuts text to `columns` characters, ending with "..." when it was longer.
static std::string ellipsize(const std::string& text, int columns) {
    columns = std::max(columns, 4);
    if (characters(text) <= columns) return text;
    size_t end = 0;
    for (int count = 0; end < text.size() && count < columns - 3; count++) {
        do end++; while (end < text.size() && (text[end] & 0xC0) == 0x80);
    }
    return text.substr(0, end) + "...";
}

// Icon colour from the file's extension.
static Uint32 fileColour(const std::string& name) {
    std::string extension = fs::path(name).extension().string();
    if (extension.empty()) return 0x8a94a6;
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(SDL_tolower(c)); });
    extension += '.';
    static const struct { const char* extensions; Uint32 colour; } kinds[] = {
        {".jpg.jpeg.png.gif.webp.bmp.heic.svg.", 0x4caf50},             // pictures
        {".mp3.ogg.wav.flac.m4a.opus.aac.mid.", 0xab47bc},              // sound
        {".mp4.mkv.webm.3gp.avi.mov.", 0xe5534b},                       // video
        {".txt.md.c.h.cpp.hpp.json.xml.csv.log.ini.html.", 0x5c9dff},   // text
        {".zip.tar.gz.xz.7z.rar.apk.aab.", 0xf0a030},                   // archives and apps
        {".pdf.doc.docx.odt.xls.xlsx.ppt.pptx.", 0xef6c00},             // documents
    };
    for (const auto& kind : kinds) {
        if (std::string(kind.extensions).find(extension) != std::string::npos) return kind.colour;
    }
    return 0x8a94a6;
}

// Sizes from the screen: unit is 1/360 of the short side (at most 480 dp, see layout); text uses SDL's 8x8 debug font at whole scales, so it stays sharp.
class Screen {
public:
    explicit Screen(SDL_Renderer* renderer) : renderer_(renderer) {}

    void layout(int width, int height, float density) {
        width_ = static_cast<float>(width);
        height_ = static_cast<float>(height);
        // 1/360 of the short side. A tablet's short side counts as at most 480 dp (density is pixels
        // per dp), so buttons and text keep a phone-like size and the extra room shows more content.
        unit = std::min({width_, height_, 480.0f * std::max(1.0f, density)}) / 360.0f;
        // The page is a column at most 540 units wide, centred: lines stay readable on a tablet or a phone on its side.
        margin_ = std::max(12.0f * unit, (width_ - 540.0f * unit) / 2);
        textScale_ = std::max(1.0f, std::round(unit));
        smallScale_ = std::max(1.0f, std::round(unit * 0.75f));
        titleScale_ = std::max(2.0f, std::round(2.0f * unit));
        rowHeight = 48.0f * unit;
        scrollBy(0);
    }

    void scrollBy(float pixels) { scroll_ = std::clamp(scroll_ + pixels, 0.0f, std::max(0.0f, contentHeight_ - height_)); }
    void scrollToTop() { scroll_ = 0; }

    bool hit(Button button, SDL_FPoint point) const { return visible_[button] && SDL_PointInRectFloat(&point, &buttons_[button]); }

    int shortcutAt(SDL_FPoint point) const {
        for (size_t i = 0; i < shortcutRects_.size(); i++) {
            if (SDL_PointInRectFloat(&point, &shortcutRects_[i])) return static_cast<int>(i);
        }
        return -1;
    }

    // The row at `point`: its index from the position, since rows are all the same height.
    int rowAt(SDL_FPoint point, size_t count) const {
        float offset = point.y + scroll_ - listTop_;
        if (offset < 0) return -1;
        auto index = static_cast<size_t>(offset / rowHeight);
        return index < count ? static_cast<int>(index) : -1;
    }

    void draw(const Explorer& explorer) {
        std::fill(std::begin(visible_), std::end(visible_), false);
        setColour(renderer_, 0x10141c);
        SDL_RenderClear(renderer_);
        if (explorer.previewing) drawPreview(explorer);
        else drawFolder(explorer);
        SDL_RenderPresent(renderer_);
    }

    float unit = 1, rowHeight = 48;

private:
    SDL_Renderer* renderer_;
    float width_ = 0, height_ = 0, margin_ = 0, textScale_ = 1, smallScale_ = 1, titleScale_ = 2;
    float scroll_ = 0;         // how far the page is scrolled up, in pixels
    float contentHeight_ = 0;  // height of the whole page, for limiting the scroll
    float listTop_ = 0;        // where the first row is, in page coordinates (without the scroll)
    SDL_FRect buttons_[ButtonCount]{};
    bool visible_[ButtonCount]{};
    std::vector<SDL_FRect> shortcutRects_;

    static int columnsFor(float width, float scale) { return static_cast<int>(width / (8.0f * scale)); }

    void fill(float x, float y, float w, float h, Uint32 colour) {
        SDL_FRect rect = {x, y, w, h};
        setColour(renderer_, colour);
        SDL_RenderFillRect(renderer_, &rect);
    }

    // Draws wrapped text and returns the height it takes; with draw false it only measures.
    float text(const std::string& value, float x, float y, float scale, float width, bool draw = true) {
        std::vector<std::string> lines = wrap(value, columnsFor(width, scale));
        if (draw) {
            SDL_SetRenderScale(renderer_, scale, scale);
            for (size_t i = 0; i < lines.size(); i++) {
                SDL_RenderDebugText(renderer_, x / scale, (y + static_cast<float>(i) * 11 * scale) / scale, lines[i].c_str());
            }
            SDL_SetRenderScale(renderer_, 1, 1);
        }
        return static_cast<float>(lines.size()) * 11 * scale;
    }

    // One line, cut to fit `width`.
    void line(const std::string& value, float x, float y, float scale, float width) {
        SDL_SetRenderScale(renderer_, scale, scale);
        SDL_RenderDebugText(renderer_, x / scale, y / scale, ellipsize(value, columnsFor(width, scale)).c_str());
        SDL_SetRenderScale(renderer_, 1, 1);
    }

    float buttonWidth(const std::string& label) const { return static_cast<float>(characters(label)) * 8 * textScale_ + 20 * unit; }

    // A filled button with a centred label; remembers where it is for taps (id < 0: the caller keeps the rectangle).
    SDL_FRect button(int id, float x, float y, float w, const std::string& label, Uint32 colour) {
        float h = 36 * unit;
        SDL_FRect rect = {x, y, w, h};
        if (id >= 0) {
            buttons_[id] = rect;
            visible_[id] = true;
        }
        fill(x, y, w, h, colour);
        float labelWidth = std::min(static_cast<float>(characters(label)) * 8 * textScale_, w - 8 * unit);
        setColour(renderer_, 0xffffff);
        line(label, x + (w - labelWidth) / 2, y + (h - 8 * textScale_) / 2, textScale_, w - 8 * unit);
        return rect;
    }

    float drawAccessCard(const Explorer& explorer, float y) {
        float inner = width_ - 2 * margin_;
        std::string message, action;
        if (explorer.access == Access::Asking) {
            message = "Waiting for the storage permission...";
        } else if (explorer.mode == Mode::AllFiles) {
            message = "Android 11 and newer show this app only its own files and the folders. To see and change every file, "
                      "turn on All files access for it.";
            action = "Allow all files access";
        } else {
            message = "Reading the phone's storage needs the \"Files and media\" permission. If you turn it on in App settings, tap Ask again.";
            action = "Ask again";
        }
        float textWidth = inner - 24 * unit;
        float textHeight = text(message, 0, 0, textScale_, textWidth, false);
        float height = textHeight + 20 * unit + (action.empty() ? 0 : 46 * unit);
        fill(margin_, y, inner, height, 0x2a2416);
        fill(margin_, y, 5 * unit, height, 0xe0a030);
        setColour(renderer_, 0xf2e8d8);
        text(message, margin_ + 14 * unit, y + 10 * unit, textScale_, textWidth);
        if (!action.empty()) {
            float x = margin_ + 14 * unit, buttonY = y + textHeight + 20 * unit;
            float w = std::min(buttonWidth(action), textWidth);
            button(AccessButton, x, buttonY, w, action, 0x3d7eff);
            float settingsWidth = buttonWidth("App settings");
            if (explorer.mode == Mode::Runtime && x + w + 8 * unit + settingsWidth < margin_ + inner) {
                button(Settings, x + w + 8 * unit, buttonY, settingsWidth, "App settings", 0x4a5568);
            }
        }
        return height + 10 * unit;
    }

    void drawPreview(const Explorer& explorer) {
        float inner = width_ - 2 * margin_;
        float y = 12.0f * unit - scroll_;  // margin_ is the side margin: it grows on wide screens
        const Entry& entry = explorer.preview;

        float x = margin_ + button(Close, margin_, y, buttonWidth("< Back"), "< Back", 0x4a5568).w + 8 * unit;
        button(Delete, x, y, buttonWidth("Delete"), "Delete", 0xb03a3a);
        y += 36 * unit + 12 * unit;

        setColour(renderer_, 0xffffff);
        float heading = std::round(textScale_ * 1.5f);
        y += text(entry.name, margin_, y, heading, inner);
        y += 6 * unit;

        std::string size = entry.sizeKnown ? humanSize(entry.size) + " (" + std::to_string(entry.size) + " bytes)" : "?";
        std::string info = size + "\nModified " + dateText(entry.modified) + "\n-" + permissionText(entry.permissions) + "\nIn " + explorer.path.string();
        setColour(renderer_, 0x8a94a6);
        y += text(info, margin_, y, smallScale_, inner);
        y += 10 * unit;

        // The contents, in a dark box.
        float pad = 8 * unit;
        float textHeight = text(explorer.previewText, 0, 0, textScale_, inner - 2 * pad, false);
        fill(margin_, y, inner, textHeight + 2 * pad, 0x0a0d12);
        setColour(renderer_, 0xd8dee8);
        text(explorer.previewText, margin_ + pad, y + pad, textScale_, inner - 2 * pad);
        y += textHeight + 2 * pad;
        contentHeight_ = y + scroll_ + 12.0f * unit;
    }

    void drawFolder(const Explorer& explorer) {
        float inner = width_ - 2 * margin_;
        float y = 12.0f * unit - scroll_;  // margin_ is the side margin: it grows on wide screens

        setColour(renderer_, 0xffffff);
        y += text("Files", margin_, y, titleScale_, inner);
        y += 4 * unit;

        // Shortcuts, flowing onto more lines when they do not fit.
        shortcutRects_.clear();
        float x = margin_;
        for (const Shortcut& shortcut : explorer.shortcuts) {
            float w = buttonWidth(shortcut.label);
            if (x > margin_ && x + w > margin_ + inner) {
                x = margin_;
                y += 36 * unit + 6 * unit;
            }
            shortcutRects_.push_back(button(-1, x, y, w, shortcut.label, shortcut.path == explorer.path ? 0x3d7eff : 0x263042));
            x += w + 6 * unit;
        }
        y += 36 * unit + 10 * unit;

        if (explorer.access != Access::Granted) y += drawAccessCard(explorer, y);

        // Where we are, and the folder's own buttons.
        setColour(renderer_, 0x7fb0ff);
        y += text(explorer.path.string(), margin_, y, textScale_, inner);
        y += 6 * unit;
        x = margin_;
        x += button(Up, x, y, buttonWidth("Up"), "Up", 0x263042).w + 6 * unit;
        x += button(NewFolder, x, y, buttonWidth("New folder"), "New folder", 0x263042).w + 6 * unit;
        std::string hidden = explorer.showHidden ? "Hidden: on" : "Hidden: off";
        button(Hidden, x, y, buttonWidth(hidden), hidden, 0x263042);
        y += 36 * unit + 8 * unit;

        std::string summary;
        if (explorer.openError) {
            summary = "Cannot open this folder: " + explorer.openError.message() + "." + explorer.advice(explorer.openError);
            setColour(renderer_, 0xff7a7a);
        } else {
            summary = std::to_string(explorer.folders) + (explorer.folders == 1 ? " folder, " : " folders, ") +
                      std::to_string(explorer.files) + (explorer.files == 1 ? " file" : " files");
            setColour(renderer_, 0x8a94a6);
        }
        y += text(summary, margin_, y, smallScale_, inner);
        if (!explorer.status.empty()) {
            setColour(renderer_, explorer.statusError ? 0xff7a7a : 0x8fe0a8);
            y += text(explorer.status, margin_, y, smallScale_, inner);
        }
        y += 6 * unit;

        // The rows. Only the visible ones are drawn: a camera folder can hold thousands of files.
        listTop_ = y + scroll_;
        for (size_t i = 0; i < explorer.entries.size(); i++, y += rowHeight) {
            if (y + rowHeight < 0 || y > height_) continue;
            const Entry& entry = explorer.entries[i];
            if (i % 2 == 1) fill(margin_, y, inner, rowHeight, 0x141a24);
            float icon = 26 * unit, iconX = margin_ + 8 * unit, iconY = y + (rowHeight - icon) / 2;
            if (entry.folder) {
                fill(iconX, iconY, icon * 0.45f, icon * 0.2f, 0xd9a43a);  // the tab
                fill(iconX, iconY + icon * 0.15f, icon, icon * 0.75f, 0xf0bf4c);
            } else {
                fill(iconX + icon * 0.15f, iconY, icon * 0.7f, icon, fileColour(entry.name));
            }
            float textX = iconX + icon + 12 * unit, textWidth = margin_ + inner - textX - 8 * unit;
            float nameY = y + rowHeight / 2 - 9 * textScale_;
            setColour(renderer_, 0xe8ecf2);
            line(entry.name, textX, nameY, textScale_, textWidth);
            std::string detail = (entry.folder ? "Folder" : entry.sizeKnown ? humanSize(entry.size) : "?") + "  " + dateText(entry.modified);
            setColour(renderer_, 0x8a94a6);
            line(detail, textX, nameY + 11 * textScale_, smallScale_, textWidth);
        }
        if (explorer.entries.empty() && !explorer.openError) {
            setColour(renderer_, 0x8a94a6);
            y += text("This folder is empty.", margin_, y, textScale_, inner);
        }
        contentHeight_ = y + scroll_ + 12.0f * unit;
    }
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

    Screen screen(renderer);
    int width = 0, height = 0;
    SDL_GetRenderOutputSize(renderer, &width, &height);
    screen.layout(width, height, SDL_GetWindowDisplayScale(window));

    Explorer explorer;
    fs::path root = storageRoot();
    explorer.addShortcut("Storage", root);
    for (const char* folder : {"Download", "Documents", "DCIM"}) explorer.addShortcut(folder, root / folder);
#ifdef __ANDROID__
    if (const char* own = SDL_GetAndroidInternalStoragePath()) explorer.addShortcut("App files", own);  // private: /data/user/0/<package>/files
#endif
    explorer.findAccess();
    explorer.goTo(root, false);

    auto tap = [&](SDL_FPoint point) {
        if (explorer.previewing) {
            if (screen.hit(Close, point)) explorer.previewing = false;
            else if (screen.hit(Delete, point)) explorer.deletePreviewed(window);
            if (!explorer.previewing) screen.scrollToTop();
            return;
        }
        if (screen.hit(Up, point)) explorer.goUp();
        else if (screen.hit(NewFolder, point)) explorer.makeFolder();
        else if (screen.hit(Hidden, point)) {
            explorer.showHidden = !explorer.showHidden;
            explorer.reload();
            return;
        } else if (screen.hit(AccessButton, point)) {
            explorer.requestAccess();
            return;
        } else if (screen.hit(Settings, point)) {
            openAppSettings();
            return;
        } else if (int shortcut = screen.shortcutAt(point); shortcut >= 0) {
            explorer.goTo(explorer.shortcuts[static_cast<size_t>(shortcut)].path);
        } else if (int row = screen.rowAt(point, explorer.entries.size()); row >= 0) {
            Entry entry = explorer.entries[static_cast<size_t>(row)];  // a copy: goTo() reloads the list
            if (entry.folder) explorer.goTo(explorer.path / entry.name);
            else explorer.openPreview(entry);
        } else {
            return;
        }
        screen.scrollToTop();
    };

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
                    SDL_GetRenderOutputSize(renderer, &width, &height);
                    screen.layout(width, height, SDL_GetWindowDisplayScale(window));
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) {
                        if (explorer.goBack()) screen.scrollToTop();
                        else running = false;
                    } else if (event.key.key == SDLK_DOWN) {
                        screen.scrollBy(screen.rowHeight);
                    } else if (event.key.key == SDLK_UP) {
                        screen.scrollBy(-screen.rowHeight);
                    }
                    break;
                case SDL_EVENT_FINGER_DOWN:
                    dragging = true;
                    dragY = event.tfinger.y * static_cast<float>(height);
                    dragDistance = 0;
                    break;
                case SDL_EVENT_FINGER_MOTION:
                    if (dragging) {
                        float y = event.tfinger.y * static_cast<float>(height);
                        screen.scrollBy(dragY - y);
                        dragDistance += std::abs(dragY - y);
                        dragY = y;
                    }
                    break;
                case SDL_EVENT_FINGER_UP:
                    dragging = false;
                    if (dragDistance < 12 * screen.unit) tap({event.tfinger.x * static_cast<float>(width), event.tfinger.y * static_cast<float>(height)});
                    break;
                case SDL_EVENT_DID_ENTER_FOREGROUND:
                    // Back from the settings: All files access may be on now.
                    if (explorer.mode == Mode::AllFiles) explorer.access = hasAllFilesAccess() ? Access::Granted : Access::Denied;
                    explorer.reload();
                    break;
                default:
                    break;
            }
        }
        explorer.checkAnswer();
        screen.draw(explorer);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
