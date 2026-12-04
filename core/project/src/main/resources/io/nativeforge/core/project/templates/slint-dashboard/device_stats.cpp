#include "device_stats.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <map>
#include <sstream>
#include <sys/statvfs.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <jni.h>
#include <sys/system_properties.h>
#endif

// ---------------------------------------------------------------- small helpers

static std::string readLine(const std::string& path) {
    std::ifstream in(path);
    std::string line;
    std::getline(in, line);
    return line;
}

static long readNumber(const std::string& path, long fallback = -1) {
    std::string line = readLine(path);
    if (line.empty()) return fallback;
    char* end = nullptr;
    long value = std::strtol(line.c_str(), &end, 10);
    return end == line.c_str() ? fallback : value;
}

static std::string lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

// System properties: the values behind android.os.Build, readable from C.
static std::string property(const char* name) {
#ifdef __ANDROID__
    char value[PROP_VALUE_MAX] = {};
    __system_property_get(name, value);
    return value;
#else
    (void)name;
    return "";
#endif
}

// ---------------------------------------------------------------- JNI

#ifdef __ANDROID__
// SDL attaches this thread to the Java VM on first use and detaches it when the thread ends.
static JNIEnv* jni() { return static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()); }

// Local references made on a native thread live until it detaches, unless a frame frees them.
struct LocalFrame {
    JNIEnv* env;
    explicit LocalFrame(JNIEnv* e) : env(e) { env->PushLocalFrame(32); }
    ~LocalFrame() { env->PopLocalFrame(nullptr); }
};

// A Java exception must be cleared before the next JNI call. Returns true if there was one.
static bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

