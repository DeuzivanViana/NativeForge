// BLE advertising data: the AD structures every advertisement is made of (Core Specification
// Vol 3 Part C §11: length, type, data) and the well-known formats found inside them.
//
// Everything here works on bytes only, so it is the same for live scans, the demo and tests.
// Multi-byte fields over the air are little-endian unless a format says otherwise (iBeacon,
// Eddystone and Ruuvi are big-endian).
#include "halo.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace halo {

// ---------------------------------------------------------------- small helpers

std::string format(const char* pattern, ...) {
    char text[512];
    va_list args;
    va_start(args, pattern);
    vsnprintf(text, sizeof text, pattern, args);
    va_end(args);
    return text;
}

std::string hex(const uint8_t* data, size_t size, bool spaced) {
    static const char digits[] = "0123456789ABCDEF";
    std::string text;
    text.reserve(size * 3);
    for (size_t i = 0; i < size; i++) {
        if (spaced && i > 0) text += ' ';
        text += digits[data[i] >> 4];
        text += digits[data[i] & 15];
    }
    return text;
}

std::string printable(const uint8_t* data, size_t size) {
    std::string text;
    for (size_t i = 0; i < size; i++) {
        const uint8_t c = data[i];
        if (c == 0) break;  // C strings padded with zeros
        if (c >= 0x80) {
            // Copy a whole UTF-8 sequence, or replace a broken one.
            const int length = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
            bool valid = length > 0 && i + length <= size;
            for (int k = 1; valid && k < length; k++) valid = (data[i + k] & 0xC0) == 0x80;
            if (valid) {
                text.append(reinterpret_cast<const char*>(data + i), length);
                i += length - 1;
            } else {
                text += '?';
            }
        } else {
            text += c < 0x20 || c == 0x7F ? '.' : static_cast<char>(c);
        }
    }
    return text;
}

double now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

namespace {

uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }
uint32_t be32(const uint8_t* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }

// Bluetooth Base UUID 00000000-0000-1000-8000-00805F9B34FB.
const uint8_t kBase[16] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB};

std::string uuidText(const uint8_t* v) {
    return format("%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", v[0], v[1], v[2], v[3], v[4],
                  v[5], v[6], v[7], v[8], v[9], v[10], v[11], v[12], v[13], v[14], v[15]);
}

}  // namespace

// ---------------------------------------------------------------- UUIDs

Uuid Uuid::fromShort(uint32_t shortValue, int bits) {
    Uuid uuid;
    uuid.bits = bits;
    memcpy(uuid.value.data(), kBase, 16);
    uuid.value[0] = static_cast<uint8_t>(shortValue >> 24);
    uuid.value[1] = static_cast<uint8_t>(shortValue >> 16);
    uuid.value[2] = static_cast<uint8_t>(shortValue >> 8);
    uuid.value[3] = static_cast<uint8_t>(shortValue);
    return uuid;
}

Uuid Uuid::fromLittleEndian(const uint8_t* data, int bytes) {
    if (bytes == 2) return fromShort(le16(data), 16);
    if (bytes == 4) return fromShort(uint32_t(le16(data)) | (uint32_t(le16(data + 2)) << 16), 32);
    Uuid uuid;
    uuid.bits = 128;
    for (int i = 0; i < 16; i++) uuid.value[i] = data[15 - i];
    return uuid;
}

bool Uuid::parse(const std::string& text, Uuid& out) {
    int digits = 0;
    Uuid uuid;
    uuid.bits = 128;
    for (char c : text) {
        if (c == '-') continue;
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0 || digits >= 32) return false;
        uuid.value[digits / 2] = static_cast<uint8_t>(uuid.value[digits / 2] | (digits % 2 == 0 ? v << 4 : v));
        digits++;
    }
    if (digits != 32) return false;
    if (uuid.isSig()) uuid.bits = uuid.shortValue() > 0xFFFF ? 32 : 16;
    out = uuid;
    return true;
}

bool Uuid::isSig() const { return memcmp(value.data() + 4, kBase + 4, 12) == 0; }

uint32_t Uuid::shortValue() const { return be32(value.data()); }

std::string Uuid::text() const {
    if (isSig()) return format(shortValue() > 0xFFFF ? "0x%08X" : "0x%04X", shortValue());
    return uuidText(value.data());
}

std::string Uuid::name() const {
    if (!isSig()) return "";
    const char* known = serviceName(shortValue());
    return known ? known : "";
}

