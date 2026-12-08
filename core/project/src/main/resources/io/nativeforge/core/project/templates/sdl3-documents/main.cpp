#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#ifdef __ANDROID__
#include <jni.h>
#endif

// Save text to Documents: type a note and save it as a .txt file in the phone's shared
// Documents folder, where the Files app, a PC over USB and other apps can see it. The files
// stay there when this app is uninstalled.
//
// Saving is plain C++: std::filesystem::create_directories(), std::ofstream and
// std::filesystem::directory_iterator on an ordinary path such as
// /storage/emulated/0/Documents/@PROJECT_NAME@. The only Android-specific parts are:
//
//  - Finding the folder: Environment.getExternalStoragePublicDirectory("Documents"), called
//    through JNI (<jni.h>).
//  - The permission. On Android 11 and newer an app may create files in Documents without any
//    permission, but it cannot change files other apps made. Older phones, and programs run
//    inside NativeForge (the IDE uses Android's classic storage model), need the "Files and
//    media" permission (WRITE_EXTERNAL_STORAGE), which this program asks for with
//    SDL_RequestAndroidPermission(). Exported apps declare it already: this project turns on
//    Export > Permissions > Shared storage.

namespace fs = std::filesystem;

// Whether the program may write to shared storage.
enum class Access {
    Granted,  // allowed, or no permission needed
    Asking,   // the system dialog is up
    Denied,   // the user said no
};

struct SavedFile {
    std::string name;
    std::uintmax_t size = 0;
};

// ---------------------------------------------------------------- Android (JNI)

// The answer to SDL_RequestAndroidPermission(). The callback may run on another thread, hence atomic.
static std::atomic<int> permissionAnswer{0};  // 0 = none yet, 1 = granted, 2 = denied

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

// Environment.getExternalStoragePublicDirectory("Documents").getAbsolutePath(), e.g. /storage/emulated/0/Documents.
static std::string documentsFolder() {
    JNIEnv* env = jni();
    if (!env) return {};
    LocalFrame frame(env, 8);
    jclass environment = env->FindClass("android/os/Environment");
    jmethodID getDir = env->GetStaticMethodID(environment, "getExternalStoragePublicDirectory", "(Ljava/lang/String;)Ljava/io/File;");
    jobject dir = env->CallStaticObjectMethod(environment, getDir, env->NewStringUTF("Documents"));
    if (failed(env) || !dir) return {};
    jmethodID getPath = env->GetMethodID(env->GetObjectClass(dir), "getAbsolutePath", "()Ljava/lang/String;");
    auto path = static_cast<jstring>(env->CallObjectMethod(dir, getPath));
    return failed(env) ? std::string() : toString(env, path);
}

// Opens this app's page in the system settings, where a permission refused for good can be turned on.
static void openAppSettings() {
    JNIEnv* env = jni();
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    LocalFrame frame(env, 16);
    jclass activityClass = env->GetObjectClass(activity);
    jobject package = env->CallObjectMethod(activity, env->GetMethodID(activityClass, "getPackageName", "()Ljava/lang/String;"));
    jclass uriClass = env->FindClass("android/net/Uri");
    jmethodID fromParts = env->GetStaticMethodID(uriClass, "fromParts", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
    jobject uri = env->CallStaticObjectMethod(uriClass, fromParts, env->NewStringUTF("package"), package, nullptr);
    jclass intentClass = env->FindClass("android/content/Intent");
    jmethodID init = env->GetMethodID(intentClass, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
    jobject intent = env->NewObject(intentClass, init, env->NewStringUTF("android.settings.APPLICATION_DETAILS_SETTINGS"), uri);
    if (failed(env)) return;
    env->CallVoidMethod(activity, env->GetMethodID(activityClass, "startActivity", "(Landroid/content/Intent;)V"), intent);
    failed(env);
}

// Android 10 and older, and apps that target them (the IDE), need WRITE_EXTERNAL_STORAGE to write here.
static bool needsPermission() { return SDL_GetAndroidSDKVersion() < 30 || targetSdk() < 30; }

static Access askPermission() {
    permissionAnswer = 0;
    auto callback = [](void*, const char* permission, bool granted) {
        SDL_Log("%s %s", permission, granted ? "granted" : "denied");
        permissionAnswer = granted ? 1 : 2;
    };
    return SDL_RequestAndroidPermission("android.permission.WRITE_EXTERNAL_STORAGE", callback, nullptr) ? Access::Asking : Access::Denied;
}

#else  // not Android: use the computer's Documents folder

static std::string documentsFolder() {
    const char* path = SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);
    const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);  // when the desktop names no Documents folder
    if (!path && !home) return {};
    std::string folder = path ? path : std::string(home) + "Documents";
    if (folder.size() > 1 && folder.back() == '/') folder.pop_back();
    return folder;
}

