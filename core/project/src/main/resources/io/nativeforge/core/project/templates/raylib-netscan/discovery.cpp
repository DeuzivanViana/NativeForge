// The LAN scan. Runs on its own thread in six phases; devices show up on screen as soon as any
// phase hears from them:
//
//   1. ICMP echo sweep     one ping socket fires at every address, replies give RTT and TTL
//   2. TCP probes          hosts that ignore pings often answer a connect() with SYN-ACK or RST
//   3. UDP name probes     NetBIOS NBSTAT (Windows/Samba names + MAC), mDNS (Apple, Android,
//                          Chromecast, printers...) and SSDP/UPnP (routers, TVs, speakers)
//   4. ARP table           MAC addresses the kernel learned while we probed (when Android allows)
//   5. Reverse DNS         names the router's DNS gives out for its DHCP leases
//   6. Fingerprint         a quick port probe, UPnP descriptions, then classify() per device
//
// mDNS and SSDP queries go out from an ordinary port, so responders answer by unicast (RFC 6762
// "legacy unicast"): no multicast lock or special permission is needed.
#include "netspecter.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

// ---------------------------------------------------------------- DNS wire format

static void putName(std::vector<uint8_t>& out, const std::string& name) {
    size_t start = 0;
    while (start < name.size()) {
        size_t dot = name.find('.', start);
        if (dot == std::string::npos) dot = name.size();
        const size_t length = std::min<size_t>(dot - start, 63);
        out.push_back(static_cast<uint8_t>(length));
        out.insert(out.end(), name.begin() + static_cast<long>(start), name.begin() + static_cast<long>(start + length));
        start = dot + 1;
    }
    out.push_back(0);
}

static void put16(std::vector<uint8_t>& out, int value) {
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value));
}

std::vector<uint8_t> dnsQuery(uint16_t id, const std::vector<std::pair<std::string, int>>& questions, bool unicastResponse, bool recursion) {
    std::vector<uint8_t> out;
    put16(out, id);
    put16(out, recursion ? 0x0100 : 0);
    put16(out, static_cast<int>(questions.size()));
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    for (const auto& question : questions) {
        putName(out, question.first);
        put16(out, question.second);
        put16(out, unicastResponse ? 0x8001 : 0x0001);  // class IN, top bit = "answer me by unicast"
    }
    return out;
}

std::string reverseName(Ip4 ip) {
    return std::to_string(ip & 255) + "." + std::to_string((ip >> 8) & 255) + "." + std::to_string((ip >> 16) & 255) + "." +
           std::to_string(ip >> 24) + ".in-addr.arpa";
}

namespace {

struct Reader {
    const uint8_t* data;
    size_t size, at = 0;
    bool ok = true;

    int u8() {
        if (at + 1 > size) { ok = false; return 0; }
        return data[at++];
    }
    int u16() {
        if (at + 2 > size) { ok = false; return 0; }
        const int value = (data[at] << 8) | data[at + 1];
        at += 2;
        return value;
    }
    uint32_t u32() {
        const uint32_t high = static_cast<uint32_t>(u16());
        return (high << 16) | static_cast<uint32_t>(u16());
    }

    // A name, following compression pointers (bounded, so a loop in a bad packet ends).
    std::string name() {
        std::string result;
        size_t position = at;
        bool jumped = false;
        for (int hops = 0; hops < 64; hops++) {
            if (position >= size) { ok = false; return result; }
            const int length = data[position];
            if (length == 0) {
                if (!jumped) at = position + 1;
                return result;
            }
            if ((length & 0xC0) == 0xC0) {
                if (position + 1 >= size) { ok = false; return result; }
                const size_t target = static_cast<size_t>(((length & 0x3F) << 8) | data[position + 1]);
                if (!jumped) at = position + 2;
                jumped = true;
                position = target;
                continue;
            }
            if (position + 1 + static_cast<size_t>(length) > size) { ok = false; return result; }
            if (!result.empty()) result += '.';
            result.append(reinterpret_cast<const char*>(data + position + 1), static_cast<size_t>(length));
            position += 1 + static_cast<size_t>(length);
        }
        ok = false;
        return result;
    }
};

}  // namespace

