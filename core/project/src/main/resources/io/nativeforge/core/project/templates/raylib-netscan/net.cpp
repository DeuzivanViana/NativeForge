// Low-level networking: the log, IPv4 text, interfaces, UDP and TCP helpers, ICMP ping sockets
// and the kernel's ARP table. Plain POSIX and Linux calls: the same code runs on Android and on a
// Linux computer.
#include "netspecter.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <linux/neighbour.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------- time and log

double nowSeconds() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    return duration<double>(steady_clock::now() - start).count();
}

static std::mutex logLock;
static std::vector<LogLine> logLines;
static size_t logDropped = 0;  // lines removed from the front, so indexes keep counting

void logLine(LogLevel level, const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    std::lock_guard<std::mutex> guard(logLock);
    logLines.push_back({nowSeconds(), level, text});
    if (logLines.size() > 3000) {  // keep the newest lines
        logLines.erase(logLines.begin(), logLines.begin() + 500);
        logDropped += 500;
    }
}

size_t logRead(size_t from, std::vector<LogLine>& out) {
    std::lock_guard<std::mutex> guard(logLock);
    const size_t end = logDropped + logLines.size();
    for (size_t i = std::max(from, logDropped); i < end; i++) out.push_back(logLines[i - logDropped]);
    return end;
}

void logClear() {
    std::lock_guard<std::mutex> guard(logLock);
    logDropped += logLines.size();
    logLines.clear();
}

std::string logText() {
    std::lock_guard<std::mutex> guard(logLock);
    std::string text;
    char stamp[32];
    for (const LogLine& line : logLines) {
        snprintf(stamp, sizeof stamp, "[%9.3f] ", line.time);
        text += stamp + line.text + "\n";
    }
    return text;
}

// ---------------------------------------------------------------- IPv4 text

std::string ipText(Ip4 ip) {
    char text[16];
    snprintf(text, sizeof text, "%u.%u.%u.%u", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
    return text;
}

bool parseIp(const std::string& text, Ip4& ip) {
    in_addr address{};
    if (inet_pton(AF_INET, text.c_str(), &address) != 1) return false;
    ip = ntohl(address.s_addr);
    return true;
}

int prefixLength(Ip4 mask) { return __builtin_popcount(mask); }

std::string macText(const uint8_t mac[6]) {
    char text[18];
    snprintf(text, sizeof text, "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return text;
}

bool isPrivate(Ip4 ip) {
    return (ip >> 24) == 10 || (ip >> 20) == 0xAC1 || (ip >> 16) == 0xC0A8 || (ip >> 22) == (0x64400000u >> 22);
}

static sockaddr_in socketAddress(Ip4 ip, int port) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<uint16_t>(port));
    address.sin_addr.s_addr = htonl(ip);
    return address;
}

// ---------------------------------------------------------------- interfaces

std::vector<Interface> listInterfaces() {
    std::vector<Interface> result;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return result;
    auto entry = [&](const char* name) -> Interface& {
        for (Interface& i : result) if (i.name == name) return i;
        result.push_back({});
        result.back().name = name;
        result.back().wireless = strncmp(name, "wlan", 4) == 0 || strncmp(name, "wl", 2) == 0 || strncmp(name, "swlan", 5) == 0;
        return result.back();
    };
    for (ifaddrs* a = list; a != nullptr; a = a->ifa_next) {
        if (a->ifa_addr == nullptr || (a->ifa_flags & IFF_UP) == 0 || (a->ifa_flags & IFF_LOOPBACK)) continue;
        if (a->ifa_addr->sa_family == AF_INET) {
            Interface& i = entry(a->ifa_name);
            i.ip = ntohl(reinterpret_cast<sockaddr_in*>(a->ifa_addr)->sin_addr.s_addr);
            if (a->ifa_netmask) i.mask = ntohl(reinterpret_cast<sockaddr_in*>(a->ifa_netmask)->sin_addr.s_addr);
        } else if (a->ifa_addr->sa_family == AF_INET6) {
            char text[INET6_ADDRSTRLEN];
            inet_ntop(AF_INET6, &reinterpret_cast<sockaddr_in6*>(a->ifa_addr)->sin6_addr, text, sizeof text);
            entry(a->ifa_name).ipv6.push_back(text);
        }
    }
    freeifaddrs(list);
    return result;
}