static void openAppSettings() {}
static bool needsPermission() { return false; }
static Access askPermission() { return Access::Granted; }

#endif

// ---------------------------------------------------------------- files (standard C++)

static std::string timeText(const char* format) {
    std::time_t now = std::time(nullptr);
    char text[64];
    std::strftime(text, sizeof text, format, std::localtime(&now));
    return text;
}

class Notes {
public:
    fs::path folder;  // Documents/<project name>, where the files go
    Access access = Access::Granted;
    std::string text = "Hello from @PROJECT_NAME@!\nThis text was written with std::ofstream.";
    std::string status;  // the result of the last action
    bool statusError = false;
    std::vector<SavedFile> files;

    // Lists the .txt files in the folder, newest first (names start with the date).
    void listFiles() {
        files.clear();
        std::error_code error;
        for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            if (it->path().extension() != ".txt" || !it->is_regular_file(error)) continue;
            files.push_back({it->path().filename().string(), it->file_size(error)});
        }
        std::sort(files.begin(), files.end(), [](const SavedFile& a, const SavedFile& b) { return a.name > b.name; });
    }

    // Writes the text to a new file named after the current time: note-2026-01-31_14-05-09.txt.
    void saveNewFile() {
        if (!makeFolder()) return;
        fs::path path = folder / timeText("note-%Y-%m-%d_%H-%M-%S.txt");
        std::ofstream out(path);
        if (!out) return report(true, "Could not save " + path.string() + ": " + std::strerror(errno) + "." + advice(errno));
        out << text << '\n';
        // close() writes what is still buffered: check it too, a full disk shows up here.
        out.close();
        if (!out) return report(true, "Could not finish " + path.string() + ": " + std::strerror(errno));
        report(false, "Saved " + std::to_string(text.size() + 1) + " bytes to " + path.string());
        listFiles();
    }

    // Adds the text with a time stamp to the end of journal.txt (std::ios::app creates it the first time).
    void appendToJournal() {
        if (!makeFolder()) return;
        fs::path path = folder / "journal.txt";
        std::ofstream out(path, std::ios::app);
        if (!out) return report(true, "Could not open " + path.string() + ": " + std::strerror(errno) + "." + advice(errno));
        out << '[' << timeText("%Y-%m-%d %H:%M:%S") << "]\n" << text << "\n\n";
        out.close();
        if (!out) return report(true, "Could not finish " + path.string() + ": " + std::strerror(errno));
        std::error_code error;
        report(false, "Added to " + path.string() + " (now " + std::to_string(fs::file_size(path, error)) + " bytes)");
        listFiles();
    }

    // Reads a saved file back into the editor.
    void openFile(const std::string& name) {
        fs::path path = folder / name;
        std::ifstream in(path);
        if (!in) return report(true, "Could not open " + path.string() + ": " + std::strerror(errno) + "." + advice(errno));
        std::ostringstream contents;
        contents << in.rdbuf();
        text = contents.str();
        if (text.size() > kMaxText) text.resize(kMaxText);
        while (!text.empty() && text.back() == '\n') text.pop_back();
        report(false, "Opened " + path.string());
    }

    void type(const char* typed) {
        if (text.size() < kMaxText) text += typed;
    }

    // Removes the last character, which may take several bytes in UTF-8.
    void deleteLastCharacter() {
        while (!text.empty()) {
            bool firstByte = (static_cast<unsigned char>(text.back()) & 0xC0) != 0x80;
            text.pop_back();
            if (firstByte) break;
        }
    }

