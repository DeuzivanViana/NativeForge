// Folders and the storage permission. Android answers through JNI and SDL; on a computer the
// home folder stands in for shared storage and no permission is needed.
#include <SDL3/SDL.h>
#include <dirent.h>
#include <sys/stat.h>

#include <atomic>
#include <memory>

#include "strata.h"

#ifdef __ANDROID__
#include <jni.h>
#endif

namespace strata::platform {

namespace {

bool isFolder(const std::string& path) {
    struct stat info {};
    return !path.empty() && ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

void addPlace(std::vector<Place>& out, std::string label, const std::string& path) {
    if (isFolder(path)) out.push_back({std::move(label), path});
}

Access state = Access::Granted;

}  // namespace

#ifdef __ANDROID__

namespace {

JNIEnv* jni() { return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()); }
jobject activity() { return static_cast<jobject>(SDL_GetAndroidActivity()); }

bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
}

// Local references made inside a scope are released when it ends.
struct LocalFrame {
    explicit LocalFrame(JNIEnv* env) : env(env) { env->PushLocalFrame(16); }
    ~LocalFrame() { env->PopLocalFrame(nullptr); }
    JNIEnv* env;
};

// 28 inside NativeForge (classic storage permissions), 35 in an exported app (All files access).
int targetSdk() {
    JNIEnv* env = jni();
    if (env == nullptr || activity() == nullptr) return 0;
    LocalFrame frame(env);
    jobject info = env->CallObjectMethod(activity(), env->GetMethodID(env->GetObjectClass(activity()), "getApplicationInfo",
                                                                       "()Landroid/content/pm/ApplicationInfo;"));
    if (failed(env) || info == nullptr) return 0;
    return env->GetIntField(info, env->GetFieldID(env->GetObjectClass(info), "targetSdkVersion", "I"));
}

bool usesAllFilesAccess() { return SDL_GetAndroidSDKVersion() >= 30 && targetSdk() >= 30; }

bool hasAllFilesAccess() {
    JNIEnv* env = jni();
    if (env == nullptr) return false;
    LocalFrame frame(env);
    jclass environment = env->FindClass("android/os/Environment");
    jboolean on = env->CallStaticBooleanMethod(environment, env->GetStaticMethodID(environment, "isExternalStorageManager", "()Z"));
    return !failed(env) && on;
}

// Opens a settings screen for this app, such as the All files access switch.
bool openSettings(const char* action) {
    JNIEnv* env = jni();
    if (env == nullptr || activity() == nullptr) return false;
    LocalFrame frame(env);
    jclass activityClass = env->GetObjectClass(activity());
    auto package = static_cast<jstring>(env->CallObjectMethod(activity(), env->GetMethodID(activityClass, "getPackageName", "()Ljava/lang/String;")));
    jclass uriClass = env->FindClass("android/net/Uri");
    jobject uri = env->CallStaticObjectMethod(uriClass, env->GetStaticMethodID(uriClass, "fromParts",
                                              "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)Landroid/net/Uri;"),
                                              env->NewStringUTF("package"), package, nullptr);
    jclass intentClass = env->FindClass("android/content/Intent");
    jobject intent = env->NewObject(intentClass, env->GetMethodID(intentClass, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V"),
                                    env->NewStringUTF(action), uri);
    if (failed(env)) return false;
    env->CallVoidMethod(activity(), env->GetMethodID(activityClass, "startActivity", "(Landroid/content/Intent;)V"), intent);
    return !failed(env);
}

std::atomic<int> answer{0};  // 0 none yet, 1 granted, 2 denied; set on SDL's thread

void SDLCALL onPermission(void*, const char*, bool granted) { answer.store(granted ? 1 : 2); }

void askClassic() {
    answer.store(0);
    state = Access::Asking;
    // READ and WRITE are one group: granting WRITE grants both with a single dialog.
    if (!SDL_RequestAndroidPermission("android.permission.WRITE_EXTERNAL_STORAGE", onPermission, nullptr)) state = Access::Denied;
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
    if (failed(env) || path == nullptr) return "/sdcard";
    const char* utf = env->GetStringUTFChars(path, nullptr);
    std::string root = utf != nullptr ? utf : "/sdcard";
    if (utf != nullptr) env->ReleaseStringUTFChars(path, utf);
    return root;
}

std::string privateFolder() {
    const char* internal = SDL_GetAndroidInternalStoragePath();
    return internal != nullptr ? internal : "/data/local/tmp";
}

void beginStorageAccess() {
    if (usesAllFilesAccess()) state = hasAllFilesAccess() ? Access::Granted : Access::Denied;
    else askClassic();
}

Access storageAccess() {
    int got = answer.load();
    if (state == Access::Asking && got != 0) state = got == 1 ? Access::Granted : Access::Denied;
    return state;
}

void requestStorageAccess() {
    if (!usesAllFilesAccess()) {
        askClassic();
    } else if (!openSettings("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION")) {
        openSettings("android.settings.APPLICATION_DETAILS_SETTINGS");
    }
}

void refreshStorageAccess() {
    if (usesAllFilesAccess()) state = hasAllFilesAccess() ? Access::Granted : Access::Denied;
}

#else  // a computer

std::string storageRoot() {
    const char* home = SDL_GetUserFolder(SDL_FOLDER_HOME);
    std::string root = home != nullptr ? home : "/";
    if (root.size() > 1 && root.back() == '/') root.pop_back();
    return root;
}

std::string privateFolder() {
    std::unique_ptr<char, decltype(&SDL_free)> pref(SDL_GetPrefPath("NativeForge", "Strata"), SDL_free);
    std::string folder = pref ? pref.get() : "/tmp/";
    if (folder.size() > 1 && folder.back() == '/') folder.pop_back();
    return folder;
}

void beginStorageAccess() { state = Access::Granted; }
Access storageAccess() { return state; }
void requestStorageAccess() {}
void refreshStorageAccess() {}

#endif

std::string exportFolder() {
    std::string download = storageRoot() + "/Download";
    return isFolder(download) ? download : privateFolder();
}

std::vector<Place> places() {
    std::vector<Place> out;
    std::string root = storageRoot();
    addPlace(out, "Storage", root);
    addPlace(out, "Download", root + "/Download");
    addPlace(out, "Documents", root + "/Documents");
    addPlace(out, "This app", privateFolder());
#ifdef __ANDROID__
    // The app's databases/ folder, where Android apps (and SQLiteOpenHelper) keep theirs.
    std::string databases = privateFolder();
    size_t slash = databases.rfind('/');
    if (slash != std::string::npos) addPlace(out, "databases/", databases.substr(0, slash) + "/databases");
    if (const char* external = SDL_GetAndroidExternalStoragePath()) addPlace(out, "Android/data", external);
#endif
    // SD cards and USB drives: /storage/XXXX-XXXX.
    if (DIR* dir = ::opendir("/storage")) {
        while (dirent* entry = ::readdir(dir)) {
            std::string name = entry->d_name;
            if (name == "." || name == ".." || name == "emulated" || name == "self") continue;
            addPlace(out, name, "/storage/" + name);
        }
        ::closedir(dir);
    }
    return out;
}

}  // namespace strata::platform
