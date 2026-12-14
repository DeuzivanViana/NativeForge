// One record per device address, updated by every advertisement or inquiry result: the last
// payload, RSSI statistics, the gaps between advertisements and an estimated distance.
#include "halo.h"

#include <algorithm>
#include <cmath>

namespace halo {

// ---------------------------------------------------------------- statistics

float Device::meanRssi() const { return packets ? static_cast<float>(sum / packets) : rssi; }

float Device::deviation() const {
    if (packets < 2) return 0;
    const double mean = sum / packets;
    return static_cast<float>(std::sqrt(std::max(0.0, sumSquares / packets - mean * mean)));
}

// The median resists the gaps left by advertisements the radio missed while on another channel.
float Device::intervalMs() const {
    if (intervalsMs.size() < 3) return -1;
    std::vector<float> sorted = intervalsMs;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
    return sorted[sorted.size() / 2];
}

// RSSI expected 1 m away: what a beacon announces, else the advertised TX power minus the
// ~41 dB a 2.4 GHz signal loses over its first metre, else a typical phone-class radio.
int Device::referencePower() const {
    if (analysis.hasMeasuredPower) return analysis.measuredPower;
    if (advert.hasTxPower) return advert.txPower - 41;
    if (last.txPower != 127) return last.txPower - 41;
    return -59;
}

bool Device::referenceIsMeasured() const {
    return analysis.hasMeasuredPower || advert.hasTxPower || last.txPower != 127;
}

// Log-distance path loss: rssi = ref - 10 n log10(d). A rough figure: bodies, walls and the
// antenna's orientation easily change it by a factor of two.
float Device::distance() const {
    if (smooth <= -127 || smooth >= 0) return -1;
    return std::pow(10.0f, (referencePower() - smooth) / (10.0f * kPathLossExponent));
}

std::string Device::title() const {
    if (!name.empty()) return name;
    if (!analysis.kind.empty()) return analysis.kind;
    if (!analysis.brand.empty()) return analysis.brand + " device";
    if (vendor != nullptr) return std::string(vendor) + " device";
    if (classOfDevice != 0) return minorClassName(classOfDevice).empty() ? majorClassName(classOfDevice) : minorClassName(classOfDevice);
    return "Unnamed";
}

// ---------------------------------------------------------------- registry

void Registry::add(const Observation& o) {
    std::lock_guard<std::mutex> guard(lock);
    stats.packets++;
    if (o.transport == kClassic) stats.classicReports++;
    else stats.leReports++;
    secondCount++;
    if (stats.started == 0) stats.started = o.time;

    auto found = std::find_if(devices.begin(), devices.end(), [&](const Device& d) { return d.address == o.address; });
    if (found == devices.end()) {
        Device d;
        d.address = o.address;
        d.firstSeen = o.time;
        d.minRssi = static_cast<float>(o.rssi);
        devices.push_back(std::move(d));
        found = devices.end() - 1;
    }
    Device& d = *found;
    if (o.transport == kLe && d.packets > 0 && (d.transports & kLe) && o.time > d.lastSeen) {
        d.intervalsMs.push_back(static_cast<float>((o.time - d.lastSeen) * 1000.0));
        if (d.intervalsMs.size() > kIntervalCount) d.intervalsMs.erase(d.intervalsMs.begin());
    }
    d.transports |= o.transport;
    d.lastSeen = o.time;
    d.packets++;

    if (o.transport == kLe) {
        if (o.payload != d.last.payload) {
            if (!d.last.payload.empty()) d.payloadChanges++;
            d.advert = parseAdvert(o.payload);
            const Analysis previous = d.analysis;
            d.analysis = analyze(d.advert);
            // Devices that interleave frames keep what they said before: the TLM frame of an
            // Eddystone UID beacon does not turn it into a "TLM" device, tags accumulate.
            d.analysis.tags |= previous.tags;
            const bool telemetry = d.analysis.kind.find("TLM") != std::string::npos;
            if (!previous.kind.empty() && (d.analysis.kind.empty() || telemetry)) d.analysis.kind = previous.kind;
            if (d.analysis.brand.empty()) d.analysis.brand = previous.brand;
            if (!d.analysis.hasMeasuredPower && previous.hasMeasuredPower) {
                d.analysis.hasMeasuredPower = true;
                d.analysis.measuredPower = previous.measuredPower;
            }
            for (const Finding& f : d.analysis.findings) {
                auto same = std::find_if(d.findings.begin(), d.findings.end(), [&](const Finding& g) { return g.title == f.title; });
                if (same != d.findings.end()) *same = f;
                else if (d.findings.size() < 8) d.findings.push_back(f);
            }
        }
    }
    if (o.hasClass) d.classOfDevice = o.classOfDevice;
    else if (d.advert.classOfDevice) d.classOfDevice = d.advert.classOfDevice;
    if (!o.name.empty()) d.name = o.name;
    else if (!d.advert.name.empty()) d.name = d.advert.name;
    d.bonded = o.bondState == 12;
    d.kind = addressKind(o.address, o.addressType, d.transports == kClassic || o.deviceType == 1);
    // Only public addresses come from the IEEE registry; random ones only look like a prefix.
    uint8_t mac[6];
    d.vendor = d.kind == AddressKind::Public && parseMac(o.address, mac) ? ouiVendor(mac) : nullptr;
    // A Classic result has no payload: keep the last advertisement's fields for dual-mode devices.
    if (o.transport == kClassic && !d.last.payload.empty()) {
        Observation merged = d.last;
        merged.rssi = o.rssi;
        merged.time = o.time;
        merged.hasClass = o.hasClass;
        merged.classOfDevice = o.classOfDevice;
        merged.bondState = o.bondState;
        d.last = merged;
    } else {
        d.last = o;
    }

    const float rssi = static_cast<float>(o.rssi);
    d.rssi = rssi;
    d.smooth = d.packets == 1 ? rssi : d.smooth + 0.25f * (rssi - d.smooth);  // EMA, ~4-packet memory
    d.minRssi = std::min(d.minRssi, rssi);
    d.maxRssi = std::max(d.maxRssi, rssi);
    d.sum += rssi;
    d.sumSquares += double(rssi) * rssi;
    d.samples.push_back({static_cast<float>(o.time - stats.started), rssi});
    const float horizon = static_cast<float>(o.time - stats.started) - kHistorySeconds;
    size_t old = 0;
    while (old < d.samples.size() && d.samples[old].time < horizon) old++;
    if (old > 0) d.samples.erase(d.samples.begin(), d.samples.begin() + old);
    version++;
}

uint64_t Registry::snapshot(uint64_t since, std::vector<Device>& out, ScanStats& outStats) {
    std::lock_guard<std::mutex> guard(lock);
    if (since == version) return version;
    out = devices;
    outStats = stats;
    return version;
}

void Registry::forget(double olderThan) {
    if (olderThan <= 0) return;
    std::lock_guard<std::mutex> guard(lock);
    const double limit = now() - olderThan;
    const size_t before = devices.size();
    devices.erase(std::remove_if(devices.begin(), devices.end(), [&](const Device& d) { return d.lastSeen < limit; }),
                  devices.end());
    if (devices.size() != before) version++;
}

void Registry::clear() {
    std::lock_guard<std::mutex> guard(lock);
    devices.clear();
    stats = ScanStats();
    secondCount = 0;
    version++;
}

void Registry::tick() {
    std::lock_guard<std::mutex> guard(lock);
    const double t = now();
    if (lastTick == 0) lastTick = t;
    if (t - lastTick < 1.0) return;
    stats.rate.push_back(static_cast<float>(secondCount / (t - lastTick)));
    if (stats.rate.size() > 90) stats.rate.erase(stats.rate.begin());
    secondCount = 0;
    lastTick = t;
    version++;
}

}  // namespace halo