bool findLan(Interface& lan) {
    // Mobile data interfaces can also have private (carrier) addresses: never scan those.
    static const char* const cellular[] = {"rmnet", "ccmni", "v4-", "clat", "dummy", "tun", "ppp", "ifb", "seth", "radio"};
    int best = -1;
    for (const Interface& i : listInterfaces()) {
        if (i.ip == 0 || i.mask == 0 || !isPrivate(i.ip)) continue;
        bool mobile = false;
        for (const char* prefix : cellular) mobile |= i.name.rfind(prefix, 0) == 0;
        if (mobile) continue;
        const int score = i.name.rfind("wlan", 0) == 0 ? 4 : i.name.rfind("eth", 0) == 0 || i.name.rfind("en", 0) == 0 ? 3 : i.wireless ? 2 : 1;
        if (score > best) {
            best = score;
            lan = i;
        }
    }
    return best > 0;
}

// ---------------------------------------------------------------- UDP

int udpSocket(Ip4 bindIp, int port) {
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_UDP);
    if (fd < 0) return -1;
    const int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    setsockopt(fd, IPPROTO_IP, IP_RECVTTL, &on, sizeof on);
    // Packets to addresses nobody has wait in the kernel for ARP and count against the send
    // buffer: a big one keeps a sweep from blocking for the 3 s ARP timeout.
    const int buffer = 4 << 20;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &buffer, sizeof buffer);
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buffer, sizeof buffer);
    if (bindIp != 0 || port != 0) {
        sockaddr_in address = socketAddress(bindIp, port);
        if (bind(fd, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) {
            close(fd);
            return -1;
        }
    }
    return fd;
}

bool sendUdp(int fd, Ip4 ip, int port, const void* data, size_t size) {
    sockaddr_in address = socketAddress(ip, port);
    return sendto(fd, data, size, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&address), sizeof address) == static_cast<ssize_t>(size);
}

// recvmsg with a control buffer, so IP_RECVTTL's TTL comes along with the data.
static int receiveWithTtl(int fd, void* buffer, size_t size, sockaddr_in& from, int* ttl) {
    iovec io{buffer, size};
    alignas(cmsghdr) char control[64];
    msghdr message{};
    message.msg_name = &from;
    message.msg_namelen = sizeof from;
    message.msg_iov = &io;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof control;
    const ssize_t n = recvmsg(fd, &message, MSG_DONTWAIT);
    if (n < 0) return -1;
    if (ttl != nullptr) {
        *ttl = 0;
        for (cmsghdr* c = CMSG_FIRSTHDR(&message); c != nullptr; c = CMSG_NXTHDR(&message, c)) {
            if (c->cmsg_level == IPPROTO_IP && c->cmsg_type == IP_TTL) memcpy(ttl, CMSG_DATA(c), sizeof(int));
        }
    }
    return static_cast<int>(n);
}

int receiveUdp(int fd, void* buffer, size_t size, Ip4& from, int& fromPort, int timeoutMs, int* ttl) {
    pollfd p{fd, POLLIN, 0};
    if (poll(&p, 1, std::max(0, timeoutMs)) <= 0) return -1;
    sockaddr_in address{};
    const int n = receiveWithTtl(fd, buffer, size, address, ttl);
    if (n < 0) return -1;
    from = ntohl(address.sin_addr.s_addr);
    fromPort = ntohs(address.sin_port);
    return n;
}

void closeSocket(int fd) {
    if (fd >= 0) close(fd);
}

// ---------------------------------------------------------------- TCP

static int startConnect(Ip4 ip, int port) {
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_TCP);
    if (fd < 0) return -1;
    // RST on close instead of FIN + TIME_WAIT: thousands of probes leave nothing behind.
    linger off{1, 0};
    setsockopt(fd, SOL_SOCKET, SO_LINGER, &off, sizeof off);
    sockaddr_in address = socketAddress(ip, port);
    if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 && errno != EINPROGRESS) {
        const int error = errno;
        close(fd);
        return error == ECONNREFUSED ? -2 : -1;
    }
    return fd;
}

