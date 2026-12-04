// Reads the phone's live data: battery, processor, memory, storage and temperatures.
//
// Android hands this information out in several places, and device_stats.cpp shows each way:
//  * Java APIs through JNI: the sticky ACTION_BATTERY_CHANGED broadcast, BatteryManager
//    (current draw) and PowerManager (thermal status and headroom).
//  * Linux files: /proc/meminfo, /proc/stat, /sys/devices/system/cpu and /sys/class/thermal.
//  * NDK C functions: system properties (<sys/system_properties.h>) and statvfs().
//
// Nothing here touches the user interface, so it can run on a background thread.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct BatteryStats {
    int percent = -1;        // -1: unknown
    int status = 0;          // BatteryManager.BATTERY_STATUS_*: 2 charging, 3 discharging, 4 not charging, 5 full
    int plugged = 0;         // BATTERY_PLUGGED_*: 1 AC, 2 USB, 4 wireless, 8 dock; 0 on battery
    int health = 0;          // BATTERY_HEALTH_*: 2 good, 3 overheat, 4 dead, 5 over voltage, 7 cold
    float celsius = -1000;   // below -273: unknown
    int millivolts = -1;
    bool has_current = false;
    int milliamps = 0;       // positive while charging
    std::string technology;  // "Li-ion"
};

struct CoreStats {
    bool online = false;
    int current_khz = 0;
    int min_khz = 0;
    int max_khz = 0;
};

struct CpuStats {
    float usage = 0;           // 0 to 1
    bool from_proc_stat = false; // false: estimated from the core clocks
    std::vector<CoreStats> cores;
};

struct MemoryStats {
    uint64_t total = 0, available = 0;  // bytes
    uint64_t swap_total = 0, swap_free = 0;
};

struct StorageStats {
    uint64_t total = 0, free = 0;  // bytes
};

struct SensorReading {
    std::string name;  // "CPU", "GPU", "Battery"...
    float celsius = 0;
};

struct ThermalStats {
    int status = -1;          // PowerManager.THERMAL_STATUS_*: 0 none ... 6 shutdown; -1 unknown
    float headroom = -1;      // 1.0 means throttling starts; below 0: unknown
    std::vector<SensorReading> sensors;
};

struct DeviceStats {
    std::string manufacturer, model, android_release, chip;
    int sdk = 0;
    int core_count = 0;
    uint64_t uptime_seconds = 0;
};

struct Snapshot {
    DeviceStats device;
    BatteryStats battery;
    CpuStats cpu;
    MemoryStats memory;
    StorageStats storage;
    ThermalStats thermal;
};

class StatsReader {
public:
    StatsReader();
    // One reading of everything. Call it about once a second: CPU usage is measured between calls.
    Snapshot read();

private:
    struct Zone {
        std::string path;   // .../thermal_zoneN/temp
        std::string group;  // "CPU", "GPU"...
    };
    std::vector<Zone> zones_;
    uint64_t last_busy_ = 0, last_total_ = 0;
    float last_headroom_ = -1;

    DeviceStats device() const;
    BatteryStats battery() const;
    CpuStats cpu();
    MemoryStats memory() const;
    StorageStats storage() const;
    ThermalStats thermal();
};
