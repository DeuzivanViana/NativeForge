// Device fingerprinting: turns the raw evidence of a scan into "TP-Link router", "iPhone",
// "Chromecast with Google TV"...
//
// Every clue adds points to one or more device types and leaves a line of evidence, so the
// details screen can show *why* a guess was made. The type with most points wins; the
// confidence comes from how far it is ahead of the runner-up. Strong clues, in rough order:
//   mDNS TXT records (Apple model identifiers, Chromecast "md", printer "ty"), UPnP device
//   descriptions, the iOS lockdown port 62078, RDP/SMB/IPP/RTSP ports, host names given by the
//   owner or the vendor's defaults, the MAC vendor, and the IP TTL (64 Unix, 128 Windows, 255 RTOS).
#include "netspecter.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace {

struct Scores {
    int points[static_cast<int>(DeviceType::Count)] = {0};
    std::vector<std::string> evidence;

    void add(DeviceType type, int value, const std::string& why) {
        points[static_cast<int>(type)] += value;
        evidence.push_back(why);
    }
    void note(const std::string& why) { evidence.push_back(why); }
};

std::string lower(std::string text) {
    for (char& c : text) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return text;
}

bool has(const std::string& text, const char* needle) { return text.find(needle) != std::string::npos; }

bool hasPort(const Device& d, int port) { return std::find(d.openPorts.begin(), d.openPorts.end(), port) != d.openPorts.end(); }

const MdnsService* service(const Device& d, const char* type) {
    for (const MdnsService& s : d.services) {
        if (s.type == type) return &s;
    }
    return nullptr;
}