bool parseDns(const uint8_t* data, size_t size, uint16_t& id, std::vector<DnsRecord>& records) {
    Reader r{data, size};
    id = static_cast<uint16_t>(r.u16());
    r.u16();  // flags
    const int questions = r.u16(), answers = r.u16(), authority = r.u16(), additional = r.u16();
    if (!r.ok || questions > 64) return false;
    for (int i = 0; i < questions && r.ok; i++) {
        r.name();
        r.u16();
        r.u16();
    }
    const int total = std::min(answers + authority + additional, 256);
    for (int i = 0; i < total && r.ok; i++) {
        DnsRecord record;
        record.name = r.name();
        record.type = r.u16();
        r.u16();  // class (with the mDNS cache-flush bit)
        r.u32();  // TTL
        const size_t length = static_cast<size_t>(r.u16());
        if (!r.ok || r.at + length > size) return false;
        const size_t end = r.at + length;
        if (record.type == 1 && length == 4) {  // A
            record.text = ipText((Ip4(data[r.at]) << 24) | (Ip4(data[r.at + 1]) << 16) | (Ip4(data[r.at + 2]) << 8) | data[r.at + 3]);
        } else if (record.type == 12 || record.type == 5) {  // PTR, CNAME
            record.text = r.name();
        } else if (record.type == 33 && length >= 7) {  // SRV: priority, weight, port, target
            r.u16();
            r.u16();
            record.port = r.u16();
            record.text = r.name();
        } else if (record.type == 16) {  // TXT: length-prefixed "key=value" strings
            size_t at = r.at;
            while (at < end) {
                const size_t n = data[at++];
                if (at + n > end) break;
                std::string entry(reinterpret_cast<const char*>(data + at), n);
                at += n;
                if (entry.empty()) continue;
                const size_t equals = entry.find('=');
                record.txt.emplace_back(entry.substr(0, equals), equals == std::string::npos ? "" : entry.substr(equals + 1));
            }
        } else if (record.type == 13) {  // HINFO: CPU and OS strings
            size_t at = r.at;
            for (int k = 0; k < 2 && at < end; k++) {
                const size_t n = data[at++];
                if (at + n > end) break;
                record.text += (k ? " / " : "") + std::string(reinterpret_cast<const char*>(data + at), n);
                at += n;
            }
        }
        r.at = end;
        records.push_back(std::move(record));
    }
    return r.ok;
}

// NBSTAT request for the wildcard name "*": NetBIOS encodes each byte as two letters 'A'+nibble.
static std::vector<uint8_t> nbstatQuery(uint16_t id) {
    std::vector<uint8_t> out;
    put16(out, id);
    put16(out, 0);
    put16(out, 1);
    put16(out, 0);
    put16(out, 0);
    put16(out, 0);
    out.push_back(32);
    for (int i = 0; i < 16; i++) {
        const uint8_t c = i == 0 ? '*' : 0;
        out.push_back(static_cast<uint8_t>('A' + (c >> 4)));
        out.push_back(static_cast<uint8_t>('A' + (c & 15)));
    }
    out.push_back(0);
    put16(out, 0x21);  // NBSTAT
    put16(out, 1);     // IN
    return out;
}

bool parseNbstat(const uint8_t* data, size_t size, std::string& name, std::string& group, uint8_t mac[6]) {
    Reader r{data, size};
    r.u16();
    r.u16();
    r.u16();
    const int answers = r.u16();
    r.u16();
    r.u16();
    if (!r.ok || answers < 1) return false;
    r.name();
    if (r.u16() != 0x21) return false;
    r.u16();
    r.u32();
    r.u16();
    const int count = r.u8();
    if (!r.ok || r.at + static_cast<size_t>(count) * 18 > size) return false;
    for (int i = 0; i < count; i++) {
        const uint8_t* entry = data + r.at + static_cast<size_t>(i) * 18;
        std::string label(reinterpret_cast<const char*>(entry), 15);
        while (!label.empty() && (label.back() == ' ' || label.back() == 0)) label.pop_back();
        const int suffix = entry[15];
        const bool isGroup = (entry[16] & 0x80) != 0;
        if (!isGroup && suffix == 0x00 && name.empty()) name = label;
        if (isGroup && suffix == 0x00 && group.empty()) group = label;
    }
    r.at += static_cast<size_t>(count) * 18;
    if (r.at + 6 <= size) memcpy(mac, data + r.at, 6);
    return !name.empty();
}

// ---------------------------------------------------------------- device names and helpers

const char* typeName(DeviceType type) {
    static const char* const names[] = {"Unknown", "Router", "Phone", "Tablet", "Computer", "TV", "Streaming stick",
                                        "Speaker", "Game console", "Printer", "Camera", "NAS / storage", "Smart home",
                                        "Wearable", "Network gear", "Virtual machine"};
    return names[static_cast<int>(type)];
}

const char* typeTag(DeviceType type) {
    static const char* const tags[] = {"???", "RTR", "PHN", "TAB", "CPU", "TV ", "STR", "SPK", "GME", "PRN",
                                       "CAM", "NAS", "IOT", "WRB", "NET", "VM "};
    return tags[static_cast<int>(type)];
}

std::string txtValue(const MdnsService& service, const char* key) {
    for (const auto& entry : service.txt) {
        if (strcasecmp(entry.first.c_str(), key) == 0) return entry.second;
    }
    return "";
}

