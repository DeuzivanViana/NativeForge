// Android APIs from a raylib program.
//
// raylib draws the screen; the rest comes from Android itself, in the two ways native code
// can reach it:
//
//  * NDK C APIs, called directly: sensors (<android/sensor.h>), the configuration with the
//    language, dark mode and screen density (<android/configuration.h>) and the log
//    (<android/log.h>).
//  * Java APIs through JNI (<jni.h>): android.os.Build for the device name, the sticky
//    battery broadcast, Display.getRotation(), and Intents that open a web page or share
//    text with another app. Anything the Android SDK can do is reachable this way.
//
// Tilt the phone to roll the ball, tap the buttons at the bottom.
#include "raylib.h"

#include <android/configuration.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_activity.h>
#include <android/sensor.h>
#include <jni.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

// raylib keeps the activity in its Android glue's struct android_app. Only the start of that
// struct is used here; it has the layout of the NDK's android_native_app_glue.h.
struct android_app {
    void* userData;
    void (*onAppCmd)(android_app* app, int32_t cmd);
    int32_t (*onInputEvent)(android_app* app, AInputEvent* event);
    ANativeActivity* activity;
    AConfiguration* config;  // kept up to date by the glue when the configuration changes
    void* savedState;
    size_t savedStateSize;
    ALooper* looper;         // the event loop raylib polls every frame
};
extern "C" android_app* GetAndroidApp(void);

static const char* TAG = "@PROJECT_NAME@";

// ---------------------------------------------------------------- JNI helpers

// The program's thread is not a Java thread: it is attached to the Java VM on first use and
// detached before main() returns.
static JNIEnv* jni() {
    JavaVM* vm = GetAndroidApp()->activity->vm;
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_EDETACHED) vm->AttachCurrentThread(&env, nullptr);
    return env;
}

// Java objects created by a native thread stay alive until it detaches, unless they are
// created inside a local frame like this one.
struct LocalFrame {
    JNIEnv* env;
    explicit LocalFrame(JNIEnv* e) : env(e) { env->PushLocalFrame(32); }
    ~LocalFrame() { env->PopLocalFrame(nullptr); }
};

// A Java exception must be cleared before the next JNI call. Returns true if there was one.
static bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionDescribe();  // prints it to the Android log
    env->ExceptionClear();
    return true;
}

static std::string toString(JNIEnv* env, jobject value) {
    if (value == nullptr) return "";
    const char* chars = env->GetStringUTFChars(static_cast<jstring>(value), nullptr);
    std::string text = chars ? chars : "";
    env->ReleaseStringUTFChars(static_cast<jstring>(value), chars);
    return text;
}

static std::string staticString(JNIEnv* env, const char* className, const char* field) {
    jclass type = env->FindClass(className);
    jfieldID id = env->GetStaticFieldID(type, field, "Ljava/lang/String;");
    return toString(env, env->GetStaticObjectField(type, id));
}

// android.os.Build: "Google Pixel 8 · Android 15 (API 35)".
static std::string deviceName() {
    JNIEnv* env = jni();
    LocalFrame frame(env);
    std::string maker = staticString(env, "android/os/Build", "MANUFACTURER");
    std::string model = staticString(env, "android/os/Build", "MODEL");
    std::string release = staticString(env, "android/os/Build$VERSION", "RELEASE");
    jclass version = env->FindClass("android/os/Build$VERSION");
    int sdk = env->GetStaticIntField(version, env->GetStaticFieldID(version, "SDK_INT", "I"));
    if (failed(env)) return "?";
    if (!maker.empty()) maker[0] = static_cast<char>(toupper(maker[0]));
    return maker + " " + model + " - Android " + release + " (API " + std::to_string(sdk) + ")";
}

struct Battery {
    int percent = -1;
    float celsius = 0;
    bool charging = false;
};

