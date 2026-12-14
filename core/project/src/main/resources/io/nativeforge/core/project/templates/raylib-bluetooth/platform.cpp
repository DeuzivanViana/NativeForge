// Android through JNI: the scan itself, adapter features, GATT inspection and the clipboard.
//
// Android reports scan results to Java callbacks, which native code cannot implement, so the
// NativeForge host ships a small helper, io.nativeforge.feature.runner.BluetoothScanner (also
// inside exported apps). It queues Android's own objects (ScanResult, the ACTION_FOUND Intent);
// this file takes them on a worker thread and reads them with ordinary JNI calls, the same
// ones a Java program would make. JNI calls from the render thread are avoided: requests are
// queued for the worker, so a slow Java call never drops a frame.
//
// On a computer (or with DEMO on), demo.cpp feeds simulated advertisements instead.
#include "halo.h"

#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <functional>
#include <thread>

namespace halo::platform {

namespace {

Registry* registry = nullptr;
std::thread worker;
std::atomic<bool> quit{false};
std::atomic<bool> demoMode{false};

std::mutex lock;  // guards everything below
bool wantScan = false, wantLe = true, wantClassic = true, wantLowLatency = true;
AdapterInfo adapterInfo;
std::string report;
double inspectStarted = 0;
std::string inspectAddress;
bool inspecting = false;

void demoStep() {
    static std::vector<Observation> batch;
    batch.clear();
    demo::step(now(), batch);
    for (const Observation& o : batch) registry->add(o);
}

}  // namespace

const char* statusText(Radio radio) {
    switch (radio) {
        case Radio::Unsupported: return "This device has no Bluetooth";
        case Radio::Off: return "Bluetooth is off";
        case Radio::NoPermission: return "Permission needed to scan";
        case Radio::LocationOff: return "Location is off: Android hides scan results";
        case Radio::Ready: return "Ready";
        default: return "Demo: simulated devices";
    }
}

bool demo() { return demoMode; }

void setScan(bool running, bool le, bool classic, bool lowLatency) {
    std::lock_guard<std::mutex> guard(lock);
    wantScan = running;
    wantLe = le;
    wantClassic = classic;
    wantLowLatency = lowLatency;
}

std::string inspection() {
    std::lock_guard<std::mutex> guard(lock);
    return report;
}

#if defined(__ANDROID__)

}  // namespace halo::platform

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