static std::string stripSuffix(std::string text, const char* suffix) {
    const size_t n = strlen(suffix);
    if (text.size() > n && strcasecmp(text.c_str() + text.size() - n, suffix) == 0) text.resize(text.size() - n);
    return text;
}

// Service types asked for by name, besides the generic _services._dns-sd._udp enumeration.
static const char* const kServiceTypes[] = {
    "_airplay._tcp", "_raop._tcp", "_googlecast._tcp", "_companion-link._tcp", "_device-info._tcp", "_homekit._tcp",
    "_hap._tcp", "_ipp._tcp", "_ipps._tcp", "_printer._tcp", "_pdl-datastream._tcp", "_scanner._tcp", "_uscan._tcp",
    "_spotify-connect._tcp", "_sonos._tcp", "_smb._tcp", "_afpovertcp._tcp", "_ssh._tcp", "_sftp-ssh._tcp",
    "_workstation._tcp", "_http._tcp", "_androidtvremote2._tcp", "_amzn-wplay._tcp", "_matter._tcp", "_matterc._udp",
    "_esphomelib._tcp", "_hue._tcp", "_mqtt._tcp", "_nvstream._tcp", "_rdlink._tcp", "_adisk._tcp", "_daap._tcp",
    "_plexmediasvr._tcp", "_googlezone._tcp", "_viziocast._tcp", "_roku-rcp._tcp", "_xbox._tcp", "_meshcop._udp",
    "_sleep-proxy._udp", "_apple-mobdev2._tcp",
};

// ---------------------------------------------------------------- Scanner

Scanner::~Scanner() { stop(); }

void Scanner::stop() {
    cancel = true;
    if (worker.joinable()) worker.join();
}

void Scanner::start(const Interface& lan, Ip4 gateway, const std::vector<Ip4>& dns, const std::string& selfModel) {
    stop();
    cancel = false;
    busy = true;
    worker = std::thread(&Scanner::run, this, lan, gateway, dns, selfModel);
}

bool Scanner::snapshot(uint64_t& version, std::vector<Device>& out, ScanStats& outStats) {
    std::lock_guard<std::mutex> guard(lock);
    if (version == changes) return false;
    version = changes;
    out.assign(devices.begin(), devices.end());
    std::sort(out.begin(), out.end(), [](const Device& a, const Device& b) { return a.ip < b.ip; });
    outStats = stats;
    return true;
}

std::vector<Ip4> Scanner::takeFound() {
    std::lock_guard<std::mutex> guard(lock);
    std::vector<Ip4> result;
    result.swap(newlyFound);
    return result;
}

Device& Scanner::deviceFor(Ip4 ip) {
    for (Device& d : devices) {
        if (d.ip == ip) return d;
    }
    devices.emplace_back();
    Device& d = devices.back();
    d.ip = ip;
    d.self = ip == selfIp;
    d.gateway = ip == gatewayIp;
    return d;
}

void Scanner::changed(Device& device) {
    classify(device, selfModelName);
    changes++;
}

void Scanner::found(Device& device, const char* how) {
    if (device.firstSeen == 0) {
        device.firstSeen = nowSeconds();
        stats.alive++;
        newlyFound.push_back(device.ip);
        logLine(LogLevel::Good, "[+] %-15s up (%s)%s", ipText(device.ip).c_str(), how, device.gateway ? "  << gateway" : "");
    }
    changed(device);
}

void Scanner::setPhase(int phase, const char* name) {
    std::lock_guard<std::mutex> guard(lock);
    static double phaseStarted = 0;
    if (phase > 1) logLine(LogLevel::Info, "    (%.2f s)", nowSeconds() - phaseStarted);
    phaseStarted = nowSeconds();
    stats.phase = phase;
    stats.phaseName = name;
    stats.progress = static_cast<float>(phase - 1) / static_cast<float>(stats.phases);
    changes++;
    logLine(LogLevel::Info, "--- phase %d/%d: %s", phase, stats.phases, name);
}

