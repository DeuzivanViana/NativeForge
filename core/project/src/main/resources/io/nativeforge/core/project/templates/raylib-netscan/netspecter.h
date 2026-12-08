// NetSpecter: shared declarations of the network side (no raylib here, so these files also
// build into a plain command-line tool on a computer).
//
// Files:
//   main.cpp         the app: tabs, input, what each screen shows
//   ui.cpp, ui.h     drawing: fonts, widgets, radar, gauge, rain, the CRT post-processing shader
//   sound.cpp        sound effects synthesized on the fly (raylib audio stream callback)
//   net.cpp          interfaces, sockets, ICMP ping sockets, the ARP table (proc and netlink)
//   discovery.cpp    the LAN scan: ping sweep, TCP probes, NetBIOS, mDNS, SSDP/UPnP, reverse DNS
//   fingerprint.cpp  guesses each device's type, model, name and OS from the evidence
//   ports.cpp        TCP connect port scanner with service names and banner grabbing
//   speedtest.cpp    latency, jitter, download, upload and bufferbloat
//   platform.cpp     Android through JNI (Wi-Fi, links, HTTPS, traffic, clipboard); desktop fallbacks
//   oui.cpp          MAC prefix -> vendor table (IEEE registry)
#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// ---------------------------------------------------------------- time and log

double nowSeconds();  // monotonic clock, seconds

enum class LogLevel { Info, Good, Warn, Bad, Data };

struct LogLine {
    double time;
    LogLevel level;
    std::string text;
};

void logLine(LogLevel level, const char* format, ...) __attribute__((format(printf, 2, 3)));
// Lines added since `from` (an index into the whole history); returns the new end index.
size_t logRead(size_t from, std::vector<LogLine>& out);
void logClear();
std::string logText();  // everything, for COPY

// ---------------------------------------------------------------- IPv4

using Ip4 = uint32_t;  // host byte order: 192.168.1.10 is 0xC0A8010A

std::string ipText(Ip4 ip);
bool parseIp(const std::string& text, Ip4& ip);
int prefixLength(Ip4 mask);
std::string macText(const uint8_t mac[6]);
bool isPrivate(Ip4 ip);

struct Interface {
    std::string name;
    Ip4 ip = 0, mask = 0;
    bool wireless = false;
    std::vector<std::string> ipv6;
};

std::vector<Interface> listInterfaces();
// The interface the LAN scan uses: Wi-Fi or Ethernet with a private IPv4 address.
bool findLan(Interface& lan);

// ---------------------------------------------------------------- what Android tells us

struct WifiDetails {
    bool connected = false;
    std::string ssid, bssid;  // hidden by Android without the location permission
    int rssi = 0;             // dBm
    int linkMbps = 0, txMbps = -1, rxMbps = -1;
    int frequency = 0;        // MHz
    int standard = 0;         // ScanResult.WIFI_STANDARD_*: 4 = 802.11n, 5 = ac, 6 = ax, 8 = be
    Ip4 dhcpServer = 0;
    int leaseSeconds = 0;
};

struct LinkDetails {
    bool known = false;
    std::string transport;    // WIFI, CELLULAR, ETHERNET, VPN...
    std::string interfaceName;
    std::vector<std::string> dns;
    std::vector<std::string> domains;
    Ip4 gateway = 0;
    bool metered = false, vpn = false, privateDnsActive = false;
    std::string privateDnsServer;
    int downKbps = 0, upKbps = 0;  // Android's own estimate
};

struct DeviceDetails {
    std::string maker, model, android;
    int sdk = 0;
    std::string abi;
};

struct TrafficCounters {
    bool known = false;
    long long totalRx = 0, totalTx = 0, appRx = 0, appTx = 0;  // bytes since boot
};

namespace platform {
void init();
DeviceDetails device();
WifiDetails wifi();
LinkDetails link();
TrafficCounters traffic();
void copyText(const std::string& text);
// Streams an HTTPS response and counts the bytes; returns false with `error` set on failure.
bool httpDownload(const std::string& url, const std::atomic<bool>& stop, std::atomic<long long>& counter, std::string& error);
// Posts `bytes` of random data in chunks, counting what is written.
bool httpUpload(const std::string& url, long long bytes, const std::atomic<bool>& stop, std::atomic<long long>& counter, std::string& error);
// Small GET, body returned as text ("" on failure).
std::string httpGet(const std::string& url, int timeoutMs);
// Call at the end of every thread that may have used platform functions.
void threadExit();
}  // namespace platform

// ---------------------------------------------------------------- sockets (net.cpp)

int udpSocket(Ip4 bindIp = 0, int port = 0);
bool sendUdp(int fd, Ip4 ip, int port, const void* data, size_t size);
// Waits up to `timeoutMs`; returns the size, -1 on timeout. `ttl` is set when the socket asked for it.
int receiveUdp(int fd, void* buffer, size_t size, Ip4& from, int& fromPort, int timeoutMs, int* ttl = nullptr);
void closeSocket(int fd);

