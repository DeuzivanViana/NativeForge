// Simulated devices for DEMO mode, phones without Bluetooth, emulators and computers. Each one
// sends real advertising bytes in a well-known format, so everything after the radio (parser,
// decoders, statistics, drawing) runs exactly as with live scans. Names and identifiers are
// made up.
#include "halo.h"

#include <cmath>
#include <cstring>
#include <random>

namespace halo::demo {

namespace {

struct Simulated {
    const char* address;
    int addressType;   // 0 public, 1 random
    int transport;
    float baseRssi;    // mean RSSI
    float intervalMs;
    float appears, leaves;  // seconds after start; leaves < 0: stays
    int deviceType;
    uint32_t classOfDevice;
    const char* name;  // what Android reports (the cached name), may be empty
    Bytes (*payload)(float t);
    bool connectable;
    int primaryPhy, secondaryPhy;
    bool legacy;
    // state
    float rssi = 0, drift = 0, next = 0;
};

void ad(Bytes& out, uint8_t type, std::initializer_list<uint8_t> data) {
    out.push_back(static_cast<uint8_t>(data.size() + 1));
    out.push_back(type);
    out.insert(out.end(), data.begin(), data.end());
}

void adText(Bytes& out, uint8_t type, const char* text) {
    out.push_back(static_cast<uint8_t>(strlen(text) + 1));
    out.push_back(type);
    out.insert(out.end(), text, text + strlen(text));
}

void adBytes(Bytes& out, uint8_t type, const Bytes& data) {
    out.push_back(static_cast<uint8_t>(data.size() + 1));
    out.push_back(type);
    out.insert(out.end(), data.begin(), data.end());
}

Bytes iBeacon(float) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0xFF, {0x4C, 0x00, 0x02, 0x15, 0xF7, 0x82, 0x6D, 0xA6, 0x4F, 0xA2, 0x4E, 0x98, 0x80, 0x24, 0xBC, 0x5B, 0x71,
                 0xE0, 0x89, 0x3E, 0x00, 0x2A, 0x01, 0x07, 0xC3});
    return b;
}

Bytes eddystone(float t) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0x03, {0xAA, 0xFE});
    if (static_cast<int>(t * 2) % 3 == 0) {  // TLM every third frame
        const int temperature = static_cast<int>((21.5 + std::sin(t / 30) * 0.8) * 256);
        const uint32_t count = static_cast<uint32_t>(t * 3 + 120000), uptime = static_cast<uint32_t>(t * 10 + 8640000);
        ad(b, 0x16, {0xAA, 0xFE, 0x20, 0x00, 0x0B, 0x9A, static_cast<uint8_t>(temperature >> 8), static_cast<uint8_t>(temperature),
                     static_cast<uint8_t>(count >> 24), static_cast<uint8_t>(count >> 16), static_cast<uint8_t>(count >> 8),
                     static_cast<uint8_t>(count), static_cast<uint8_t>(uptime >> 24), static_cast<uint8_t>(uptime >> 16),
                     static_cast<uint8_t>(uptime >> 8), static_cast<uint8_t>(uptime)});
    } else {
        ad(b, 0x16, {0xAA, 0xFE, 0x00, 0xEE, 0x8B, 0x0C, 0xA7, 0x50, 0xE1, 0x8C, 0x72, 0x3D, 0x91, 0x4F, 0x00, 0x00, 0x00,
                     0x00, 0x13, 0x37, 0x00, 0x00});
    }
    return b;
}

Bytes eddystoneUrl(float) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0x03, {0xAA, 0xFE});
    ad(b, 0x16, {0xAA, 0xFE, 0x10, 0xEB, 0x03, 'e', 'x', 'a', 'm', 'p', 'l', 'e', 0x07});
    return b;
}

Bytes findMy(float) {
    Bytes b;
    Bytes data = {0x4C, 0x00, 0x12, 0x19, 0x10};
    for (int i = 0; i < 22; i++) data.push_back(static_cast<uint8_t>(0x9E ^ (i * 37)));
    data.push_back(0x01);
    data.push_back(0x00);
    adBytes(b, 0xFF, data);
    return b;
}

Bytes nearbyInfo(float t) {
    Bytes b;
    ad(b, 0x01, {0x1A});
    ad(b, 0x0A, {0xF4});
    ad(b, 0xFF, {0x4C, 0x00, 0x10, 0x05, static_cast<uint8_t>(0x18 | ((static_cast<int>(t / 20) % 2) ? 0x07 : 0x03)), 0x1C,
                 0x71, 0x5D, 0x2E});
    return b;
}