// context.getSystemService(name): "batterymanager", "power"...
static jobject systemService(JNIEnv* env, jobject context, const char* name) {
    jmethodID get = env->GetMethodID(env->GetObjectClass(context), "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
    jobject service = env->CallObjectMethod(context, get, env->NewStringUTF(name));
    return failed(env) ? nullptr : service;
}
#endif

// ---------------------------------------------------------------- reader

StatsReader::StatsReader() {
    // Temperature sensors, grouped by what they measure. Phones have dozens of zones with
    // vendor names; only the ones that can be read and named are kept.
    static const std::pair<const char*, const char*> groups[] = {
        {"gpu", "GPU"}, {"cpu", "CPU"}, {"tsens", "CPU"}, {"soc", "CPU"}, {"apc", "CPU"},
        {"battery", "Battery"}, {"bms", "Battery"}, {"skin", "Skin"}, {"quiet", "Skin"},
        {"xo", "Board"}, {"board", "Board"}, {"pa_therm", "Radio"}, {"modem", "Radio"}, {"mdm", "Radio"},
        {"ddr", "Memory"}, {"charger", "Charger"}, {"usb", "USB port"}, {"camera", "Camera"},
    };
    DIR* dir = opendir("/sys/class/thermal");
    if (!dir) return;
    while (dirent* entry = readdir(dir)) {
        if (std::strncmp(entry->d_name, "thermal_zone", 12) != 0) continue;
        std::string base = std::string("/sys/class/thermal/") + entry->d_name;
        std::string type = lower(readLine(base + "/type"));
        if (type.empty() || readNumber(base + "/temp", -1000000) == -1000000) continue;
        for (const auto& [key, group] : groups) {
            if (type.find(key) != std::string::npos) {
                zones_.push_back({base + "/temp", group});
                break;
            }
        }
    }
    closedir(dir);
}

Snapshot StatsReader::read() {
    Snapshot s;
    s.device = device();
    s.battery = battery();
    s.cpu = cpu();
    s.memory = memory();
    s.storage = storage();
    s.thermal = thermal();
    return s;
}

DeviceStats StatsReader::device() const {
    DeviceStats d;
    d.manufacturer = property("ro.product.manufacturer");
    d.model = property("ro.product.model");
    d.android_release = property("ro.build.version.release");
    d.sdk = std::atoi(property("ro.build.version.sdk").c_str());
    // ro.soc.model exists since Android 12; older phones name the board instead.
    d.chip = property("ro.soc.model");
    if (d.chip.empty()) d.chip = property("ro.board.platform");
    if (d.chip.empty()) d.chip = property("ro.hardware");
    d.core_count = static_cast<int>(sysconf(_SC_NPROCESSORS_CONF));
    timespec now{};
    clock_gettime(CLOCK_BOOTTIME, &now);  // includes deep sleep, unlike CLOCK_MONOTONIC
    d.uptime_seconds = static_cast<uint64_t>(now.tv_sec);
    return d;
}

BatteryStats StatsReader::battery() const {
    BatteryStats b;
#ifdef __ANDROID__
    JNIEnv* env = jni();
    if (!env) return b;
    LocalFrame frame(env);
    jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!activity) return b;

    // registerReceiver(null, filter) returns the last ACTION_BATTERY_CHANGED broadcast
    // without registering anything.
    jclass filterClass = env->FindClass("android/content/IntentFilter");
    jobject filter = env->NewObject(filterClass, env->GetMethodID(filterClass, "<init>", "(Ljava/lang/String;)V"),
                                    env->NewStringUTF("android.intent.action.BATTERY_CHANGED"));
    jmethodID registerReceiver = env->GetMethodID(env->GetObjectClass(activity), "registerReceiver",
        "(Landroid/content/BroadcastReceiver;Landroid/content/IntentFilter;)Landroid/content/Intent;");
    jobject intent = env->CallObjectMethod(activity, registerReceiver, nullptr, filter);
    if (failed(env) || !intent) return b;
    jclass intentClass = env->GetObjectClass(intent);
    jmethodID getInt = env->GetMethodID(intentClass, "getIntExtra", "(Ljava/lang/String;I)I");
    jmethodID getString = env->GetMethodID(intentClass, "getStringExtra", "(Ljava/lang/String;)Ljava/lang/String;");
    auto extra = [&](const char* name, int fallback) { return env->CallIntMethod(intent, getInt, env->NewStringUTF(name), fallback); };
    int level = extra("level", -1), scale = extra("scale", 100);
    b.percent = level >= 0 && scale > 0 ? level * 100 / scale : -1;
    b.status = extra("status", 0);
    b.plugged = extra("plugged", 0);
    b.health = extra("health", 0);
    int tenths = extra("temperature", -10000);
    b.celsius = tenths > -10000 ? tenths / 10.0f : -1000;
    b.millivolts = extra("voltage", -1);
    if (auto tech = static_cast<jstring>(env->CallObjectMethod(intent, getString, env->NewStringUTF("technology")))) {
        const char* chars = env->GetStringUTFChars(tech, nullptr);
        b.technology = chars ? chars : "";
        env->ReleaseStringUTFChars(tech, chars);
    }
    failed(env);

    // BatteryManager.getIntProperty(BATTERY_PROPERTY_CURRENT_NOW): microamperes. Phones
    // disagree on the sign, so it is made positive while charging.
    if (jobject manager = systemService(env, activity, "batterymanager")) {
        jmethodID getProperty = env->GetMethodID(env->GetObjectClass(manager), "getIntProperty", "(I)I");
        int microamps = env->CallIntMethod(manager, getProperty, 2);
        if (!failed(env) && microamps != 0 && microamps != INT32_MIN) {
            // Some phones report milliamperes in the same property.
            int milliamps = std::abs(microamps) > 20000 ? microamps / 1000 : microamps;
            bool charging = b.status == 2 || b.status == 5;
            b.milliamps = charging ? std::abs(milliamps) : -std::abs(milliamps);
            b.has_current = true;
        }
    }
#else
    // On a desktop SDL knows the percentage and whether the charger is plugged in.
    int percent = -1;
    SDL_PowerState state = SDL_GetPowerInfo(nullptr, &percent);
    b.percent = percent;
    b.status = state == SDL_POWERSTATE_CHARGING ? 2 : state == SDL_POWERSTATE_CHARGED ? 5 : state == SDL_POWERSTATE_ON_BATTERY ? 3 : 0;
    b.plugged = state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED ? 1 : 0;
#endif
    return b;
}