void probeTcp(std::vector<TcpProbe>& probes, int timeoutMs, int parallel, const std::atomic<bool>* stop) {
    struct Pending {
        size_t index;
        int fd;
        double started;
    };
    std::vector<Pending> pending;
    std::vector<pollfd> polls;
    size_t next = 0;
    while (next < probes.size() || !pending.empty()) {
        if (stop != nullptr && stop->load()) break;
        while (next < probes.size() && static_cast<int>(pending.size()) < parallel) {
            TcpProbe& probe = probes[next];
            const double started = nowSeconds();
            const int fd = startConnect(probe.ip, probe.port);
            if (fd == -2) {
                probe.state = 2;
                probe.ms = 0.1f;
            } else if (fd < 0) {
                probe.state = 3;
            } else {
                pending.push_back({next, fd, started});
            }
            next++;
        }
        polls.clear();
        for (const Pending& p : pending) polls.push_back({p.fd, POLLOUT, 0});
        if (!polls.empty()) poll(polls.data(), polls.size(), 20);
        const double now = nowSeconds();
        for (size_t i = pending.size(); i-- > 0;) {
            TcpProbe& probe = probes[pending[i].index];
            bool finished = false;
            if (polls[i].revents != 0) {
                int error = 0;
                socklen_t length = sizeof error;
                getsockopt(pending[i].fd, SOL_SOCKET, SO_ERROR, &error, &length);
                probe.state = error == 0 ? 1 : error == ECONNREFUSED ? 2 : 3;
                probe.ms = static_cast<float>((now - pending[i].started) * 1000.0);
                finished = true;
            } else if ((now - pending[i].started) * 1000.0 > timeoutMs) {
                probe.state = 3;
                finished = true;
            }
            if (finished) {
                close(pending[i].fd);
                pending.erase(pending.begin() + static_cast<long>(i));
            }
        }
    }
    for (const Pending& p : pending) close(p.fd);
}

// Blocking-with-timeout connect for banners and small HTTP requests.
static int connectWithin(Ip4 ip, int port, int timeoutMs) {
    const int fd = startConnect(ip, port);
    if (fd < 0) return -1;
    pollfd p{fd, POLLOUT, 0};
    int error = 0;
    socklen_t length = sizeof error;
    if (poll(&p, 1, timeoutMs) <= 0 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) != 0 || error != 0) {
        close(fd);
        return -1;
    }
    linger normal{0, 0};  // a real conversation closes politely
    setsockopt(fd, SOL_SOCKET, SO_LINGER, &normal, sizeof normal);
    return fd;
}

static std::string readFor(int fd, int timeoutMs, size_t limit) {
    std::string data;
    char buffer[4096];
    const double deadline = nowSeconds() + timeoutMs / 1000.0;
    while (data.size() < limit) {
        const int left = static_cast<int>((deadline - nowSeconds()) * 1000.0);
        if (left <= 0) break;
        pollfd p{fd, POLLIN, 0};
        if (poll(&p, 1, left) <= 0) break;
        const ssize_t n = recv(fd, buffer, sizeof buffer, 0);
        if (n <= 0) break;
        data.append(buffer, static_cast<size_t>(n));
    }
    return data;
}

static void writeAll(int fd, const std::string& text) {
    size_t sent = 0;
    while (sent < text.size()) {
        const ssize_t n = send(fd, text.data() + sent, text.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            if (n < 0 && errno == EAGAIN) {
                pollfd p{fd, POLLOUT, 0};
                if (poll(&p, 1, 500) > 0) continue;
            }
            return;
        }
        sent += static_cast<size_t>(n);
    }
}

static std::string printable(const std::string& text, size_t limit) {
    std::string out;
    for (char c : text) {
        if (c == '\r' || c == '\n') break;
        out += (c >= 32 && c < 127) ? c : '.';
        if (out.size() >= limit) break;
    }
    return out;
}

static std::string headerValue(const std::string& response, const char* name) {
    const size_t length = strlen(name);
    size_t start = 0;
    while (start < response.size()) {
        size_t end = response.find('\n', start);
        if (end == std::string::npos) end = response.size();
        if (end - start > length && strncasecmp(response.c_str() + start, name, length) == 0 && response[start + length] == ':') {
            std::string value = response.substr(start + length + 1, end - start - length - 1);
            while (!value.empty() && (value.front() == ' ')) value.erase(0, 1);
            while (!value.empty() && (value.back() == '\r' || value.back() == ' ')) value.pop_back();
            return value;
        }
        start = end + 1;
    }
    return "";
}