Bytes earbuds(float t) {
    Bytes b;
    const uint8_t battery = static_cast<uint8_t>(0x98 - static_cast<int>(t / 120));
    ad(b, 0xFF, {0x4C, 0x00, 0x07, 0x17, 0x01, 0x14, 0x20, 0x2B, battery, 0x94, 0x8F, 0x01, 0x00, 0x05, 0x3E, 0xA1,
                 0x0B, 0x77, 0x44, 0xD2, 0x91, 0x10, 0x9C, 0xE3, 0x55, 0x0A, 0x38});
    return b;
}

Bytes swiftPairMouse(float) {
    Bytes b;
    ad(b, 0x01, {0x05});
    ad(b, 0x19, {0xC2, 0x03});
    ad(b, 0x03, {0x12, 0x18});
    ad(b, 0xFF, {0x06, 0x00, 0x03, 0x00, 0x80, 'T', 'r', 'a', 'v', 'e', 'l', ' ', 'M', 'o', 'u', 's', 'e'});
    return b;
}

Bytes fastPairHeadphones(float) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0x16, {0x2C, 0xFE, 0x0E, 0x30, 0xC3});
    ad(b, 0x0A, {0xF6});
    return b;
}

Bytes ruuvi(float t) {
    Bytes b;
    ad(b, 0x01, {0x06});
    const int temperature = static_cast<int>((4.2 + std::sin(t / 40) * 0.6) / 0.005);
    const int humidity = static_cast<int>((83.0 + std::cos(t / 55) * 2) / 0.0025);
    const int pressure = 100830 - 50000;
    const uint16_t sequence = static_cast<uint16_t>(t);
    ad(b, 0xFF, {0x99, 0x04, 0x05, static_cast<uint8_t>(temperature >> 8), static_cast<uint8_t>(temperature),
                 static_cast<uint8_t>(humidity >> 8), static_cast<uint8_t>(humidity), static_cast<uint8_t>(pressure >> 8),
                 static_cast<uint8_t>(pressure), 0x00, 0x0C, 0xFF, 0xF4, 0x03, 0xF8, 0xB0, 0x76, 0x0B,
                 static_cast<uint8_t>(sequence >> 8), static_cast<uint8_t>(sequence), 0xE4, 0x1F, 0x4A, 0x67, 0x2C, 0x88});
    return b;
}

Bytes bthome(float t) {
    Bytes b;
    ad(b, 0x01, {0x06});
    adText(b, 0x09, "Kitchen sensor");
    const int temperature = static_cast<int>((22.4 + std::sin(t / 25) * 0.5) * 100);
    const int humidity = static_cast<int>((47.2 + std::sin(t / 33)) * 100);
    ad(b, 0x16, {0xD2, 0xFC, 0x40, 0x00, static_cast<uint8_t>(t / 10), 0x01, 0x5D, 0x02, static_cast<uint8_t>(temperature),
                 static_cast<uint8_t>(temperature >> 8), 0x03, static_cast<uint8_t>(humidity), static_cast<uint8_t>(humidity >> 8)});
    return b;
}

Bytes atcThermometer(float t) {
    Bytes b;
    ad(b, 0x01, {0x06});
    const int temperature = static_cast<int>((19.6 + std::cos(t / 45) * 0.4) * 10);
    ad(b, 0x16, {0x1A, 0x18, 0xA4, 0xC1, 0x38, 0x4F, 0x2A, 0x1C, static_cast<uint8_t>(temperature >> 8),
                 static_cast<uint8_t>(temperature), 0x3A, 0x55, 0x0B, 0x8D, static_cast<uint8_t>(t / 5)});
    adText(b, 0x09, "ATC_4F2A1C");
    return b;
}

Bytes windowsLaptop(float) {
    Bytes b;
    ad(b, 0xFF, {0x06, 0x00, 0x01, 0x0F, 0x20, 0x02, 0x9D, 0x51, 0x3B, 0xE0, 0x41, 0x7C, 0x8A, 0x10, 0x55, 0xC9, 0xF2,
                 0x6E, 0x03, 0xB8, 0x4D, 0x27, 0x9A, 0x61, 0xEE, 0x0D, 0x48});
    return b;
}

Bytes tile(float) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0x03, {0xED, 0xFE});
    ad(b, 0x16, {0xED, 0xFE, 0x02, 0x00, 0x8C, 0x31, 0x7A, 0xE5, 0x10, 0x44, 0x29, 0x5B});
    return b;
}

Bytes heartRate(float) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0x03, {0x0D, 0x18, 0x0F, 0x18, 0x0A, 0x18});
    ad(b, 0x19, {0x41, 0x03});
    adText(b, 0x09, "HR Strap 7A2");
    ad(b, 0x12, {0x06, 0x00, 0x0C, 0x00});
    return b;
}

