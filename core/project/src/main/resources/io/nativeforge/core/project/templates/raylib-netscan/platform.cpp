// What only the operating system knows: Wi-Fi details, the active network, traffic counters,
// the clipboard, and HTTPS for the speed test.
//
// On Android this goes through JNI to the Java APIs (WifiManager, ConnectivityManager,
// TrafficStats, HttpURLConnection...). Background threads are attached to the Java VM on first
// use and detached by platform::threadExit(). On a Linux computer the same functions read /proc
// and run curl, so the program also works there.
#include "netspecter.h"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <sstream>

#if defined(__ANDROID__)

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

namespace {

JavaVM* vm = nullptr;
jobject activity = nullptr;  // NativeActivity's global reference: usable from any thread
int sdkLevel = 0;

struct Attachment {
    JNIEnv* env = nullptr;
    bool attached = false;
    ~Attachment() {
        if (attached) vm->DetachCurrentThread();
    }
};
thread_local Attachment attachment;

JNIEnv* jni() {
    if (attachment.env == nullptr) {
        if (vm->GetEnv(reinterpret_cast<void**>(&attachment.env), JNI_VERSION_1_6) == JNI_EDETACHED) {
            vm->AttachCurrentThread(&attachment.env, nullptr);
            attachment.attached = true;
        }
    }
    return attachment.env;
}

// Local references made inside a frame are freed when it ends: native threads that loop over
// JNI calls would otherwise fill the local reference table.
struct Frame {
    JNIEnv* env;
    explicit Frame(JNIEnv* e, int capacity = 64) : env(e) { env->PushLocalFrame(capacity); }
    ~Frame() { env->PopLocalFrame(nullptr); }
};

// A pending Java exception must be cleared before the next JNI call.
bool failed(JNIEnv* env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

jmethodID method(JNIEnv* env, jobject object, const char* name, const char* signature) {
    if (object == nullptr) return nullptr;
    jmethodID id = env->GetMethodID(env->GetObjectClass(object), name, signature);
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

void callVoid(JNIEnv* env, jobject object, const char* name, const char* signature, ...) {
    jmethodID id = method(env, object, name, signature);
    if (id == nullptr) return;
    va_list args;
    va_start(args, signature);
    env->CallVoidMethodV(object, id, args);
    va_end(args);
    failed(env);
}

std::string text(JNIEnv* env, jobject value) {
    if (value == nullptr) return "";
    const char* chars = env->GetStringUTFChars(static_cast<jstring>(value), nullptr);
    std::string result = chars ? chars : "";
    env->ReleaseStringUTFChars(static_cast<jstring>(value), chars);
    return result;
}

std::string staticString(JNIEnv* env, const char* className, const char* field) {
    jclass type = env->FindClass(className);
    if (failed(env) || type == nullptr) return "";
    jfieldID id = env->GetStaticFieldID(type, field, "Ljava/lang/String;");
    if (failed(env) || id == nullptr) return "";
    return text(env, env->GetStaticObjectField(type, id));
}

long long staticLong(JNIEnv* env, const char* className, const char* name, const char* signature, int argument = -1) {
    jclass type = env->FindClass(className);
    if (failed(env) || type == nullptr) return -1;
    jmethodID id = env->GetStaticMethodID(type, name, signature);
    if (failed(env) || id == nullptr) return -1;
    const long long value = argument >= 0 ? env->CallStaticLongMethod(type, id, argument) : env->CallStaticLongMethod(type, id);
    return failed(env) ? -1 : value;
}

// Context.getSystemService("wifi"), on the application context as Android recommends.
jobject systemService(JNIEnv* env, const char* name) {
    jobject context = callObject(env, activity, "getApplicationContext", "()Landroid/content/Context;");
    if (context == nullptr) context = activity;
    jstring serviceName = env->NewStringUTF(name);
    return callObject(env, context, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;", serviceName);
}

// Android keeps IPv4 addresses in an int whose lowest byte is the first number.
Ip4 fromAndroidInt(int value) {
    const uint32_t v = static_cast<uint32_t>(value);
    return ((v & 255) << 24) | (((v >> 8) & 255) << 16) | (((v >> 16) & 255) << 8) | (v >> 24);
}

int intField(JNIEnv* env, jobject object, const char* name) {
    jfieldID id = env->GetFieldID(env->GetObjectClass(object), name, "I");
    if (failed(env) || id == nullptr) return 0;
    return env->GetIntField(object, id);
}

// java.net.URL(url).openConnection() as HttpURLConnection, with timeouts and no caching.
jobject openConnection(JNIEnv* env, const std::string& url, int timeoutMs, std::string& error) {
    jclass urlClass = env->FindClass("java/net/URL");
    jobject address = env->NewObject(urlClass, env->GetMethodID(urlClass, "<init>", "(Ljava/lang/String;)V"), env->NewStringUTF(url.c_str()));
    if (failed(env)) {
        error = "bad URL";
        return nullptr;
    }
    jobject connection = callObject(env, address, "openConnection", "()Ljava/net/URLConnection;");
    if (connection == nullptr) {
        error = "cannot open connection";
        return nullptr;
    }
    callVoid(env, connection, "setConnectTimeout", "(I)V", timeoutMs);
    callVoid(env, connection, "setReadTimeout", "(I)V", timeoutMs);
    callVoid(env, connection, "setUseCaches", "(Z)V", JNI_FALSE);
    callVoid(env, connection, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V", env->NewStringUTF("Accept-Encoding"),
             env->NewStringUTF("identity"));
    return connection;
}

std::string exceptionText(JNIEnv* env) {
    jthrowable error = env->ExceptionOccurred();
    if (error == nullptr) return "";
    env->ExceptionClear();
    std::string message = text(env, callObject(env, error, "toString", "()Ljava/lang/String;"));
    return message.empty() ? "Java exception" : message;
}

}  // namespace

void platform::init() {
    android_app* app = GetAndroidApp();
    vm = app->activity->vm;
    activity = app->activity->clazz;
    sdkLevel = app->activity->sdkVersion;
}

DeviceDetails platform::device() {
    DeviceDetails d;
    JNIEnv* env = jni();
    Frame frame(env);
    d.maker = staticString(env, "android/os/Build", "MANUFACTURER");
    d.model = staticString(env, "android/os/Build", "MODEL");
    d.android = staticString(env, "android/os/Build$VERSION", "RELEASE");
    d.sdk = sdkLevel;
    jclass build = env->FindClass("android/os/Build");
    jfieldID abis = build ? env->GetStaticFieldID(build, "SUPPORTED_ABIS", "[Ljava/lang/String;") : nullptr;
    if (!failed(env) && abis != nullptr) {
        auto list = static_cast<jobjectArray>(env->GetStaticObjectField(build, abis));
        if (list != nullptr && env->GetArrayLength(list) > 0) d.abi = text(env, env->GetObjectArrayElement(list, 0));
    }
    failed(env);
    if (!d.maker.empty()) d.maker[0] = static_cast<char>(toupper(static_cast<unsigned char>(d.maker[0])));
    return d;
}

WifiDetails platform::wifi() {
    WifiDetails w;
    JNIEnv* env = jni();
    Frame frame(env);
    jobject manager = systemService(env, "wifi");
    jobject info = callObject(env, manager, "getConnectionInfo", "()Landroid/net/wifi/WifiInfo;");
    if (info == nullptr) return w;
    w.connected = callInt(env, info, "getIpAddress", "()I", 0) != 0;
    if (!w.connected) return w;
    w.rssi = callInt(env, info, "getRssi", "()I", 0);
    w.linkMbps = callInt(env, info, "getLinkSpeed", "()I", 0);
    w.frequency = callInt(env, info, "getFrequency", "()I", 0);
    if (sdkLevel >= 29) {
        w.txMbps = callInt(env, info, "getTxLinkSpeedMbps", "()I", -1);
        w.rxMbps = callInt(env, info, "getRxLinkSpeedMbps", "()I", -1);
    }
    if (sdkLevel >= 30) w.standard = callInt(env, info, "getWifiStandard", "()I", 0);
    // Without the location permission Android answers "<unknown ssid>" and 02:00:00:00:00:00.
    w.ssid = text(env, callObject(env, info, "getSSID", "()Ljava/lang/String;"));
    if (w.ssid.size() >= 2 && w.ssid.front() == '"' && w.ssid.back() == '"') w.ssid = w.ssid.substr(1, w.ssid.size() - 2);
    if (w.ssid == "<unknown ssid>") w.ssid.clear();
    w.bssid = text(env, callObject(env, info, "getBSSID", "()Ljava/lang/String;"));
    if (w.bssid == "02:00:00:00:00:00") w.bssid.clear();
    jobject dhcp = callObject(env, manager, "getDhcpInfo", "()Landroid/net/DhcpInfo;");
    if (dhcp != nullptr) {
        w.dhcpServer = fromAndroidInt(intField(env, dhcp, "serverAddress"));
        w.leaseSeconds = intField(env, dhcp, "leaseDuration");
    }
    return w;
}

LinkDetails platform::link() {
    LinkDetails l;
    JNIEnv* env = jni();
    Frame frame(env, 128);
    jobject manager = systemService(env, "connectivity");
    jobject network = callObject(env, manager, "getActiveNetwork", "()Landroid/net/Network;");
    if (network == nullptr) return l;
    l.known = true;
    jobject caps = callObject(env, manager, "getNetworkCapabilities", "(Landroid/net/Network;)Landroid/net/NetworkCapabilities;", network);
    if (caps != nullptr) {
        static const char* const transports[] = {"CELLULAR", "WIFI", "BLUETOOTH", "ETHERNET", "VPN", "WIFI_AWARE", "LOWPAN", "USB", "THREAD", "SATELLITE"};
        for (int t = 0; t < 10; t++) {
            if (!callBool(env, caps, "hasTransport", "(I)Z", t)) continue;
            if (t == 4) l.vpn = true;
            l.transport += (l.transport.empty() ? "" : "+") + std::string(transports[t]);
        }
        l.downKbps = callInt(env, caps, "getLinkDownstreamBandwidthKbps", "()I", 0);
        l.upKbps = callInt(env, caps, "getLinkUpstreamBandwidthKbps", "()I", 0);
    }
    l.metered = callBool(env, manager, "isActiveNetworkMetered", "()Z");
    jobject properties = callObject(env, manager, "getLinkProperties", "(Landroid/net/Network;)Landroid/net/LinkProperties;", network);
    if (properties == nullptr) return l;
    l.interfaceName = text(env, callObject(env, properties, "getInterfaceName", "()Ljava/lang/String;"));
    std::istringstream domains(text(env, callObject(env, properties, "getDomains", "()Ljava/lang/String;")));
    for (std::string domain; std::getline(domains, domain, ',');) {
        if (!domain.empty()) l.domains.push_back(domain);
    }
    if (sdkLevel >= 28) {
        l.privateDnsActive = callBool(env, properties, "isPrivateDnsActive", "()Z");
        l.privateDnsServer = text(env, callObject(env, properties, "getPrivateDnsServerName", "()Ljava/lang/String;"));
    }
    jobject servers = callObject(env, properties, "getDnsServers", "()Ljava/util/List;");
    const int count = callInt(env, servers, "size", "()I", 0);
    for (int i = 0; i < count; i++) {
        jobject address = callObject(env, servers, "get", "(I)Ljava/lang/Object;", i);
        l.dns.push_back(text(env, callObject(env, address, "getHostAddress", "()Ljava/lang/String;")));
        env->DeleteLocalRef(address);
    }
    jobject routes = callObject(env, properties, "getRoutes", "()Ljava/util/List;");
    const int routeCount = callInt(env, routes, "size", "()I", 0);
    for (int i = 0; i < routeCount && l.gateway == 0; i++) {
        jobject route = callObject(env, routes, "get", "(I)Ljava/lang/Object;", i);
        if (callBool(env, route, "isDefaultRoute", "()Z")) {
            jobject gateway = callObject(env, route, "getGateway", "()Ljava/net/InetAddress;");
            auto bytes = static_cast<jbyteArray>(callObject(env, gateway, "getAddress", "()[B"));
            if (bytes != nullptr && env->GetArrayLength(bytes) == 4) {
                jbyte b[4];
                env->GetByteArrayRegion(bytes, 0, 4, b);
                l.gateway = (Ip4(uint8_t(b[0])) << 24) | (Ip4(uint8_t(b[1])) << 16) | (Ip4(uint8_t(b[2])) << 8) | uint8_t(b[3]);
            }
        }
        env->DeleteLocalRef(route);
    }
    return l;
}

TrafficCounters platform::traffic() {
    TrafficCounters t;
    JNIEnv* env = jni();
    Frame frame(env);
    t.totalRx = staticLong(env, "android/net/TrafficStats", "getTotalRxBytes", "()J");
    t.totalTx = staticLong(env, "android/net/TrafficStats", "getTotalTxBytes", "()J");
    jclass process = env->FindClass("android/os/Process");
    const int uid = process ? env->CallStaticIntMethod(process, env->GetStaticMethodID(process, "myUid", "()I")) : -1;
    if (failed(env)) return t;
    t.appRx = staticLong(env, "android/net/TrafficStats", "getUidRxBytes", "(I)J", uid);
    t.appTx = staticLong(env, "android/net/TrafficStats", "getUidTxBytes", "(I)J", uid);
    t.known = t.totalRx >= 0;
    return t;
}

void platform::copyText(const std::string& value) {
    JNIEnv* env = jni();
    Frame frame(env);
    jobject clipboard = systemService(env, "clipboard");
    jclass clipData = env->FindClass("android/content/ClipData");
    if (clipboard == nullptr || failed(env) || clipData == nullptr) return;
    jmethodID newPlainText = env->GetStaticMethodID(clipData, "newPlainText", "(Ljava/lang/CharSequence;Ljava/lang/CharSequence;)Landroid/content/ClipData;");
    jobject clip = env->CallStaticObjectMethod(clipData, newPlainText, env->NewStringUTF("NetSpecter"), env->NewStringUTF(value.c_str()));
    if (failed(env)) return;
    callVoid(env, clipboard, "setPrimaryClip", "(Landroid/content/ClipData;)V", clip);
}

bool platform::httpDownload(const std::string& url, const std::atomic<bool>& stop, std::atomic<long long>& counter, std::string& error) {
    JNIEnv* env = jni();
    Frame frame(env);
    jobject connection = openConnection(env, url, 6000, error);
    if (connection == nullptr) return false;
    const int code = callInt(env, connection, "getResponseCode", "()I", -1);
    if (code != 200) {
        error = code < 0 ? "no response from server" : "HTTP " + std::to_string(code);
        callVoid(env, connection, "disconnect", "()V");
        return false;
    }
    jobject input = callObject(env, connection, "getInputStream", "()Ljava/io/InputStream;");
    jmethodID read = method(env, input, "read", "([B)I");
    jbyteArray buffer = env->NewByteArray(64 * 1024);
    bool ok = input != nullptr && read != nullptr;
    while (ok && !stop) {
        const int n = env->CallIntMethod(input, read, buffer);
        if (env->ExceptionCheck()) {
            error = exceptionText(env);
            ok = false;
            break;
        }
        if (n < 0) break;
        counter += n;
    }
    callVoid(env, input, "close", "()V");
    callVoid(env, connection, "disconnect", "()V");
    return ok;
}

bool platform::httpUpload(const std::string& url, long long bytes, const std::atomic<bool>& stop, std::atomic<long long>& counter, std::string& error) {
    JNIEnv* env = jni();
    Frame frame(env);
    jobject connection = openConnection(env, url, 6000, error);
    if (connection == nullptr) return false;
    callVoid(env, connection, "setDoOutput", "(Z)V", JNI_TRUE);
    callVoid(env, connection, "setRequestMethod", "(Ljava/lang/String;)V", env->NewStringUTF("POST"));
    callVoid(env, connection, "setFixedLengthStreamingMode", "(J)V", static_cast<jlong>(bytes));
    callVoid(env, connection, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V", env->NewStringUTF("Content-Type"),
             env->NewStringUTF("application/octet-stream"));
    jobject output = callObject(env, connection, "getOutputStream", "()Ljava/io/OutputStream;");
    if (output == nullptr) {
        error = "cannot connect for upload";
        return false;
    }
    // Random bytes, so nothing on the way can compress them.
    const int chunk = 64 * 1024;
    std::vector<jbyte> noise(chunk);
    uint32_t seed = 0x9E3779B9u;
    for (jbyte& b : noise) {
        seed = seed * 1664525u + 1013904223u;
        b = static_cast<jbyte>(seed >> 24);
    }
    jbyteArray buffer = env->NewByteArray(chunk);
    env->SetByteArrayRegion(buffer, 0, chunk, noise.data());
    jmethodID write = method(env, output, "write", "([BII)V");
    long long sent = 0;
    bool ok = write != nullptr;
    while (ok && sent < bytes && !stop) {
        const int n = static_cast<int>(std::min<long long>(chunk, bytes - sent));
        env->CallVoidMethod(output, write, buffer, 0, n);
        if (env->ExceptionCheck()) {
            error = exceptionText(env);
            ok = false;
            break;
        }
        sent += n;
        counter += n;
    }
    if (ok && sent == bytes) {
        callVoid(env, output, "close", "()V");
        const int code = callInt(env, connection, "getResponseCode", "()I", -1);
        if (code != 200) error = "HTTP " + std::to_string(code);
    }
    callVoid(env, connection, "disconnect", "()V");  // also ends an upload stopped half way
    return ok;
}

std::string platform::httpGet(const std::string& url, int timeoutMs) {
    JNIEnv* env = jni();
    Frame frame(env);
    std::string error;
    jobject connection = openConnection(env, url, timeoutMs, error);
    if (connection == nullptr || callInt(env, connection, "getResponseCode", "()I", -1) != 200) return "";
    jobject input = callObject(env, connection, "getInputStream", "()Ljava/io/InputStream;");
    jmethodID read = method(env, input, "read", "([B)I");
    jbyteArray buffer = env->NewByteArray(8192);
    std::string body;
    while (input != nullptr && read != nullptr && body.size() < 65536) {
        const int n = env->CallIntMethod(input, read, buffer);
        if (failed(env) || n < 0) break;
        std::vector<jbyte> bytes(static_cast<size_t>(n));
        env->GetByteArrayRegion(buffer, 0, n, bytes.data());
        body.append(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }
    callVoid(env, input, "close", "()V");
    callVoid(env, connection, "disconnect", "()V");
    return body;
}

void platform::threadExit() {
    if (attachment.attached) {
        vm->DetachCurrentThread();
        attachment.attached = false;
    }
    attachment.env = nullptr;
}

#else  // ---------------------------------------------------------------- Linux computer

#include <sys/utsname.h>

#include <fstream>

namespace {

std::string firstLine(const char* command) {
    std::string out;
    if (FILE* pipe = popen(command, "r")) {
        char line[512];
        if (fgets(line, sizeof line, pipe) != nullptr) out = line;
        pclose(pipe);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

}  // namespace

void platform::init() {}

DeviceDetails platform::device() {
    DeviceDetails d;
    utsname name{};
    uname(&name);
    d.maker = "Linux";
    d.model = name.nodename;
    d.android = name.release;
    d.abi = name.machine;
    return d;
}

WifiDetails platform::wifi() {
    // /proc/net/wireless: "wlan0: 0000   58.  -52.  -256 ..." (link quality, level in dBm).
    WifiDetails w;
    std::ifstream file("/proc/net/wireless");
    std::string line;
    while (std::getline(file, line)) {
        char name[32];
        float quality = 0, level = 0;
        int status = 0;
        if (sscanf(line.c_str(), " %31[^:]: %x %f %f", name, &status, &quality, &level) == 4) {
            w.connected = true;
            w.rssi = static_cast<int>(level);
        }
    }
    w.ssid = firstLine("iwgetid -r 2>/dev/null");
    return w;
}

LinkDetails platform::link() {
    LinkDetails l;
    std::ifstream routes("/proc/net/route");
    std::string line;
    while (std::getline(routes, line)) {
        char iface[32];
        unsigned destination = 1, gateway = 0;
        if (sscanf(line.c_str(), "%31s %x %x", iface, &destination, &gateway) == 3 && destination == 0 && gateway != 0) {
            l.known = true;
            l.interfaceName = iface;
            l.gateway = ((gateway & 255) << 24) | (((gateway >> 8) & 255) << 16) | (((gateway >> 16) & 255) << 8) | (gateway >> 24);
            l.transport = strncmp(iface, "wl", 2) == 0 ? "WIFI" : "ETHERNET";
            break;
        }
    }
    std::ifstream resolv("/etc/resolv.conf");
    while (std::getline(resolv, line)) {
        char server[64];
        if (sscanf(line.c_str(), "nameserver %63s", server) == 1) l.dns.push_back(server);
    }
    return l;
}

TrafficCounters platform::traffic() {
    TrafficCounters t;
    std::ifstream dev("/proc/net/dev");
    std::string line;
    while (std::getline(dev, line)) {
        const size_t colon = line.find(':');
        if (colon == std::string::npos || line.find("lo:") != std::string::npos) continue;
        long long rx = 0, tx = 0, skip = 0;
        if (sscanf(line.c_str() + colon + 1, "%lld %lld %lld %lld %lld %lld %lld %lld %lld", &rx, &skip, &skip, &skip, &skip, &skip, &skip, &skip, &tx) == 9) {
            t.totalRx += rx;
            t.totalTx += tx;
            t.known = true;
        }
    }
    t.appRx = t.appTx = -1;
    return t;
}

void platform::copyText(const std::string&) {}  // main.cpp uses raylib's clipboard on computers

// HTTPS through curl, reading or feeding its pipe chunk by chunk to count the bytes.
bool platform::httpDownload(const std::string& url, const std::atomic<bool>& stop, std::atomic<long long>& counter, std::string& error) {
    FILE* pipe = popen(("curl -s --fail --max-time 30 '" + url + "'").c_str(), "r");
    if (pipe == nullptr) {
        error = "curl not found";
        return false;
    }
    char buffer[65536];
    size_t total = 0, n;
    while (!stop && (n = fread(buffer, 1, sizeof buffer, pipe)) > 0) {
        counter += static_cast<long long>(n);
        total += n;
    }
    pclose(pipe);
    if (total == 0) error = "curl got nothing";
    return total > 0;
}

bool platform::httpUpload(const std::string& url, long long bytes, const std::atomic<bool>& stop, std::atomic<long long>& counter, std::string& error) {
    FILE* pipe = popen(("curl -s --fail --max-time 30 -o /dev/null -X POST -H 'Content-Type: application/octet-stream' --data-binary @- '" + url + "'").c_str(), "w");
    if (pipe == nullptr) {
        error = "curl not found";
        return false;
    }
    std::vector<char> noise(65536);
    uint32_t seed = 0x9E3779B9u;
    for (char& b : noise) {
        seed = seed * 1664525u + 1013904223u;
        b = static_cast<char>(seed >> 24);
    }
    long long sent = 0;
    while (!stop && sent < bytes) {
        const size_t n = fwrite(noise.data(), 1, static_cast<size_t>(std::min<long long>(65536, bytes - sent)), pipe);
        if (n == 0) break;
        sent += static_cast<long long>(n);
        counter += static_cast<long long>(n);
    }
    pclose(pipe);
    if (sent == 0) error = "curl upload failed";
    return sent > 0;
}

std::string platform::httpGet(const std::string& url, int timeoutMs) {
    std::string body;
    if (FILE* pipe = popen(("curl -s --fail --max-time " + std::to_string(timeoutMs / 1000 + 1) + " '" + url + "'").c_str(), "r")) {
        char buffer[4096];
        size_t n;
        while ((n = fread(buffer, 1, sizeof buffer, pipe)) > 0 && body.size() < 65536) body.append(buffer, n);
        pclose(pipe);
    }
    return body;
}

void platform::threadExit() {}

#endif