std::string grabBanner(Ip4 ip, int port, int timeoutMs) {
    static const int http[] = {80, 81, 591, 1400, 2869, 3000, 5000, 5001, 7000, 8000, 8008, 8060, 8080, 8081, 8088, 8888, 9000, 9080, 32400, 49152, 49153, 49154};
    const bool isHttp = std::find(std::begin(http), std::end(http), port) != std::end(http);
    if (port == 443 || port == 8443 || port == 993 || port == 995 || port == 465 || port == 5986) return "TLS (encrypted)";
    const int fd = connectWithin(ip, port, timeoutMs);
    if (fd < 0) return "";
    std::string reply;
    if (isHttp) {
        writeAll(fd, "HEAD / HTTP/1.0\r\nHost: " + ipText(ip) + "\r\nUser-Agent: NetSpecter\r\n\r\n");
        reply = readFor(fd, timeoutMs, 4096);
        const std::string server = headerValue(reply, "Server");
        const std::string status = printable(reply, 40);
        close(fd);
        if (reply.empty()) return "";
        return server.empty() ? status : printable(server, 60) + "  (" + status + ")";
    }
    if (port == 554 || port == 8554) {
        writeAll(fd, "OPTIONS * RTSP/1.0\r\nCSeq: 1\r\n\r\n");
        reply = readFor(fd, timeoutMs, 2048);
        close(fd);
        const std::string server = headerValue(reply, "Server");
        return server.empty() ? printable(reply, 60) : "RTSP " + printable(server, 60);
    }
    // Services that greet first: SSH, FTP, SMTP, POP3, IMAP, MySQL, telnet...
    reply = readFor(fd, timeoutMs, 512);
    close(fd);
    if (port == 3306 && reply.size() > 5) return "MySQL " + printable(reply.substr(5), 40);
    return printable(reply, 70);
}

std::string httpGetLan(Ip4 ip, int port, const std::string& path, int timeoutMs) {
    const int fd = connectWithin(ip, port, timeoutMs);
    if (fd < 0) return "";
    writeAll(fd, "GET " + path + " HTTP/1.0\r\nHost: " + ipText(ip) + ":" + std::to_string(port) +
                     "\r\nUser-Agent: NetSpecter\r\nConnection: close\r\n\r\n");
    const std::string reply = readFor(fd, timeoutMs, 128 * 1024);
    close(fd);
    const size_t body = reply.find("\r\n\r\n");
    return body == std::string::npos ? "" : reply.substr(body + 4);
}

// ---------------------------------------------------------------- ICMP

struct EchoHeader {
    uint8_t type, code;
    uint16_t checksum, id, sequence;
};

bool Pinger::open() {
    fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_ICMP);
    if (fd < 0) return false;
    const int on = 1;
    setsockopt(fd, IPPROTO_IP, IP_RECVTTL, &on, sizeof on);
    const int buffer = 4 << 20;  // see udpSocket()
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &buffer, sizeof buffer);
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buffer, sizeof buffer);
    return true;
}

Pinger::~Pinger() {
    if (fd >= 0) close(fd);
}

bool Pinger::send(Ip4 ip, uint16_t sequence) {
    uint8_t packet[32] = {0};
    EchoHeader header{8, 0, 0, 0, htons(sequence)};  // the kernel fills the id and checksum
    memcpy(packet, &header, sizeof header);
    memcpy(packet + sizeof header, "NETSPECTER-PING", 15);
    sockaddr_in address = socketAddress(ip, 0);
    return sendto(fd, packet, sizeof packet, MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&address), sizeof address) > 0;
}

int Pinger::receive(Ip4& from, uint16_t& sequence, int& ttl, int timeoutMs) {
    const double deadline = nowSeconds() + timeoutMs / 1000.0;
    for (;;) {
        const int left = static_cast<int>((deadline - nowSeconds()) * 1000.0);
        pollfd p{fd, POLLIN, 0};
        if (left < 0 || poll(&p, 1, left) <= 0) return -1;
        uint8_t packet[256];
        sockaddr_in address{};
        const int n = receiveWithTtl(fd, packet, sizeof packet, address, &ttl);
        if (n < static_cast<int>(sizeof(EchoHeader))) continue;
        EchoHeader header;
        memcpy(&header, packet, sizeof header);
        if (header.type != 0) continue;  // only echo replies
        from = ntohl(address.sin_addr.s_addr);
        sequence = ntohs(header.sequence);
        return n;
    }
}

float pingOnce(Ip4 ip, int timeoutMs, int* ttl) {
    Pinger pinger;
    if (!pinger.open()) return -1;
    static std::atomic<uint16_t> counter{1};
    const uint16_t sequence = counter++;
    const double started = nowSeconds();
    if (!pinger.send(ip, sequence)) return -1;
    const double deadline = started + timeoutMs / 1000.0;
    for (;;) {
        Ip4 from = 0;
        uint16_t got = 0;
        int hops = 0;
        const int left = static_cast<int>((deadline - nowSeconds()) * 1000.0);
        if (left <= 0 || pinger.receive(from, got, hops, left) < 0) return -1;
        if (from == ip && got == sequence) {
            if (ttl != nullptr) *ttl = hops;
            return static_cast<float>((nowSeconds() - started) * 1000.0);
        }
    }
}

// ---------------------------------------------------------------- ARP table