void Scanner::run(Interface lan, Ip4 gateway, std::vector<Ip4> dns, std::string selfModel) {
    Ip4 mask = lan.mask;
    // A /16 has 65534 addresses: scan the /22 around us (1022 hosts) instead.
    if (prefixLength(mask) < 22) {
        logLine(LogLevel::Warn, "subnet /%d is large: scanning the /22 around %s", prefixLength(mask), ipText(lan.ip).c_str());
        mask = 0xFFFFFC00u;
    }
    std::vector<Ip4> targets;
    {
        std::lock_guard<std::mutex> guard(lock);
        devices.clear();
        newlyFound.clear();
        selfModelName = selfModel;
        selfIp = lan.ip;
        gatewayIp = gateway;
        network = lan.ip & mask;
        netmask = mask;
        stats = ScanStats{};
        stats.running = true;
        stats.started = nowSeconds();
        stats.network = network;
        stats.mask = mask;
        stats.self = selfIp;
        stats.gateway = gateway;
        for (Ip4 ip = network + 1; ip < (network | ~mask); ip++) {
            if (ip != selfIp) targets.push_back(ip);
        }
        stats.targets = static_cast<int>(targets.size());
        Device& self = deviceFor(selfIp);
        self.rtt = self.rttBest = 0;
        found(self, "this device");
    }
    logLine(LogLevel::Info, "target %s/%d on %s: %zu addresses", ipText(network).c_str(), prefixLength(mask), lan.name.c_str(), targets.size());

    if (!cancel) { setPhase(1, "ICMP ECHO SWEEP"); icmpSweep(targets); }
    if (!cancel) { setPhase(2, "TCP CONNECT PROBES"); tcpSweep(targets); }
    if (!cancel) { setPhase(3, "NETBIOS / MDNS / SSDP"); udpProbes(targets, lan.ip); }
    if (!cancel) { setPhase(4, "ARP CACHE"); arpTable(); }
    if (!cancel) { setPhase(5, "REVERSE DNS"); reverseDns(dns); }
    if (!cancel) {
        setPhase(6, "FINGERPRINTING");
        quickPorts();
        if (!cancel) upnpDescriptions();
    }

    std::lock_guard<std::mutex> guard(lock);
    if (gatewayIp != 0 && inSubnet(gatewayIp)) {  // the router exists even if it ignored every probe
        Device& router = deviceFor(gatewayIp);
        if (router.firstSeen == 0) found(router, "DHCP gateway");
    }
    for (Device& d : devices) classify(d, selfModelName);
    stats.running = false;
    stats.finished = nowSeconds();
    stats.progress = 1;
    stats.phaseName = cancel ? "ABORTED" : "COMPLETE";
    changes++;
    logLine(cancel ? LogLevel::Warn : LogLevel::Good, "scan %s: %d devices in %.1f s", cancel ? "aborted" : "complete", stats.alive,
            stats.finished - stats.started);
    for (const Device& d : devices) {
        logLine(LogLevel::Data, "[%s] %-15s %s%s%s", typeTag(d.type), ipText(d.ip).c_str(), d.name.c_str(),
                d.model.empty() ? "" : " | ", d.model.c_str());
    }
    busy = false;
}

void Scanner::icmpSweep(const std::vector<Ip4>& targets) {
    Pinger pinger;
    if (!pinger.open()) {
        logLine(LogLevel::Warn, "ICMP ping sockets refused (%s): skipping to TCP", strerror(errno));
        return;
    }
    std::vector<double> sentAt(targets.size() * 2, 0);
    std::vector<bool> answered(targets.size(), false);
    auto drain = [&](int timeoutMs) {
        const double until = nowSeconds() + timeoutMs / 1000.0;
        do {
            Ip4 from = 0;
            uint16_t sequence = 0;
            int ttl = 0;
            const int wait = std::max(0, static_cast<int>((until - nowSeconds()) * 1000.0));
            if (pinger.receive(from, sequence, ttl, wait) < 0) break;
            const size_t slot = (sequence & 0x7FFF) - 1u;
            if (!inSubnet(from) || slot >= sentAt.size() || sentAt[slot] == 0) continue;
            const size_t index = slot % targets.size();
            const float ms = static_cast<float>((nowSeconds() - sentAt[slot]) * 1000.0);
            std::lock_guard<std::mutex> guard(lock);
            stats.icmpReplies++;
            Device& d = deviceFor(from);
            d.viaIcmp = true;
            d.ttl = ttl;
            d.rtt = ms;
            d.rttBest = d.rttBest < 0 ? ms : std::min(d.rttBest, ms);
            if (index < answered.size()) answered[index] = true;
            found(d, "icmp echo");
        } while (nowSeconds() < until);
    };
    for (int round = 0; round < 2 && !cancel; round++) {
        for (size_t i = 0; i < targets.size() && !cancel; i++) {
            if (answered[i]) continue;
            const size_t slot = i + static_cast<size_t>(round) * targets.size();
            sentAt[slot] = nowSeconds();
            if (pinger.send(targets[i], static_cast<uint16_t>(slot + 1))) {
                std::lock_guard<std::mutex> guard(lock);
                stats.icmpSent++;
                stats.progress = (static_cast<float>(round) + static_cast<float>(i) / static_cast<float>(targets.size())) / 2.0f / static_cast<float>(stats.phases);
            }
            if (i % 4 == 3) drain(1);  // ~1 ms between small bursts: gentle on Wi-Fi
        }
        drain(round == 0 ? 700 : 1000);
    }
}

