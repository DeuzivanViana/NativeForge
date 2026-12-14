// Halo: what the scanner knows, independent of drawing. See main.cpp for the tour.
//
//   adv.cpp      parses BLE advertising data (AD structures) and decodes well-known formats
//   names.cpp    Bluetooth SIG numbers: company identifiers, UUIDs, appearance, Class of Device
//   oui.cpp      vendor of public MAC addresses
//   devices.cpp  one record per device: RSSI statistics, advertising interval, distance
//   gatt.cpp     reads the GATT report of BluetoothScanner.inspect() and formats values
//   platform.cpp Android through JNI (scanning on a worker thread), demo data elsewhere
//   demo.cpp     simulated devices, so the program also runs without Bluetooth
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace halo {

using Bytes = std::vector<uint8_t>;

std::string format(const char* pattern, ...) __attribute__((format(printf, 1, 2)));
std::string hex(const uint8_t* data, size_t size, bool spaced = false);
inline std::string hex(const Bytes& data, bool spaced = false) { return hex(data.data(), data.size(), spaced); }
// Keeps printable UTF-8 and replaces control bytes, so names from the air are safe to draw.
std::string printable(const uint8_t* data, size_t size);
double now();  // seconds, monotonic

// ---------------------------------------------------------------- advertising data

// A Bluetooth UUID. 16- and 32-bit ones are shorthands of the SIG base UUID
// 0000xxxx-0000-1000-8000-00805F9B34FB; `value` is always the full 128 bits, big-endian.
struct Uuid {
    int bits = 16;
    std::array<uint8_t, 16> value{};
    static Uuid fromShort(uint32_t shortValue, int bits = 16);
    static Uuid fromLittleEndian(const uint8_t* data, int bytes);  // as sent over the air
    static bool parse(const std::string& text, Uuid& out);         // "0000180f-0000-1000-8000-00805f9b34fb"
    bool isSig() const;                                             // built on the SIG base
    uint32_t shortValue() const;                                    // the xxxx part (valid when isSig())
    std::string text() const;                                       // "0x180F" or the full form
    std::string name() const;                                       // known service name or ""
    bool operator==(const Uuid& other) const { return value == other.value; }
};

struct AdStructure {
    uint8_t type = 0;
    size_t offset = 0;  // of its length byte in the payload
    Bytes data;         // without the length and type bytes
};

struct ManufacturerData {
    uint16_t company = 0;
    Bytes data;  // after the company identifier
};

struct ServiceData {
    Uuid uuid;
    Bytes data;
};

// Every field the Core Specification Supplement defines that a scanner can show.
struct Advert {
    std::vector<AdStructure> structures;
    bool malformed = false;  // a length ran past the end: what came before is still valid
    int flags = -1;
    std::string name;
    bool completeName = false;
    std::vector<Uuid> services;   // 16-, 32- and 128-bit lists, complete or not
    std::vector<Uuid> solicited;  // service solicitation
    bool hasTxPower = false;
    int txPower = 0;              // dBm, "TX Power Level" AD type
    int appearance = -1;
    int advInterval = -1;         // units of 0.625 ms
    int connIntervalMin = -1, connIntervalMax = -1;  // units of 1.25 ms
    int leRole = -1;
    uint32_t classOfDevice = 0;   // 0 when absent
    std::string uri;
    std::vector<ManufacturerData> manufacturer;
    std::vector<ServiceData> serviceData;
};

Advert parseAdvert(const uint8_t* data, size_t size);
inline Advert parseAdvert(const Bytes& data) { return parseAdvert(data.data(), data.size()); }

// ---------------------------------------------------------------- decoding

struct Fact {
    std::string label, value;
};

// One recognised format inside an advertisement, e.g. an iBeacon frame or a Ruuvi reading.
struct Finding {
    std::string title;
    std::vector<Fact> facts;
};

enum Tag : uint32_t {
    kTagBeacon = 1u << 0,
    kTagTracker = 1u << 1,
    kTagApple = 1u << 2,
    kTagMicrosoft = 1u << 3,
    kTagGoogle = 1u << 4,
    kTagSensor = 1u << 5,
    kTagAudio = 1u << 6,
    kTagMesh = 1u << 7,
    kTagHid = 1u << 8,
    kTagPairing = 1u << 9,  // advertises that it wants to pair (Swift Pair, Fast Pair, Apple setup)
};

struct Analysis {
    std::vector<Finding> findings;
    uint32_t tags = 0;
    bool hasMeasuredPower = false;
    int measuredPower = 0;  // RSSI at 1 m announced by a beacon
    std::string kind;       // best short description: "iBeacon", "Find My (separated)", "Ruuvi tag"...
    std::string brand;      // company that made the device or the format, when the advert says so
};

Analysis analyze(const Advert& advert);
std::vector<std::string> tagNames(uint32_t tags);

// ---------------------------------------------------------------- names (names.cpp, oui.cpp)

const char* companyName(uint16_t id);    // nullptr when not in the table
const char* serviceName(uint32_t uuid16);
const char* characteristicName(uint32_t uuid16);
const char* descriptorName(uint32_t uuid16);
const char* adTypeName(uint8_t type);
std::string appearanceName(int appearance);
std::string flagsText(int flags);
std::string majorClassName(uint32_t cod);
std::string minorClassName(uint32_t cod);
std::vector<std::string> serviceClassNames(uint32_t cod);
const char* appleTypeName(uint8_t type);
const char* ouiVendor(const uint8_t mac[6]);
int ouiCount();

// ---------------------------------------------------------------- addresses

enum class AddressKind { Public, RandomStatic, Resolvable, NonResolvable, Random, Unknown };

bool parseMac(const std::string& text, uint8_t out[6]);
// androidType: BluetoothDevice.getAddressType() where available (0 public, 1 random), else -1.
AddressKind addressKind(const std::string& address, int androidType, bool classicOnly);
const char* addressKindName(AddressKind kind);
const char* addressKindShort(AddressKind kind);

// ---------------------------------------------------------------- devices (devices.cpp)

enum Transport : int { kLe = 1, kClassic = 2 };

// One sighting: a BLE advertisement or a Classic inquiry result.
struct Observation {
    std::string address;
    int addressType = -1;   // see addressKind()
    std::string name;       // from Android (cached name or inquiry), may be empty
    int rssi = -127;
    double time = 0;        // now() when received
    int transport = kLe;
    Bytes payload;          // LE advertising data
    bool connectable = true;
    bool legacy = true;
    int primaryPhy = 1, secondaryPhy = 0;  // 1 = 1M, 2 = 2M, 3 = Coded; 0 = none
    int sid = 255;
    int txPower = 127;      // ScanResult.getTxPower(), 127 = not present
    int periodicInterval = 0;
    int deviceType = 0;     // BluetoothDevice.getType(): 1 Classic, 2 LE, 3 dual
    int bondState = 10;     // 10 none, 11 bonding, 12 bonded
    bool hasClass = false;
    uint32_t classOfDevice = 0;
};

struct Device {
    std::string address;
    std::string name;
    AddressKind kind = AddressKind::Unknown;
    const char* vendor = nullptr;  // from the OUI of a public address
    int transports = 0;
    Observation last;
    Advert advert;
    Analysis analysis;
    double firstSeen = 0, lastSeen = 0;
    uint64_t packets = 0;
    int payloadChanges = 0;
    float rssi = -127, smooth = -127, minRssi = 0, maxRssi = -127;
    double sum = 0, sumSquares = 0;
    struct Sample {
        float time, rssi;
    };
    std::vector<Sample> samples;     // last kHistorySeconds
    std::vector<float> intervalsMs;  // gaps between advertisements, last kIntervalCount
    uint32_t classOfDevice = 0;
    bool bonded = false;
    // Decoded formats of the last payloads, one per title: beacons that interleave frames
    // (Eddystone UID + TLM) keep showing all of them.
    std::vector<Finding> findings;

    float meanRssi() const;
    float deviation() const;
    float intervalMs() const;        // median gap, < 0 when unknown
    int referencePower() const;      // RSSI expected at 1 m
    bool referenceIsMeasured() const;
    float distance() const;          // metres, < 0 when unknown
    std::string title() const;       // name, else what it is, else its vendor
    bool isTracker() const { return (analysis.tags & kTagTracker) != 0; }
};

constexpr float kHistorySeconds = 90;
constexpr size_t kIntervalCount = 48;
constexpr float kPathLossExponent = 2.2f;  // between open space (2) and a room with people (2.5-3)

struct ScanStats {
    uint64_t packets = 0, leReports = 0, classicReports = 0;
    double started = 0;
    std::vector<float> rate;  // reports per second, one value per second
};

// Thread-safe: the scan thread adds, the render thread takes snapshots.
class Registry {
public:
    void add(const Observation& observation);
    // Copies the devices if anything changed since `version`; returns the new version.
    uint64_t snapshot(uint64_t version, std::vector<Device>& out, ScanStats& stats);
    void forget(double olderThanSeconds);  // drops devices not seen for that long (0: never)
    void clear();
    void tick();                           // once a second: report-rate history

private:
    std::mutex lock;
    std::vector<Device> devices;
    ScanStats stats;
    uint64_t version = 1;
    uint64_t secondCount = 0;
    double lastTick = 0;
};

// ---------------------------------------------------------------- GATT report (gatt.cpp)

struct GattCharacteristic {
    Uuid uuid;
    int properties = 0;
    std::vector<Uuid> descriptors;
    bool read = false;  // a value or an error came back
    int status = 0;     // 0 = success
    Bytes value;
};

struct GattService {
    Uuid uuid;
    bool primary = true;
    std::vector<GattCharacteristic> characteristics;
};

struct GattReport {
    std::vector<GattService> services;
    std::string progress, error;
    bool finished = false;
};

GattReport parseGattReport(const std::string& text);
std::string propertiesText(int properties);  // "read write notify"
std::string formatValue(const Uuid& characteristic, const Bytes& value);

// ---------------------------------------------------------------- platform (platform.cpp)

enum class Radio { Unsupported, Off, NoPermission, LocationOff, Ready, Demo };

struct AdapterInfo {
    bool known = false;
    std::string name, address, phone, android;
    int sdk = 0;
    bool le2M = false, leCoded = false, extendedAdvertising = false, periodicAdvertising = false;
    bool multipleAdvertisement = false, offloadedFiltering = false, offloadedBatching = false;
    int leAudio = -1;  // -1 unknown, 0 no, 1 yes (Android 13+)
    int maxAdvertisingDataLength = 0;
    int scanError = 0;
    std::vector<std::string> bonded;  // "name  address"
};

namespace platform {
void init(Registry* registry);
void shutdown();
Radio status();
const char* statusText(Radio radio);
void requestPermissions();
void openSettings(int which);  // 0 Bluetooth, 1 location, 2 app permissions
void setScan(bool running, bool le, bool classic, bool lowLatency);
void setDemo(bool demo);
bool demo();
AdapterInfo adapter();
bool inspect(const std::string& address, bool readAll);
std::string inspection();
void copyText(const std::string& text);
}  // namespace platform

// demo.cpp
namespace demo {
void step(double time, std::vector<Observation>& out);  // advertisements since the last call
std::string inspect(const std::string& address, double elapsed);
}  // namespace demo

}  // namespace halo