// What a MAC vendor usually makes. Weak clues: Samsung makes phones, TVs and fridges.
struct VendorHint {
    const char* vendor;
    DeviceType type;
    int points;
};
const VendorHint kVendorHints[] = {
    {"Apple", DeviceType::Phone, 12}, {"Samsung", DeviceType::Phone, 15}, {"Xiaomi", DeviceType::Phone, 15},
    {"Huawei", DeviceType::Phone, 8}, {"Honor", DeviceType::Phone, 25}, {"OPPO", DeviceType::Phone, 25},
    {"vivo", DeviceType::Phone, 25}, {"OnePlus", DeviceType::Phone, 25}, {"realme", DeviceType::Phone, 25},
    {"Motorola", DeviceType::Phone, 25}, {"Nothing", DeviceType::Phone, 25}, {"Fairphone", DeviceType::Phone, 25},
    {"Tecno/Infinix", DeviceType::Phone, 25}, {"HTC", DeviceType::Phone, 15}, {"BlackBerry", DeviceType::Phone, 20},
    {"Google", DeviceType::Streamer, 10}, {"LG", DeviceType::Tv, 15}, {"TCL", DeviceType::Tv, 25},
    {"Hisense", DeviceType::Tv, 25}, {"Vizio", DeviceType::Tv, 30}, {"Panasonic", DeviceType::Tv, 12},
    {"Sharp", DeviceType::Tv, 15}, {"Sony", DeviceType::Tv, 10}, {"Roku", DeviceType::Streamer, 45},
    {"Amazon", DeviceType::Streamer, 20}, {"Sonos", DeviceType::Speaker, 50}, {"Bose", DeviceType::Speaker, 40},
    {"Harman/JBL", DeviceType::Speaker, 30}, {"Nintendo", DeviceType::Console, 45}, {"Valve", DeviceType::Console, 35},
    {"Canon", DeviceType::Printer, 35}, {"Epson", DeviceType::Printer, 40}, {"Brother", DeviceType::Printer, 45},
    {"Xerox", DeviceType::Printer, 45}, {"Lexmark", DeviceType::Printer, 45}, {"HP", DeviceType::Computer, 10},
    {"Hikvision", DeviceType::Camera, 45}, {"Dahua", DeviceType::Camera, 45}, {"EZVIZ", DeviceType::Camera, 45},
    {"Wyze", DeviceType::Camera, 35}, {"Arlo", DeviceType::Camera, 40}, {"Ring", DeviceType::Camera, 35},
    {"Synology", DeviceType::Storage, 50}, {"QNAP", DeviceType::Storage, 50}, {"Western Digital", DeviceType::Storage, 30},
    {"Espressif", DeviceType::SmartHome, 40}, {"Tuya", DeviceType::SmartHome, 45}, {"Shelly", DeviceType::SmartHome, 50},
    {"Sonoff", DeviceType::SmartHome, 50}, {"Philips/Signify", DeviceType::SmartHome, 45}, {"Aqara", DeviceType::SmartHome, 45},
    {"Nest", DeviceType::SmartHome, 35}, {"Silicon Labs", DeviceType::SmartHome, 25}, {"Texas Instruments", DeviceType::SmartHome, 15},
    {"Nordic", DeviceType::SmartHome, 20}, {"Garmin", DeviceType::Wearable, 35}, {"Fitbit", DeviceType::Wearable, 45},
    {"Meta", DeviceType::Console, 25}, {"Raspberry Pi", DeviceType::Computer, 40},
    {"Intel", DeviceType::Computer, 30}, {"Dell", DeviceType::Computer, 30}, {"Lenovo", DeviceType::Computer, 25},
    {"ASUS", DeviceType::Computer, 12}, {"Acer", DeviceType::Computer, 30}, {"Microsoft", DeviceType::Computer, 20},
    {"Realtek", DeviceType::Computer, 10}, {"AzureWave", DeviceType::Computer, 20}, {"Lite-On", DeviceType::Computer, 20},
    {"Foxconn", DeviceType::Computer, 12}, {"Compal", DeviceType::Computer, 25}, {"Quanta", DeviceType::Computer, 25},
    {"Wistron", DeviceType::Computer, 25}, {"Pegatron", DeviceType::Computer, 20}, {"Murata", DeviceType::Phone, 10},
    {"Positivo", DeviceType::Computer, 25}, {"Multilaser", DeviceType::Tablet, 15},
    {"Amlogic", DeviceType::Streamer, 30}, {"Rockchip", DeviceType::Streamer, 20}, {"Allwinner", DeviceType::Streamer, 20},
    {"TP-Link", DeviceType::Network, 20}, {"Netgear", DeviceType::Network, 25}, {"D-Link", DeviceType::Network, 25},
    {"Ubiquiti", DeviceType::Network, 40}, {"MikroTik", DeviceType::Network, 45}, {"Cisco Meraki", DeviceType::Network, 45},
    {"Linksys", DeviceType::Network, 30}, {"ZTE", DeviceType::Network, 20}, {"Intelbras", DeviceType::Network, 20},
    {"Tenda", DeviceType::Network, 35}, {"Mercusys", DeviceType::Network, 40}, {"AVM (FRITZ!)", DeviceType::Network, 40},
    {"Arris", DeviceType::Network, 35}, {"Technicolor", DeviceType::Network, 40}, {"Sagemcom", DeviceType::Network, 40},
    {"Askey", DeviceType::Network, 35}, {"Fiberhome", DeviceType::Network, 35}, {"Zyxel", DeviceType::Network, 35},
    {"Nokia", DeviceType::Network, 20}, {"eero", DeviceType::Network, 45}, {"Plume", DeviceType::Network, 45},
    {"VMware", DeviceType::Virtual, 70}, {"Parallels", DeviceType::Virtual, 70}, {"VirtualBox", DeviceType::Virtual, 70},
    {"QEMU/KVM", DeviceType::Virtual, 60},
};

