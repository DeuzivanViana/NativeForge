// A live dashboard of the phone: battery, processor, memory, storage and temperatures,
// drawn with Slint.
//
//  * dashboard.slint holds the whole user interface. NativeForge runs the Slint compiler on it
//    before building, which writes dashboard.h with a C++ class per exported component.
//  * device_stats.cpp reads the data from Android (JNI, NDK functions and Linux files).
//  * This file connects the two: a background thread reads the phone once a second and hands
//    the numbers to the user interface thread with slint::invoke_from_event_loop().
//
// slint_nativeforge.h runs Slint full screen in NativeForge's SDL3 host: Slint's software
// renderer draws only what changed, and taps arrive as pointer events.
#include "dashboard.h"
#include "device_stats.h"

#include <slint_nativeforge.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

// ---------------------------------------------------------------- formatting

static std::string format(const char* pattern, double value) {
    char text[64];
    std::snprintf(text, sizeof text, pattern, value);
    return text;
}

static std::string bytes(uint64_t value) {
    double gib = double(value) / (1024.0 * 1024.0 * 1024.0);
    return gib >= 100 ? format("%.0f GB", gib) : gib >= 1 ? format("%.1f GB", gib) : format("%.0f MB", gib * 1024);
}

static std::string duration(uint64_t seconds) {
    uint64_t days = seconds / 86400, hours = seconds / 3600 % 24, minutes = seconds / 60 % 60;
    if (days > 0) return std::to_string(days) + " d " + std::to_string(hours) + " h";
    if (hours > 0) return std::to_string(hours) + " h " + std::to_string(minutes) + " min";
    return std::to_string(minutes) + " min";
}

static const char* batteryState(int status) {
    switch (status) {
        case 2: return "Charging";
        case 3: return "Discharging";
        case 4: return "Not charging";
        case 5: return "Full";
        default: return "Unknown";
    }
}

static const char* batteryHealth(int health) {
    switch (health) {
        case 2: return "Good";
        case 3: return "Overheat";
        case 4: return "Dead";
        case 5: return "Over voltage";
        case 6: return "Failure";
        case 7: return "Cold";
        default: return "—";
    }
}

static const char* powerSource(int plugged) {
    switch (plugged) {
        case 1: return "AC CHARGER";
        case 2: return "USB";
        case 4: return "WIRELESS";
        case 8: return "DOCK";
        default: return "ON BATTERY";
    }
}

static const char* thermalStatus(int status) {
    static const char* names[] = {"Normal", "Light", "Moderate", "Severe", "Critical", "Emergency", "Shutdown"};
    return status >= 0 && status <= 6 ? names[status] : "Not reported";
}

// ---------------------------------------------------------------- CPU history graph

// The last 60 readings as SVG path commands in a 100 × 100 box (y grows downwards).
class History {
public:
    void add(float value) {
        values_.push_back(std::clamp(value, 0.0f, 1.0f));
        if (values_.size() > kSize) values_.pop_front();
    }
    std::string line() const {
        std::string path;
        for (size_t i = 0; i < values_.size(); ++i) path += (i == 0 ? "M " : " L ") + point(i);
        return path;
    }
    // The same line closed along the bottom edge, for the gradient under it.
    std::string area() const {
        if (values_.empty()) return "";
        return line() + " L " + format("%.2f", x(values_.size() - 1)) + " 100 L " + format("%.2f", x(0)) + " 100 Z";
    }

private:
    static constexpr size_t kSize = 60;
    std::deque<float> values_;
    // Newest reading on the right edge.
    double x(size_t i) const { return 100.0 * double(kSize - values_.size() + i) / double(kSize - 1); }
    std::string point(size_t i) const { return format("%.2f", x(i)) + " " + format("%.2f", 96.0 - 88.0 * values_[i]); }
};

// ---------------------------------------------------------------- snapshot -> user interface