Bytes nordicUart(float) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0x07, {0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x01, 0x00, 0x40, 0x6E});
    adText(b, 0x09, "nRF52 UART");
    ad(b, 0xFF, {0x59, 0x00, 0xBE, 0xEF});
    return b;
}

Bytes meshProxy(float) {
    Bytes b;
    ad(b, 0x01, {0x06});
    ad(b, 0x03, {0x28, 0x18});
    ad(b, 0x16, {0x28, 0x18, 0x00, 0x3E, 0x17, 0xC4, 0x05, 0x6A, 0x92, 0xD0, 0x18});
    return b;
}

Bytes broadcastAudio(float) {
    Bytes b;
    ad(b, 0x16, {0x52, 0x18, 0x7B, 0x2D, 0x0A});
    ad(b, 0x16, {0x56, 0x18, 0x02, 0x00});
    adText(b, 0x30, "Gate 12 audio");
    return b;
}

Bytes none(float) { return {}; }

std::vector<Simulated>& devices() {
    static std::vector<Simulated> list = {
        {"D4:3E:71:0A:5C:21", 1, kLe, -58, 100, 0, -1, 2, 0, "", iBeacon, false, 1, 0, true},
        {"E2:91:5B:44:03:7F", 1, kLe, -71, 300, 0, -1, 2, 0, "", eddystone, false, 1, 0, true},
        {"F0:13:AC:62:9D:08", 1, kLe, -84, 1000, 3, -1, 2, 0, "", eddystoneUrl, false, 1, 0, true},
        {"5A:C2:17:E8:31:9B", 1, kLe, -77, 2000, 5, -1, 2, 0, "", findMy, false, 1, 0, true},
        {"6B:04:D9:3F:A2:5E", 1, kLe, -49, 180, 0, -1, 2, 0, "", nearbyInfo, true, 1, 0, true},
        {"4F:8D:21:7C:B0:16", 1, kLe, -55, 200, 1, -1, 2, 0, "", earbuds, true, 1, 0, true},
        {"C8:27:9E:15:6D:A3", 1, kLe, -63, 60, 0, 40, 2, 0, "", swiftPairMouse, true, 1, 0, true},
        {"F4:7B:09:C3:58:E2", 1, kLe, -67, 100, 8, -1, 2, 0, "Studio Buds Pro", fastPairHeadphones, true, 1, 0, true},
        {"E4:1F:4A:67:2C:88", 1, kLe, -80, 1285, 0, -1, 2, 0, "Ruuvi 2C88", ruuvi, true, 1, 0, true},
        {"C1:9A:42:D7:0E:55", 1, kLe, -69, 1000, 2, -1, 2, 0, "", bthome, false, 1, 0, true},
        {"A4:C1:38:4F:2A:1C", 0, kLe, -74, 2500, 0, -1, 2, 0, "", atcThermometer, false, 1, 0, true},
        {"7E:B3:56:0D:91:C4", 1, kLe, -86, 1000, 0, -1, 2, 0, "", windowsLaptop, false, 1, 0, true},
        {"DB:6A:30:F1:27:4C", 1, kLe, -91, 2000, 12, 70, 2, 0, "", tile, true, 1, 0, true},
        {"F9:02:6E:A8:B3:1D", 1, kLe, -60, 50, 0, -1, 2, 0, "", heartRate, true, 1, 0, true},
        {"C6:45:9B:2E:7A:F0", 1, kLe, -72, 250, 0, -1, 2, 0, "", nordicUart, true, 1, 2, false},
        {"F2:3C:88:05:D1:6B", 1, kLe, -88, 600, 6, -1, 2, 0, "", meshProxy, true, 1, 0, true},
        {"EA:71:0C:9D:46:B2", 1, kLe, -79, 90, 15, -1, 2, 0, "", broadcastAudio, false, 3, 2, false},
        {"00:1A:7D:DA:71:13", 0, kClassic, -66, 9000, 4, -1, 1, 0x240420, "Car Audio", none, true, 1, 0, true},
        {"00:02:78:9F:20:6B", 0, kClassic, -73, 11000, 9, -1, 3, 0x5A020C, "Galaxy phone", none, true, 1, 0, true},
        {"3C:A6:F6:41:D8:0C", 0, kClassic, -82, 12000, 14, -1, 1, 0x12010C, "WORKSTATION-07", none, true, 1, 0, true},
    };
    return list;
}

std::mt19937 rng(7);

float gauss(float sigma) { return std::normal_distribution<float>(0.0f, sigma)(rng); }

double startTime = 0;

}  // namespace

