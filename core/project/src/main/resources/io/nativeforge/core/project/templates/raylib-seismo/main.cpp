// The window, the Android lifecycle and the frame loop.
//
// raylib runs on NativeActivity. The sensors are read on their own thread (sensors.cpp); this
// file turns them off while the app is in the background by chaining raylib's handler of the
// activity's commands (APP_CMD_PAUSE / APP_CMD_RESUME), finds a folder for recordings and
// shares a CSV through NativeForge's FileOpener.
#include "seismo.h"

#include <sys/stat.h>

#include <cstdint>
#include <string>

#ifdef __ANDROID__
#include <android/native_activity.h>
#include <jni.h>

// raylib keeps the activity in its Android glue's struct android_app; only the start of that
// struct is needed here (the layout of the NDK's android_native_app_glue.h).
struct android_app {
    void* userData;
    void (*onAppCmd)(android_app* app, int32_t cmd);
    int32_t (*onInputEvent)(android_app* app, void* event);
    ANativeActivity* activity;
};
extern "C" android_app* GetAndroidApp(void);
#endif

namespace seismo {

namespace {
SensorHub* activeHub = nullptr;  // for the lifecycle callback

#ifdef __ANDROID__
// Values of the native app glue's APP_CMD_* enum.
constexpr int32_t kCommandResume = 11;
constexpr int32_t kCommandPause = 13;

void (*raylibOnAppCmd)(android_app*, int32_t) = nullptr;

// Runs on the main thread, inside raylib's event polling.
void onAppCmd(android_app* app, int32_t cmd) {
    if (raylibOnAppCmd != nullptr) raylibOnAppCmd(app, cmd);
    if (activeHub == nullptr) return;
    if (cmd == kCommandPause) activeHub->pause(true);
    else if (cmd == kCommandResume) activeHub->pause(false);
}

JNIEnv* jni() {
    JavaVM* vm = GetAndroidApp()->activity->vm;
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_EDETACHED) vm->AttachCurrentThread(&env, nullptr);
    return env;
}

bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();  // into the log
    env->ExceptionClear();
    return true;
}
#endif
}  // namespace

std::string appDataFolder() {
#ifdef __ANDROID__
    // The app's folder on shared storage (Android/data/<package>/files): no permission needed,
    // and reachable from a computer over USB. The private folder if there is none.
    const ANativeActivity* activity = GetAndroidApp()->activity;
    std::string folder = activity->externalDataPath != nullptr ? activity->externalDataPath : activity->internalDataPath;
#else
    std::string folder = ".";
#endif
    mkdir(folder.c_str(), 0700);
    return folder;
}

bool shareFile(const std::string& path) {
#ifdef __ANDROID__
    // FileOpener lives in NativeForge's runner and in exported apps. FindClass() on a native
    // thread sees only system classes, so it is loaded through the activity's class loader.
    JNIEnv* env = jni();
    if (env == nullptr || env->PushLocalFrame(16) != 0) return false;
    jobject activity = GetAndroidApp()->activity->clazz;
    jclass classClass = env->FindClass("java/lang/Class");
    jobject loader = env->CallObjectMethod(env->GetObjectClass(activity), env->GetMethodID(classClass, "getClassLoader", "()Ljava/lang/ClassLoader;"));
    jclass opener = nullptr;
    if (!failed(env) && loader != nullptr) {
        jmethodID loadClass = env->GetMethodID(env->GetObjectClass(loader), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
        opener = static_cast<jclass>(env->CallObjectMethod(loader, loadClass, env->NewStringUTF("io.nativeforge.feature.runner.FileOpener")));
        if (failed(env)) opener = nullptr;
    }
    bool shown = false;
    if (opener != nullptr) {
        jmethodID share = env->GetStaticMethodID(opener, "share", "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)I");
        if (!failed(env) && share != nullptr) {
            const jint result = env->CallStaticIntMethod(opener, share, activity, env->NewStringUTF(path.c_str()), env->NewStringUTF("text/csv"),
                                                         env->NewStringUTF("Share recording"));
            shown = !failed(env) && result == 0;
        }
    }
    env->PopLocalFrame(nullptr);
    return shown;
#else
    (void)path;
    return false;
#endif
}

}  // namespace seismo

int main() {
    using namespace seismo;
    InitWindow(0, 0, "@PROJECT_NAME@");  // 0 x 0: the whole screen
    SetTargetFPS(60);
    SetExitKey(KEY_NULL);                 // Escape and Back are handled below
#ifdef __ANDROID__
    android_app* glue = GetAndroidApp();
    raylibOnAppCmd = glue->onAppCmd;
    glue->onAppCmd = onAppCmd;
#endif
    uiInit();
    {
        App app;
        activeHub = &app.hub;
        app.dataFolder = appDataFolder();
        // Defaults: the accelerometer on the scope, gravity (or raw acceleration) for the level.
        const int accelerometer = app.hub.findDefault(1);
        const int gravity = app.hub.findDefault(9);
        app.levelSensor = app.compassGravity = gravity >= 0 ? gravity : accelerometer;
        app.compassMagnet = app.hub.findDefault(2);
        int first = accelerometer;
        for (const SensorInfo& s : app.hub.list())
            if (first < 0 && s.streamable() && s.reporting == Reporting::Continuous) first = s.index;
        selectScopeSensor(app, first);
        app.tab = first >= 0 ? Tab::Scope : Tab::Sensors;
        applyWanted(app);

        double lastBack = -10;
        bool running = true;
        while (running && !WindowShouldClose()) {
            uiLayout();
            uiInput();
            absorb(app);
            if (IsKeyPressed(KEY_BACK) || IsKeyPressed(KEY_ESCAPE)) {
                // Back walks towards the Sensors list, then leaves on a second press.
                if (app.tab == Tab::Sensors) {
                    if (GetTime() - lastBack < 2) running = false;
                    lastBack = GetTime();
                    if (running) showToast(app, "Press Back again to leave");
                } else {
                    app.tab = app.tab == Tab::Scope ? Tab::Sensors : Tab::Scope;
                    applyWanted(app);
                }
            }
            BeginDrawing();
            drawApp(app);
            EndDrawing();
        }
        app.hub.stopRecording();
        activeHub = nullptr;
    }  // the hub's thread stops here
    uiQuit();
    CloseWindow();
    return 0;
}
