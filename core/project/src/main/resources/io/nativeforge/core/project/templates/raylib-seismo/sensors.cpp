// The sensor hub. On Android a worker thread prepares its own ALooper, attaches a sensor event
// queue to it and sleeps in ALooper_pollOnce() until readings arrive, so sampling never waits
// for a frame to be drawn and fast sensors (400+ Hz) lose nothing. The UI thread changes what
// is wanted and wakes the looper with ALooper_wake(); readings travel back in a vector that
// drain() swaps out under a mutex. On a computer the hub simulates a few sensors instead.
#include "seismo.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <unistd.h>
#include <mutex>
#include <random>
#include <thread>

#ifdef __ANDROID__
#include <android/looper.h>
#include <android/sensor.h>
#endif

namespace seismo {

ChannelLayout layoutFor(int type) {
    switch (type) {
        case 1:   // accelerometer
        case 9:   // gravity
        case 10:  // linear acceleration
            return {3, "m/s\xc2\xb2", {"x", "y", "z"}};
        case 2: return {3, "\xc2\xb5T", {"x", "y", "z"}};  // magnetic field
        case 4: return {3, "rad/s", {"x", "y", "z"}};       // gyroscope
        case 5: return {1, "lx", {"light"}};
        case 6: return {1, "hPa", {"pressure"}};
        case 8: return {1, "cm", {"distance"}};
        case 11:  // rotation vector
        case 15:  // game rotation vector
        case 20:  // geomagnetic rotation vector
            return {4, "", {"x", "y", "z", "w"}};
        case 12: return {1, "%", {"humidity"}};
        case 13: return {1, "\xc2\xb0" "C", {"temp"}};
        case 14: return {6, "\xc2\xb5T", {"x", "y", "z", "bias x", "bias y", "bias z"}};
        case 16: return {6, "rad/s", {"x", "y", "z", "drift x", "drift y", "drift z"}};
        case 18: return {1, "", {"step"}};
        case 19: return {1, "steps", {"steps"}};
        case 21: return {1, "bpm", {"heart"}};
        case 35: return {6, "m/s\xc2\xb2", {"x", "y", "z", "bias x", "bias y", "bias z"}};
        default: return {3, "", {"v0", "v1", "v2"}};
    }
}

#ifdef __ANDROID__
// "android.sensor.linear_acceleration" -> "linear acceleration"
static std::string prettyType(const char* raw, int type) {
    std::string name = raw != nullptr ? raw : "";
    if (name.rfind("android.sensor.", 0) == 0) name = name.substr(15);
    std::replace(name.begin(), name.end(), '_', ' ');
    return name.empty() ? "type " + std::to_string(type) : name;
}
#endif

static void fillLayout(SensorInfo& info) {
    ChannelLayout layout = layoutFor(info.type);
    info.channels = layout.channels;
    info.unit = layout.unit;
    info.labels = layout.labels;
}

struct SensorHub::Impl {
    std::vector<SensorInfo> sensors;
    mutable std::mutex lock;  // guards everything below
    std::vector<Sample> pending;
    std::vector<std::pair<int, int>> wanted;
    bool paused = false;
    FILE* file = nullptr;
    int recordSensor = -1;
    int64_t recordStart = -1;
    Recording record;
    std::atomic<bool> quit{false};
    std::thread thread;
#ifdef __ANDROID__
    ASensorManager* manager = nullptr;
    ALooper* looper = nullptr;
#endif

    // What the worker should have on: nothing while paused, except a sensor being recorded.
    std::vector<std::pair<int, int>> target() {
        std::lock_guard<std::mutex> guard(lock);
        if (!paused) return wanted;
        std::vector<std::pair<int, int>> keep;
        for (const auto& w : wanted)
            if (w.first == recordSensor && file != nullptr) keep.push_back(w);
        return keep;
    }