// ---------------------------------------------------------------- AD structures

Advert parseAdvert(const uint8_t* data, size_t size) {
    Advert advert;
    size_t at = 0;
    while (at < size) {
        const size_t length = data[at];
        if (length == 0) break;  // the rest is padding (legacy adverts are padded to 31 bytes)
        if (at + 1 + length > size) {
            advert.malformed = true;
            break;
        }
        AdStructure ad;
        ad.offset = at;
        ad.type = data[at + 1];
        ad.data.assign(data + at + 2, data + at + 1 + length);
        const uint8_t* p = ad.data.data();
        const size_t n = ad.data.size();
        auto uuids = [&](std::vector<Uuid>& list, int bytes) {
            for (size_t i = 0; i + bytes <= n; i += bytes) list.push_back(Uuid::fromLittleEndian(p + i, bytes));
        };
        switch (ad.type) {
            case 0x01: if (n >= 1) advert.flags = p[0]; break;
            case 0x02: case 0x03: uuids(advert.services, 2); break;
            case 0x04: case 0x05: uuids(advert.services, 4); break;
            case 0x06: case 0x07: uuids(advert.services, 16); break;
            case 0x14: uuids(advert.solicited, 2); break;
            case 0x1F: uuids(advert.solicited, 4); break;
            case 0x15: uuids(advert.solicited, 16); break;
            case 0x08: case 0x09: case 0x30:
                // A complete name wins over a shortened one; the broadcast name only fills a gap.
                if (ad.type == 0x09 || advert.name.empty()) {
                    advert.name = printable(p, n);
                    advert.completeName = ad.type != 0x08;
                }
                break;
            case 0x0A:
                if (n >= 1) {
                    advert.hasTxPower = true;
                    advert.txPower = static_cast<int8_t>(p[0]);
                }
                break;
            case 0x0D: if (n >= 3) advert.classOfDevice = p[0] | (p[1] << 8) | (p[2] << 16); break;
            case 0x12:
                if (n >= 4) {
                    advert.connIntervalMin = le16(p);
                    advert.connIntervalMax = le16(p + 2);
                }
                break;
            case 0x19: if (n >= 2) advert.appearance = le16(p); break;
            case 0x1A: if (n >= 2) advert.advInterval = le16(p); break;
            case 0x2F: if (n >= 3) advert.advInterval = p[0] | (p[1] << 8) | (p[2] << 16); break;
            case 0x1C: if (n >= 1) advert.leRole = p[0]; break;
            case 0x16: if (n >= 2) advert.serviceData.push_back({Uuid::fromLittleEndian(p, 2), Bytes(p + 2, p + n)}); break;
            case 0x20: if (n >= 4) advert.serviceData.push_back({Uuid::fromLittleEndian(p, 4), Bytes(p + 4, p + n)}); break;
            case 0x21: if (n >= 16) advert.serviceData.push_back({Uuid::fromLittleEndian(p, 16), Bytes(p + 16, p + n)}); break;
            case 0x24:
                if (n >= 1) {
                    // The first byte replaces the scheme (Assigned Numbers, "URI Schemes"): 0x01 none, 0x16 http, 0x17 https.
                    const std::string rest = printable(p + 1, n - 1);
                    advert.uri = p[0] == 0x16 ? "http:" + rest : p[0] == 0x17 ? "https:" + rest
                               : p[0] == 0x01 ? rest : format("[scheme 0x%02X]", p[0]) + rest;
                }
                break;
            case 0xFF: if (n >= 2) advert.manufacturer.push_back({le16(p), Bytes(p + 2, p + n)}); break;
            default: break;
        }
        advert.structures.push_back(std::move(ad));
        at += 1 + length;
    }
    return advert;
}

// ---------------------------------------------------------------- decoders