// The last ACTION_BATTERY_CHANGED broadcast, read with registerReceiver(null, filter).
static Battery readBattery() {
    Battery battery;
    JNIEnv* env = jni();
    LocalFrame frame(env);
    jobject activity = GetAndroidApp()->activity->clazz;
    jclass filterClass = env->FindClass("android/content/IntentFilter");
    jobject filter = env->NewObject(filterClass, env->GetMethodID(filterClass, "<init>", "(Ljava/lang/String;)V"),
                                    env->NewStringUTF("android.intent.action.BATTERY_CHANGED"));
    jmethodID registerReceiver = env->GetMethodID(env->GetObjectClass(activity), "registerReceiver",
        "(Landroid/content/BroadcastReceiver;Landroid/content/IntentFilter;)Landroid/content/Intent;");
    jobject intent = env->CallObjectMethod(activity, registerReceiver, nullptr, filter);
    if (failed(env) || intent == nullptr) return battery;
    jmethodID getInt = env->GetMethodID(env->GetObjectClass(intent), "getIntExtra", "(Ljava/lang/String;I)I");
    auto extra = [&](const char* name, int fallback) { return env->CallIntMethod(intent, getInt, env->NewStringUTF(name), fallback); };
    int level = extra("level", -1), scale = extra("scale", 100);
    battery.percent = level >= 0 && scale > 0 ? level * 100 / scale : -1;
    battery.celsius = extra("temperature", 0) / 10.0f;
    battery.charging = extra("plugged", 0) != 0;
    failed(env);
    return battery;
}

// 0, 1, 2 or 3 quarter turns from the phone's natural orientation (Display.getRotation()).
static int screenRotation() {
    JNIEnv* env = jni();
    LocalFrame frame(env);
    jobject activity = GetAndroidApp()->activity->clazz;
    jobject manager = env->CallObjectMethod(activity, env->GetMethodID(env->GetObjectClass(activity), "getWindowManager", "()Landroid/view/WindowManager;"));
    if (failed(env) || manager == nullptr) return 0;
    jobject display = env->CallObjectMethod(manager, env->GetMethodID(env->GetObjectClass(manager), "getDefaultDisplay", "()Landroid/view/Display;"));
    if (failed(env) || display == nullptr) return 0;
    int rotation = env->CallIntMethod(display, env->GetMethodID(env->GetObjectClass(display), "getRotation", "()I"));
    return failed(env) ? 0 : rotation;
}

// Starts another app with an Intent, like startActivity() in Java. False if none can handle it.
static bool startActivity(JNIEnv* env, jobject intent) {
    jobject activity = GetAndroidApp()->activity->clazz;
    env->CallVoidMethod(activity, env->GetMethodID(env->GetObjectClass(activity), "startActivity", "(Landroid/content/Intent;)V"), intent);
    return !failed(env);
}