    // Called by the worker with a batch: queue for the UI and append to the recording.
    void deliver(const Sample* samples, size_t count) {
        std::lock_guard<std::mutex> guard(lock);
        // Nobody drains while the app is in the background: keep the newest readings only.
        if (pending.size() > 400000) pending.erase(pending.begin(), pending.begin() + 200000);
        pending.insert(pending.end(), samples, samples + count);
        if (file == nullptr) return;
        for (size_t i = 0; i < count; i++) {
            const Sample& s = samples[i];
            if (s.sensor != recordSensor) continue;
            if (recordStart < 0) recordStart = s.time;
            std::fprintf(file, "%.6f", (double)(s.time - recordStart) / 1e9);
            for (int c = 0; c < sensors[s.sensor].channels; c++) std::fprintf(file, ",%.7g", s.v[c]);
            std::fputc('\n', file);
            record.rows++;
        }
        if (std::ferror(file)) {
            record.error = "write failed (storage full?)";
            std::fclose(file);
            file = nullptr;
            record.active = false;
        }
    }

    void run();
    void wake();  // makes the worker look at wanted/paused now
};

#ifdef __ANDROID__

static constexpr int kLooperId = 3;

SensorHub::SensorHub() : impl_(new Impl) {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    impl_->manager = ASensorManager_getInstance();  // ...ForPackage() needs API 26
#pragma clang diagnostic pop
    if (impl_->manager != nullptr) {
        ASensorList list = nullptr;
        int count = ASensorManager_getSensorList(impl_->manager, &list);
        for (int i = 0; i < count; i++) {
            const ASensor* s = list[i];
            SensorInfo info;
            info.index = static_cast<int>(impl_->sensors.size());
            info.type = ASensor_getType(s);
            info.name = ASensor_getName(s) ? ASensor_getName(s) : "?";
            info.vendor = ASensor_getVendor(s) ? ASensor_getVendor(s) : "";
            info.typeName = prettyType(ASensor_getStringType(s), info.type);
            info.resolution = ASensor_getResolution(s);
            info.minDelayUs = ASensor_getMinDelay(s);
            info.fifoMax = ASensor_getFifoMaxEventCount(s);
            info.fifoReserved = ASensor_getFifoReservedEventCount(s);
            switch (ASensor_getReportingMode(s)) {
                case AREPORTING_MODE_ON_CHANGE: info.reporting = Reporting::OnChange; break;
                case AREPORTING_MODE_ONE_SHOT: info.reporting = Reporting::OneShot; break;
                case AREPORTING_MODE_SPECIAL_TRIGGER: info.reporting = Reporting::Special; break;
                default: info.reporting = Reporting::Continuous; break;
            }
            info.wakeUp = ASensor_isWakeUpSensor(s);
            info.handle = s;
            fillLayout(info);
            impl_->sensors.push_back(std::move(info));
        }
    }
    impl_->thread = std::thread([this] { impl_->run(); });
}

void SensorHub::Impl::run() {
    // ALLOW_NON_CALLBACKS: the queue is identified by kLooperId instead of a callback.
    ALooper* own = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    ALooper_acquire(own);
    ASensorEventQueue* queue = manager != nullptr ? ASensorManager_createEventQueue(manager, own, kLooperId, nullptr, nullptr) : nullptr;
    {
        std::lock_guard<std::mutex> guard(lock);
        looper = own;
    }
    std::vector<std::pair<int, int>> enabled;
    ASensorEvent events[64];
    Sample batch[64];
    while (!quit.load()) {
        std::vector<std::pair<int, int>> next = target();
        if (queue != nullptr && next != enabled) {
            for (const auto& e : enabled)
                if (std::find(next.begin(), next.end(), e) == next.end()) ASensorEventQueue_disableSensor(queue, static_cast<const ASensor*>(sensors[e.first].handle));
            for (const auto& n : next) {
                if (std::find(enabled.begin(), enabled.end(), n) != enabled.end()) continue;
                const ASensor* s = static_cast<const ASensor*>(sensors[n.first].handle);
                ASensorEventQueue_enableSensor(queue, s);
                // A period below the sensor's minimum is raised to it by Android.
                ASensorEventQueue_setEventRate(queue, s, std::max(n.second, sensors[n.first].minDelayUs));
            }
            enabled = next;
        }
        int id = ALooper_pollOnce(500, nullptr, nullptr, nullptr);  // woken early by want()/pause()
        if (id != kLooperId || queue == nullptr) continue;
        ssize_t got;
        while ((got = ASensorEventQueue_getEvents(queue, events, 64)) > 0) {
            size_t used = 0;
            for (ssize_t i = 0; i < got; i++) {
                const ASensorEvent& e = events[i];
                int index = -1;  // the enabled sensor of this type
                for (const auto& on : enabled)
                    if (sensors[on.first].type == e.type) index = on.first;
                if (index < 0) continue;
                Sample& s = batch[used++];
                s.sensor = index;
                s.time = e.timestamp;
                s.v.fill(0);
                if (e.type == ASENSOR_TYPE_STEP_COUNTER) s.v[0] = static_cast<float>(e.u64.step_counter);
                else
                    for (int c = 0; c < sensors[index].channels; c++) s.v[c] = e.data[c];
            }
            deliver(batch, used);
        }
    }
    if (queue != nullptr) {
        for (const auto& e : enabled) ASensorEventQueue_disableSensor(queue, static_cast<const ASensor*>(sensors[e.first].handle));
        ASensorManager_destroyEventQueue(manager, queue);
    }
    std::lock_guard<std::mutex> guard(lock);
    looper = nullptr;
    ALooper_release(own);
}

void SensorHub::Impl::wake() {
    std::lock_guard<std::mutex> guard(lock);
    if (looper != nullptr) ALooper_wake(looper);
}

#else  // a computer: simulated sensors, so the program runs and can be tried anywhere

namespace {
struct Simulated {
    int type;
    const char* name;
    int minDelayUs;
    Reporting reporting;
};
const Simulated kSimulated[] = {
    {1, "Simulated accelerometer", 2500, Reporting::Continuous},
    {4, "Simulated gyroscope", 2500, Reporting::Continuous},
    {2, "Simulated magnetometer", 10000, Reporting::Continuous},
    {9, "Simulated gravity", 5000, Reporting::Continuous},
    {6, "Simulated barometer", 40000, Reporting::Continuous},
    {5, "Simulated light sensor", 0, Reporting::OnChange},
};
}  // namespace

SensorHub::SensorHub() : impl_(new Impl) {
    for (const Simulated& s : kSimulated) {
        SensorInfo info;
        info.index = static_cast<int>(impl_->sensors.size());
        info.type = s.type;
        info.name = s.name;
        info.vendor = "Seismo";
        static const char* const kTypeNames[] = {"", "accelerometer", "magnetic field", "", "gyroscope", "light", "pressure", "", "", "gravity"};
        info.typeName = kTypeNames[s.type];
        info.resolution = 0.0012f;
        info.minDelayUs = s.minDelayUs;
        info.reporting = s.reporting;
        fillLayout(info);
        impl_->sensors.push_back(std::move(info));
    }
    impl_->thread = std::thread([this] { impl_->run(); });
}

void SensorHub::Impl::run() {
    using namespace std::chrono;
    std::mt19937 random(7);
    std::normal_distribution<float> noise(0.0f, 1.0f);
    const auto start = steady_clock::now();
    std::vector<int64_t> next(sensors.size(), 0);
    std::vector<Sample> batch;
    while (!quit.load()) {
        std::this_thread::sleep_for(milliseconds(4));
        const int64_t now = duration_cast<nanoseconds>(steady_clock::now() - start).count();
        batch.clear();
        for (const auto& w : target()) {
            const SensorInfo& info = sensors[w.first];
            int64_t period = 1000LL * std::max({w.second, info.minDelayUs, 1000});
            if (info.reporting == Reporting::OnChange) period = 250000000;
            if (next[w.first] == 0 || next[w.first] < now - 200000000) next[w.first] = now;
            for (; next[w.first] <= now; next[w.first] += period) {
                const double t = next[w.first] / 1e9;
                const double tau = 2 * 3.14159265358979;
                Sample s;
                s.sensor = w.first;
                s.time = next[w.first];
                switch (info.type) {
                    case 1:  // a phone on a table next to a 25 Hz motor, nudged now and then
                        s.v[0] = 0.25f * std::sin(tau * 1.3 * t) + 0.02f * noise(random);
                        s.v[1] = 0.15f * std::sin(tau * 7 * t) + 0.02f * noise(random);
                        s.v[2] = 9.81f + 0.4f * std::sin(tau * 25 * t) + 0.03f * noise(random);
                        break;
                    case 4:
                        for (int c = 0; c < 3; c++) s.v[c] = 0.05f * std::sin(tau * (0.5 + c) * t) + 0.003f * noise(random);
                        break;
                    case 2:
                        s.v[0] = 18 + 0.3f * noise(random);
                        s.v[1] = 12 + 0.3f * noise(random);
                        s.v[2] = -38 + 0.3f * noise(random);
                        break;
                    case 9:
                        s.v[0] = 0.8f * std::sin(tau * 0.05 * t);
                        s.v[1] = 0.5f;
                        s.v[2] = 9.76f;
                        break;
                    case 6: s.v[0] = 1013.25f + 0.02f * noise(random); break;
                    default: s.v[0] = 320 + 40 * std::sin(tau * 0.2 * t); break;
                }
                batch.push_back(s);
            }
        }
        if (!batch.empty()) deliver(batch.data(), batch.size());
    }
}

void SensorHub::Impl::wake() {}  // the simulation looks every 4 ms

#endif

SensorHub::~SensorHub() {
    impl_->quit.store(true);
    impl_->wake();
    if (impl_->thread.joinable()) impl_->thread.join();
    stopRecording();
}

const std::vector<SensorInfo>& SensorHub::list() const { return impl_->sensors; }

int SensorHub::findDefault(int type) const {
#ifdef __ANDROID__
    if (impl_->manager != nullptr) {
        const ASensor* s = ASensorManager_getDefaultSensor(impl_->manager, type);
        for (const SensorInfo& info : impl_->sensors)
            if (info.handle == s && s != nullptr) return info.index;
    }
#endif
    for (const SensorInfo& info : impl_->sensors)
        if (info.type == type && !info.wakeUp) return info.index;
    return -1;
}

void SensorHub::want(const std::vector<std::pair<int, int>>& sensors) {
    std::vector<std::pair<int, int>> clean;
    for (const auto& s : sensors) {
        if (s.first < 0 || s.first >= static_cast<int>(impl_->sensors.size()) || !impl_->sensors[s.first].streamable()) continue;
        bool sameType = false;  // readings are told apart by type
        for (const auto& c : clean) sameType |= impl_->sensors[c.first].type == impl_->sensors[s.first].type;
        if (!sameType) clean.push_back(s);
    }
    {
        std::lock_guard<std::mutex> guard(impl_->lock);
        if (clean == impl_->wanted) return;
        impl_->wanted = clean;
    }
    impl_->wake();
}

void SensorHub::drain(std::vector<Sample>& out) {
    out.clear();
    std::lock_guard<std::mutex> guard(impl_->lock);
    std::swap(out, impl_->pending);
}

void SensorHub::pause(bool paused) {
    {
        std::lock_guard<std::mutex> guard(impl_->lock);
        impl_->paused = paused;
    }
    impl_->wake();
}

bool SensorHub::startRecording(int sensor, const std::string& folder, std::string& error) {
    stopRecording();
    if (sensor < 0 || sensor >= static_cast<int>(impl_->sensors.size())) {
        error = "no sensor";
        return false;
    }
    const SensorInfo& info = impl_->sensors[sensor];
    char stamp[32];
    std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &local);
    std::string type = info.typeName;
    std::replace(type.begin(), type.end(), ' ', '-');
    std::string path = folder + "/seismo-" + type + "-" + stamp + ".csv";
    // open() + fdopen(): raylib wraps fopen() on Android to look in the APK's assets first.
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    FILE* file = fd >= 0 ? fdopen(fd, "w") : nullptr;
    if (file == nullptr) {
        if (fd >= 0) close(fd);
        error = path + ": " + std::strerror(errno);
        return false;
    }
    std::fprintf(file, "# Seismo recording: %s (%s), %s\n", info.name.c_str(), info.vendor.c_str(), info.typeName.c_str());
    std::fprintf(file, "time_s");
    for (int c = 0; c < info.channels; c++) std::fprintf(file, ",%s%s%s%s", info.labels[c], *info.unit ? " (" : "", info.unit, *info.unit ? ")" : "");
    std::fputc('\n', file);
    std::lock_guard<std::mutex> guard(impl_->lock);
    impl_->file = file;
    impl_->recordSensor = sensor;
    impl_->recordStart = -1;
    impl_->record = Recording{true, path, "", 0};
    return true;
}

void SensorHub::stopRecording() {
    std::lock_guard<std::mutex> guard(impl_->lock);
    if (impl_->file != nullptr) std::fclose(impl_->file);
    impl_->file = nullptr;
    impl_->record.active = false;
}

Recording SensorHub::recording() const {
    std::lock_guard<std::mutex> guard(impl_->lock);
    return impl_->record;
}

}  // namespace seismo