// Non-blocking TCP connect; returns elapsed ms when the port answered (open, or `refused` set when
// the host replied with RST), -1 on timeout.
struct TcpProbe {
    Ip4 ip;
    int port;
    int state = 0;  // 0 pending, 1 open, 2 refused (host is up), 3 timeout/unreachable
    float ms = 0;
};
void probeTcp(std::vector<TcpProbe>& probes, int timeoutMs, int parallel, const std::atomic<bool>* stop = nullptr);
// Connects and reads/writes a few bytes: SSH/FTP greetings, HTTP and RTSP Server headers.
std::string grabBanner(Ip4 ip, int port, int timeoutMs);
// Plain HTTP GET of a small document on the LAN (UPnP descriptions).
std::string httpGetLan(Ip4 ip, int port, const std::string& path, int timeoutMs);

// ICMP echo through an unprivileged ping socket (SOCK_DGRAM, IPPROTO_ICMP), which Android allows.
class Pinger {
public:
    bool open();
    ~Pinger();
    bool send(Ip4 ip, uint16_t sequence);
    // One reply or -1 after timeoutMs; fills the sender, sequence and TTL.
    int receive(Ip4& from, uint16_t& sequence, int& ttl, int timeoutMs);
    bool ok() const { return fd >= 0; }

private:
    int fd = -1;
};
// Round-trip time to one host in ms, or -1.
float pingOnce(Ip4 ip, int timeoutMs, int* ttl = nullptr);

struct Neighbor {
    Ip4 ip;
    uint8_t mac[6];
    std::string device;
};
// The kernel's ARP table. Android 10+ hides it from apps that target API 29 or newer: `source`
// says which way worked ("/proc/net/arp", "netlink") or why none did.
std::vector<Neighbor> readNeighbors(std::string& source);

// ---------------------------------------------------------------- vendors (oui.cpp)

// Vendor of a MAC address from its first three bytes, "" when unknown.
const char* macVendor(const uint8_t mac[6]);
// Locally administered address: Android, iOS and Windows make one up per network for privacy.
bool isRandomMac(const uint8_t mac[6]);
int ouiCount();
int ouiVendorCount();

// ---------------------------------------------------------------- devices (discovery.cpp)

enum class DeviceType {
    Unknown, Router, Phone, Tablet, Computer, Tv, Streamer, Speaker, Console, Printer,
    Camera, Storage, SmartHome, Wearable, Network, Virtual, Count
};
const char* typeName(DeviceType type);   // "Router"
const char* typeTag(DeviceType type);    // "RTR", three letters for lists

struct MdnsService {
    std::string type;      // _googlecast._tcp
    std::string instance;  // Living Room TV
    int port = 0;
    std::vector<std::pair<std::string, std::string>> txt;
};

struct Device {
    Ip4 ip = 0;
    uint8_t mac[6] = {0};
    bool hasMac = false, randomMac = false;
    std::string vendor;
    std::string dnsName, mdnsName, netbiosName, netbiosGroup;
    std::string upnpName, upnpMaker, upnpModel, upnpType, upnpLocation, ssdpServer;
    std::string hinfo;  // mDNS HINFO: "CPU / OS"
    std::vector<MdnsService> services;
    std::vector<int> openPorts;  // from the quick probe during the scan
    int ttl = 0;
    float rtt = -1, rttBest = -1;
    bool viaIcmp = false, viaTcp = false, viaArp = false, viaMdns = false, viaSsdp = false, viaNetbios = false;
    bool self = false, gateway = false;
    double firstSeen = 0;
    // Filled by classify().
    DeviceType type = DeviceType::Unknown;
    int confidence = 0;  // 0..100
    std::string name, model, os;
    std::vector<std::string> evidence;
};

// Guesses type, model, OS and a display name from everything collected (fingerprint.cpp).
void classify(Device& device, const std::string& selfModel);
std::string txtValue(const MdnsService& service, const char* key);

struct ScanStats {
    bool running = false;
    int phase = 0, phases = 6;
    std::string phaseName;
    float progress = 0;
    int targets = 0, alive = 0;
    double started = 0, finished = 0;
    long long icmpSent = 0, icmpReplies = 0, tcpProbes = 0, tcpAnswers = 0;
    long long udpSent = 0, udpReplies = 0;
    int mdnsAnswers = 0, ssdpAnswers = 0, netbiosAnswers = 0, dnsAnswers = 0, arpEntries = 0;
    std::string arpSource;
    Ip4 network = 0, mask = 0, self = 0, gateway = 0;
};