void Scanner::tcpSweep(const std::vector<Ip4>& targets) {
    // Ports that make most devices answer: web, SMB, SSH, the iPhone sync port, RTSP.
    std::vector<int> ports = {80, 443, 62078, 445, 22, 554};
    if (targets.size() > 300) ports = {80, 443, 62078};
    std::vector<TcpProbe> probes;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (Ip4 ip : targets) {
            bool known = false;
            for (const Device& d : devices) known |= d.ip == ip && d.firstSeen != 0;
            if (known) continue;
            for (int port : ports) probes.push_back({ip, port});
        }
    }
    logLine(LogLevel::Info, "%zu silent hosts x %zu ports", probes.size() / ports.size(), ports.size());
    const size_t chunk = 384;
    for (size_t start = 0; start < probes.size() && !cancel; start += chunk) {
        std::vector<TcpProbe> batch(probes.begin() + static_cast<long>(start), probes.begin() + static_cast<long>(std::min(probes.size(), start + chunk)));
        probeTcp(batch, 650, 384, &cancel);
        std::lock_guard<std::mutex> guard(lock);
        stats.tcpProbes += static_cast<long long>(batch.size());
        for (const TcpProbe& p : batch) {
            if (p.state != 1 && p.state != 2) continue;
            stats.tcpAnswers++;
            Device& d = deviceFor(p.ip);
            d.viaTcp = true;
            if (d.rtt < 0) d.rtt = d.rttBest = p.ms;
            if (p.state == 1 && std::find(d.openPorts.begin(), d.openPorts.end(), p.port) == d.openPorts.end()) d.openPorts.push_back(p.port);
            char how[32];
            snprintf(how, sizeof how, "tcp/%d %s", p.port, p.state == 1 ? "open" : "rst");
            found(d, how);
        }
        stats.progress = (1.0f + static_cast<float>(start + batch.size()) / static_cast<float>(probes.size())) / static_cast<float>(stats.phases);
        changes++;
    }
}

namespace {

struct UpnpReply {
    std::string location, server, st;
};

std::string httpHeader(const std::string& text, const char* name) {
    const size_t n = strlen(name);
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        if (end - start > n && strncasecmp(text.c_str() + start, name, n) == 0 && text[start + n] == ':') {
            std::string value = text.substr(start + n + 1, end - start - n - 1);
            while (!value.empty() && value.front() == ' ') value.erase(0, 1);
            while (!value.empty() && (value.back() == '\r' || value.back() == ' ')) value.pop_back();
            return value;
        }
        start = end + 1;
    }
    return "";
}

// 192.168.1.1 from "http://192.168.1.1:1900/rootDesc.xml", 0 when it is not an IPv4 URL.
Ip4 locationHost(const std::string& url) {
    if (url.rfind("http://", 0) != 0) return 0;
    const size_t end = url.find_first_of(":/", 7);
    Ip4 ip = 0;
    return parseIp(url.substr(7, end == std::string::npos ? std::string::npos : end - 7), ip) ? ip : 0;
}

}  // namespace