namespace {

std::string dbm(int value) { return format("%d dBm", value); }

void apple(const Bytes& d, Analysis& out) {
    out.tags |= kTagApple;
    out.brand = "Apple";
    // Continuity messages: a list of (type, length, data).
    size_t at = 0;
    while (at + 2 <= d.size()) {
        const uint8_t type = d[at], length = d[at + 1];
        if (at + 2 + length > d.size()) break;
        const uint8_t* p = d.data() + at + 2;
        Finding f;
        const char* name = appleTypeName(type);
        f.title = name ? format("Apple %s", name) : format("Apple type 0x%02X", type);
        f.facts.push_back({"Type", format("0x%02X, %u bytes", type, length)});
        if (type == 0x02 && length == 0x15) {
            out.tags |= kTagBeacon;
            out.kind = "iBeacon";
            f.facts.push_back({"Proximity UUID", uuidText(p)});
            f.facts.push_back({"Major", format("%u", be16(p + 16))});
            f.facts.push_back({"Minor", format("%u", be16(p + 18))});
            f.facts.push_back({"Measured power", dbm(static_cast<int8_t>(p[20])) + " at 1 m"});
            out.hasMeasuredPower = true;
            out.measuredPower = static_cast<int8_t>(p[20]);
        } else if (type == 0x12) {
            out.tags |= kTagTracker;
            // Offline finding: 25 bytes carry the full public key, sent while away from the owner.
            const bool separated = length >= 25;
            out.kind = separated ? "Find My (separated)" : "Find My (near owner)";
            f.facts.push_back({"Mode", separated ? "away from its owner: full key" : "owner nearby: short form"});
            if (length >= 1) f.facts.push_back({"Status", format("0x%02X", p[0])});
            if (separated) f.facts.push_back({"Key bytes", hex(p + 1, 22)});
        } else if (type == 0x07) {
            out.tags |= kTagAudio | kTagPairing;
            if (out.kind.empty()) out.kind = "AirPods / Beats";
            if (length >= 3) f.facts.push_back({"Model", format("0x%04X", be16(p + 1))});
            if (length >= 4) f.facts.push_back({"Status", format("0x%02X", p[3])});
        } else if (type == 0x10 && length >= 1) {
            if (out.kind.empty()) out.kind = "Apple device";
            f.facts.push_back({"Status flags", format("0x%X", p[0] >> 4)});
            f.facts.push_back({"Action code", format("%u", p[0] & 0x0F)});
        } else if (type == 0x0F && length >= 2) {
            out.tags |= kTagPairing;
            f.facts.push_back({"Flags", format("0x%02X", p[0])});
            f.facts.push_back({"Action", format("0x%02X", p[1])});
        } else if (length > 0) {
            if (out.kind.empty()) out.kind = "Apple device";
            f.facts.push_back({"Data", hex(p, length, true)});
        }
        out.findings.push_back(std::move(f));
        at += 2 + length;
    }
}

void microsoft(const Bytes& d, Analysis& out) {
    out.tags |= kTagMicrosoft;
    if (d.size() >= 3 && d[0] == 0x03) {  // Swift Pair
        out.tags |= kTagPairing;
        out.kind = "Swift Pair";
        Finding f{"Microsoft Swift Pair", {}};
        static const char* const modes[] = {"LE only", "BR/EDR (address follows)", "LE and BR/EDR"};
        f.facts.push_back({"Scenario", d[1] < 3 ? modes[d[1]] : format("0x%02X", d[1])});
        f.facts.push_back({"Reserved RSSI", format("0x%02X", d[2])});
        size_t nameAt = 3;
        if (d[1] == 0x01 && d.size() >= 12) {
            f.facts.push_back({"BR/EDR address", format("%02X:%02X:%02X:%02X:%02X:%02X", d[8], d[7], d[6], d[5], d[4], d[3])});
            f.facts.push_back({"Class of Device", format("0x%06X", d[9] | (d[10] << 8) | (d[11] << 16))});
            nameAt = 12;
        }
        if (d.size() > nameAt) f.facts.push_back({"Display name", printable(d.data() + nameAt, d.size() - nameAt)});
        out.findings.push_back(std::move(f));
    } else if (d.size() >= 2 && d[0] == 0x01) {  // Connected Devices Platform ([MS-CDP] beacon)
        static const char* const types[] = {"", "Xbox One", "", "", "", "", "iPhone", "iPad", "Android",
                                            "Windows 10 desktop", "", "Windows 10 phone", "Linux", "Windows IoT",
                                            "Surface Hub", "Windows laptop", "Windows tablet"};
        const int type = d[1] & 0x1F;
        const char* name = type < 17 ? types[type] : "";
        out.kind = std::string("Microsoft CDP") + (name[0] ? std::string(": ") + name : "");
        Finding f{"Microsoft Connected Devices", {}};
        f.facts.push_back({"Device type", name[0] ? format("%s (%d)", name, type) : format("%d", type)});
        f.facts.push_back({"Version", format("%d", d[1] >> 5)});
        if (d.size() >= 3) f.facts.push_back({"Flags", format("0x%02X", d[2])});
        out.findings.push_back(std::move(f));
    }
}

void ruuvi(const Bytes& d, Analysis& out) {
    if (d.size() < 24 || d[0] != 0x05) return;
    out.tags |= kTagSensor;
    out.kind = "Ruuvi tag";
    const uint8_t* p = d.data();
    Finding f{"Ruuvi RAWv2 (format 5)", {}};
    const int16_t temperature = static_cast<int16_t>(be16(p + 1));
    if (temperature != INT16_MIN) f.facts.push_back({"Temperature", format("%.2f °C", temperature * 0.005)});
    if (be16(p + 3) != 0xFFFF) f.facts.push_back({"Humidity", format("%.2f %%", be16(p + 3) * 0.0025)});
    if (be16(p + 5) != 0xFFFF) f.facts.push_back({"Pressure", format("%.2f hPa", (be16(p + 5) + 50000) / 100.0)});
    f.facts.push_back({"Acceleration", format("%d, %d, %d mg", static_cast<int16_t>(be16(p + 7)),
                                              static_cast<int16_t>(be16(p + 9)), static_cast<int16_t>(be16(p + 11)))});
    const uint16_t power = be16(p + 13);
    f.facts.push_back({"Battery", format("%d mV", (power >> 5) + 1600)});
    f.facts.push_back({"TX power", dbm(-40 + 2 * (power & 0x1F))});
    f.facts.push_back({"Movements", format("%u", p[15])});
    f.facts.push_back({"Sequence", format("%u", be16(p + 16))});
    out.findings.push_back(std::move(f));
}

void altBeacon(const Bytes& d, Analysis& out) {
    if (d.size() < 24 || d[0] != 0xBE || d[1] != 0xAC) return;
    out.tags |= kTagBeacon;
    out.kind = "AltBeacon";
    Finding f{"AltBeacon", {}};
    f.facts.push_back({"Beacon ID", hex(d.data() + 2, 20)});
    f.facts.push_back({"Reference RSSI", dbm(static_cast<int8_t>(d[22])) + " at 1 m"});
    f.facts.push_back({"Reserved", format("0x%02X", d[23])});
    out.hasMeasuredPower = true;
    out.measuredPower = static_cast<int8_t>(d[22]);
    out.findings.push_back(std::move(f));
}

void eddystone(const Bytes& d, Analysis& out) {
    if (d.empty()) return;
    out.tags |= kTagBeacon | kTagGoogle;
    Finding f;
    const uint8_t frame = d[0];
    if (frame == 0x00 && d.size() >= 18) {
        out.kind = "Eddystone UID";
        f.title = "Eddystone UID";
        f.facts.push_back({"TX power at 0 m", dbm(static_cast<int8_t>(d[1]))});
        f.facts.push_back({"Namespace", hex(d.data() + 2, 10)});
        f.facts.push_back({"Instance", hex(d.data() + 12, 6)});
        out.hasMeasuredPower = true;
        out.measuredPower = static_cast<int8_t>(d[1]) - 41;  // 41 dB of loss over the first metre
    } else if (frame == 0x10 && d.size() >= 3) {
        static const char* const schemes[] = {"http://www.", "https://www.", "http://", "https://"};
        static const char* const expansions[] = {".com/", ".org/", ".edu/", ".net/", ".info/", ".biz/", ".gov/",
                                                 ".com", ".org", ".edu", ".net", ".info", ".biz", ".gov"};
        std::string url = d[2] < 4 ? schemes[d[2]] : "?";
        for (size_t i = 3; i < d.size(); i++) {
            if (d[i] < 14) url += expansions[d[i]];
            else if (d[i] > 0x20 && d[i] < 0x7F) url += static_cast<char>(d[i]);
            else url += '?';
        }
        out.kind = "Eddystone URL";
        f.title = "Eddystone URL";
        f.facts.push_back({"URL", url});
        f.facts.push_back({"TX power at 0 m", dbm(static_cast<int8_t>(d[1]))});
        out.hasMeasuredPower = true;
        out.measuredPower = static_cast<int8_t>(d[1]) - 41;
    } else if (frame == 0x20 && d.size() >= 14 && d[1] == 0x00) {
        if (out.kind.empty()) out.kind = "Eddystone TLM";
        f.title = "Eddystone TLM (telemetry)";
        f.facts.push_back({"Battery", be16(d.data() + 2) ? format("%u mV", be16(d.data() + 2)) : "not reported"});
        const int16_t t = static_cast<int16_t>(be16(d.data() + 4));
        f.facts.push_back({"Temperature", t == INT16_MIN ? "not reported" : format("%.2f °C", t / 256.0)});
        f.facts.push_back({"Advertisements", format("%u", be32(d.data() + 6))});
        const uint32_t tenths = be32(d.data() + 10);
        f.facts.push_back({"Uptime", format("%.1f days", tenths / 10.0 / 86400.0)});
    } else if (frame == 0x20 && d.size() >= 2 && d[1] == 0x01) {
        f.title = "Eddystone TLM (encrypted)";
        f.facts.push_back({"Data", hex(d.data() + 2, d.size() - 2)});
    } else if (frame == 0x30 && d.size() >= 10) {
        out.kind = "Eddystone EID";
        f.title = "Eddystone EID (rotating identifier)";
        f.facts.push_back({"TX power at 0 m", dbm(static_cast<int8_t>(d[1]))});
        f.facts.push_back({"EID", hex(d.data() + 2, 8)});
    } else if ((frame == 0x40 || frame == 0x41) && d.size() >= 2) {
        // Google's Find Hub network: 0x41 means unwanted-tracking protection is on.
        out.tags |= kTagTracker;
        out.kind = "Find Hub tracker";
        f.title = "Find Hub network (FMDN)";
        f.facts.push_back({"Frame", frame == 0x41 ? "0x41, unwanted-tracking protection on" : "0x40"});
        f.facts.push_back({"Identifier", hex(d.data() + 1, std::min<size_t>(20, d.size() - 1))});
    } else {
        f.title = format("Eddystone frame 0x%02X", frame);
        f.facts.push_back({"Data", hex(d, true)});
    }
    out.findings.push_back(std::move(f));
}

// BTHome v2 (bthome.io): objects of (id, value), little-endian, used by Home Assistant sensors.
void bthome(const Bytes& d, Analysis& out) {
    if (d.empty()) return;
    out.tags |= kTagSensor;
    if (out.kind.empty()) out.kind = "BTHome sensor";
    Finding f{"BTHome", {}};
    f.facts.push_back({"Version", format("%d%s", d[0] >> 5, (d[0] & 1) ? ", encrypted" : "")});
    if (d[0] & 1) {
        out.findings.push_back(std::move(f));
        return;
    }
    struct Object {
        uint8_t id;
        int size;
        bool isSigned;
        double scale;
        const char *label, *unit;
    };
    static const Object objects[] = {
        {0x00, 1, false, 1, "Packet", ""}, {0x01, 1, false, 1, "Battery", "%"},
        {0x02, 2, true, 0.01, "Temperature", "°C"}, {0x03, 2, false, 0.01, "Humidity", "%"},
        {0x04, 3, false, 0.01, "Pressure", "hPa"}, {0x05, 3, false, 0.01, "Illuminance", "lx"},
        {0x0C, 2, false, 0.001, "Voltage", "V"}, {0x11, 1, false, 1, "Opening", ""},
        {0x12, 2, false, 1, "CO2", "ppm"}, {0x1A, 1, false, 1, "Door", ""}, {0x21, 1, false, 1, "Motion", ""},
        {0x2D, 1, false, 1, "Window", ""}, {0x2E, 1, false, 1, "Humidity", "%"},
        {0x3A, 1, false, 1, "Button event", ""}, {0x45, 2, true, 0.1, "Temperature", "°C"},
    };
    size_t at = 1;
    while (at < d.size()) {
        const Object* object = nullptr;
        for (const Object& o : objects) {
            if (o.id == d[at]) object = &o;
        }
        if (object == nullptr || at + 1 + object->size > d.size()) {
            f.facts.push_back({"Undecoded", hex(d.data() + at, d.size() - at)});  // sizes of unknown ids are unknown
            break;
        }
        int64_t raw = 0;
        for (int k = object->size - 1; k >= 0; k--) raw = (raw << 8) | d[at + 1 + k];
        if (object->isSigned && (raw & (int64_t(1) << (object->size * 8 - 1)))) raw -= int64_t(1) << (object->size * 8);
        const double value = raw * object->scale;
        f.facts.push_back({object->label, object->scale < 1 ? format("%.2f %s", value, object->unit)
                                                            : format("%lld %s", static_cast<long long>(raw), object->unit)});
        at += 1 + object->size;
    }
    out.findings.push_back(std::move(f));
}

// Custom firmwares for cheap Xiaomi thermometers (ATC_MiThermometer) broadcast on 0x181A.
void environmental(const Bytes& d, Analysis& out) {
    if (d.size() == 13) {  // "atc1441": big-endian
        out.tags |= kTagSensor;
        out.kind = "ATC thermometer";
        Finding f{"ATC thermometer (atc1441 format)", {}};
        f.facts.push_back({"Temperature", format("%.1f °C", static_cast<int16_t>(be16(d.data() + 6)) / 10.0)});
        f.facts.push_back({"Humidity", format("%u %%", d[8])});
        f.facts.push_back({"Battery", format("%u %%, %u mV", d[9], be16(d.data() + 10))});
        f.facts.push_back({"Counter", format("%u", d[12])});
        out.findings.push_back(std::move(f));
    } else if (d.size() == 15) {  // "pvvx custom": little-endian
        out.tags |= kTagSensor;
        out.kind = "ATC thermometer";
        Finding f{"ATC thermometer (pvvx format)", {}};
        f.facts.push_back({"Temperature", format("%.2f °C", static_cast<int16_t>(le16(d.data() + 6)) / 100.0)});
        f.facts.push_back({"Humidity", format("%.2f %%", le16(d.data() + 8) / 100.0)});
        f.facts.push_back({"Battery", format("%u %%, %u mV", d[12], le16(d.data() + 10))});
        f.facts.push_back({"Counter", format("%u", d[13])});
        out.findings.push_back(std::move(f));
    }
}

void serviceData(const ServiceData& sd, Analysis& out) {
    if (!sd.uuid.isSig()) return;
    const Bytes& d = sd.data;
    switch (sd.uuid.shortValue()) {
        case 0xFEAA: eddystone(d, out); break;
        case 0xFCD2: bthome(d, out); break;
        case 0x181A: environmental(d, out); break;
        case 0x180F:
            if (d.size() >= 1) out.findings.push_back({"Battery service data", {{"Level", format("%u %%", d[0])}}});
            break;
        case 0xFE2C: {
            out.tags |= kTagGoogle;
            Finding f{"Google Fast Pair", {}};
            if (d.size() == 3) {
                out.tags |= kTagPairing;
                out.kind = "Fast Pair (pairing mode)";
                f.facts.push_back({"Model ID", format("0x%06X", (d[0] << 16) | (d[1] << 8) | d[2])});
            } else {
                if (out.kind.empty()) out.kind = "Fast Pair accessory";
                f.facts.push_back({"Account key data", hex(d, true)});
            }
            out.findings.push_back(std::move(f));
            break;
        }
        case 0xFD6F:
            if (d.size() >= 20) {
                out.kind = "Exposure Notification";
                out.findings.push_back({"Exposure Notification",
                                        {{"Rolling proximity ID", hex(d.data(), 16)}, {"Metadata (encrypted)", hex(d.data() + 16, 4)}}});
            }
            break;
        case 0xFE95:
            if (d.size() >= 5) {
                out.tags |= kTagSensor;
                if (out.kind.empty()) out.kind = "Xiaomi device";
                out.findings.push_back({"Xiaomi MiBeacon", {{"Frame control", format("0x%04X", le16(d.data()))},
                                                           {"Product ID", format("0x%04X", le16(d.data() + 2))},
                                                           {"Counter", format("%u", d[4])}}});
            }
            break;
        case 0xFEED: case 0xFD5A: case 0xFCB2: case 0xFD44: break;  // trackers: see analyze()
        default: break;
    }
}

}  // namespace