static bool openWebPage(const char* url) {
    JNIEnv* env = jni();
    LocalFrame frame(env);
    jclass uriClass = env->FindClass("android/net/Uri");
    jobject uri = env->CallStaticObjectMethod(uriClass, env->GetStaticMethodID(uriClass, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"), env->NewStringUTF(url));
    jclass intentClass = env->FindClass("android/content/Intent");
    jobject intent = env->NewObject(intentClass, env->GetMethodID(intentClass, "<init>", "(Ljava/lang/String;Landroid/net/Uri;)V"),
                                    env->NewStringUTF("android.intent.action.VIEW"), uri);
    return !failed(env) && startActivity(env, intent);
}

static bool shareText(const std::string& text) {
    JNIEnv* env = jni();
    LocalFrame frame(env);
    jclass intentClass = env->FindClass("android/content/Intent");
    jobject intent = env->NewObject(intentClass, env->GetMethodID(intentClass, "<init>", "(Ljava/lang/String;)V"),
                                    env->NewStringUTF("android.intent.action.SEND"));
    env->CallObjectMethod(intent, env->GetMethodID(intentClass, "setType", "(Ljava/lang/String;)Landroid/content/Intent;"), env->NewStringUTF("text/plain"));
    env->CallObjectMethod(intent, env->GetMethodID(intentClass, "putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;"),
                          env->NewStringUTF("android.intent.extra.kText"), env->NewStringUTF(text.c_str()));
    jobject chooser = env->CallStaticObjectMethod(intentClass,
        env->GetStaticMethodID(intentClass, "createChooser", "(Landroid/content/Intent;Ljava/lang/CharSequence;)Landroid/content/Intent;"),
        intent, env->NewStringUTF("Share with"));
    return !failed(env) && startActivity(env, chooser);
}

// ---------------------------------------------------------------- NDK: configuration

static std::string describeConfiguration(AConfiguration* config) {
    char language[3] = {0}, country[3] = {0};
    AConfiguration_getLanguage(config, language);
    AConfiguration_getCountry(config, country);
    std::string text = std::string(language) + (country[0] ? std::string("-") + country : "");
    text += AConfiguration_getUiModeNight(config) == ACONFIGURATION_UI_MODE_NIGHT_YES ? " - dark mode" : " - light mode";
    text += " - " + std::to_string(AConfiguration_getDensity(config)) + " dpi";
    text += " - " + std::to_string(AConfiguration_getScreenWidthDp(config)) + "x" + std::to_string(AConfiguration_getScreenHeightDp(config)) + " dp";
    return text;
}

// ---------------------------------------------------------------- NDK: sensors

struct Sensors {
    ASensorManager* manager = nullptr;
    ASensorEventQueue* queue = nullptr;
    const ASensor* accelerometer = nullptr;
    const ASensor* light = nullptr;
    bool enabled = false;
    float accel[3] = {0, 0, 9.81f};
    float lux = -1;
    int readings = 0;
};

// Called by the looper while raylib polls its events each frame.
static int onSensorEvents(int, int, void* data) {
    auto* sensors = static_cast<Sensors*>(data);
    ASensorEvent event;
    while (ASensorEventQueue_getEvents(sensors->queue, &event, 1) > 0) {
        sensors->readings++;
        if (event.type == ASENSOR_TYPE_ACCELEROMETER) std::copy(event.acceleration.v, event.acceleration.v + 3, sensors->accel);
        else if (event.type == ASENSOR_TYPE_LIGHT) sensors->lux = event.light;
    }
    return 1;  // keep receiving
}

static void openSensors(Sensors& sensors) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    sensors.manager = ASensorManager_getInstance();  // ASensorManager_getInstanceForPackage() from API 26
#pragma clang diagnostic pop
    if (sensors.manager == nullptr) return;
    sensors.accelerometer = ASensorManager_getDefaultSensor(sensors.manager, ASENSOR_TYPE_ACCELEROMETER);
    sensors.light = ASensorManager_getDefaultSensor(sensors.manager, ASENSOR_TYPE_LIGHT);
    sensors.queue = ASensorManager_createEventQueue(sensors.manager, GetAndroidApp()->looper, ALOOPER_POLL_CALLBACK, onSensorEvents, &sensors);
}

// Sensors only run while the app is in front, to save battery.
static void enableSensors(Sensors& sensors, bool enable) {
    if (sensors.queue == nullptr || sensors.enabled == enable) return;
    for (const ASensor* sensor : {sensors.accelerometer, sensors.light}) {
        if (sensor == nullptr) continue;
        if (enable) {
            ASensorEventQueue_enableSensor(sensors.queue, sensor);
            ASensorEventQueue_setEventRate(sensors.queue, sensor, 1000000 / 60);  // microseconds
        } else {
            ASensorEventQueue_disableSensor(sensors.queue, sensor);
        }
    }
    sensors.enabled = enable;
}

// ---------------------------------------------------------------- drawing

static const Color kBackground{24, 26, 33, 255};
static const Color kCard{33, 37, 46, 255};
static const Color kBorder{52, 58, 70, 255};
static const Color kText{215, 218, 224, 255};
static const Color kMuted{139, 146, 158, 255};
static const Color kAccent{97, 175, 239, 255};
static const Color kGreen{152, 195, 121, 255};
static const Color kYellow{229, 192, 123, 255};

struct Ui {
    float unit;  // 1/360 of the screen's short side, which counts as at most 480 dp on a tablet

    int size(float points) const { return std::max(10, static_cast<int>(points * unit)); }

    // Draws text cut to maxWidth, so long device names never leave their card.
    void text(std::string value, float x, float y, float points, Color color, float maxWidth) const {
        const int fontSize = size(points);
        while (value.size() > 3 && MeasureText(value.c_str(), fontSize) > maxWidth) value = value.substr(0, value.size() - 4) + "...";
        DrawText(value.c_str(), static_cast<int>(x), static_cast<int>(y), fontSize, color);
    }

    // A card with a title; returns the area for its content.
    Rectangle card(Rectangle box, const char* title, const char* api) const {
        DrawRectangleRounded(box, 0.12f, 8, kCard);
        DrawRectangleRoundedLinesEx(box, 0.12f, 8, std::max(1.0f, unit), kBorder);
        const float pad = 10 * unit;
        DrawText(title, static_cast<int>(box.x + pad), static_cast<int>(box.y + pad), size(15), kText);
        text(api, box.x + pad + MeasureText(title, size(15)) + 8 * unit, box.y + pad + 3 * unit, 10, kMuted, box.width - 2 * pad - MeasureText(title, size(15)) - 8 * unit);
        return {box.x + pad, box.y + pad + 24 * unit, box.width - 2 * pad, box.height - 2 * pad - 24 * unit};
    }

    bool button(Rectangle box, const char* label, Color color) const {
        const bool pressed = IsMouseButtonDown(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), box);
        DrawRectangleRounded(box, 0.3f, 8, pressed ? ColorBrightness(color, -0.3f) : color);
        const int fontSize = size(14);
        DrawText(label, static_cast<int>(box.x + (box.width - MeasureText(label, fontSize)) / 2),
                 static_cast<int>(box.y + (box.height - fontSize) / 2), fontSize, kBackground);
        return IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(GetMousePosition(), box);
    }
};

