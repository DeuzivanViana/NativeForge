// TCP connect() port scanner. No raw sockets (apps can't have them): every port gets a real,
// non-blocking connect. SYN-ACK = open, RST = closed, silence = filtered by a firewall. Many
// connects run at once; open ports then get a banner grab (SSH greeting, HTTP Server header...).
#include "netspecter.h"

#include <algorithm>
#include <map>

namespace {

struct Known {
    int port;
    const char* name;
};

// The ports most worth trying on a home network, with what usually listens there.
const Known kKnown[] = {
    {20, "ftp-data"}, {21, "ftp"}, {22, "ssh"}, {23, "telnet"}, {25, "smtp"}, {53, "dns"}, {67, "dhcp"},
    {69, "tftp"}, {80, "http"}, {81, "http-alt"}, {88, "kerberos"}, {110, "pop3"}, {111, "rpcbind"},
    {119, "nntp"}, {123, "ntp"}, {135, "msrpc"}, {137, "netbios-ns"}, {139, "netbios-ssn"}, {143, "imap"},
    {161, "snmp"}, {179, "bgp"}, {389, "ldap"}, {427, "slp"}, {443, "https"}, {445, "smb"}, {465, "smtps"},
    {500, "isakmp"}, {515, "lpd"}, {548, "afp"}, {554, "rtsp"}, {587, "submission"}, {593, "rpc-http"},
    {623, "ipmi"}, {631, "ipp"}, {636, "ldaps"}, {853, "dns-over-tls"}, {873, "rsync"}, {902, "vmware"},
    {990, "ftps"}, {993, "imaps"}, {995, "pop3s"}, {1080, "socks"}, {1194, "openvpn"}, {1400, "sonos"},
    {1433, "mssql"}, {1521, "oracle"}, {1723, "pptp"}, {1883, "mqtt"}, {1900, "upnp"}, {2049, "nfs"},
    {2082, "cpanel"}, {2181, "zookeeper"}, {2375, "docker"}, {2376, "docker-tls"}, {2869, "upnp-http"},
    {3000, "dev-http"}, {3128, "squid"}, {3260, "iscsi"}, {3306, "mysql"}, {3389, "rdp"}, {3478, "stun"},
    {3689, "daap"}, {4070, "spotify"}, {4444, "metasploit?"}, {4567, "http-alt"}, {5000, "upnp/dsm"},
    {5001, "dsm-https"}, {5060, "sip"}, {5222, "xmpp"}, {5353, "mdns"}, {5357, "wsd"}, {5432, "postgres"},
    {5555, "adb"}, {5671, "amqps"}, {5672, "amqp"}, {5683, "coap"}, {5800, "vnc-http"}, {5900, "vnc"},
    {5985, "winrm"}, {5986, "winrm-tls"}, {6000, "x11"}, {6379, "redis"}, {6443, "kubernetes"},
    {6466, "androidtv-remote"}, {6467, "androidtv-pair"}, {6600, "mpd"}, {6881, "bittorrent"},
    {7000, "airplay"}, {7100, "airplay-mirror"}, {7547, "tr-069"}, {8000, "http-alt"}, {8008, "cast-http"},
    {8009, "cast"}, {8060, "roku-ecp"}, {8080, "http-proxy"}, {8081, "http-alt"}, {8083, "mqtt-ws"},
    {8086, "influxdb"}, {8088, "http-alt"}, {8123, "home-assistant"}, {8181, "http-alt"}, {8200, "vault"},
    {8291, "winbox"}, {8443, "https-alt"}, {8554, "rtsp-alt"}, {8728, "mikrotik-api"}, {8883, "mqtts"},
    {8888, "http-alt"}, {9000, "http-alt"}, {9080, "http-alt"}, {9090, "prometheus"}, {9091, "transmission"},
    {9100, "jetdirect"}, {9200, "elasticsearch"}, {9443, "https-alt"}, {10000, "webmin"}, {11211, "memcached"},
    {16992, "intel-amt"}, {17500, "dropbox-lan"}, {20000, "dnp3"}, {27017, "mongodb"}, {32400, "plex"},
    {32469, "plex-dlna"}, {37777, "dahua-dvr"}, {49152, "upnp"}, {49153, "upnp"}, {49154, "upnp"},
    {50000, "sap/upnp"}, {51820, "wireguard"}, {55443, "https-alt"}, {62078, "iphone-sync"},
};

}  // namespace

const std::vector<int>& topPorts() {
    static const std::vector<int> ports = [] {
        std::vector<int> list;
        for (const Known& k : kKnown) list.push_back(k.port);
        return list;
    }();
    return ports;
}

const char* serviceName(int port) {
    for (const Known& k : kKnown) {
        if (k.port == port) return k.name;
    }
    return port >= 49152 ? "dynamic" : "";
}