namespace halo::platform {

namespace {

constexpr const char* kHelper = "io.nativeforge.feature.runner.BluetoothScanner";
std::atomic<int> radioStatus{static_cast<int>(Radio::Demo)};  // what BluetoothScanner.status() said
constexpr int kStatusReady = 4;

JavaVM* vm = nullptr;
jobject activity = nullptr;  // NativeActivity's global reference
jclass helper = nullptr;     // global reference, null when the host has no BluetoothScanner
std::deque<std::function<void(JNIEnv*)>> jobs;  // run by the worker (guarded by lock)

// A pending Java exception must be cleared before the next JNI call.
bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

// Local references made inside a frame are freed when it ends: the worker loops over JNI
// calls for hours and would otherwise fill the local reference table.
struct Frame {
    JNIEnv* env;
    explicit Frame(JNIEnv* e, int capacity = 32) : env(e) { env->PushLocalFrame(capacity); }
    ~Frame() { env->PopLocalFrame(nullptr); }
};

jmethodID method(JNIEnv* env, jobject object, const char* name, const char* signature) {
    if (object == nullptr) return nullptr;
    jclass type = env->GetObjectClass(object);
    jmethodID id = env->GetMethodID(type, name, signature);
    env->DeleteLocalRef(type);
    if (failed(env)) return nullptr;  // NoSuchMethodError on older Android versions
    return id;
}

jobject callObject(JNIEnv* env, jobject object, const char* name, const char* signature, ...) {
    jmethodID id = method(env, object, name, signature);
    if (id == nullptr) return nullptr;
    va_list args;
    va_start(args, signature);
    jobject result = env->CallObjectMethodV(object, id, args);
    va_end(args);
    return failed(env) ? nullptr : result;
}

int callInt(JNIEnv* env, jobject object, const char* name, const char* signature, int fallback, ...) {
    jmethodID id = method(env, object, name, signature);
    if (id == nullptr) return fallback;
    va_list args;
    va_start(args, fallback);
    const int result = env->CallIntMethodV(object, id, args);
    va_end(args);
    return failed(env) ? fallback : result;
}

bool callBool(JNIEnv* env, jobject object, const char* name, const char* signature, ...) {
    jmethodID id = method(env, object, name, signature);
    if (id == nullptr) return false;
    va_list args;
    va_start(args, signature);
    const bool result = env->CallBooleanMethodV(object, id, args) == JNI_TRUE;
    va_end(args);
    return !failed(env) && result;
}

std::string text(JNIEnv* env, jobject value) {
    if (value == nullptr) return "";
    const char* chars = env->GetStringUTFChars(static_cast<jstring>(value), nullptr);
    std::string result = chars ? chars : "";
    if (chars) env->ReleaseStringUTFChars(static_cast<jstring>(value), chars);
    return result;
}

// NewStringUTF() wants "modified UTF-8" and aborts on 4-byte characters (emoji in a device
// name): build the String from the bytes instead.
jstring javaString(JNIEnv* env, const std::string& value) {
    jbyteArray array = env->NewByteArray(static_cast<jsize>(value.size()));
    env->SetByteArrayRegion(array, 0, static_cast<jsize>(value.size()), reinterpret_cast<const jbyte*>(value.data()));
    jclass type = env->FindClass("java/lang/String");
    jmethodID init = env->GetMethodID(type, "<init>", "([BLjava/lang/String;)V");
    jobject text = env->NewObject(type, init, array, env->NewStringUTF("UTF-8"));
    return failed(env) ? nullptr : static_cast<jstring>(text);
}

Bytes bytes(JNIEnv* env, jobject array) {
    if (array == nullptr) return {};
    const jsize size = env->GetArrayLength(static_cast<jbyteArray>(array));
    Bytes out(static_cast<size_t>(size));
    env->GetByteArrayRegion(static_cast<jbyteArray>(array), 0, size, reinterpret_cast<jbyte*>(out.data()));
    return out;
}

// Static methods of the helper; their names and signatures are its public API.
jmethodID staticMethod(JNIEnv* env, const char* name, const char* signature) {
    if (helper == nullptr) return nullptr;
    jmethodID id = env->GetStaticMethodID(helper, name, signature);
    return failed(env) ? nullptr : id;
}

int helperStatus(JNIEnv* env) {
    static jmethodID id = staticMethod(env, "status", "(Landroid/content/Context;)I");
    if (id == nullptr) return 0;
    const int value = env->CallStaticIntMethod(helper, id, activity);
    return failed(env) ? 0 : value;
}

void helperStart(JNIEnv* env, int modes, bool lowLatency) {
    static jmethodID id = staticMethod(env, "start", "(Landroid/app/Activity;IZ)I");
    if (id == nullptr) return;
    env->CallStaticIntMethod(helper, id, activity, modes, lowLatency ? JNI_TRUE : JNI_FALSE);
    failed(env);
}

void helperStop(JNIEnv* env) {
    static jmethodID id = staticMethod(env, "stop", "(Landroid/app/Activity;)V");
    if (id == nullptr) return;
    env->CallStaticVoidMethod(helper, id, activity);
    failed(env);
}

// Finds the helper through the activity's class loader: FindClass on a native thread only sees
// the system classes.
void loadHelper(JNIEnv* env) {
    Frame frame(env);
    jobject loader = callObject(env, activity, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jstring name = env->NewStringUTF(kHelper);
    jobject type = callObject(env, loader, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;", name);
    if (type != nullptr) helper = static_cast<jclass>(env->NewGlobalRef(type));
}

// ---------------------------------------------------------------- reading scan results

struct LeMethods {
    jmethodID device, rssi, record, connectable, legacy, primaryPhy, secondaryPhy, sid, txPower, periodic, recordBytes;
    jmethodID address, name, type, bondState, addressType;
};

LeMethods leMethods(JNIEnv* env) {
    LeMethods m{};
    auto get = [env](const char* className, const char* name, const char* signature) -> jmethodID {
        jclass type = env->FindClass(className);
        if (failed(env) || type == nullptr) return nullptr;
        jmethodID id = env->GetMethodID(type, name, signature);
        env->DeleteLocalRef(type);
        return failed(env) ? nullptr : id;
    };
    m.device = get("android/bluetooth/le/ScanResult", "getDevice", "()Landroid/bluetooth/BluetoothDevice;");
    m.rssi = get("android/bluetooth/le/ScanResult", "getRssi", "()I");
    m.record = get("android/bluetooth/le/ScanResult", "getScanRecord", "()Landroid/bluetooth/le/ScanRecord;");
    m.connectable = get("android/bluetooth/le/ScanResult", "isConnectable", "()Z");
    m.legacy = get("android/bluetooth/le/ScanResult", "isLegacy", "()Z");
    m.primaryPhy = get("android/bluetooth/le/ScanResult", "getPrimaryPhy", "()I");
    m.secondaryPhy = get("android/bluetooth/le/ScanResult", "getSecondaryPhy", "()I");
    m.sid = get("android/bluetooth/le/ScanResult", "getAdvertisingSid", "()I");
    m.txPower = get("android/bluetooth/le/ScanResult", "getTxPower", "()I");
    m.periodic = get("android/bluetooth/le/ScanResult", "getPeriodicAdvertisingInterval", "()I");
    m.recordBytes = get("android/bluetooth/le/ScanRecord", "getBytes", "()[B");
    m.address = get("android/bluetooth/BluetoothDevice", "getAddress", "()Ljava/lang/String;");
    m.name = get("android/bluetooth/BluetoothDevice", "getName", "()Ljava/lang/String;");
    m.type = get("android/bluetooth/BluetoothDevice", "getType", "()I");
    m.bondState = get("android/bluetooth/BluetoothDevice", "getBondState", "()I");
    m.addressType = get("android/bluetooth/BluetoothDevice", "getAddressType", "()I");  // Android 15+
    return m;
}

int intOf(JNIEnv* env, jobject object, jmethodID id, int fallback) {
    if (object == nullptr || id == nullptr) return fallback;
    const int value = env->CallIntMethod(object, id);
    return failed(env) ? fallback : value;
}

bool boolOf(JNIEnv* env, jobject object, jmethodID id, bool fallback) {
    if (object == nullptr || id == nullptr) return fallback;
    const bool value = env->CallBooleanMethod(object, id) == JNI_TRUE;
    return failed(env) ? fallback : value;
}

jobject objectOf(JNIEnv* env, jobject object, jmethodID id) {
    if (object == nullptr || id == nullptr) return nullptr;
    jobject value = env->CallObjectMethod(object, id);
    return failed(env) ? nullptr : value;
}

// getName() needs BLUETOOTH_CONNECT on Android 12+: without it a SecurityException is cleared and the name stays empty.
void readDevice(JNIEnv* env, const LeMethods& m, jobject device, Observation& o) {
    o.address = text(env, objectOf(env, device, m.address));
    o.name = text(env, objectOf(env, device, m.name));
    o.deviceType = intOf(env, device, m.type, 0);
    o.bondState = intOf(env, device, m.bondState, 10);
    o.addressType = intOf(env, device, m.addressType, -1);
    if (o.addressType > 1) o.addressType = -1;  // ADDRESS_TYPE_UNKNOWN / anonymous
}

bool readLe(JNIEnv* env, const LeMethods& m, jobject result, Observation& o) {
    jobject device = objectOf(env, result, m.device);
    if (device == nullptr) return false;
    readDevice(env, m, device, o);
    o.transport = kLe;
    o.time = now();
    o.rssi = intOf(env, result, m.rssi, -127);
    o.payload = bytes(env, objectOf(env, objectOf(env, result, m.record), m.recordBytes));
    o.connectable = boolOf(env, result, m.connectable, true);
    o.legacy = boolOf(env, result, m.legacy, true);
    o.primaryPhy = intOf(env, result, m.primaryPhy, 1);
    o.secondaryPhy = intOf(env, result, m.secondaryPhy, 0);
    o.sid = intOf(env, result, m.sid, 255);
    o.txPower = intOf(env, result, m.txPower, 127);
    o.periodicInterval = intOf(env, result, m.periodic, 0);
    return !o.address.empty();
}

bool readClassic(JNIEnv* env, const LeMethods& m, jobject intent, Observation& o) {
    jstring key = env->NewStringUTF("android.bluetooth.device.extra.DEVICE");
    jobject device = callObject(env, intent, "getParcelableExtra", "(Ljava/lang/String;)Landroid/os/Parcelable;", key);
    if (device == nullptr) return false;
    readDevice(env, m, device, o);
    o.transport = kClassic;
    o.time = now();
    jmethodID shortExtra = method(env, intent, "getShortExtra", "(Ljava/lang/String;S)S");
    if (shortExtra != nullptr) {
        jstring rssiKey = env->NewStringUTF("android.bluetooth.device.extra.RSSI");
        o.rssi = env->CallShortMethod(intent, shortExtra, rssiKey, static_cast<jshort>(-127));
        if (failed(env)) o.rssi = -127;
    }
    if (o.name.empty()) {
        jstring nameKey = env->NewStringUTF("android.bluetooth.device.extra.NAME");
        o.name = text(env, callObject(env, intent, "getStringExtra", "(Ljava/lang/String;)Ljava/lang/String;", nameKey));
    }
    jstring classKey = env->NewStringUTF("android.bluetooth.device.extra.CLASS");
    jobject type = callObject(env, intent, "getParcelableExtra", "(Ljava/lang/String;)Landroid/os/Parcelable;", classKey);
    if (type != nullptr) {
        // BluetoothClass has no getter for the raw 24 bits: rebuild them from the device class and service bits.
        uint32_t cod = static_cast<uint32_t>(callInt(env, type, "getDeviceClass", "()I", 0));
        for (int bit = 13; bit <= 23; bit++) {
            if (callBool(env, type, "hasService", "(I)Z", 1 << bit)) cod |= 1u << bit;
        }
        o.hasClass = true;
        o.classOfDevice = cod;
    }
    return !o.address.empty();
}

// ---------------------------------------------------------------- adapter

void readAdapter(JNIEnv* env) {
    Frame frame(env, 64);
    AdapterInfo info;
    info.known = true;
    jclass build = env->FindClass("android/os/Build");
    jclass version = env->FindClass("android/os/Build$VERSION");
    failed(env);
    auto staticText = [&](jclass type, const char* field) {
        if (type == nullptr) return std::string();
        jfieldID id = env->GetStaticFieldID(type, field, "Ljava/lang/String;");
        if (failed(env) || id == nullptr) return std::string();
        return text(env, env->GetStaticObjectField(type, id));
    };
    info.phone = staticText(build, "MANUFACTURER") + " " + staticText(build, "MODEL");
    info.android = staticText(version, "RELEASE");
    if (version != nullptr) {
        jfieldID sdk = env->GetStaticFieldID(version, "SDK_INT", "I");
        if (!failed(env) && sdk != nullptr) info.sdk = env->GetStaticIntField(version, sdk);
    }
    jclass adapterClass = env->FindClass("android/bluetooth/BluetoothAdapter");
    jobject adapter = nullptr;
    if (!failed(env) && adapterClass != nullptr) {
        jmethodID get = env->GetStaticMethodID(adapterClass, "getDefaultAdapter", "()Landroid/bluetooth/BluetoothAdapter;");
        if (!failed(env) && get != nullptr) adapter = env->CallStaticObjectMethod(adapterClass, get);
        failed(env);
    }
    if (adapter != nullptr) {
        info.name = text(env, callObject(env, adapter, "getName", "()Ljava/lang/String;"));
        info.address = text(env, callObject(env, adapter, "getAddress", "()Ljava/lang/String;"));
        info.le2M = callBool(env, adapter, "isLe2MPhySupported", "()Z");
        info.leCoded = callBool(env, adapter, "isLeCodedPhySupported", "()Z");
        info.extendedAdvertising = callBool(env, adapter, "isLeExtendedAdvertisingSupported", "()Z");
        info.periodicAdvertising = callBool(env, adapter, "isLePeriodicAdvertisingSupported", "()Z");
        info.multipleAdvertisement = callBool(env, adapter, "isMultipleAdvertisementSupported", "()Z");
        info.offloadedFiltering = callBool(env, adapter, "isOffloadedFilteringSupported", "()Z");
        info.offloadedBatching = callBool(env, adapter, "isOffloadedScanBatchingSupported", "()Z");
        info.maxAdvertisingDataLength = callInt(env, adapter, "getLeMaximumAdvertisingDataLength", "()I", 0);
        // BluetoothStatusCodes.FEATURE_SUPPORTED = 10, FEATURE_NOT_SUPPORTED = 11 (Android 13+).
        const int audio = callInt(env, adapter, "isLeAudioSupported", "()I", -1);
        info.leAudio = audio == 10 ? 1 : audio == 11 ? 0 : -1;
        jobject bonded = callObject(env, adapter, "getBondedDevices", "()Ljava/util/Set;");
        jobject array = callObject(env, bonded, "toArray", "()[Ljava/lang/Object;");
        if (array != nullptr) {
            const jsize count = env->GetArrayLength(static_cast<jobjectArray>(array));
            for (jsize i = 0; i < count && i < 64; i++) {
                jobject device = env->GetObjectArrayElement(static_cast<jobjectArray>(array), i);
                const std::string name = text(env, callObject(env, device, "getName", "()Ljava/lang/String;"));
                const std::string address = text(env, callObject(env, device, "getAddress", "()Ljava/lang/String;"));
                info.bonded.push_back(name.empty() ? address : name + "  " + address);
                env->DeleteLocalRef(device);
            }
        }
    }
    if (helper != nullptr) {
        jmethodID lastError = staticMethod(env, "lastError", "()I");
        if (lastError != nullptr) info.scanError = env->CallStaticIntMethod(helper, lastError);
        failed(env);
    }
    std::lock_guard<std::mutex> guard(lock);
    adapterInfo = info;
}

void queue(std::function<void(JNIEnv*)> job) {
    std::lock_guard<std::mutex> guard(lock);
    jobs.push_back(std::move(job));
}

// ---------------------------------------------------------------- worker

void run() {
    JNIEnv* env = nullptr;
    vm->AttachCurrentThread(&env, nullptr);
    loadHelper(env);
    const LeMethods m = leMethods(env);
    jmethodID pollLe = staticMethod(env, "pollLe", "()Landroid/bluetooth/le/ScanResult;");
    jmethodID pollClassic = staticMethod(env, "pollClassic", "()Landroid/content/Intent;");
    jmethodID inspectionText = staticMethod(env, "inspection", "()Ljava/lang/String;");

    int startedModes = 0;  // what the helper is scanning for now
    bool startedLowLatency = true;
    double lastStatus = 0, lastAdapter = 0;
    while (!quit) {
        const double t = now();
        // Requests from the render thread.
        for (;;) {
            std::function<void(JNIEnv*)> job;
            {
                std::lock_guard<std::mutex> guard(lock);
                if (jobs.empty()) break;
                job = std::move(jobs.front());
                jobs.pop_front();
            }
            Frame frame(env);
            job(env);
            failed(env);
        }
        if (t - lastStatus > 0.5) {
            lastStatus = t;
            const int status = helper ? helperStatus(env) : 0;
            radioStatus = demoMode ? static_cast<int>(Radio::Demo) : status;
            if (status == kStatusReady && t - lastAdapter > 10) {
                lastAdapter = t;
                readAdapter(env);
            } else if (status != kStatusReady) {
                startedModes = 0;  // Bluetooth went off or a permission was taken back: start again when ready
            }
            bool scan, le, classic, lowLatency;
            {
                std::lock_guard<std::mutex> guard(lock);
                scan = wantScan && !demoMode;
                le = wantLe;
                classic = wantClassic;
                lowLatency = wantLowLatency;
            }
            const int modes = scan ? (le ? 1 : 0) | (classic ? 2 : 0) : 0;
            // Only on changes: Android blocks apps that start more than five scans in 30 seconds.
            if (status == kStatusReady && (modes != startedModes || (modes && lowLatency != startedLowLatency))) {
                if (modes == 0) helperStop(env);
                else helperStart(env, modes, lowLatency);
                startedModes = modes;
                startedLowLatency = lowLatency;
            }
        }
        if (demoMode) {
            demoStep();
        } else {
            // Take what arrived; the queues are bounded by the helper.
            for (int i = 0; i < 400 && pollLe; i++) {
                Frame frame(env);
                jobject result = env->CallStaticObjectMethod(helper, pollLe);
                if (failed(env) || result == nullptr) break;
                Observation o;
                if (readLe(env, m, result, o)) registry->add(o);
            }
            for (int i = 0; i < 100 && pollClassic; i++) {
                Frame frame(env);
                jobject intent = env->CallStaticObjectMethod(helper, pollClassic);
                if (failed(env) || intent == nullptr) break;
                Observation o;
                if (readClassic(env, m, intent, o)) registry->add(o);
            }
        }
        bool active;
        {
            std::lock_guard<std::mutex> guard(lock);
            active = inspecting;
        }
        if (active && demoMode) {
            std::string text = demo::inspect(inspectAddress, t - inspectStarted);
            std::lock_guard<std::mutex> guard(lock);
            inspecting = text.find("END") == std::string::npos;
            report = std::move(text);
        } else if (active && inspectionText != nullptr) {
            Frame frame(env);
            std::string text = halo::platform::text(env, env->CallStaticObjectMethod(helper, inspectionText));
            failed(env);
            std::lock_guard<std::mutex> guard(lock);
            if (text.size() >= 3 && text.compare(text.size() - 3, 3, "END") == 0) inspecting = false;
            report = std::move(text);
        }
        registry->tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    if (startedModes != 0) helperStop(env);
    vm->DetachCurrentThread();
}

}  // namespace

void init(Registry* r) {
    registry = r;
    android_app* app = GetAndroidApp();
    vm = app->activity->vm;
    activity = app->activity->clazz;
    radioStatus = static_cast<int>(Radio::Ready);  // no warning banner before the first check
    worker = std::thread(run);
}

void shutdown() {
    quit = true;
    if (worker.joinable()) worker.join();
}

Radio status() { return static_cast<Radio>(radioStatus.load()); }

void setDemo(bool on) {
    demoMode = on;
    if (on) radioStatus = static_cast<int>(Radio::Demo);
}

void requestPermissions() {
    queue([](JNIEnv* env) {
        jmethodID id = staticMethod(env, "requestPermissions", "(Landroid/app/Activity;)V");
        if (id != nullptr) env->CallStaticVoidMethod(helper, id, activity);
    });
}

void openSettings(int which) {
    queue([which](JNIEnv* env) {
        jmethodID id = staticMethod(env, "openSettings", "(Landroid/app/Activity;I)Z");
        if (id != nullptr) env->CallStaticBooleanMethod(helper, id, activity, which);
    });
}

AdapterInfo adapter() {
    std::lock_guard<std::mutex> guard(lock);
    return adapterInfo;
}

bool inspect(const std::string& address, bool readAll) {
    {
        std::lock_guard<std::mutex> guard(lock);
        if (inspecting) return false;
        inspecting = true;
        inspectAddress = address;
        inspectStarted = now();
        report = "P starting";
    }
    if (demoMode) return true;
    queue([address, readAll](JNIEnv* env) {
        jmethodID id = staticMethod(env, "inspect", "(Landroid/app/Activity;Ljava/lang/String;Z)Z");
        jstring value = env->NewStringUTF(address.c_str());
        const bool started = id != nullptr && env->CallStaticBooleanMethod(helper, id, activity, value, readAll ? JNI_TRUE : JNI_FALSE);
        if (failed(env) || !started) {
            std::lock_guard<std::mutex> guard(lock);
            inspecting = false;
            report = "E could not start the connection\nEND";
        }
    });
    return true;
}

void copyText(const std::string& value) {
    queue([value](JNIEnv* env) {
        jstring service = env->NewStringUTF("clipboard");
        jobject clipboard = callObject(env, activity, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;", service);
        jclass clipData = env->FindClass("android/content/ClipData");
        if (failed(env) || clipboard == nullptr || clipData == nullptr) return;
        jmethodID plain = env->GetStaticMethodID(clipData, "newPlainText",
                                                 "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;)Landroid/content/ClipData;");
        if (failed(env)) return;
        jobject clip = env->CallStaticObjectMethod(clipData, plain, env->NewStringUTF("Halo"), javaString(env, value));
        if (failed(env) || clip == nullptr) return;
        jmethodID set = method(env, clipboard, "setPrimaryClip", "(Landroid/content/ClipData;)V");
        if (set != nullptr) env->CallVoidMethod(clipboard, set, clip);
    });
}

#else  // a computer: simulated devices only

namespace {

void run() {
    while (!quit) {
        bool scan;
        {
            std::lock_guard<std::mutex> guard(lock);
            scan = wantScan;
        }
        if (scan) demoStep();
        bool active;
        {
            std::lock_guard<std::mutex> guard(lock);
            active = inspecting;
        }
        if (active) {
            std::string text = demo::inspect(inspectAddress, now() - inspectStarted);
            std::lock_guard<std::mutex> guard(lock);
            inspecting = text.find("END") == std::string::npos;
            report = std::move(text);
        }
        registry->tick();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
}

}  // namespace

void init(Registry* r) {
    registry = r;
    demoMode = true;
    worker = std::thread(run);
}

void shutdown() {
    quit = true;
    if (worker.joinable()) worker.join();
}

Radio status() { return Radio::Demo; }
void setDemo(bool) {}
void requestPermissions() {}
void openSettings(int) {}

AdapterInfo adapter() {
    AdapterInfo info;
    info.known = true;
    info.name = "Demo adapter";
    info.address = "02:00:00:00:00:00";
    info.phone = "Computer (simulated radio)";
    info.le2M = info.leCoded = info.extendedAdvertising = info.periodicAdvertising = true;
    info.multipleAdvertisement = info.offloadedFiltering = info.offloadedBatching = true;
    info.leAudio = 1;
    info.maxAdvertisingDataLength = 1650;
    return info;
}

bool inspect(const std::string& address, bool) {
    std::lock_guard<std::mutex> guard(lock);
    if (inspecting) return false;
    inspecting = true;
    inspectAddress = address;
    inspectStarted = now();
    report = "P starting";
    return true;
}

void copyText(const std::string& value) { fprintf(stderr, "[clipboard] %zu bytes\n", value.size()); }

#endif

}  // namespace halo::platform