class Scanner {
public:
    ~Scanner();
    void start(const Interface& lan, Ip4 gateway, const std::vector<Ip4>& dns, const std::string& selfModel);
    void stop();
    bool running() const { return busy.load(); }
    // Copies the state when it changed since `version`; returns true when it did.
    bool snapshot(uint64_t& version, std::vector<Device>& devices, ScanStats& stats);
    // Addresses found since the last call, for sounds and effects.
    std::vector<Ip4> takeFound();

private:
    void run(Interface lan, Ip4 gateway, std::vector<Ip4> dns, std::string selfModel);
    Device& deviceFor(Ip4 ip);  // call with `lock` held
    void found(Device& device, const char* how);  // marks it alive; `lock` held
    void changed(Device& device);                 // reclassifies; `lock` held
    void setPhase(int phase, const char* name);
    void icmpSweep(const std::vector<Ip4>& targets);
    void tcpSweep(const std::vector<Ip4>& targets);
    void udpProbes(const std::vector<Ip4>& targets, Ip4 lanIp);
    void arpTable();
    void reverseDns(const std::vector<Ip4>& dns);
    void quickPorts();
    void upnpDescriptions();
    bool inSubnet(Ip4 ip) const { return (ip & netmask) == network && ip != network && ip != (network | ~netmask); }

    mutable std::mutex lock;
    std::thread worker;
    std::atomic<bool> busy{false}, cancel{false};
    std::deque<Device> devices;  // a deque: references stay valid when devices are added
    ScanStats stats;
    uint64_t changes = 1;
    std::vector<Ip4> newlyFound;
    std::string selfModelName;
    Ip4 selfIp = 0, gatewayIp = 0, network = 0, netmask = 0;
};

// ---------------------------------------------------------------- port scanner (ports.cpp)

enum class PortState : uint8_t { Untested, Testing, Open, Closed, Filtered };

struct OpenPort {
    int port;
    float ms;
    std::string service, banner;
};

enum class PortMode { Top, WellKnown, All };

class PortScanner {
public:
    ~PortScanner();
    void start(Ip4 target, PortMode mode);
    void stop();
    bool running() const { return busy.load(); }
    // Ports in scan order for the current mode, and each one's state (indexed by port number).
    void snapshot(std::vector<OpenPort>& open, std::vector<int>& ports, std::vector<PortState>& states,
                  int& done, int& closed, int& filtered, double& started, double& finished, Ip4& target);
    std::vector<int> takeOpened();

private:
    void run(Ip4 target, std::vector<int> ports);
    mutable std::mutex lock;
    std::thread worker;
    std::atomic<bool> busy{false}, cancel{false};
    std::vector<OpenPort> open;
    std::vector<int> order;
    std::vector<PortState> state = std::vector<PortState>(65536, PortState::Untested);
    std::vector<int> opened;
    int scanned = 0, refused = 0, timedOut = 0;
    double begin = 0, end = 0;
    Ip4 host = 0;
};
const std::vector<int>& topPorts();
const char* serviceName(int port);

// ---------------------------------------------------------------- speed test (speedtest.cpp)

enum class SpeedPhase { Idle, Server, Latency, Download, Upload, Done, Failed };

struct SpeedResult {
    SpeedPhase phase = SpeedPhase::Idle;
    float phaseProgress = 0;
    float liveMbps = 0;
    double downloadMbps = -1, uploadMbps = -1, peakDownload = 0, peakUpload = 0;
    double idleMs = -1, jitterMs = -1, loadedDownMs = -1, loadedUpMs = -1;
    int lossPercent = -1;
    long long bytesUsed = 0;
    int streams = 0;
    std::vector<float> downSamples, upSamples, pingSamples;  // Mbps every 250 ms, ms per ping
    std::string server, colo, ip, isp, asn, city, country, error;
};

class SpeedTest {
public:
    ~SpeedTest();
    void start();
    void stop();
    bool running() const { return busy.load(); }
    SpeedResult snapshot() const;

private:
    void run();
    double measure(bool upload);
    mutable std::mutex lock;
    std::thread worker;
    std::atomic<bool> busy{false}, cancel{false};
    SpeedResult result;
};

// Public address and provider as Cloudflare sees it (also used by the NET tab).
struct PublicInfo {
    std::string ip, isp, asn, city, country, colo;
};
bool fetchPublicInfo(PublicInfo& info);
const char* bufferbloatGrade(double idleMs, double loadedMs);

// ---------------------------------------------------------------- DNS wire format (discovery.cpp)

struct DnsRecord {
    std::string name;
    int type = 0;
    std::string text;                                        // PTR/CNAME target, A as dotted text
    int port = 0;                                            // SRV
    std::vector<std::pair<std::string, std::string>> txt;   // TXT key=value
};
// Parses answers, authority and additional records; false when the packet is malformed.
bool parseDns(const uint8_t* data, size_t size, uint16_t& id, std::vector<DnsRecord>& records);
std::vector<uint8_t> dnsQuery(uint16_t id, const std::vector<std::pair<std::string, int>>& questions, bool unicastResponse, bool recursion);
std::string reverseName(Ip4 ip);  // 4.3.2.1.in-addr.arpa
// Parses a NetBIOS NBSTAT reply: the machine name, workgroup and the MAC address it reports.
bool parseNbstat(const uint8_t* data, size_t size, std::string& name, std::string& group, uint8_t mac[6]);