PortScanner::~PortScanner() { stop(); }

void PortScanner::stop() {
    cancel = true;
    if (worker.joinable()) worker.join();
}

void PortScanner::start(Ip4 target, PortMode mode) {
    stop();
    std::vector<int> ports;
    if (mode == PortMode::Top) {
        ports = topPorts();
    } else {
        const int last = mode == PortMode::WellKnown ? 1024 : 65535;
        for (int p = 1; p <= last; p++) ports.push_back(p);
    }
    {
        std::lock_guard<std::mutex> guard(lock);
        open.clear();
        opened.clear();
        order = ports;
        std::fill(state.begin(), state.end(), PortState::Untested);
        scanned = refused = timedOut = 0;
        begin = nowSeconds();
        end = 0;
        host = target;
    }
    cancel = false;
    busy = true;
    worker = std::thread(&PortScanner::run, this, target, ports);
}

void PortScanner::snapshot(std::vector<OpenPort>& openOut, std::vector<int>& ports, std::vector<PortState>& states, int& done,
                           int& closed, int& filtered, double& started, double& finished, Ip4& target) {
    std::lock_guard<std::mutex> guard(lock);
    openOut = open;
    if (ports.size() != order.size() || (!ports.empty() && ports.back() != order.back())) ports = order;
    states = state;
    done = scanned;
    closed = refused;
    filtered = timedOut;
    started = begin;
    finished = end;
    target = host;
}

std::vector<int> PortScanner::takeOpened() {
    std::lock_guard<std::mutex> guard(lock);
    std::vector<int> result;
    result.swap(opened);
    return result;
}

void PortScanner::run(Ip4 target, std::vector<int> ports) {
    logLine(LogLevel::Info, "portscan %s: %zu ports, connect() scan", ipText(target).c_str(), ports.size());
    // A LAN host answers in a few ms; 900 ms covers slow Wi-Fi. 256 connects in flight at once.
    const size_t chunk = 512;
    for (size_t start = 0; start < ports.size() && !cancel; start += chunk) {
        std::vector<TcpProbe> batch;
        {
            std::lock_guard<std::mutex> guard(lock);
            for (size_t i = start; i < std::min(ports.size(), start + chunk); i++) {
                batch.push_back({target, ports[i]});
                state[static_cast<size_t>(ports[i])] = PortState::Testing;
            }
        }
        probeTcp(batch, 900, 256, &cancel);
        std::lock_guard<std::mutex> guard(lock);
        for (const TcpProbe& p : batch) {
            PortState& s = state[static_cast<size_t>(p.port)];
            if (p.state == 0) {
                s = PortState::Untested;  // cancelled
                continue;
            }
            scanned++;
            if (p.state == 1) {
                s = PortState::Open;
                open.push_back({p.port, p.ms, serviceName(p.port), ""});
                opened.push_back(p.port);
                logLine(LogLevel::Good, "    %5d/tcp open  %-14s %.1f ms", p.port, serviceName(p.port), p.ms);
            } else if (p.state == 2) {
                s = PortState::Closed;
                refused++;
            } else {
                s = PortState::Filtered;
                timedOut++;
            }
        }
    }
    // Banners, a few at a time.
    std::vector<int> toGrab;
    {
        std::lock_guard<std::mutex> guard(lock);
        for (const OpenPort& p : open) toGrab.push_back(p.port);
    }
    for (size_t i = 0; i < toGrab.size() && !cancel; i += 8) {
        std::vector<std::thread> grabbers;
        std::vector<std::string> banners(std::min<size_t>(8, toGrab.size() - i));
        for (size_t k = 0; k < banners.size(); k++) {
            grabbers.emplace_back([&, k] { banners[k] = grabBanner(target, toGrab[i + k], 1500); });
        }
        for (std::thread& t : grabbers) t.join();
        std::lock_guard<std::mutex> guard(lock);
        for (size_t k = 0; k < banners.size(); k++) {
            for (OpenPort& p : open) {
                if (p.port == toGrab[i + k] && !banners[k].empty()) {
                    p.banner = banners[k];
                    logLine(LogLevel::Data, "    %5d banner: %s", p.port, banners[k].c_str());
                }
            }
        }
    }
    std::lock_guard<std::mutex> guard(lock);
    end = nowSeconds();
    std::sort(open.begin(), open.end(), [](const OpenPort& a, const OpenPort& b) { return a.port < b.port; });
    logLine(cancel ? LogLevel::Warn : LogLevel::Good, "portscan %s: %zu open, %d closed, %d filtered in %.1f s", cancel ? "aborted" : "done",
            open.size(), refused, timedOut, end - begin);
    busy = false;
}