private:
    static constexpr size_t kMaxText = 4000;  // the screen shows the whole text, so keep it short

    void report(bool error, std::string message) {
        status = std::move(message);
        statusError = error;
        SDL_Log("%s", status.c_str());
    }

    // Adds advice to an error from errno: what usually causes it in shared storage.
    std::string advice(int error) const {
        if (error != EACCES && error != EPERM) return "";
        if (access != Access::Granted) return " Allow the storage permission first.";
        return " Android lets an app write its own files in Documents, not files that other apps (or an earlier install of this one) made.";
    }

    // Documents itself may not exist on a new phone: create_directories makes every missing level.
    bool makeFolder() {
        std::error_code error;
        fs::create_directories(folder, error);
        if (!error) return true;
        report(true, "Could not create " + folder.string() + ": " + error.message() + "." + advice(error.value()));
        return false;
    }
};

// ---------------------------------------------------------------- drawing

enum Button { Save, Journal, Clear, Ask, Settings, ButtonCount };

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

// Cuts text to at most `columns` characters (UTF-8 aware).
static std::string fit(const std::string& text, int columns) {
    size_t end = 0;
    for (int count = 0; end < text.size() && count < columns; count++) {
        do end++; while (end < text.size() && (text[end] & 0xC0) == 0x80);
    }
    return text.substr(0, end);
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
        margin_ = std::max(16.0f * unit, (width_ - 540.0f * unit) / 2);
        textScale_ = std::max(1.0f, std::round(unit));
        titleScale_ = std::max(2.0f, std::round(2.0f * unit));
        scrollBy(0);
    }

    void scrollBy(float pixels) { scroll_ = std::clamp(scroll_ + pixels, 0.0f, std::max(0.0f, contentHeight_ - height_)); }

    bool hit(Button button, SDL_FPoint point) const { return visible_[button] && SDL_PointInRectFloat(&point, &buttons_[button]); }
    bool inEditor(SDL_FPoint point) const { return SDL_PointInRectFloat(&point, &editor_); }

    // Index of the file row at `point`, or -1.
    int fileAt(SDL_FPoint point) const {
        for (size_t i = 0; i < fileRows_.size(); i++) {
            if (SDL_PointInRectFloat(&point, &fileRows_[i])) return static_cast<int>(i);
        }
        return -1;
    }

    void draw(const Notes& notes, bool typing) {
        float scale = textScale_, inner = width_ - 2 * margin_;
        int columns = columnsFor(inner, scale);
        float y = 16.0f * unit - scroll_;  // margin_ is the side margin: it grows on wide screens
        std::fill(std::begin(visible_), std::end(visible_), false);
        fileRows_.clear();
        setColour(renderer_, 0x10141c);
        SDL_RenderClear(renderer_);

        setColour(renderer_, 0xffffff);
        y += text("Save text to Documents", margin_, y, titleScale_, columnsFor(inner, titleScale_));
        setColour(renderer_, 0x8a94a6);
        y += text("std::ofstream into the phone's shared storage", margin_, y, scale, columns);
        y += 10 * unit;
        setColour(renderer_, 0x7fb0ff);
        y += text("Folder", margin_, y, scale, columns);
        setColour(renderer_, 0xe8ecf2);
        y += text(notes.folder.empty() ? "(no Documents folder found)" : notes.folder.string(), margin_, y, scale, columns);
        y += 12 * unit;

        // Permission card, only while access is missing.
        if (notes.access != Access::Granted) {
            std::string message = notes.access == Access::Asking
                ? "Waiting for the storage permission..."
                : "Writing to Documents needs the \"Files and media\" permission on this phone. Without it saving fails with "
                  "\"Permission denied\". If you turn it on in App settings, tap Ask again.";
            int cardColumns = columnsFor(inner - 24 * unit, scale);
            float textHeight = text(message, 0, 0, scale, cardColumns, false);
            float cardHeight = textHeight + 20 * unit + (notes.access == Access::Denied ? 50 * unit : 0);
            fill({margin_, y, inner, cardHeight}, 0x2a2416);
            fill({margin_, y, 5 * unit, cardHeight}, 0xe0a030);
            setColour(renderer_, 0xf2e8d8);
            text(message, margin_ + 14 * unit, y + 10 * unit, scale, cardColumns);
            if (notes.access == Access::Denied) {
                float buttonY = y + textHeight + 20 * unit, w = (inner - 34 * unit) / 2;
                button(Ask, margin_ + 14 * unit, buttonY, w, "Ask again", 0x3d7eff);
                button(Settings, margin_ + 24 * unit + w, buttonY, w, "App settings", 0x4a5568);
            }
            y += cardHeight + 12 * unit;
        }

        // The editor: a box with the text and, while typing, a blinking cursor.
        setColour(renderer_, 0x7fb0ff);
        y += text(typing ? "Your text (typing)" : "Your text (tap to type)", margin_, y, scale, columns);
        y += 4 * unit;
        bool cursor = typing && (SDL_GetTicks() / 500) % 2 == 0;
        std::string shown = notes.text + (cursor ? "_" : "");
        float pad = 10 * unit;
        int editorColumns = columnsFor(inner - 2 * pad, scale);
        float textHeight = text(shown, 0, 0, scale, editorColumns, false);
        editor_ = {margin_, y, inner, std::max(textHeight, 6 * 11 * scale) + 2 * pad};
        fill(editor_, typing ? 0x23304a : 0x1b2230);
        setColour(renderer_, typing ? 0x3d7eff : 0x2c3648);
        SDL_RenderRect(renderer_, &editor_);
        setColour(renderer_, 0xe8ecf2);
        text(shown, margin_ + pad, y + pad, scale, editorColumns);
        y += editor_.h + 10 * unit;

        // Actions.
        float gap = 8 * unit, w = (inner - gap) / 2;
        button(Save, margin_, y, w, "Save as new file", 0x2f9e5b);
        button(Journal, margin_ + w + gap, y, w, "Add to journal", 0x3d7eff);
        y += 40 * unit + gap;
        button(Clear, margin_, y, w, "Clear text", 0x4a5568);
        y += 40 * unit + 12 * unit;

        if (!notes.status.empty()) {
            setColour(renderer_, notes.statusError ? 0xff7a7a : 0x8fe0a8);
            y += text(notes.status, margin_, y, scale, columns);
            y += 12 * unit;
        }

        // The files already in the folder; tap one to open it.
        float headingScale = std::round(scale * 1.5f);
        setColour(renderer_, 0xffffff);
        y += text("Files in the folder", margin_, y, headingScale, columnsFor(inner, headingScale));
        y += 6 * unit;
        if (notes.files.empty()) {
            setColour(renderer_, 0x8a94a6);
            y += text("None yet. Saved files show up here and in the Files app, under Documents.", margin_, y, scale, columns);
        }
        for (const SavedFile& file : notes.files) {
            float rowHeight = 36 * unit;
            SDL_FRect row = {margin_, y, inner, rowHeight - 4 * unit};
            fileRows_.push_back(row);
            fill(row, 0x1b2230);
            std::string size = std::to_string(file.size) + " B";
            float sizeWidth = static_cast<float>(size.size()) * 8 * scale;
            float textY = y + (row.h - 8 * scale) / 2;
            setColour(renderer_, 0xe8ecf2);
            text(fit(file.name, columnsFor(inner - sizeWidth - 30 * unit, scale)), margin_ + 10 * unit, textY, scale, 200);
            setColour(renderer_, 0x8a94a6);
            text(size, margin_ + inner - 10 * unit - sizeWidth, textY, scale, 64);
            y += rowHeight;
        }
        contentHeight_ = y + scroll_ + 16.0f * unit;
        SDL_RenderPresent(renderer_);
    }

    float unit = 1;

