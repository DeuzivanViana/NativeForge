// Numbers the Bluetooth SIG assigns, with their names. Source: the public "Assigned Numbers"
// document and the Core Specification Supplement (bluetooth.com/specifications/assigned-numbers).
// Only a selection: unknown numbers are shown as hex, so add rows freely.
#include "halo.h"

#include <cstdio>

namespace halo {

namespace {

template <typename Key>
struct Name {
    Key key;
    const char* name;
};

template <typename Key, size_t N>
const char* find(const Name<Key> (&table)[N], Key key) {
    for (const auto& row : table) {
        if (row.key == key) return row.name;
    }
    return nullptr;
}

const Name<uint16_t> kCompanies[] = {
    {0x0000, "Ericsson"}, {0x0001, "Nokia"}, {0x0002, "Intel"}, {0x0003, "IBM"}, {0x0004, "Toshiba"},
    {0x0005, "3Com"}, {0x0006, "Microsoft"}, {0x0007, "Lucent"}, {0x0008, "Motorola"},
    {0x000A, "Qualcomm (CSR)"}, {0x000D, "Texas Instruments"}, {0x000F, "Broadcom"}, {0x001D, "Qualcomm"},
    {0x0030, "STMicroelectronics"}, {0x0046, "MediaTek"}, {0x0047, "Bluegiga"}, {0x0048, "Marvell"},
    {0x004C, "Apple"}, {0x0057, "Harman"}, {0x0059, "Nordic Semiconductor"}, {0x005D, "Realtek"},
    {0x0067, "GN Netcom (Jabra)"}, {0x0075, "Samsung"}, {0x0087, "Garmin"}, {0x0089, "GN ReSound"},
    {0x009E, "Bose"}, {0x00C4, "LG Electronics"}, {0x00E0, "Google"}, {0x0118, "Radius Networks"},
    {0x012D, "Sony"}, {0x0131, "Cypress Semiconductor"}, {0x0154, "Pebble"}, {0x0157, "Huami (Amazfit)"},
    {0x0171, "Amazon"}, {0x01DA, "Logitech"}, {0x027D, "Huawei"}, {0x02E5, "Espressif"},
    {0x02FF, "Silicon Labs"}, {0x038F, "Xiaomi"}, {0x0499, "Ruuvi Innovations"}, {0x0822, "Adafruit"},
};

const Name<uint16_t> kServices[] = {
    {0x1800, "Generic Access"}, {0x1801, "Generic Attribute"}, {0x1802, "Immediate Alert"},
    {0x1803, "Link Loss"}, {0x1804, "Tx Power"}, {0x1805, "Current Time"}, {0x1808, "Glucose"},
    {0x1809, "Health Thermometer"}, {0x180A, "Device Information"}, {0x180D, "Heart Rate"},
    {0x180F, "Battery"}, {0x1810, "Blood Pressure"}, {0x1811, "Alert Notification"},
    {0x1812, "Human Interface Device"}, {0x1813, "Scan Parameters"}, {0x1814, "Running Speed and Cadence"},
    {0x1816, "Cycling Speed and Cadence"}, {0x1818, "Cycling Power"}, {0x1819, "Location and Navigation"},
    {0x181A, "Environmental Sensing"}, {0x181B, "Body Composition"}, {0x181C, "User Data"},
    {0x181D, "Weight Scale"}, {0x1820, "Internet Protocol Support"}, {0x1822, "Pulse Oximeter"},
    {0x1826, "Fitness Machine"}, {0x1827, "Mesh Provisioning"}, {0x1828, "Mesh Proxy"},
    {0x1843, "Audio Input Control"}, {0x1844, "Volume Control"}, {0x1845, "Volume Offset Control"},
    {0x1846, "Coordinated Set Identification"}, {0x1848, "Media Control"}, {0x1849, "Generic Media Control"},
    {0x184C, "Generic Telephone Bearer"}, {0x184D, "Microphone Control"}, {0x184E, "Audio Stream Control"},
    {0x184F, "Broadcast Audio Scan"}, {0x1850, "Published Audio Capabilities"},
    {0x1851, "Basic Audio Announcement"}, {0x1852, "Broadcast Audio Announcement"},
    {0x1853, "Common Audio"}, {0x1854, "Hearing Access"}, {0x1855, "Telephony and Media Audio"},
    {0x1856, "Public Broadcast Announcement"},
    // 16-bit UUIDs assigned to member companies
    {0xFCB2, "Unwanted tracker detection (DULT)"}, {0xFCD2, "BTHome"}, {0xFD44, "Apple Find My accessory"},
    {0xFD5A, "Samsung SmartTag"}, {0xFD6F, "Exposure Notification"}, {0xFE2C, "Google Fast Pair"},
    {0xFE59, "Nordic Secure DFU"}, {0xFE95, "Xiaomi MiBeacon"}, {0xFE9A, "Estimote"},
    {0xFEAA, "Eddystone (Google)"}, {0xFEED, "Tile"},
};

const Name<uint16_t> kCharacteristics[] = {
    {0x2A00, "Device Name"}, {0x2A01, "Appearance"}, {0x2A02, "Peripheral Privacy Flag"},
    {0x2A04, "Preferred Connection Parameters"}, {0x2A05, "Service Changed"}, {0x2A06, "Alert Level"},
    {0x2A07, "Tx Power Level"}, {0x2A19, "Battery Level"}, {0x2A1C, "Temperature Measurement"},
    {0x2A23, "System ID"}, {0x2A24, "Model Number"}, {0x2A25, "Serial Number"},
    {0x2A26, "Firmware Revision"}, {0x2A27, "Hardware Revision"}, {0x2A28, "Software Revision"},
    {0x2A29, "Manufacturer Name"}, {0x2A2B, "Current Time"}, {0x2A37, "Heart Rate Measurement"},
    {0x2A38, "Body Sensor Location"}, {0x2A4A, "HID Information"}, {0x2A4B, "Report Map"},
    {0x2A4C, "HID Control Point"}, {0x2A4D, "Report"}, {0x2A4E, "Protocol Mode"}, {0x2A50, "PnP ID"},
    {0x2A6D, "Pressure"}, {0x2A6E, "Temperature"}, {0x2A6F, "Humidity"}, {0x2AA6, "Central Address Resolution"},
    {0x2AC9, "Resolvable Private Address Only"}, {0x2B29, "Client Supported Features"},
    {0x2B2A, "Database Hash"}, {0x2B3A, "Server Supported Features"},
};

const Name<uint16_t> kDescriptors[] = {
    {0x2900, "Extended Properties"}, {0x2901, "User Description"}, {0x2902, "Client Configuration"},
    {0x2903, "Server Configuration"}, {0x2904, "Presentation Format"}, {0x2905, "Aggregate Format"},
    {0x2908, "Report Reference"},
};

const Name<uint8_t> kAdTypes[] = {
    {0x01, "Flags"}, {0x02, "16-bit UUIDs (partial)"}, {0x03, "16-bit UUIDs"}, {0x04, "32-bit UUIDs (partial)"},
    {0x05, "32-bit UUIDs"}, {0x06, "128-bit UUIDs (partial)"}, {0x07, "128-bit UUIDs"},
    {0x08, "Short name"}, {0x09, "Complete name"}, {0x0A, "TX power level"}, {0x0D, "Class of Device"},
    {0x0E, "Pairing hash C-192"}, {0x0F, "Pairing randomizer R-192"}, {0x10, "Device ID / SM TK"},
    {0x11, "SM OOB flags"}, {0x12, "Connection interval range"}, {0x14, "16-bit solicitation UUIDs"},
    {0x15, "128-bit solicitation UUIDs"}, {0x16, "Service data, 16-bit UUID"}, {0x17, "Public target address"},
    {0x18, "Random target address"}, {0x19, "Appearance"}, {0x1A, "Advertising interval"},
    {0x1B, "LE device address"}, {0x1C, "LE role"}, {0x1D, "Pairing hash C-256"},
    {0x1E, "Pairing randomizer R-256"}, {0x1F, "32-bit solicitation UUIDs"}, {0x20, "Service data, 32-bit UUID"},
    {0x21, "Service data, 128-bit UUID"}, {0x22, "LE SC confirmation"}, {0x23, "LE SC random"},
    {0x24, "URI"}, {0x25, "Indoor positioning"}, {0x26, "Transport discovery"}, {0x27, "LE supported features"},
    {0x28, "Channel map update"}, {0x29, "Mesh provisioning (PB-ADV)"}, {0x2A, "Mesh message"},
    {0x2B, "Mesh beacon"}, {0x2C, "BIGInfo"}, {0x2D, "Broadcast code"}, {0x2E, "Resolvable set identifier"},
    {0x2F, "Advertising interval (long)"}, {0x30, "Broadcast name"}, {0x31, "Encrypted advertising data"},
    {0x32, "PAwR timing"}, {0x34, "Electronic shelf label"}, {0x3D, "3D information"},
    {0xFF, "Manufacturer data"},
};

// Appearance category (bits 6-15).
const Name<uint16_t> kAppearance[] = {
    {0x000, "Unknown"}, {0x001, "Phone"}, {0x002, "Computer"}, {0x003, "Watch"}, {0x004, "Clock"},
    {0x005, "Display"}, {0x006, "Remote control"}, {0x007, "Eyeglasses"}, {0x008, "Tag"}, {0x009, "Keyring"},
    {0x00A, "Media player"}, {0x00B, "Barcode scanner"}, {0x00C, "Thermometer"}, {0x00D, "Heart rate sensor"},
    {0x00E, "Blood pressure"}, {0x00F, "Human interface device"}, {0x010, "Glucose meter"},
    {0x011, "Running/walking sensor"}, {0x012, "Cycling"}, {0x013, "Control device"}, {0x014, "Network device"},
    {0x015, "Sensor"}, {0x016, "Light fixture"}, {0x017, "Fan"}, {0x018, "HVAC"}, {0x019, "Air conditioning"},
    {0x01A, "Humidifier"}, {0x01B, "Heating"}, {0x01C, "Access control"}, {0x01D, "Motorized device"},
    {0x01E, "Power device"}, {0x01F, "Light source"}, {0x020, "Window covering"}, {0x021, "Audio sink"},
    {0x022, "Audio source"}, {0x023, "Motorized vehicle"}, {0x024, "Domestic appliance"},
    {0x025, "Wearable audio device"}, {0x026, "Aircraft"}, {0x027, "AV equipment"}, {0x028, "Display equipment"},
    {0x029, "Hearing aid"}, {0x02A, "Gaming"}, {0x02B, "Signage"}, {0x031, "Pulse oximeter"},
    {0x032, "Weight scale"}, {0x033, "Personal mobility device"}, {0x034, "Continuous glucose monitor"},
    {0x035, "Insulin pump"}, {0x036, "Medication delivery"}, {0x037, "Spirometer"},
    {0x051, "Outdoor sports activity"},
};

// HID sub-categories (category 0x00F), the most common appearance in practice.
const Name<uint16_t> kHidAppearance[] = {
    {0x3C1, "Keyboard"}, {0x3C2, "Mouse"}, {0x3C3, "Joystick"}, {0x3C4, "Gamepad"},
    {0x3C5, "Digitizer tablet"}, {0x3C6, "Card reader"}, {0x3C7, "Digital pen"}, {0x3C8, "Barcode scanner"},
};

const Name<uint8_t> kAppleTypes[] = {
    {0x02, "iBeacon"}, {0x03, "AirPrint"}, {0x05, "AirDrop"}, {0x06, "HomeKit"},
    {0x07, "Proximity Pairing"}, {0x08, "Hey Siri"}, {0x09, "AirPlay target"}, {0x0A, "AirPlay source"},
    {0x0B, "Magic Switch"}, {0x0C, "Handoff"}, {0x0D, "Instant Hotspot target"}, {0x0E, "Instant Hotspot source"},
    {0x0F, "Nearby Action"}, {0x10, "Nearby Info"}, {0x12, "Find My"},
};

const char* const kMajorClasses[] = {
    "Miscellaneous", "Computer", "Phone", "Network access point", "Audio/video", "Peripheral",
    "Imaging", "Wearable", "Toy", "Health",
};

}  // namespace

const char* companyName(uint16_t id) { return find(kCompanies, id); }
const char* serviceName(uint32_t uuid16) { return uuid16 > 0xFFFF ? nullptr : find(kServices, static_cast<uint16_t>(uuid16)); }
const char* characteristicName(uint32_t uuid16) {
    return uuid16 > 0xFFFF ? nullptr : find(kCharacteristics, static_cast<uint16_t>(uuid16));
}
const char* descriptorName(uint32_t uuid16) { return uuid16 > 0xFFFF ? nullptr : find(kDescriptors, static_cast<uint16_t>(uuid16)); }
const char* adTypeName(uint8_t type) { return find(kAdTypes, type); }
const char* appleTypeName(uint8_t type) { return find(kAppleTypes, type); }

std::string appearanceName(int appearance) {
    if (appearance < 0) return "";
    if (const char* hid = find(kHidAppearance, static_cast<uint16_t>(appearance))) return hid;
    const char* category = find(kAppearance, static_cast<uint16_t>(appearance >> 6));
    if (category == nullptr) return format("0x%04X", appearance);
    const int sub = appearance & 0x3F;
    return sub == 0 ? category : format("%s (sub 0x%02X)", category, sub);
}

std::string flagsText(int flags) {
    if (flags < 0) return "";
    static const char* const bits[] = {"LE Limited Discoverable", "LE General Discoverable", "BR/EDR not supported",
                                       "LE + BR/EDR (controller)", "LE + BR/EDR (host)"};
    std::string text;
    for (int bit = 0; bit < 5; bit++) {
        if (flags & (1 << bit)) text += (text.empty() ? "" : ", ") + std::string(bits[bit]);
    }
    return text.empty() ? "none" : text;
}

// Class of Device: bits 2-7 minor class, 8-12 major class, 13-23 service classes.
std::string majorClassName(uint32_t cod) {
    const uint32_t major = (cod >> 8) & 0x1F;
    if (major == 0x1F) return "Uncategorized";
    if (major < sizeof kMajorClasses / sizeof kMajorClasses[0]) return kMajorClasses[major];
    return format("Major 0x%02X", major);
}

std::string minorClassName(uint32_t cod) {
    const uint32_t major = (cod >> 8) & 0x1F;
    const uint32_t minor = (cod >> 2) & 0x3F;
    auto pick = [minor](std::initializer_list<const char*> names) -> std::string {
        if (minor < names.size()) return *(names.begin() + minor);
        return format("minor 0x%02X", minor);
    };
    switch (major) {
        case 1: return pick({"Uncategorized", "Desktop", "Server", "Laptop", "Handheld PC/PDA", "Palm-size PC/PDA",
                             "Wearable computer", "Tablet"});
        case 2: return pick({"Uncategorized", "Cellular", "Cordless", "Smartphone", "Modem/voice gateway", "ISDN access"});
        case 3: {
            static const char* const load[] = {"fully available", "1-17% used", "17-33% used", "33-50% used",
                                               "50-67% used", "67-83% used", "83-99% used", "no service"};
            return load[minor >> 3];
        }
        case 4: return pick({"Uncategorized", "Headset", "Hands-free", "Reserved", "Microphone", "Loudspeaker",
                             "Headphones", "Portable audio", "Car audio", "Set-top box", "HiFi audio", "VCR",
                             "Video camera", "Camcorder", "Video monitor", "Video display + speaker",
                             "Video conferencing", "Reserved", "Gaming/toy"});
        case 5: {
            static const char* const kinds[] = {"", "Keyboard", "Pointing device", "Keyboard + pointing"};
            static const char* const types[] = {"", "Joystick", "Gamepad", "Remote control", "Sensing device",
                                                "Digitizer tablet", "Card reader", "Digital pen", "Handheld scanner",
                                                "Gestural input"};
            const uint32_t type = minor & 0x0F;
            std::string text = kinds[minor >> 4];
            if (type != 0) text += (text.empty() ? "" : ", ") + std::string(type < 10 ? types[type] : "other");
            return text.empty() ? "Uncategorized" : text;
        }
        case 6: {
            std::string text;
            static const char* const kinds[] = {"Display", "Camera", "Scanner", "Printer"};
            for (int bit = 0; bit < 4; bit++) {
                if (minor & (4u << bit)) text += (text.empty() ? "" : ", ") + std::string(kinds[bit]);
            }
            return text.empty() ? "Uncategorized" : text;
        }
        case 7: return pick({"Uncategorized", "Wristwatch", "Pager", "Jacket", "Helmet", "Glasses", "Pin"});
        case 8: return pick({"Uncategorized", "Robot", "Vehicle", "Doll/action figure", "Controller", "Game"});
        case 9: return pick({"Uncategorized", "Blood pressure monitor", "Thermometer", "Weighing scale", "Glucose meter",
                             "Pulse oximeter", "Heart rate monitor", "Health data display", "Step counter",
                             "Body composition analyzer", "Peak flow monitor", "Medication monitor",
                             "Knee prosthesis", "Ankle prosthesis", "Generic health manager",
                             "Personal mobility device"});
        default: return minor == 0 ? "" : format("minor 0x%02X", minor);
    }
}

std::vector<std::string> serviceClassNames(uint32_t cod) {
    static const char* const names[] = {"Limited discoverable", "LE Audio", "Reserved", "Positioning", "Networking",
                                        "Rendering", "Capturing", "Object transfer", "Audio", "Telephony",
                                        "Information"};
    std::vector<std::string> out;
    for (int bit = 13; bit <= 23; bit++) {
        if (cod & (1u << bit)) out.push_back(names[bit - 13]);
    }
    return out;
}

}  // namespace halo