// Apple model identifiers (from mDNS TXT "model"/"am") to product names.
struct AppleModel {
    const char* prefix;
    const char* name;
    DeviceType type;
};
const AppleModel kAppleExact[] = {
    {"AudioAccessory1,", "HomePod", DeviceType::Speaker}, {"AudioAccessory5,1", "HomePod mini", DeviceType::Speaker},
    {"AudioAccessory6,1", "HomePod (2nd generation)", DeviceType::Speaker}, {"AppleTV5,3", "Apple TV HD", DeviceType::Streamer},
    {"AppleTV6,2", "Apple TV 4K", DeviceType::Streamer}, {"AppleTV11,1", "Apple TV 4K (2nd generation)", DeviceType::Streamer},
    {"AppleTV14,1", "Apple TV 4K (3rd generation)", DeviceType::Streamer}, {"MacBookAir10,1", "MacBook Air (M1, 2020)", DeviceType::Computer},
    {"MacBookPro17,1", "MacBook Pro 13\" (M1, 2020)", DeviceType::Computer}, {"Macmini9,1", "Mac mini (M1, 2020)", DeviceType::Computer},
    {"iMac21,", "iMac 24\" (M1, 2021)", DeviceType::Computer},
};
const AppleModel kAppleFamilies[] = {
    {"iPhone", "iPhone", DeviceType::Phone}, {"iPad", "iPad", DeviceType::Tablet}, {"iPod", "iPod touch", DeviceType::Phone},
    {"MacBookPro", "MacBook Pro", DeviceType::Computer}, {"MacBookAir", "MacBook Air", DeviceType::Computer},
    {"MacBook", "MacBook", DeviceType::Computer}, {"iMac", "iMac", DeviceType::Computer}, {"Macmini", "Mac mini", DeviceType::Computer},
    {"MacPro", "Mac Pro", DeviceType::Computer}, {"Mac", "Mac", DeviceType::Computer}, {"AppleTV", "Apple TV", DeviceType::Streamer},
    {"AudioAccessory", "HomePod", DeviceType::Speaker}, {"Watch", "Apple Watch", DeviceType::Wearable},
};

bool appleModel(const std::string& identifier, std::string& name, DeviceType& type) {
    for (const AppleModel& m : kAppleExact) {
        if (identifier.rfind(m.prefix, 0) == 0) {
            name = std::string(m.name) + " [" + identifier + "]";
            type = m.type;
            return true;
        }
    }
    for (const AppleModel& m : kAppleFamilies) {
        if (identifier.rfind(m.prefix, 0) == 0 && identifier.size() > strlen(m.prefix) && isdigit(static_cast<unsigned char>(identifier[strlen(m.prefix)]))) {
            name = std::string(m.name) + " [" + identifier + "]";
            type = m.type;
            return true;
        }
    }
    return false;
}