CpuStats StatsReader::cpu() {
    CpuStats c;
    // Each core's clock against its range. Readable by apps on most phones.
    int count = static_cast<int>(sysconf(_SC_NPROCESSORS_CONF));
    float clockLoad = 0;
    int online = 0;
    for (int i = 0; i < count; ++i) {
        std::string base = "/sys/devices/system/cpu/cpu" + std::to_string(i) + "/cpufreq/";
        CoreStats core;
        core.current_khz = static_cast<int>(readNumber(base + "scaling_cur_freq", 0));
        core.min_khz = static_cast<int>(readNumber(base + "cpuinfo_min_freq", 0));
        core.max_khz = static_cast<int>(readNumber(base + "cpuinfo_max_freq", 0));
        core.online = core.current_khz > 0;  // offline cores have no cpufreq files
        if (core.online && core.max_khz > core.min_khz) {
            clockLoad += float(core.current_khz - core.min_khz) / float(core.max_khz - core.min_khz);
            ++online;
        }
        c.cores.push_back(core);
    }

    // Time spent busy since the last call, from the first line of /proc/stat. Android 8 and
    // newer hide this file from apps, so most phones use the clock estimate.
    std::ifstream stat("/proc/stat");
    std::string label;
    uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
    if (stat >> label >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal && label == "cpu") {
        uint64_t busy = user + nice + system + irq + softirq + steal;
        uint64_t total = busy + idle + iowait;
        if (last_total_ != 0 && total > last_total_) {
            c.usage = float(busy - last_busy_) / float(total - last_total_);
            c.from_proc_stat = true;
        }
        last_busy_ = busy;
        last_total_ = total;
        if (c.from_proc_stat) return c;
    }
    c.usage = online > 0 ? clockLoad / float(online) : 0;
    return c;
}

MemoryStats StatsReader::memory() const {
    MemoryStats m;
    std::ifstream in("/proc/meminfo");
    std::string key;
    uint64_t kib = 0;
    std::string unit;
    while (in >> key >> kib) {
        std::getline(in, unit);
        if (key == "MemTotal:") m.total = kib * 1024;
        else if (key == "MemAvailable:") m.available = kib * 1024;
        else if (key == "SwapTotal:") m.swap_total = kib * 1024;
        else if (key == "SwapFree:") m.swap_free = kib * 1024;
    }
    return m;
}

StorageStats StatsReader::storage() const {
    StorageStats st;
#ifdef __ANDROID__
    // The app's private folder lives on the internal storage partition (/data).
    const char* path = SDL_GetAndroidInternalStoragePath();
#else
    const char* path = "/";
#endif
    struct statvfs fs{};
    if (path && statvfs(path, &fs) == 0) {
        st.total = uint64_t(fs.f_blocks) * fs.f_frsize;
        st.free = uint64_t(fs.f_bavail) * fs.f_frsize;
    }
    return st;
}

ThermalStats StatsReader::thermal() {
    ThermalStats t;
    // The hottest sensor of each group.
    std::map<std::string, float> hottest;
    for (const Zone& zone : zones_) {
        long raw = readNumber(zone.path, -1000000);
        if (raw == -1000000) continue;
        float celsius = std::abs(raw) >= 1000 ? raw / 1000.0f : float(raw);  // millidegrees on most kernels
        if (celsius < -40 || celsius > 150) continue;
        auto it = hottest.find(zone.group);
        if (it == hottest.end() || celsius > it->second) hottest[zone.group] = celsius;
    }
    for (const auto& [group, celsius] : hottest) t.sensors.push_back({group, celsius});
    std::sort(t.sensors.begin(), t.sensors.end(), [](const auto& a, const auto& b) { return a.celsius > b.celsius; });

#ifdef __ANDROID__
    // PowerManager.getCurrentThermalStatus() (Android 10) and getThermalHeadroom() (Android 11).
    int sdk = std::atoi(property("ro.build.version.sdk").c_str());
    JNIEnv* env = jni();
    if (env && sdk >= 29) {
        LocalFrame frame(env);
        jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (jobject power = activity ? systemService(env, activity, "power") : nullptr) {
            jclass type = env->GetObjectClass(power);
            t.status = env->CallIntMethod(power, env->GetMethodID(type, "getCurrentThermalStatus", "()I"));
            if (failed(env)) t.status = -1;
            if (sdk >= 30) {
                // NaN when the phone has no forecast or when asked more than once a second.
                float headroom = env->CallFloatMethod(power, env->GetMethodID(type, "getThermalHeadroom", "(I)F"), 10);
                if (!failed(env) && !std::isnan(headroom) && headroom >= 0) last_headroom_ = headroom;
            }
        }
    }
#endif
    t.headroom = last_headroom_;
    return t;
}
