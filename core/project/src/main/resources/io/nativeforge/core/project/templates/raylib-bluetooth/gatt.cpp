// The GATT report of BluetoothScanner.inspect(), one item per line:
//   P <text>                  progress
//   S <uuid> primary|secondary a service
//   C <uuid> <properties hex> a characteristic of the last service
//   D <uuid>                  a descriptor of the last characteristic
//   V <index> <status> <hex>  the value of the index-th characteristic (0 = success)
//   E <text>                  an error
//   END                       the connection is closed
// and the formatting of standard characteristic values.
#include "halo.h"

#include <cstdlib>
#include <sstream>

namespace halo {

GattReport parseGattReport(const std::string& text) {
    GattReport report;
    std::vector<GattCharacteristic*> all;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        if (line.size() < 1) continue;
        const char kind = line[0];
        const std::string rest = line.size() > 2 ? line.substr(2) : "";
        if (line == "END") {
            report.finished = true;
        } else if (kind == 'P') {
            report.progress = rest;
        } else if (kind == 'E') {
            report.error = rest;
        } else if (kind == 'S') {
            GattService service;
            Uuid::parse(rest.substr(0, rest.find(' ')), service.uuid);
            service.primary = rest.find("secondary") == std::string::npos;
            report.services.push_back(std::move(service));
            all.clear();  // pointers into the old vector may move: rebuilt below
        } else if (kind == 'C' && !report.services.empty()) {
            GattCharacteristic c;
            const size_t space = rest.find(' ');
            Uuid::parse(rest.substr(0, space), c.uuid);
            if (space != std::string::npos) c.properties = static_cast<int>(strtol(rest.c_str() + space + 1, nullptr, 16));
            report.services.back().characteristics.push_back(std::move(c));
        } else if (kind == 'D' && !report.services.empty() && !report.services.back().characteristics.empty()) {
            Uuid u;
            if (Uuid::parse(rest, u)) report.services.back().characteristics.back().descriptors.push_back(u);
        } else if (kind == 'V') {
            if (all.empty()) {
                for (GattService& s : report.services) {
                    for (GattCharacteristic& c : s.characteristics) all.push_back(&c);
                }
            }
            std::istringstream fields(rest);
            size_t index = 0;
            int status = 0;
            std::string value;
            fields >> index >> status >> value;
            if (index < all.size()) {
                GattCharacteristic& c = *all[index];
                c.read = true;
                c.status = status;
                c.value.clear();
                for (size_t i = 0; i + 1 < value.size(); i += 2) {
                    c.value.push_back(static_cast<uint8_t>(strtol(value.substr(i, 2).c_str(), nullptr, 16)));
                }
            }
        }
    }
    return report;
}

std::string propertiesText(int p) {
    static const char* const names[] = {"broadcast", "read", "write-no-response", "write", "notify", "indicate",
                                        "signed-write", "extended"};
    std::string text;
    for (int bit = 0; bit < 8; bit++) {
        if (p & (1 << bit)) text += (text.empty() ? "" : " ") + std::string(names[bit]);
    }
    return text;
}

std::string formatValue(const Uuid& uuid, const Bytes& v) {
    if (v.empty()) return "(empty)";
    const uint32_t id = uuid.isSig() ? uuid.shortValue() : 0;
    switch (id) {
        case 0x2A00: case 0x2A24: case 0x2A25: case 0x2A26: case 0x2A27: case 0x2A28: case 0x2A29:
            return "\"" + printable(v.data(), v.size()) + "\"";
        case 0x2A19: return format("%u %%", v[0]);
        case 0x2A07: return format("%d dBm", static_cast<int8_t>(v[0]));
        case 0x2A01:
            if (v.size() >= 2) return appearanceName(v[0] | (v[1] << 8));
            break;
        case 0x2A04:
            if (v.size() >= 8) {
                return format("interval %.2f-%.2f ms, latency %u, timeout %u ms", (v[0] | (v[1] << 8)) * 1.25,
                              (v[2] | (v[3] << 8)) * 1.25, v[4] | (v[5] << 8), (v[6] | (v[7] << 8)) * 10);
            }
            break;
        case 0x2A50:
            if (v.size() >= 7) {
                const int source = v[0];
                const int vendor = v[1] | (v[2] << 8);
                const char* company = source == 1 ? companyName(static_cast<uint16_t>(vendor)) : nullptr;
                return format("%s vendor 0x%04X%s%s, product 0x%04X, version 0x%04X",
                              source == 1 ? "Bluetooth SIG" : source == 2 ? "USB-IF" : "?", vendor,
                              company ? " " : "", company ? company : "", v[3] | (v[4] << 8), v[5] | (v[6] << 8));
            }
            break;
        case 0x2AA6: return v[0] ? "supported" : "not supported";
        default: break;
    }
    // Unknown: text when it looks like text, else hex.
    bool text = true;
    for (uint8_t c : v) text = text && ((c >= 0x20 && c < 0x7F) || c == 0);
    if (text && v.size() > 1) return "\"" + printable(v.data(), v.size()) + "\"  " + hex(v, true);
    return hex(v, true);
}

}  // namespace halo