// "Galaxy-S23-Ultra" -> "Galaxy S23 Ultra": up to `words` words from where `marker` starts.
std::string productFromHost(const std::string& host, const char* marker, int words) {
    const std::string low = lower(host);
    const size_t at = low.find(marker);
    if (at == std::string::npos) return "";
    std::string out;
    int count = 1;
    for (size_t i = at; i < host.size(); i++) {
        char c = host[i];
        if (c == '-' || c == '_' || c == ' ' || c == '.') {
            if (++count > words || c == '.') break;
            c = ' ';
        }
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string firstLabel(const std::string& name) {
    const size_t dot = name.find('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

}  // namespace

void classify(Device& d, const std::string& selfModel) {
    Scores s;
    d.model.clear();
    d.os.clear();
    std::string modelFrom;
    auto setModel = [&](const std::string& model, const char* source) {
        if (d.model.empty() && !model.empty()) {
            d.model = model;
            modelFrom = source;
        }
    };

    if (d.self) {
        d.type = DeviceType::Phone;
        d.confidence = 100;
        d.model = selfModel;
        d.name = selfModel.empty() ? "This device" : selfModel;
#if defined(__ANDROID__)
        d.os = "Android";
#else
        d.os = "Linux";
#endif
        d.evidence = {"this is the device running the scan", "model from the system (android.os.Build)"};
        return;
    }
    if (d.gateway) s.add(DeviceType::Router, 70, "default gateway of this network (DHCP)");

    // ---- MAC address
    if (d.hasMac && d.randomMac) {
        s.add(DeviceType::Phone, 18, "private (randomized) MAC: phones, tablets and laptops do this per network");
        s.points[static_cast<int>(DeviceType::Tablet)] += 6;
        s.points[static_cast<int>(DeviceType::Computer)] += 6;
    }
    if (!d.vendor.empty()) {
        for (const VendorHint& h : kVendorHints) {
            if (d.vendor == h.vendor) {
                s.add(h.type, h.points, "MAC vendor " + d.vendor + " usually means " + lower(typeName(h.type)));
                break;
            }
        }
    }

    // ---- names: the owner's or the maker's defaults
    std::string names = lower(d.dnsName + " " + d.mdnsName + " " + d.netbiosName + " " + d.upnpName);
    for (const MdnsService& sv : d.services) names += " " + lower(sv.instance);
    struct NameRule {
        const char* needle;
        DeviceType type;
        int points;
        const char* model;
    };
    static const NameRule nameRules[] = {
        {"iphone", DeviceType::Phone, 60, "iPhone"}, {"ipad", DeviceType::Tablet, 60, "iPad"},
        {"macbook", DeviceType::Computer, 55, "MacBook"}, {"imac", DeviceType::Computer, 55, "iMac"},
        {"mac-mini", DeviceType::Computer, 55, "Mac mini"}, {"apple-tv", DeviceType::Streamer, 60, "Apple TV"},
        {"appletv", DeviceType::Streamer, 60, "Apple TV"}, {"homepod", DeviceType::Speaker, 60, "HomePod"},
        {"galaxy-tab", DeviceType::Tablet, 60, nullptr}, {"galaxy tab", DeviceType::Tablet, 60, nullptr},
        {"galaxy", DeviceType::Phone, 50, nullptr}, {"pixel", DeviceType::Phone, 45, nullptr},
        {"redmi", DeviceType::Phone, 50, nullptr}, {"poco", DeviceType::Phone, 45, nullptr},
        {"moto", DeviceType::Phone, 35, nullptr}, {"oneplus", DeviceType::Phone, 50, nullptr},
        {"android", DeviceType::Phone, 35, nullptr}, {"desktop-", DeviceType::Computer, 50, nullptr},
        {"laptop-", DeviceType::Computer, 50, nullptr}, {"raspberrypi", DeviceType::Computer, 55, "Raspberry Pi"},
        {"esp_", DeviceType::SmartHome, 50, "ESP8266/ESP32 module"}, {"esp-", DeviceType::SmartHome, 50, "ESP8266/ESP32 module"},
        {"esp32", DeviceType::SmartHome, 55, "ESP32"}, {"tasmota", DeviceType::SmartHome, 60, "Tasmota firmware"},
        {"shelly", DeviceType::SmartHome, 60, nullptr}, {"sonoff", DeviceType::SmartHome, 60, nullptr},
        {"chromecast", DeviceType::Streamer, 60, "Chromecast"}, {"roku", DeviceType::Streamer, 50, nullptr},
        {"firetv", DeviceType::Streamer, 55, "Fire TV"}, {"fire-tv", DeviceType::Streamer, 55, "Fire TV"},
        {"echo", DeviceType::Speaker, 30, nullptr}, {"lgwebostv", DeviceType::Tv, 65, "LG webOS TV"},
        {"webos", DeviceType::Tv, 50, nullptr}, {"bravia", DeviceType::Tv, 60, "Sony BRAVIA"},
        {"smart-tv", DeviceType::Tv, 50, nullptr}, {"smarttv", DeviceType::Tv, 50, nullptr},
        {"printer", DeviceType::Printer, 50, nullptr}, {"epson", DeviceType::Printer, 40, nullptr},
        {"laserjet", DeviceType::Printer, 60, nullptr}, {"officejet", DeviceType::Printer, 60, nullptr},
        {"deskjet", DeviceType::Printer, 60, nullptr}, {"canon", DeviceType::Printer, 30, nullptr},
        {"ipcam", DeviceType::Camera, 50, nullptr}, {"camera", DeviceType::Camera, 45, nullptr},
        {"diskstation", DeviceType::Storage, 65, "Synology DiskStation"}, {"nas", DeviceType::Storage, 25, nullptr},
        {"xbox", DeviceType::Console, 65, "Xbox"}, {"playstation", DeviceType::Console, 65, "PlayStation"},
        {"ps5", DeviceType::Console, 50, "PlayStation 5"}, {"ps4", DeviceType::Console, 50, "PlayStation 4"},
        {"nintendo", DeviceType::Console, 55, "Nintendo Switch"}, {"steamdeck", DeviceType::Console, 65, "Steam Deck"},
        {"watch", DeviceType::Wearable, 30, nullptr}, {"kindle", DeviceType::Tablet, 55, "Kindle"},
        {"router", DeviceType::Router, 40, nullptr}, {"archer", DeviceType::Router, 40, nullptr},
        {"fritz", DeviceType::Router, 50, "FRITZ!Box"}, {"homeassistant", DeviceType::Computer, 50, "Home Assistant"},
        {"octopi", DeviceType::Computer, 45, "OctoPrint on Raspberry Pi"}, {"windows", DeviceType::Computer, 30, nullptr},
    };
    const char* nameModel = nullptr;  // used last: every other source is more precise
    for (const NameRule& rule : nameRules) {
        if (!has(names, rule.needle)) continue;
        s.add(rule.type, rule.points, std::string("name contains \"") + rule.needle + "\"");
        nameModel = rule.model;
        break;  // the first, most specific rule only
    }

    // ---- mDNS services
    std::string appleId;
    for (const char* key : {"model", "am", "rpMd"}) {
        for (const MdnsService& sv : d.services) {
            const std::string value = txtValue(sv, key);
            if (appleId.empty() && !value.empty()) {
                std::string name;
                DeviceType type;
                if (appleModel(value, name, type)) appleId = value;
            }
        }
    }
    if (!appleId.empty()) {
        std::string name;
        DeviceType type = DeviceType::Unknown;
        appleModel(appleId, name, type);
        s.add(type, 90, "Apple model identifier " + appleId + " in mDNS TXT");
        setModel(name, "mDNS TXT");
    }
    if (const MdnsService* cast = service(d, "_googlecast._tcp")) {
        const std::string md = txtValue(*cast, "md");
        const std::string low = lower(md);
        DeviceType type = DeviceType::Streamer;
        if (has(low, "nest mini") || has(low, "nest audio") || has(low, "home mini") || has(low, "google home") || has(low, "speaker")) type = DeviceType::Speaker;
        else if (has(low, "nest hub")) type = DeviceType::SmartHome;
        else if (has(low, "tv") && !has(low, "google tv") && !has(low, "chromecast")) type = DeviceType::Tv;
        s.add(type, 80, "Google Cast receiver" + (md.empty() ? std::string() : " model \"" + md + "\""));
        setModel(md, "Google Cast TXT md");
    }
    for (const char* printer : {"_ipp._tcp", "_ipps._tcp", "_printer._tcp", "_pdl-datastream._tcp", "_uscan._tcp", "_scanner._tcp"}) {
        if (const MdnsService* p = service(d, printer)) {
            s.add(DeviceType::Printer, 75, std::string("announces ") + printer);
            std::string ty = txtValue(*p, "ty");
            if (ty.empty()) ty = txtValue(*p, "usb_MDL");
            if (ty.empty()) ty = txtValue(*p, "product");
            setModel(ty, "printer TXT ty");
            break;
        }
    }
    struct ServiceRule {
        const char* type;
        DeviceType device;
        int points;
        const char* why;
    };
    static const ServiceRule serviceRules[] = {
        {"_apple-mobdev2._tcp", DeviceType::Phone, 45, "iOS Wi-Fi sync service"},
        {"_companion-link._tcp", DeviceType::Phone, 12, "Apple companion link (iCloud device)"},
        {"_airplay._tcp", DeviceType::Streamer, 25, "AirPlay receiver"},
        {"_raop._tcp", DeviceType::Speaker, 25, "AirPlay audio (RAOP) receiver"},
        {"_sonos._tcp", DeviceType::Speaker, 75, "Sonos service"},
        {"_spotify-connect._tcp", DeviceType::Speaker, 25, "Spotify Connect speaker"},
        {"_hap._tcp", DeviceType::SmartHome, 50, "HomeKit accessory"},
        {"_homekit._tcp", DeviceType::SmartHome, 40, "HomeKit"},
        {"_matter._tcp", DeviceType::SmartHome, 45, "Matter smart-home device"},
        {"_matterc._udp", DeviceType::SmartHome, 45, "Matter device waiting to be paired"},
        {"_esphomelib._tcp", DeviceType::SmartHome, 70, "ESPHome firmware"},
        {"_hue._tcp", DeviceType::SmartHome, 70, "Philips Hue bridge"},
        {"_meshcop._udp", DeviceType::SmartHome, 25, "Thread border router"},
        {"_androidtvremote2._tcp", DeviceType::Tv, 55, "Android TV remote service"},
        {"_amzn-wplay._tcp", DeviceType::Streamer, 55, "Amazon Fire TV"},
        {"_roku-rcp._tcp", DeviceType::Streamer, 65, "Roku"},
        {"_viziocast._tcp", DeviceType::Tv, 65, "Vizio SmartCast"},
        {"_xbox._tcp", DeviceType::Console, 75, "Xbox service"},
        {"_nvstream._tcp", DeviceType::Computer, 35, "NVIDIA GameStream/Sunshine host"},
        {"_workstation._tcp", DeviceType::Computer, 45, "Linux workstation (Avahi)"},
        {"_ssh._tcp", DeviceType::Computer, 20, "announces SSH"},
        {"_smb._tcp", DeviceType::Computer, 20, "announces SMB file sharing"},
        {"_afpovertcp._tcp", DeviceType::Storage, 20, "announces AFP file sharing"},
        {"_adisk._tcp", DeviceType::Storage, 35, "Time Machine disk"},
        {"_plexmediasvr._tcp", DeviceType::Storage, 25, "Plex media server"},
        {"_sleep-proxy._udp", DeviceType::Streamer, 15, "Bonjour sleep proxy (Apple TV, HomePod)"},
        {"_daap._tcp", DeviceType::Computer, 15, "iTunes/Music library sharing"},
    };
    for (const ServiceRule& rule : serviceRules) {
        if (service(d, rule.type) != nullptr) s.add(rule.device, rule.points, std::string(rule.why) + " (" + rule.type + ")");
    }
    if (const MdnsService* hap = service(d, "_hap._tcp")) setModel(txtValue(*hap, "md"), "HomeKit TXT md");
    if (const MdnsService* air = service(d, "_airplay._tcp")) {
        const std::string model = txtValue(*air, "model");
        if (!model.empty() && appleId.empty()) setModel(model, "AirPlay TXT model");
    }
    if (service(d, "_esphomelib._tcp") != nullptr) setModel("ESPHome device", "mDNS");
    if (service(d, "_hue._tcp") != nullptr) setModel("Philips Hue Bridge", "mDNS");

    // ---- UPnP / SSDP
    const std::string upnp = lower(d.upnpType), server = lower(d.ssdpServer);
    if (upnp == "internetgatewaydevice") s.add(DeviceType::Router, 70, "UPnP InternetGatewayDevice");
    else if (has(upnp, "wlanaccesspoint")) s.add(DeviceType::Network, 50, "UPnP WLAN access point");
    else if (upnp == "mediarenderer") s.add(DeviceType::Tv, 35, "UPnP media renderer (TV or speaker)");
    else if (upnp == "mediaserver") s.add(DeviceType::Storage, 30, "UPnP media server");
    else if (upnp == "zoneplayer") s.add(DeviceType::Speaker, 75, "Sonos ZonePlayer");
    else if (has(upnp, "printer")) s.add(DeviceType::Printer, 60, "UPnP printer");
    else if (has(upnp, "dial")) s.add(DeviceType::Tv, 30, "DIAL (cast-to-TV) device");
    if (has(server, "sonos")) s.add(DeviceType::Speaker, 50, "SSDP server says Sonos");
    if (has(server, "roku")) s.add(DeviceType::Streamer, 50, "SSDP server says Roku");
    if (has(server, "webos") || has(server, "tizen")) s.add(DeviceType::Tv, 50, "smart TV OS in SSDP server");
    if (has(server, "miniupnpd")) s.add(DeviceType::Router, 35, "MiniUPnPd (router UPnP daemon)");
    if (has(server, "windows")) s.add(DeviceType::Computer, 30, "SSDP server says Windows");
    if (!d.upnpMaker.empty() || !d.upnpModel.empty()) {
        // "Archer C6" from "TP-Link": prefix the maker's first word unless the model already has it.
        std::string model = d.upnpModel;
        const std::string makerWord = d.upnpMaker.substr(0, d.upnpMaker.find(' '));
        if (!makerWord.empty() && !has(lower(model), lower(makerWord).c_str())) model = d.upnpMaker + (model.empty() ? "" : " " + model);
        setModel(model, "UPnP description");
    }

    // ---- open ports
    struct PortRule {
        int port;
        DeviceType type;
        int points;
        const char* why;
    };
    static const PortRule portRules[] = {
        {62078, DeviceType::Phone, 70, "tcp/62078 open: iOS lockdown service (iPhone/iPad)"},
        {3389, DeviceType::Computer, 55, "tcp/3389 open: Windows Remote Desktop"},
        {445, DeviceType::Computer, 20, "tcp/445 open: SMB file sharing"},
        {139, DeviceType::Computer, 10, "tcp/139 open: NetBIOS session"},
        {548, DeviceType::Storage, 20, "tcp/548 open: AFP (Mac or NAS)"},
        {9100, DeviceType::Printer, 60, "tcp/9100 open: raw printing (JetDirect)"},
        {631, DeviceType::Printer, 35, "tcp/631 open: IPP printing"},
        {515, DeviceType::Printer, 40, "tcp/515 open: LPD printing"},
        {554, DeviceType::Camera, 50, "tcp/554 open: RTSP video stream"},
        {8009, DeviceType::Streamer, 40, "tcp/8009 open: Google Cast"},
        {8060, DeviceType::Streamer, 60, "tcp/8060 open: Roku ECP"},
        {1400, DeviceType::Speaker, 55, "tcp/1400 open: Sonos"},
        {5555, DeviceType::Streamer, 25, "tcp/5555 open: adb (Android TV box or debug phone)"},
        {53, DeviceType::Router, 30, "tcp/53 open: DNS forwarder"},
        {23, DeviceType::Network, 20, "tcp/23 open: telnet (routers, IoT)"},
        {1883, DeviceType::SmartHome, 20, "tcp/1883 open: MQTT broker"},
        {32400, DeviceType::Storage, 25, "tcp/32400 open: Plex server"},
        {22, DeviceType::Computer, 12, "tcp/22 open: SSH"},
        {21, DeviceType::Storage, 12, "tcp/21 open: FTP"},
        {7000, DeviceType::Streamer, 15, "tcp/7000 open: AirPlay"},
    };
    for (const PortRule& rule : portRules) {
        if (hasPort(d, rule.port)) s.add(rule.type, rule.points, rule.why);
    }
    if (hasPort(d, 5000) && hasPort(d, 5001)) s.add(DeviceType::Storage, 45, "tcp/5000+5001 open: Synology DSM web");

    // ---- NetBIOS, TTL
    if (!d.netbiosName.empty()) s.add(DeviceType::Computer, 30, "answers NetBIOS as \"" + d.netbiosName + "\" (Windows or Samba)");
    if (d.ttl > 128) s.add(DeviceType::Network, 15, "TTL " + std::to_string(d.ttl) + ": network gear or embedded RTOS starts at 255");
    else if (d.ttl > 64) s.add(DeviceType::Computer, 15, "TTL " + std::to_string(d.ttl) + ": Windows starts at 128");
    else if (d.ttl > 0) s.note("TTL " + std::to_string(d.ttl) + ": Linux, Android, iOS or macOS start at 64");

    // A gateway that also looks like "network gear" is simply the router.
    if (d.gateway) {
        s.points[static_cast<int>(DeviceType::Router)] += s.points[static_cast<int>(DeviceType::Network)];
        s.points[static_cast<int>(DeviceType::Network)] = 0;
    }

    // ---- pick the winner
    int best = 0, second = 0;
    DeviceType winner = DeviceType::Unknown;
    for (int t = 1; t < static_cast<int>(DeviceType::Count); t++) {
        const int p = s.points[t];
        if (p > best) {
            second = best;
            best = p;
            winner = static_cast<DeviceType>(t);
        } else if (p > second) {
            second = p;
        }
    }
    d.type = best >= 12 ? winner : DeviceType::Unknown;
    d.confidence = d.type == DeviceType::Unknown ? 0 : std::max(5, std::min(99, best - second / 2));

    // ---- model from the host name when nothing better said it
    if (nameModel != nullptr) setModel(nameModel, "host name");
    const std::string host = !d.dnsName.empty() ? firstLabel(d.dnsName) : !d.mdnsName.empty() ? d.mdnsName : d.netbiosName;
    for (const auto& marker : {std::make_pair("galaxy", 4), std::make_pair("pixel", 3), std::make_pair("redmi", 4),
                               std::make_pair("poco", 3), std::make_pair("moto", 3), std::make_pair("oneplus", 3)}) {
        setModel(productFromHost(host, marker.first, marker.second), "host name");
    }

    // ---- operating system
    const std::string modelLow = lower(d.model);
    if (has(modelLow, "apple tv")) d.os = "tvOS";
    else if (has(modelLow, "homepod")) d.os = "audioOS";
    else if (has(modelLow, "iphone") || has(modelLow, "ipad")) d.os = "iOS / iPadOS";
    else if (has(modelLow, "mac")) d.os = "macOS";
    else if (hasPort(d, 62078) || service(d, "_apple-mobdev2._tcp")) d.os = "iOS / iPadOS";
    else if (hasPort(d, 3389) || has(names, "desktop-") || has(names, "laptop-") || has(server, "windows")) d.os = "Windows";
    else if (service(d, "_androidtvremote2._tcp") || hasPort(d, 5555)) d.os = "Android / Google TV";
    else if (has(names, "android") || has(names, "galaxy") || has(names, "pixel") || has(names, "redmi")) d.os = "Android";
    else if (has(server, "webos")) d.os = "webOS";
    else if (has(server, "tizen")) d.os = "Tizen";
    else if (service(d, "_esphomelib._tcp") || d.vendor == "Espressif") d.os = "ESP-IDF / RTOS firmware";
    else if (service(d, "_workstation._tcp") || d.vendor == "Raspberry Pi") d.os = "Linux";
    else if (!d.netbiosName.empty() && d.ttl > 64 && d.ttl <= 128) d.os = "Windows";
    else if (!d.hinfo.empty()) d.os = d.hinfo;
    else if (d.ttl > 128) d.os = "Embedded / network OS (TTL 255)";
    else if (d.ttl > 64) d.os = "Windows (TTL 128)";
    else if (d.ttl > 0) d.os = "Unix-like (TTL 64)";

    // ---- display name
    std::string name;
    if (const MdnsService* cast = service(d, "_googlecast._tcp")) name = txtValue(*cast, "fn");
    if (name.empty()) name = d.upnpName;
    if (name.empty()) {
        for (const char* type : {"_airplay._tcp", "_companion-link._tcp", "_raop._tcp", "_hap._tcp", "_ipp._tcp", "_printer._tcp", "_sonos._tcp"}) {
            if (const MdnsService* sv = service(d, type)) {
                name = sv->instance;
                const size_t at = name.find('@');  // RAOP: "A1B2C3D4E5F6@Kitchen"
                if (at != std::string::npos) name = name.substr(at + 1);
                break;
            }
        }
    }
    if (name.empty()) name = d.mdnsName;
    if (name.empty()) name = d.netbiosName;
    if (name.empty() && !d.dnsName.empty()) name = firstLabel(d.dnsName);
    if (name.empty() && !d.model.empty()) name = d.model.substr(0, d.model.find(" ["));
    if (name.empty() && d.gateway) name = d.vendor.empty() ? "Router" : d.vendor + " router";
    if (name.empty() && !d.vendor.empty()) name = d.vendor + (d.type == DeviceType::Unknown ? " device" : " " + lower(typeName(d.type)));
    if (name.empty()) name = d.type == DeviceType::Unknown ? "Unknown device" : typeName(d.type);
    d.name = name;
    if (!modelFrom.empty()) s.note("model from " + modelFrom);
    d.evidence = std::move(s.evidence);
}