static void show(Dashboard& ui, const Snapshot& s, History& history, const std::string& display, bool tick) {
    auto& stats = ui.global<Stats>();

    std::string maker = s.device.manufacturer;
    if (!maker.empty()) maker[0] = char(std::toupper(static_cast<unsigned char>(maker[0])));
    std::string name = s.device.model.rfind(maker, 0) == 0 ? s.device.model : maker + " " + s.device.model;
    stats.set_device(DeviceInfo{
        .name = name.size() > 1 ? slint::SharedString(name) : "This device",
        .android = s.device.sdk > 0 ? slint::SharedString("Android " + s.device.android_release + " · API " + std::to_string(s.device.sdk))
                                    : slint::SharedString("Desktop preview"),
        .chip = slint::SharedString((s.device.chip.empty() ? std::string() : s.device.chip + " · ") +
                                    std::to_string(s.device.core_count) + " CORES"),
        .display = slint::SharedString(display),
        .uptime = slint::SharedString(duration(s.device.uptime_seconds)),
    });

    const BatteryStats& b = s.battery;
    bool charging = b.status == 2 || b.status == 5;
    stats.set_battery(BatteryInfo{
        .level = b.percent >= 0 ? b.percent / 100.0f : 0.0f,
        .percent = b.percent >= 0 ? slint::SharedString(std::to_string(b.percent)) : "—",
        .state = batteryState(b.status),
        .charging = charging,
        .temperature = b.celsius > -273 ? slint::SharedString(format("%.1f °C", b.celsius)) : "—",
        .voltage = b.millivolts > 0 ? slint::SharedString(format("%.2f V", b.millivolts / 1000.0)) : "—",
        .current = b.has_current ? slint::SharedString(format("%+.0f mA", b.milliamps)) : "—",
        .health = batteryHealth(b.health),
        .source = powerSource(b.plugged),
        .technology = b.technology.empty() ? slint::SharedString("—") : slint::SharedString(b.technology),
    });

    history.add(s.cpu.usage);
    auto cores = std::make_shared<slint::VectorModel<CoreLoad>>();
    double khz = 0;
    int online = 0;
    for (const CoreStats& core : s.cpu.cores) {
        float load = core.max_khz > core.min_khz ? float(core.current_khz - core.min_khz) / float(core.max_khz - core.min_khz) : 0.0f;
        cores->push_back(CoreLoad{.load = std::clamp(load, 0.0f, 1.0f), .online = core.online});
        if (core.online) { khz += core.current_khz; ++online; }
    }
    stats.set_cpu(CpuInfo{
        .usage = s.cpu.usage,
        .percent = slint::SharedString(format("%.0f", s.cpu.usage * 100.0)),
        .method = s.cpu.from_proc_stat ? "BUSY TIME · /proc/stat" : "ESTIMATED FROM CORE CLOCKS",
        .history = slint::SharedString(history.line()),
        .history_fill = slint::SharedString(history.area()),
        .frequency = online > 0 ? slint::SharedString(format("%.2f GHz average", khz / online / 1e6)) : "Clock not readable",
        .cores = cores,
    });

    const MemoryStats& m = s.memory;
    uint64_t used = m.total > m.available ? m.total - m.available : 0;
    float ram = m.total > 0 ? float(used) / float(m.total) : 0.0f;
    uint64_t swapUsed = m.swap_total > m.swap_free ? m.swap_total - m.swap_free : 0;
    stats.set_memory(MemoryInfo{
        .ram = ram,
        .ram_used = slint::SharedString(bytes(used)),
        .ram_total = slint::SharedString(bytes(m.total)),
        .ram_percent = slint::SharedString(format("%.0f", ram * 100.0)),
        .available = slint::SharedString(bytes(m.available)),
        .swap = m.swap_total > 0 ? float(swapUsed) / float(m.swap_total) : 0.0f,
        .swap_text = m.swap_total > 0 ? slint::SharedString(bytes(swapUsed) + " / " + bytes(m.swap_total)) : "None",
    });

    const StorageStats& st = s.storage;
    stats.set_storage(StorageInfo{
        .used = st.total > 0 ? float(st.total - st.free) / float(st.total) : 0.0f,
        .used_text = slint::SharedString(bytes(st.total - st.free)),
        .free_text = slint::SharedString(bytes(st.free)),
        .total_text = slint::SharedString(bytes(st.total) + " INTERNAL"),
    });

    auto sensors = std::make_shared<slint::VectorModel<Sensor>>();
    // The battery temperature from the broadcast is the one sensor every phone reports.
    bool hasBattery = false;
    for (const SensorReading& r : s.thermal.sensors) hasBattery |= r.name == "Battery";
    std::vector<SensorReading> readings = s.thermal.sensors;
    if (!hasBattery && b.celsius > -273) readings.push_back({"Battery", b.celsius});
    for (const SensorReading& r : readings) {
        sensors->push_back(Sensor{
            .name = slint::SharedString(r.name),
            .value = slint::SharedString(format("%.1f °C", r.celsius)),
            .level = std::clamp((r.celsius - 20.0f) / 70.0f, 0.0f, 1.0f),
        });
    }
    stats.set_thermal(ThermalInfo{
        .status = thermalStatus(s.thermal.status),
        .level = s.thermal.status,
        .headroom = s.thermal.headroom >= 0 ? slint::SharedString(format("HEADROOM %.0f%%", s.thermal.headroom * 100.0)) : "",
        .sensors = sensors,
    });

    std::time_t now = std::time(nullptr);
    char clock[16];
    std::strftime(clock, sizeof clock, "%H:%M:%S", std::localtime(&now));
    stats.set_clock(clock);
    stats.set_tick(tick);
}