void Scanner::udpProbes(const std::vector<Ip4>& targets, Ip4 lanIp) {
    const int fd = udpSocket(lanIp, 0);
    if (fd < 0) {
        logLine(LogLevel::Bad, "UDP socket failed: %s", strerror(errno));
        return;
    }
    in_addr local{};
    local.s_addr = htonl(lanIp);
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &local, sizeof local);
    const unsigned char hops = 255;
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &hops, sizeof hops);

    const Ip4 mdnsGroup = 0xE00000FBu;  // 224.0.0.251
    const Ip4 ssdpGroup = 0xEFFFFFFAu;  // 239.255.255.250
    std::set<std::string> knownTypes;
    for (const char* type : kServiceTypes) knownTypes.insert(std::string(type) + ".local");
    auto browse = [&](const std::vector<std::string>& types, bool withEnumeration) {
        std::vector<std::pair<std::string, int>> questions;
        if (withEnumeration) questions.emplace_back("_services._dns-sd._udp.local", 12);
        for (const std::string& type : types) {
            questions.emplace_back(type, 12);
            if (questions.size() >= 24) {  // keep each packet well under the 1500-byte MTU
                std::vector<uint8_t> packet = dnsQuery(0, questions, true, false);
                sendUdp(fd, mdnsGroup, 5353, packet.data(), packet.size());
                questions.clear();
            }
        }
        if (!questions.empty()) {
            std::vector<uint8_t> packet = dnsQuery(0, questions, true, false);
            sendUdp(fd, mdnsGroup, 5353, packet.data(), packet.size());
        }
    };
    const std::string search = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: ssdp:all\r\n\r\n";
    const std::string searchRoot = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: upnp:rootdevice\r\n\r\n";

    // Fire everything, a little paced, then listen.
    browse(std::vector<std::string>(knownTypes.begin(), knownTypes.end()), true);
    sendUdp(fd, ssdpGroup, 1900, search.data(), search.size());
    sendUdp(fd, ssdpGroup, 1900, searchRoot.data(), searchRoot.size());
    long long sent = 3;
    const std::vector<uint8_t> nbstat = nbstatQuery(0x4E53);
    for (size_t i = 0; i < targets.size() && !cancel; i++) {
        sent += sendUdp(fd, targets[i], 137, nbstat.data(), nbstat.size());
        // A unicast mDNS question straight to the host: "what is your name?" (reverse PTR).
        std::vector<uint8_t> reverse = dnsQuery(static_cast<uint16_t>(i + 1), {{reverseName(targets[i]), 12}}, false, false);
        sent += sendUdp(fd, targets[i], 5353, reverse.data(), reverse.size());
        if (i % 16 == 15) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    {
        std::lock_guard<std::mutex> guard(lock);
        stats.udpSent += sent;
    }

    std::set<std::string> discoveredTypes;
    bool secondRound = false;
    const double begin = nowSeconds();
    double quietUntil = begin + 3.0;
    uint8_t buffer[9000];
    while (!cancel && nowSeconds() < quietUntil && nowSeconds() - begin < 8.0) {
        if (!secondRound && nowSeconds() - begin > 1.2) {
            // Round two: types other devices announced, plus a repeat of the multicast searches.
            secondRound = true;
            std::vector<std::string> extra;
            for (const std::string& type : discoveredTypes) {
                if (!knownTypes.count(type)) extra.push_back(type);
            }
            browse(extra, true);
            sendUdp(fd, ssdpGroup, 1900, search.data(), search.size());
            if (gatewayIp != 0) sendUdp(fd, gatewayIp, 1900, searchRoot.data(), searchRoot.size());
            logLine(LogLevel::Info, "mdns round 2: %zu more service types", extra.size());
        }
        Ip4 from = 0;
        int fromPort = 0;
        const int n = receiveUdp(fd, buffer, sizeof buffer - 1, from, fromPort, 100);
        {
            std::lock_guard<std::mutex> guard(lock);
            stats.progress = (2.0f + std::min(1.0f, static_cast<float>((nowSeconds() - begin) / 3.0))) / static_cast<float>(stats.phases);
        }
        if (n <= 0 || !inSubnet(from)) continue;
        quietUntil = std::max(quietUntil, nowSeconds() + 0.8);  // keep listening while answers come in
        std::lock_guard<std::mutex> guard(lock);
        stats.udpReplies++;
        buffer[n] = 0;
        // SSDP answers are HTTP over UDP and may come from any port.
        const bool isSsdp = n > 12 && (memcmp(buffer, "HTTP/1.1 200", 12) == 0 || memcmp(buffer, "NOTIFY * HTTP", 13) == 0);
        if (fromPort == 137 && !isSsdp) {
            std::string name, group;
            uint8_t mac[6] = {0};
            if (!parseNbstat(buffer, static_cast<size_t>(n), name, group, mac)) continue;
            stats.netbiosAnswers++;
            Device& d = deviceFor(from);
            d.viaNetbios = true;
            d.netbiosName = name;
            d.netbiosGroup = group;
            if (!d.hasMac && (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) != 0) {
                memcpy(d.mac, mac, 6);
                d.hasMac = true;
                d.randomMac = isRandomMac(mac);
                d.vendor = macVendor(mac);
            }
            logLine(LogLevel::Data, "    nbns %-15s %s / %s", ipText(from).c_str(), name.c_str(), group.c_str());
            found(d, "netbios");
        } else if (fromPort == 5353 && !isSsdp) {
            uint16_t id = 0;
            std::vector<DnsRecord> records;
            if (!parseDns(buffer, static_cast<size_t>(n), id, records) || records.empty()) continue;
            stats.mdnsAnswers++;
            Device& d = deviceFor(from);
            d.viaMdns = true;
            // Pointers first, so SRV/TXT records in the same packet find their service.
            for (const DnsRecord& r : records) {
                if (r.type != 12) continue;
                if (strcasecmp(r.name.c_str(), "_services._dns-sd._udp.local") == 0) {
                    discoveredTypes.insert(r.text);
                } else if (r.name.find(".in-addr.arpa") != std::string::npos) {
                    if (d.mdnsName.empty()) d.mdnsName = stripSuffix(r.text, ".local");
                } else if (r.text.size() > r.name.size() + 1) {
                    MdnsService service;
                    service.type = stripSuffix(r.name, ".local");
                    service.instance = r.text.substr(0, r.text.size() - r.name.size() - 1);
                    bool known = false;
                    for (const MdnsService& s : d.services) known |= s.type == service.type && s.instance == service.instance;
                    if (!known) {
                        logLine(LogLevel::Data, "    mdns %-15s %s  \"%s\"", ipText(from).c_str(), service.type.c_str(), service.instance.c_str());
                        d.services.push_back(service);
                    }
                }
            }
            for (const DnsRecord& r : records) {
                if (r.type == 33 || r.type == 16) {
                    for (MdnsService& s : d.services) {
                        if (strcasecmp((s.instance + "." + s.type + ".local").c_str(), r.name.c_str()) != 0) continue;
                        if (r.type == 33) {
                            s.port = r.port;
                            if (d.mdnsName.empty()) d.mdnsName = stripSuffix(r.text, ".local");
                        } else if (!r.txt.empty()) {
                            s.txt = r.txt;
                        }
                    }
                } else if (r.type == 1) {
                    Ip4 address = 0;
                    if (parseIp(r.text, address) && address == from && d.mdnsName.empty()) d.mdnsName = stripSuffix(r.name, ".local");
                } else if (r.type == 13 && !r.text.empty()) {
                    d.hinfo = r.text;
                }
            }
            found(d, "mdns");
        } else if (isSsdp) {
            const std::string text(reinterpret_cast<char*>(buffer), static_cast<size_t>(n));
            stats.ssdpAnswers++;
            const std::string location = httpHeader(text, "LOCATION"), server = httpHeader(text, "SERVER");
            const std::string st = httpHeader(text, "ST");
            // The description URL names the device itself (some stacks answer for others).
            const Ip4 owner = locationHost(location);
            Device& d = deviceFor(owner != 0 && inSubnet(owner) ? owner : from);
            d.viaSsdp = true;
            if (!server.empty()) d.ssdpServer = server;
            // Prefer the root device's description: it names the whole box.
            if (!location.empty() && (d.upnpLocation.empty() || st == "upnp:rootdevice")) d.upnpLocation = location;
            if (st.find("InternetGatewayDevice") != std::string::npos) d.upnpType = "InternetGatewayDevice";
            found(d, "ssdp");
        }
    }
    closeSocket(fd);
}

