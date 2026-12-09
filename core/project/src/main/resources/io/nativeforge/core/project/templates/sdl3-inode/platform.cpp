// Android through JNI (storage permissions, settings, FileOpener) and the desktop fallbacks.
#include "platform.h"

#include <SDL3/SDL.h>
#include <dirent.h>
#include <sys/stat.h>

#include <atomic>
#include <memory>

#include "fileops.h"

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace inode::platform {

namespace {

bool isFolder(const std::string& path) {
    struct stat info;
    return !path.empty() && ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

void addPlace(std::vector<Place>& out, std::string label, const std::string& path) {
    if (isFolder(path)) out.push_back({std::move(label), path});
}

}  // namespace

#ifdef __ANDROID__

// ---------------------------------------------------------------- JNI helpers

namespace {

// SDL attached this thread to the Java VM. Local references live until the frame is popped.
JNIEnv* jni() { return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()); }
jobject activity() { return static_cast<jobject>(SDL_GetAndroidActivity()); }

// A Java exception must be cleared before the next JNI call. Returns true if there was one.
bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();  // to the Android log
    env->ExceptionClear();
    return true;
}

// Pops the local reference frame when leaving a scope.
class LocalFrame {
public:
    explicit LocalFrame(JNIEnv* env, int capacity = 16) : env_(env) { env_->PushLocalFrame(capacity); }
    ~LocalFrame() { env_->PopLocalFrame(nullptr); }
    LocalFrame(const LocalFrame&) = delete;
    LocalFrame& operator=(const LocalFrame&) = delete;

private:
    JNIEnv* env_;
};

std::string toString(JNIEnv* env, jstring text) {
    if (text == nullptr) return {};
    const char* utf = env->GetStringUTFChars(text, nullptr);
    std::string out = utf != nullptr ? utf : "";
    if (utf != nullptr) env->ReleaseStringUTFChars(text, utf);
    return out;
}

// The targetSdkVersion of the running app: 28 inside NativeForge, 35 in exported apps.
int targetSdk() {
    JNIEnv* env = jni();
    jobject self = activity();
    if (env == nullptr || self == nullptr) return 0;
    LocalFrame frame(env);
    jmethodID getInfo = env->GetMethodID(env->GetObjectClass(self), "getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    jobject info = env->CallObjectMethod(self, getInfo);
    if (failed(env) || info == nullptr) return 0;
    jfieldID field = env->GetFieldID(env->GetObjectClass(info), "targetSdkVersion", "I");
    return env->GetIntField(info, field);
}

// Environment.isExternalStorageManager() (Android 11+): true once "All files access" is on.
bool hasAllFilesAccess() {
    JNIEnv* env = jni();
    if (env == nullptr) return false;
    LocalFrame frame(env);
    jclass environment = env->FindClass("android/os/Environment");
    jmethodID method = env->GetStaticMethodID(environment, "isExternalStorageManager", "()Z");
    jboolean on = env->CallStaticBooleanMethod(environment, method);
    return !failed(env) && on;
}

// Starts the settings screen `action` for this app ("package:<name>"); false if the phone has none.
bool openSettings(const char* action) {
    JNIEnv* env = jni();
    jobject self = activity();
    if (env == nullptr || self == nullptr) return false;
    LocalFrame frame(env);
    jclass activityClass = env->GetObjectClass(self);
    auto package = static_cast<jstring>(env->CallObjectMethod(self, env->GetMethodID(activityClass, "getPackageName", "()Ljava/lang/String;")));
    jclass uriClass = env->FindClass("android/net/Uri");
    jmethodID fromParts = env->GetStaticMethodID(uriClass, "fromParts", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;");
    jobject uri = env->CallStaticObjectMethod(uriClass, fromParts, env->NewStringUTF("package"), package, nullptr);
    jclass intentClass = env->FindClass("android/content/Intent");
    jmethodID init = env->GetMethodID(intentClass, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V");
    jobject intent = env->NewObject(intentClass, init, env->NewStringUTF(action), uri);
    if (failed(env)) return false;
    // Throws ActivityNotFoundException when the phone lacks the screen.
    env->CallVoidMethod(self, env->GetMethodID(activityClass, "startActivity", "(Landroid/content/Intent;)V"), intent);
    return !failed(env);
}

// A class of the NativeForge host (feature/runner). FindClass() on a native thread only sees
// the system classes, so it is loaded through the activity's class loader.
jclass hostClass(JNIEnv* env, const char* name) {
    jobject self = activity();
    if (self == nullptr) return nullptr;
    jclass classClass = env->FindClass("java/lang/Class");
    jmethodID getLoader = env->GetMethodID(classClass, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = env->CallObjectMethod(env->GetObjectClass(self), getLoader);
    if (failed(env) || loader == nullptr) return nullptr;
    jmethodID loadClass = env->GetMethodID(env->GetObjectClass(loader), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    auto found = static_cast<jclass>(env->CallObjectMethod(loader, loadClass, env->NewStringUTF(name)));
    if (failed(env)) return nullptr;  // ClassNotFoundException: a NativeForge without FileOpener
    return found;
}

// FileOpener.open/share(Activity, String path, String mimeType, String chooserTitle): int
Handoff callFileOpener(const char* method, const std::string& path, const char* title) {
    JNIEnv* env = jni();
    if (env == nullptr || activity() == nullptr) return Handoff::Unavailable;
    LocalFrame frame(env);
    jclass opener = hostClass(env, "io.nativeforge.feature.runner.FileOpener");
    if (opener == nullptr) return Handoff::Unavailable;
    jmethodID call = env->GetStaticMethodID(opener, method, "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I");
    if (failed(env) || call == nullptr) return Handoff::Unavailable;
    jint result = env->CallStaticIntMethod(opener, call, activity(), env->NewStringUTF(path.c_str()), nullptr,
                                           env->NewStringUTF(title));
    if (failed(env)) return Handoff::Failed;
    switch (result) {
        case 0: return Handoff::Shown;
        case 1: return Handoff::NoApp;
        default: return Handoff::Failed;
    }
}

// The answer to SDL_RequestAndroidPermission(); the callback may run on another thread.
std::atomic<int> permissionAnswer{0};  // 0 = none yet, 1 = granted, 2 = denied

void SDLCALL onPermission(void*, const char* permission, bool granted) {
    SDL_Log("%s %s", permission, granted ? "granted" : "denied");
    permissionAnswer.store(granted ? 1 : 2);
}

}  // namespace

std::string storageRoot() {
    JNIEnv* env = jni();
    if (env == nullptr) return "/sdcard";
    LocalFrame frame(env);
    jclass environment = env->FindClass("android/os/Environment");
    jobject dir = env->CallStaticObjectMethod(environment, env->GetStaticMethodID(environment, "getExternalStorageDirectory", "()Ljava/io/File;"));
    if (failed(env) || dir == nullptr) return "/sdcard";
    auto path = static_cast<jstring>(env->CallObjectMethod(dir, env->GetMethodID(env->GetObjectClass(dir), "getAbsolutePath", "()Ljava/lang/String;")));
    if (failed(env)) return "/sdcard";
    return toString(env, path);
}

std::string scratchFolder() {
    const char* cache = SDL_GetAndroidCachePath();
    std::string folder = files::join(cache != nullptr ? cache : "/data/local/tmp", "opened");
    ::mkdir(folder.c_str(), 0700);
    return folder;
}

void StorageAccess::begin() {
    // Apps that target Android 10 or older (the NativeForge IDE targets 28) keep the classic model.
    allFiles_ = SDL_GetAndroidSDKVersion() >= 30 && targetSdk() >= 30;
    if (allFiles_) state_ = hasAllFilesAccess() ? Access::Granted : Access::Denied;
    else ask(0);
}

void StorageAccess::ask(int step) {
    state_ = Access::Asking;
    step_ = step;
    permissionAnswer.store(0);
    const char* name = step == 0 ? "android.permission.READ_EXTERNAL_STORAGE" : "android.permission.WRITE_EXTERNAL_STORAGE";
    if (!SDL_RequestAndroidPermission(name, onPermission, nullptr)) state_ = Access::Denied;
}

void StorageAccess::update() {
    int answer = permissionAnswer.load();
    if (state_ != Access::Asking || answer == 0) return;
    if (answer == 1 && step_ == 0) {
        ask(1);  // READ granted: WRITE (same group) follows without a dialog
        return;
    }
    // READ is what browsing needs; without WRITE only changes fail.
    state_ = (answer == 1 || step_ == 1) ? Access::Granted : Access::Denied;
}

void StorageAccess::request() {
    if (allFiles_) {
        if (!openSettings("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION")) openAppSettings();
    } else {
        ask(0);  // shows the dialog again, unless the user chose "Don't ask again"
    }
}

void StorageAccess::refresh() {
    if (allFiles_) state_ = hasAllFilesAccess() ? Access::Granted : Access::Denied;
}

void StorageAccess::openAppSettings() {
    openSettings("android.settings.APPLICATION_DETAILS_SETTINGS");
}

Handoff openWith(const std::string& path) { return callFileOpener("open", path, "Open with"); }
Handoff share(const std::string& path) { return callFileOpener("share", path, "Share"); }

#else  // a computer: the home folder, and the desktop's own "open" for files

std::string storageRoot() {
    const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);
    std::string root = home != nullptr ? home : "/";
    if (root.size() > 1 && root.back() == '/') root.pop_back();
    return root;
}

std::string scratchFolder() {
    std::unique_ptr<char, decltype(&SDL_free)> pref(SDL_GetPrefPath("NativeForge", "Inode"), SDL_free);
    std::string folder = files::join(pref ? pref.get() : "/tmp", "opened");
    ::mkdir(folder.c_str(), 0700);
    return folder;
}

void StorageAccess::begin() { state_ = Access::Granted; }
void StorageAccess::ask(int) {}
void StorageAccess::update() {}
void StorageAccess::request() {}
void StorageAccess::refresh() {}
void StorageAccess::openAppSettings() {}

Handoff openWith(const std::string& path) {
    return SDL_OpenURL(("file://" + path).c_str()) ? Handoff::Shown : Handoff::Failed;
}

Handoff share(const std::string&) { return Handoff::Unavailable; }

#endif

const char* StorageAccess::explanation() const {
    if (state_ == Access::Asking) return "Waiting for the storage permission...";
    if (allFiles_) return "Android shows this app only its own files until All files access is on.";
    return "Reading the phone's storage needs the Files and media permission.";
}

std::vector<Place> places() {
    std::vector<Place> out;
    std::string root = storageRoot();
    addPlace(out, "Internal storage", root);
    for (const char* folder : {"Download", "DCIM", "Pictures", "Documents", "Music", "Movies", "Android"}) {
        addPlace(out, folder, files::join(root, folder));
    }
    // SD cards and USB drives appear in /storage under their volume ID, such as 1A2B-3C4D.
    if (DIR* dir = ::opendir("/storage")) {
        while (dirent* entry = ::readdir(dir)) {
            std::string name = entry->d_name;
            if (name == "." || name == ".." || name == "emulated" || name == "self") continue;
            addPlace(out, "Volume " + name, files::join("/storage", name));
        }
        ::closedir(dir);
    }
#ifdef __ANDROID__
    if (const char* internal = SDL_GetAndroidInternalStoragePath()) addPlace(out, "App files (private)", internal);
    if (const char* external = SDL_GetAndroidExternalStoragePath()) addPlace(out, "App files (Android/data)", external);
    if (const char* cache = SDL_GetAndroidCachePath()) addPlace(out, "App cache", cache);
    addPlace(out, "/data/local/tmp", "/data/local/tmp");
    addPlace(out, "/system", "/system");
#endif
    addPlace(out, "Root  /", "/");
    return out;
}

const char* describe(Handoff result) {
    switch (result) {
        case Handoff::Shown: return "";
        case Handoff::NoApp: return "No installed app opens this kind of file";
        case Handoff::Failed: return "Android refused to hand over this file (see the log)";
        case Handoff::Unavailable: return "Not available: this NativeForge has no FileOpener yet; update NativeForge";
    }
    return "";
}

void copyToClipboard(const std::string& text) {
    SDL_SetClipboardText(text.c_str());
}

}  // namespace inode::platform