static bool parseMac(const char* text, uint8_t mac[6]) {
    unsigned v[6];
    if (sscanf(text, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
    for (int i = 0; i < 6; i++) mac[i] = static_cast<uint8_t>(v[i]);
    return (v[0] | v[1] | v[2] | v[3] | v[4] | v[5]) != 0;
}

static bool readProcArp(std::vector<Neighbor>& out) {
    FILE* file = fopen("/proc/net/arp", "r");
    if (file == nullptr) return false;
    char line[256];
    bool any = fgets(line, sizeof line, file) != nullptr;  // header
    while (fgets(line, sizeof line, file) != nullptr) {
        char ip[64], type[16], flags[16], mac[64], mask[16], device[64];
        if (sscanf(line, "%63s %15s %15s %63s %15s %63s", ip, type, flags, mac, mask, device) != 6) continue;
        Neighbor n{};
        if (!parseIp(ip, n.ip) || (strtol(flags, nullptr, 16) & 0x2) == 0 || !parseMac(mac, n.mac)) continue;
        n.device = device;
        out.push_back(n);
    }
    fclose(file);
    return any;
}

// RTM_GETNEIGH over rtnetlink: what `ip neigh` prints. Refused to apps targeting API 30+.
static bool readNetlinkNeighbors(std::vector<Neighbor>& out) {
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (fd < 0) return false;
    struct {
        nlmsghdr header;
        ndmsg body;
    } request{};
    request.header.nlmsg_len = sizeof request;
    request.header.nlmsg_type = RTM_GETNEIGH;
    request.header.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
    request.header.nlmsg_seq = 1;
    request.body.ndm_family = AF_INET;
    if (send(fd, &request, sizeof request, 0) < 0) {
        close(fd);
        return false;
    }
    bool ok = false, done = false;
    std::vector<char> buffer(32768);
    while (!done) {
        pollfd p{fd, POLLIN, 0};
        if (poll(&p, 1, 1000) <= 0) break;
        const ssize_t n = recv(fd, buffer.data(), buffer.size(), 0);
        if (n <= 0) break;
        int length = static_cast<int>(n);
        for (nlmsghdr* h = reinterpret_cast<nlmsghdr*>(buffer.data()); NLMSG_OK(h, static_cast<unsigned>(length)); h = NLMSG_NEXT(h, length)) {
            if (h->nlmsg_type == NLMSG_DONE) { done = true; ok = true; break; }
            if (h->nlmsg_type == NLMSG_ERROR) { done = true; break; }
            if (h->nlmsg_type != RTM_NEWNEIGH) continue;
            const ndmsg* body = static_cast<const ndmsg*>(NLMSG_DATA(h));
            if (body->ndm_state & (NUD_INCOMPLETE | NUD_FAILED | NUD_NOARP)) continue;
            Neighbor neighbor{};
            bool hasIp = false, hasMac = false;
            int attributes = static_cast<int>(h->nlmsg_len - NLMSG_LENGTH(sizeof(ndmsg)));
            for (rtattr* a = reinterpret_cast<rtattr*>(reinterpret_cast<char*>(const_cast<ndmsg*>(body)) + NLMSG_ALIGN(sizeof(ndmsg)));
                 RTA_OK(a, attributes); a = RTA_NEXT(a, attributes)) {
                if (a->rta_type == NDA_DST && RTA_PAYLOAD(a) == 4) {
                    uint32_t value;
                    memcpy(&value, RTA_DATA(a), 4);
                    neighbor.ip = ntohl(value);
                    hasIp = true;
                } else if (a->rta_type == NDA_LLADDR && RTA_PAYLOAD(a) == 6) {
                    memcpy(neighbor.mac, RTA_DATA(a), 6);
                    hasMac = (neighbor.mac[0] | neighbor.mac[1] | neighbor.mac[2] | neighbor.mac[3] | neighbor.mac[4] | neighbor.mac[5]) != 0;
                }
            }
            char name[IF_NAMESIZE] = "";
            if (if_indextoname(static_cast<unsigned>(body->ndm_ifindex), name) != nullptr) neighbor.device = name;
            if (hasIp && hasMac) out.push_back(neighbor);
        }
    }
    close(fd);
    return ok;
}

std::vector<Neighbor> readNeighbors(std::string& source) {
    std::vector<Neighbor> table;
    if (readProcArp(table) && !table.empty()) {
        source = "/proc/net/arp";
        return table;
    }
    table.clear();
    if (readNetlinkNeighbors(table)) {
        source = "netlink RTM_GETNEIGH";
        return table;
    }
    source = "blocked (Android 10+ hides MAC addresses from apps)";
    return {};
}