private:
    SDL_Renderer* renderer_;
    float width_ = 0, height_ = 0, margin_ = 0, textScale_ = 1, titleScale_ = 2;
    float scroll_ = 0;         // how far the page is scrolled up, in pixels
    float contentHeight_ = 0;  // height of the whole page, for limiting the scroll
    SDL_FRect editor_{};       // where to tap to type
    SDL_FRect buttons_[ButtonCount]{};
    bool visible_[ButtonCount]{};
    std::vector<SDL_FRect> fileRows_;

    static int columnsFor(float width, float scale) { return static_cast<int>(width / (8.0f * scale)); }

    void fill(const SDL_FRect& rect, Uint32 colour) {
        setColour(renderer_, colour);
        SDL_RenderFillRect(renderer_, &rect);
    }

    // Draws wrapped text and returns the height it takes; with draw false it only measures.
    float text(const std::string& value, float x, float y, float scale, int columns, bool draw = true) {
        std::vector<std::string> lines = wrap(value, columns);
        if (draw) {
            SDL_SetRenderScale(renderer_, scale, scale);
            for (size_t i = 0; i < lines.size(); i++) {
                SDL_RenderDebugText(renderer_, x / scale, (y + static_cast<float>(i) * 11 * scale) / scale, lines[i].c_str());
            }
            SDL_SetRenderScale(renderer_, 1, 1);
        }
        return static_cast<float>(lines.size()) * 11 * scale;
    }

    // A filled button with a centred label; remembers where it is for taps.
    void button(Button id, float x, float y, float w, const std::string& label, Uint32 colour) {
        float h = 40 * unit;
        buttons_[id] = {x, y, w, h};
        visible_[id] = true;
        fill(buttons_[id], colour);
        std::string shown = fit(label, columnsFor(w - 8 * unit, textScale_));
        float labelWidth = static_cast<float>(SDL_utf8strlen(shown.c_str())) * 8 * textScale_;
        setColour(renderer_, 0xffffff);
        text(shown, x + (w - labelWidth) / 2, y + (h - 8 * textScale_) / 2, textScale_, 64);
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

    Notes notes;
    std::string documents = documentsFolder();
    if (!documents.empty()) {
        // A folder of our own inside Documents, named after the project ('/' would make a subfolder).
        std::string name = "@PROJECT_NAME@";
        std::replace(name.begin(), name.end(), '/', '_');
        notes.folder = fs::path(documents) / name;
    }
    notes.access = needsPermission() ? askPermission() : Access::Granted;
    notes.listFiles();

    bool typing = false;
    auto setTyping = [&](bool on) {
        if (on == typing) return;
        typing = on;
        if (on) SDL_StartTextInput(window);  // shows the on-screen keyboard
        else SDL_StopTextInput(window);
    };
    auto tap = [&](SDL_FPoint point) {
        if (screen.inEditor(point)) return setTyping(true);
        setTyping(false);
        if (screen.hit(Save, point)) notes.saveNewFile();
        else if (screen.hit(Journal, point)) notes.appendToJournal();
        else if (screen.hit(Clear, point)) notes.text.clear();
        else if (screen.hit(Ask, point)) notes.access = askPermission();
        else if (screen.hit(Settings, point)) openAppSettings();
        else if (int file = screen.fileAt(point); file >= 0) notes.openFile(notes.files[static_cast<size_t>(file)].name);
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
                case SDL_EVENT_TEXT_INPUT:  // typed characters, already in UTF-8
                    notes.type(event.text.text);
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (event.key.key == SDLK_AC_BACK || event.key.key == SDLK_ESCAPE) {
                        if (typing) setTyping(false);
                        else running = false;
                    } else if (typing && event.key.key == SDLK_BACKSPACE) {
                        notes.deleteLastCharacter();
                    } else if (typing && (event.key.key == SDLK_RETURN || event.key.key == SDLK_KP_ENTER)) {
                        notes.type("\n");
                    } else if (event.key.key == SDLK_DOWN) {
                        screen.scrollBy(40 * screen.unit);
                    } else if (event.key.key == SDLK_UP) {
                        screen.scrollBy(-40 * screen.unit);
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
                case SDL_EVENT_DID_ENTER_FOREGROUND:  // other apps may have changed the folder
                    notes.listFiles();
                    break;
                default:
                    break;
            }
        }

        // The permission answer arrives from another thread; act on it here.
        if (notes.access == Access::Asking && permissionAnswer != 0) {
            notes.access = permissionAnswer == 1 ? Access::Granted : Access::Denied;
            notes.listFiles();
        }
        screen.draw(notes, typing);
    }

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