void Scanner::arpTable() {
    std::string source;
    const std::vector<Neighbor> table = readNeighbors(source);
    std::lock_guard<std::mutex> guard(lock);
    stats.arpSource = source;
    int added = 0;
    for (const Neighbor& n : table) {
        if (!inSubnet(n.ip)) continue;
        stats.arpEntries++;
        Device& d = deviceFor(n.ip);
        d.viaArp = true;
        memcpy(d.mac, n.mac, 6);
        d.hasMac = true;
        d.randomMac = isRandomMac(n.mac);
        d.vendor = macVendor(n.mac);
        added += d.firstSeen == 0;
        found(d, "arp");
    }
    logLine(table.empty() ? LogLevel::Warn : LogLevel::Info, "arp table via %s: %zu entries, %d new hosts", source.c_str(), table.size(), added);
}

void Scanner::reverseDns(const std::vector<Ip4>& servers) {
    // Only resolvers inside private networks (the router, a Pi-hole...): public ones know nothing
    // about local names, and the questions would leak the LAN's layout.
    std::vector<Ip4> resolvers;
    for (Ip4 server : servers) {
        if (isPrivate(server)) resolvers.push_back(server);
    }
    if (gatewayIp != 0 && std::find(resolvers.begin(), resolvers.end(), gatewayIp) == resolvers.end()) resolvers.push_back(gatewayIp);
    std::vector<Ip4> hosts;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const Device& d : devices) {
            if (d.firstSeen != 0) hosts.push_back(d.ip);
        }
    }
    const int fd = udpSocket();
    if (fd < 0 || resolvers.empty()) {
        closeSocket(fd);
        return;
    }
    for (size_t i = 0; i < hosts.size(); i++) {
        const std::vector<uint8_t> query = dnsQuery(static_cast<uint16_t>(0x1000 + i), {{reverseName(hosts[i]), 12}}, false, true);
        for (Ip4 resolver : resolvers) sendUdp(fd, resolver, 53, query.data(), query.size());
    }
    const double until = nowSeconds() + 1.8;
    uint8_t buffer[1500];
    int names = 0;
    std::vector<bool> answered(hosts.size(), false);
    size_t answers = 0;
    while (!cancel && nowSeconds() < until && answers < hosts.size()) {
        Ip4 from = 0;
        int port = 0;
        const int n = receiveUdp(fd, buffer, sizeof buffer, from, port, 100);
        if (n <= 0 || port != 53) continue;
        uint16_t id = 0;
        std::vector<DnsRecord> records;
        if (!parseDns(buffer, static_cast<size_t>(n), id, records)) continue;
        const size_t index = static_cast<size_t>(id) - 0x1000;
        if (index >= hosts.size()) continue;
        if (!answered[index]) {  // a name or "no such name": either way that host is settled
            answered[index] = true;
            answers++;
        }
        for (const DnsRecord& r : records) {
            if (r.type != 12 || r.text.empty()) continue;
            std::lock_guard<std::mutex> guard(lock);
            stats.dnsAnswers++;
            Device& d = deviceFor(hosts[index]);
            if (d.dnsName.empty()) {
                d.dnsName = r.text;
                names++;
                logLine(LogLevel::Data, "    dns  %-15s %s", ipText(d.ip).c_str(), r.text.c_str());
                changed(d);
            }
            break;
        }
    }
    closeSocket(fd);
    logLine(LogLevel::Info, "reverse dns: %d names from %zu resolvers", names, resolvers.size());
}