// "1080 × 2400 · 120 Hz · 420 dpi" for the screen the window is on.
static std::string displayText() {
    SDL_Window* window = slint_nativeforge::sdl_window();
    const SDL_DisplayMode* mode = window ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : nullptr;
    if (!mode) return "—";
    float density = SDL_GetWindowDisplayScale(window);
    int w = int(mode->w * mode->pixel_density), h = int(mode->h * mode->pixel_density);
    std::string text = std::to_string(w) + " × " + std::to_string(h);
    if (mode->refresh_rate > 0) text += format(" · %.0f Hz", mode->refresh_rate);
    return text + format(" · %.0f dpi", density * 160.0);
}

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;
    if (!slint_nativeforge::init()) return 1;

    auto ui = Dashboard::create();

    // Keep the cards clear of the status bar, the camera cutout and the navigation bar.
    auto applyInsets = [weak = slint::ComponentWeakHandle<Dashboard>(ui)](slint_nativeforge::Insets insets) {
        if (auto ui = weak.lock()) {
            (*ui)->set_inset_top(insets.top);
            (*ui)->set_inset_bottom(insets.bottom);
            (*ui)->set_inset_left(insets.left);
            (*ui)->set_inset_right(insets.right);
        }
    };
    applyInsets(slint_nativeforge::insets());
    slint_nativeforge::on_insets_changed(applyInsets);

    // The first reading before the window shows, so it never appears empty.
    StatsReader reader;
    History history;
    std::string display = displayText();
    show(*ui, reader.read(), history, display, true);

    // The background thread: reading /sys and calling Java can take a few milliseconds, which
    // would make scrolling stutter on the user interface thread.
    std::mutex mutex;
    std::condition_variable wake;
    bool stop = false;
    // The newest reading not shown yet. While the app is in the background the user interface
    // thread sleeps; keeping one reading (not one per second) keeps memory flat meanwhile.
    std::optional<Snapshot> latest;
    bool tick = true;  // flipped on the user interface thread: the "live" dot pulses
    std::thread worker([&, weak = slint::ComponentWeakHandle<Dashboard>(ui)] {
        std::unique_lock lock(mutex);
        while (!wake.wait_for(lock, std::chrono::seconds(1), [&] { return stop; })) {
            lock.unlock();
            Snapshot snapshot = reader.read();
            lock.lock();
            bool queued = latest.has_value();
            latest = std::move(snapshot);
            if (queued) continue;  // the user interface thread has not taken the last one yet
            // Slint objects belong to the user interface thread: hand the data over to it.
            slint::invoke_from_event_loop([&, weak] {
                std::optional<Snapshot> next;
                {
                    std::lock_guard taken(mutex);
                    next.swap(latest);
                }
                tick = !tick;
                if (auto ui = weak.lock(); ui && next) show(**ui, *next, history, display, tick);
            });
        }
    });

    ui->run();  // returns when the app is closed

    {
        std::lock_guard lock(mutex);
        stop = true;
    }
    wake.notify_one();
    worker.join();
    return 0;
}