void step(double time, std::vector<Observation>& out) {
    if (startTime == 0) startTime = time;
    const float t = static_cast<float>(time - startTime);
    for (Simulated& s : devices()) {
        if (t < s.appears || (s.leaves >= 0 && t > s.leaves)) {
            s.next = 0;
            continue;
        }
        if (s.next == 0) {
            s.next = t + std::uniform_real_distribution<float>(0, s.intervalMs / 1000)(rng);
            s.rssi = s.baseRssi;
        }
        int burst = 0;
        while (s.next <= t && burst++ < 4) {
            // Slow drift (people moving around) plus fast multipath fading.
            s.drift += gauss(0.35f) - s.drift * 0.02f;
            const float fading = gauss(2.6f) - (std::uniform_real_distribution<float>(0, 1)(rng) < 0.06f ? 9.0f : 0.0f);
            const int rssi = static_cast<int>(std::lround(std::fmin(-30.0f, s.baseRssi + s.drift * 3 + fading)));
            // BLE adds 0-10 ms of random delay to every advertising event.
            s.next += s.intervalMs / 1000 + std::uniform_real_distribution<float>(0, 0.010f)(rng);
            // The radio misses some advertisements while it listens on another channel.
            if (s.transport == kLe && std::uniform_real_distribution<float>(0, 1)(rng) < 0.18f) continue;
            Observation o;
            o.address = s.address;
            o.addressType = s.addressType;
            o.name = s.name;
            o.rssi = rssi;
            o.time = startTime + s.next;
            o.transport = s.transport;
            o.payload = s.payload(t);
            o.connectable = s.connectable;
            o.legacy = s.legacy;
            o.primaryPhy = s.primaryPhy;
            o.secondaryPhy = s.secondaryPhy;
            o.sid = s.legacy ? 255 : 3;
            o.deviceType = s.deviceType;
            o.hasClass = s.classOfDevice != 0;
            o.classOfDevice = s.classOfDevice;
            out.push_back(std::move(o));
        }
    }
}

std::string inspect(const std::string& address, double elapsed) {
    std::string report = "P connecting to " + address;
    if (elapsed < 0.8) return report;
    if (address == "5A:C2:17:E8:31:9B" || address == "7E:B3:56:0D:91:C4") {
        return report + "\nE connection failed (status 133): the device does not accept connections\nEND";
    }
    report += "\nP connected, discovering services";
    if (elapsed < 1.6) return report;
    report +=
        "\nS 00001800-0000-1000-8000-00805f9b34fb primary"
        "\nC 00002a00-0000-1000-8000-00805f9b34fb 2"
        "\nC 00002a01-0000-1000-8000-00805f9b34fb 2"
        "\nC 00002a04-0000-1000-8000-00805f9b34fb 2"
        "\nS 00001801-0000-1000-8000-00805f9b34fb primary"
        "\nC 00002a05-0000-1000-8000-00805f9b34fb 20"
        "\nD 00002902-0000-1000-8000-00805f9b34fb"
        "\nC 00002b2a-0000-1000-8000-00805f9b34fb 2"
        "\nS 0000180a-0000-1000-8000-00805f9b34fb primary"
        "\nC 00002a29-0000-1000-8000-00805f9b34fb 2"
        "\nC 00002a24-0000-1000-8000-00805f9b34fb 2"
        "\nC 00002a26-0000-1000-8000-00805f9b34fb 2"
        "\nC 00002a50-0000-1000-8000-00805f9b34fb 2"
        "\nS 0000180f-0000-1000-8000-00805f9b34fb primary"
        "\nC 00002a19-0000-1000-8000-00805f9b34fb 12"
        "\nD 00002902-0000-1000-8000-00805f9b34fb"
        "\nS 6e400001-b5a3-f393-e0a9-e50e24dcca9e primary"
        "\nC 6e400002-b5a3-f393-e0a9-e50e24dcca9e c"
        "\nC 6e400003-b5a3-f393-e0a9-e50e24dcca9e 10"
        "\nD 00002902-0000-1000-8000-00805f9b34fb"
        "\nP reading 8 characteristic(s)";
    if (elapsed < 2.4) return report;
    return report +
           "\nV 0 0 48616c6f2044656d6f"  // "Halo Demo"
           "\nV 1 0 4003"                // heart rate belt
           "\nV 2 0 06000c0000009001"
           "\nV 5 0 41636d6520526164696f"  // "Acme Radio"
           "\nV 6 0 4143522d3132"
           "\nV 7 0 322e342e31"
           "\nV 8 0 01590034310201"      // PnP ID: SIG vendor 0x0059
           "\nV 9 0 57"                  // 87 %
           "\nEND";
}

}  // namespace halo::demo