void Scanner::quickPorts() {
    // Ports that say a lot about what a device is (see fingerprint.cpp).
    static const int ports[] = {21, 22, 23, 53, 80, 139, 443, 445, 515, 548, 554, 631, 1400, 1883, 3389, 5000,
                                5001, 5555, 7000, 8008, 8009, 8060, 8080, 8443, 9100, 32400, 49152, 62078};
    std::vector<TcpProbe> probes;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const Device& d : devices) {
            if (d.firstSeen == 0 || d.self) continue;
            for (int port : ports) {
                if (std::find(d.openPorts.begin(), d.openPorts.end(), port) == d.openPorts.end()) probes.push_back({d.ip, port});
            }
        }
    }
    probeTcp(probes, 900, 160, &cancel);
    std::lock_guard<std::mutex> guard(lock);
    stats.tcpProbes += static_cast<long long>(probes.size());
    for (const TcpProbe& p : probes) {
        if (p.state != 1) continue;
        stats.tcpAnswers++;
        Device& d = deviceFor(p.ip);
        d.openPorts.push_back(p.port);
        std::sort(d.openPorts.begin(), d.openPorts.end());
        changed(d);
    }
    stats.progress = 5.5f / static_cast<float>(stats.phases);
}

static std::string xmlTag(const std::string& xml, const char* tag) {
    const std::string open = std::string("<") + tag + ">", close = std::string("</") + tag + ">";
    const size_t start = xml.find(open);
    if (start == std::string::npos) return "";
    const size_t end = xml.find(close, start);
    if (end == std::string::npos) return "";
    std::string value = xml.substr(start + open.size(), end - start - open.size());
    static const char* const entities[][2] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}};
    for (const auto& e : entities) {
        for (size_t at; (at = value.find(e[0])) != std::string::npos;) value.replace(at, strlen(e[0]), e[1]);
    }
    return value.size() > 80 ? value.substr(0, 80) : value;
}

void Scanner::upnpDescriptions() {
    std::vector<std::pair<Ip4, std::string>> jobs;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const Device& d : devices) {
            if (!d.upnpLocation.empty()) jobs.emplace_back(d.ip, d.upnpLocation);
        }
    }
    for (const auto& job : jobs) {
        if (cancel) break;
        // http://192.168.1.1:1900/rootDesc.xml
        const std::string& url = job.second;
        if (url.rfind("http://", 0) != 0) continue;
        const size_t hostEnd = url.find('/', 7);
        const std::string hostPort = url.substr(7, hostEnd == std::string::npos ? std::string::npos : hostEnd - 7);
        const std::string path = hostEnd == std::string::npos ? "/" : url.substr(hostEnd);
        const size_t colon = hostPort.find(':');
        Ip4 host = 0;
        if (!parseIp(hostPort.substr(0, colon), host) || !inSubnet(host)) continue;
        const int port = colon == std::string::npos ? 80 : atoi(hostPort.c_str() + colon + 1);
        const std::string xml = httpGetLan(host, port, path, 1500);
        if (xml.empty()) continue;
        std::lock_guard<std::mutex> guard(lock);
        Device& d = deviceFor(job.first);
        d.upnpName = xmlTag(xml, "friendlyName");
        d.upnpMaker = xmlTag(xml, "manufacturer");
        d.upnpModel = xmlTag(xml, "modelName");
        const std::string number = xmlTag(xml, "modelNumber");
        if (!number.empty() && d.upnpModel.find(number) == std::string::npos) d.upnpModel += (d.upnpModel.empty() ? "" : " ") + number;
        const std::string type = xmlTag(xml, "deviceType");  // urn:schemas-upnp-org:device:MediaRenderer:1
        if (!type.empty()) {
            const size_t a = type.find(":device:");
            d.upnpType = a == std::string::npos ? type : type.substr(a + 8, type.find(':', a + 8) - a - 8);
        }
        logLine(LogLevel::Data, "    upnp %-15s %s | %s %s [%s]", ipText(d.ip).c_str(), d.upnpName.c_str(), d.upnpMaker.c_str(), d.upnpModel.c_str(),
                d.upnpType.c_str());
        changed(d);
    }
}