Analysis analyze(const Advert& advert) {
    Analysis out;
    for (const ManufacturerData& m : advert.manufacturer) {
        if (const char* company = companyName(m.company)) {
            if (out.brand.empty()) out.brand = company;
        }
        if (m.company == 0x004C) apple(m.data, out);
        else if (m.company == 0x0006) microsoft(m.data, out);
        else if (m.company == 0x0499) ruuvi(m.data, out);
        altBeacon(m.data, out);  // any company may send one
    }
    for (const ServiceData& sd : advert.serviceData) serviceData(sd, out);
    auto has = [&](uint32_t uuid16) {
        for (const Uuid& u : advert.services) {
            if (u.isSig() && u.shortValue() == uuid16) return true;
        }
        for (const ServiceData& sd : advert.serviceData) {
            if (sd.uuid.isSig() && sd.uuid.shortValue() == uuid16) return true;
        }
        return false;
    };
    struct TrackerService {
        uint32_t uuid;
        const char *kind, *brand;
    };
    static const TrackerService trackers[] = {{0xFEED, "Tile tracker", "Tile"},
                                              {0xFD5A, "SmartTag", "Samsung"},
                                              {0xFCB2, "Tracker (DULT)", ""},
                                              {0xFD44, "Find My accessory", "Apple"}};
    for (const TrackerService& t : trackers) {
        if (!has(t.uuid)) continue;
        out.tags |= kTagTracker;
        out.kind = t.kind;
        if (t.brand[0] && out.brand.empty()) out.brand = t.brand;
    }
    if (has(0x1812)) out.tags |= kTagHid;
    if (has(0x1827) || has(0x1828)) out.tags |= kTagMesh;
    for (uint32_t audio : {0x184EU, 0x184FU, 0x1850U, 0x1851U, 0x1852U, 0x1853U, 0x1856U}) {
        if (has(audio)) out.tags |= kTagAudio;
    }
    for (const AdStructure& ad : advert.structures) {
        if (ad.type == 0x29 || ad.type == 0x2A || ad.type == 0x2B) out.tags |= kTagMesh;
    }
    if (out.kind.empty() && advert.appearance > 0) out.kind = appearanceName(advert.appearance);
    if (out.kind.empty() && (out.tags & kTagHid)) out.kind = "HID device";
    if (out.kind.empty() && (out.tags & kTagAudio)) out.kind = "LE Audio device";
    if (out.kind.empty() && (out.tags & kTagMesh)) out.kind = "Mesh node";
    return out;
}