int main() {
    InitWindow(0, 0, "@PROJECT_NAME@");  // 0 x 0: the whole screen
    SetTargetFPS(60);

    android_app* app = GetAndroidApp();
    const std::string device = deviceName();
    Battery battery = readBattery();
    double batteryTime = GetTime();
    Sensors sensors;
    openSensors(sensors);
    __android_log_print(ANDROID_LOG_INFO, TAG, "Started on %s", device.c_str());

    Vector2 ball{0.5f, 0.5f};  // position in the tilt box, 0..1
    Vector2 velocity{0, 0};
    int rotation = screenRotation();
    int lastWidth = GetScreenWidth(), lastHeight = GetScreenHeight();
    int logCount = 0;
    std::string status = "Tap a button: each one calls Android.";

    while (!WindowShouldClose()) {
        enableSensors(sensors, IsWindowFocused());
        if (GetScreenWidth() != lastWidth || GetScreenHeight() != lastHeight) {
            lastWidth = GetScreenWidth();
            lastHeight = GetScreenHeight();
            rotation = screenRotation();  // the sensor axes stay fixed to the phone, the screen turns
        }
        if (GetTime() - batteryTime > 10) {
            battery = readBattery();
            batteryTime = GetTime();
        }

        // The accelerometer measures the push that holds the phone up, so the ball rolls
        // against it: towards the side that is tilted down.
        const float ax = sensors.accel[0], ay = sensors.accel[1];
        Vector2 push{-ax, ay};
        if (rotation == 1) push = {ay, ax};
        else if (rotation == 2) push = {ax, -ay};
        else if (rotation == 3) push = {-ay, -ax};
        const float dt = GetFrameTime();
        velocity.x = (velocity.x + push.x * 0.12f * dt) * 0.98f;
        velocity.y = (velocity.y + push.y * 0.12f * dt) * 0.98f;
        ball.x += velocity.x * dt * 3;
        ball.y += velocity.y * dt * 3;
        if (ball.x < 0 || ball.x > 1) { ball.x = std::clamp(ball.x, 0.0f, 1.0f); velocity.x *= -0.5f; }
        if (ball.y < 0 || ball.y > 1) { ball.y = std::clamp(ball.y, 0.0f, 1.0f); velocity.y *= -0.5f; }

        const float width = static_cast<float>(GetScreenWidth()), height = static_cast<float>(GetScreenHeight());
        const Ui ui{std::min({width, height, 480 * std::max(1.0f, GetWindowScaleDPI().x)}) / 360.0f};
        const float u = ui.unit, margin = 12 * u, gap = 10 * u;
        const bool wide = width > height * 1.2f;

        BeginDrawing();
        ClearBackground(kBackground);
        ui.text("Android APIs from C++", margin, margin, 22, kText, width - 2 * margin);
        ui.text("raylib draws; the NDK and JNI talk to Android", margin, margin + 28 * u, 12, kMuted, width - 2 * margin);

        // Two columns side by side in landscape, one under the other upright.
        const float top = margin + 52 * u, buttonsHeight = 44 * u;
        const float columnWidth = wide ? (width - 2 * margin - gap) / 2 : width - 2 * margin;
        const float infoHeight = 64 * u;
        float y = top;
        auto info = [&](const char* title, const char* api, const std::string& line1, const std::string& line2, Color color) {
            Rectangle area = ui.card({margin, y, columnWidth, infoHeight}, title, api);
            ui.text(line1, area.x, area.y, 13, color, area.width);
            if (!line2.empty()) ui.text(line2, area.x + MeasureText(line1.c_str(), ui.size(13)) + 8 * u, area.y, 13, kMuted, area.width);
            y += infoHeight + gap;
        };
        info("Device", "JNI: android.os.Build", device, "", kText);
        info("Battery", "JNI: BATTERY_CHANGED",
             battery.percent < 0 ? std::string("not available") : std::to_string(battery.percent) + "%",
             battery.percent < 0 ? "" : (battery.charging ? "charging - " : "on battery - ") + std::to_string(static_cast<int>(std::lround(battery.celsius))) + " C",
             battery.percent > 20 || battery.charging ? kGreen : kYellow);
        info("Configuration", "NDK: AConfiguration", describeConfiguration(app->config), "", kText);

        // The tilt box fills the rest of its column, above the buttons.
        const float boxX = wide ? margin + columnWidth + gap : margin;
        const float boxTop = wide ? top : y;
        const float boxBottom = height - margin - buttonsHeight - gap - 24 * u;
        Rectangle sensorArea = ui.card({boxX, boxTop, columnWidth, std::max(boxBottom - boxTop, 120 * u)}, "Sensors", "NDK: ASensorManager");
        std::string lux = sensors.lux < 0 ? "no light sensor" : "light " + std::to_string(static_cast<int>(sensors.lux)) + " lx";
        ui.text(sensors.accelerometer ? TextFormat("tilt %5.1f %5.1f %5.1f m/s2 - %s", ax, ay, sensors.accel[2], lux.c_str()) : "no accelerometer",
                sensorArea.x, sensorArea.y, 12, kMuted, sensorArea.width);
        Rectangle tilt{sensorArea.x, sensorArea.y + 20 * u, sensorArea.width, sensorArea.height - 20 * u};
        DrawRectangleRoundedLinesEx(tilt, 0.08f, 8, std::max(1.0f, u), kBorder);
        const float radius = 14 * u;
        DrawCircleV({tilt.x + radius + ball.x * (tilt.width - 2 * radius), tilt.y + radius + ball.y * (tilt.height - 2 * radius)}, radius, kAccent);

        // Buttons along the bottom.
        const float buttonY = height - margin - buttonsHeight;
        const float buttonWidth = (width - 2 * margin - 2 * gap) / 3;
        if (ui.button({margin, buttonY, buttonWidth, buttonsHeight}, "Open web page", kAccent)) {
            status = openWebPage("https://developer.android.com/ndk/reference") ? "Opened with an ACTION_VIEW Intent." : "No app can open web pages.";
        }
        if (ui.button({margin + buttonWidth + gap, buttonY, buttonWidth, buttonsHeight}, "Share text", kGreen)) {
            status = shareText("Sent from a C++ program made with NativeForge on my " + device) ? "Opened the share sheet (ACTION_SEND)." : "Nothing to share with.";
        }
        if (ui.button({margin + 2 * (buttonWidth + gap), buttonY, buttonWidth, buttonsHeight}, "Write to log", kYellow)) {
            __android_log_print(ANDROID_LOG_INFO, TAG, "Button pressed %d time(s)", ++logCount);
            status = TextFormat("Logged \"%s\" message %d: see it in Program log.", TAG, logCount);
        }
        ui.text(status, margin, buttonY - 20 * u, 12, kMuted, width - 2 * margin);
        EndDrawing();
    }

    enableSensors(sensors, false);
    if (sensors.queue != nullptr) ASensorManager_destroyEventQueue(sensors.manager, sensors.queue);
    CloseWindow();
    app->activity->vm->DetachCurrentThread();
    return 0;
}