std::vector<std::string> tagNames(uint32_t tags) {
    static const char* const names[] = {"BEACON", "TRACKER", "APPLE", "MICROSOFT", "GOOGLE",
                                        "SENSOR", "AUDIO", "MESH", "HID", "PAIRING"};
    std::vector<std::string> out;
    for (int bit = 0; bit < 10; bit++) {
        if (tags & (1u << bit)) out.push_back(names[bit]);
    }
    return out;
}

// ---------------------------------------------------------------- addresses

bool parseMac(const std::string& text, uint8_t out[6]) {
    unsigned v[6];
    if (sscanf(text.c_str(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
    for (int i = 0; i < 6; i++) out[i] = static_cast<uint8_t>(v[i]);
    return true;
}

// Random LE addresses mark their kind in the two top bits (Core Vol 6 Part B §1.3):
// 11 static, 01 resolvable private (rotates, an IRK resolves it), 00 non-resolvable.
AddressKind addressKind(const std::string& address, int androidType, bool classicOnly) {
    uint8_t mac[6];
    if (!parseMac(address, mac)) return AddressKind::Unknown;
    if (classicOnly || androidType == 0) return AddressKind::Public;
    const int top = mac[0] >> 6;
    if (androidType == 1) {
        return top == 3 ? AddressKind::RandomStatic : top == 1 ? AddressKind::Resolvable
             : top == 0 ? AddressKind::NonResolvable : AddressKind::Random;
    }
    // Android before 14 does not say: a public address with a known vendor is the likely reading.
    if (ouiVendor(mac) != nullptr) return AddressKind::Public;
    return top == 3 ? AddressKind::RandomStatic : top == 1 ? AddressKind::Resolvable : AddressKind::Unknown;
}

const char* addressKindName(AddressKind kind) {
    switch (kind) {
        case AddressKind::Public: return "Public (IEEE)";
        case AddressKind::RandomStatic: return "Random static";
        case AddressKind::Resolvable: return "Resolvable private (rotates)";
        case AddressKind::NonResolvable: return "Non-resolvable private";
        case AddressKind::Random: return "Random";
        default: return "Unknown";
    }
}

const char* addressKindShort(AddressKind kind) {
    switch (kind) {
        case AddressKind::Public: return "PUB";
        case AddressKind::RandomStatic: return "STATIC";
        case AddressKind::Resolvable: return "RPA";
        case AddressKind::NonResolvable: return "NRPA";
        case AddressKind::Random: return "RANDOM";
        default: return "?";
    }
}

}  // namespace halo
