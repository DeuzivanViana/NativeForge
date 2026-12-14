/*
 * The network tools, on plain POSIX sockets. They run on the job thread, print through
 * out_line(), and every wait has a timeout of a second or two so Stop is quick.
 *
 * Ping and traceroute need no root: Android lets apps open ICMP "ping sockets"
 * (socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP)). The kernel fills in the echo identifier, and
 * with IP_RECVERR the ICMP errors of a probe (time exceeded from a router, unreachable from
 * the end) arrive on the socket's error queue with the address of the router that sent them.
 */
#define _GNU_SOURCE
#include "tracer.h"

#include <arpa/inet.h>
#include <errno.h>
#include <linux/errqueue.h>
#include <math.h>
#include <netdb.h>
#include <netinet/icmp6.h>
#include <netinet/in.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static void address_text(const struct sockaddr *sa, char *out, size_t size)
{
    const void *bytes = sa->sa_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)sa)->sin6_addr
                                                  : (const void *)&((const struct sockaddr_in *)sa)->sin_addr;
    if (inet_ntop(sa->sa_family, bytes, out, (socklen_t)size) == NULL) snprintf(out, size, "?");
}

/* ---------------------------------------------------------------- targets */

bool parse_target(const char *text, target *out)
{
    memset(out, 0, sizeof *out);
    while (*text == ' ') text++;
    char clean[512];
    snprintf(clean, sizeof clean, "%s", text);
    size_t length = strlen(clean);
    while (length > 0 && (clean[length - 1] == ' ' || clean[length - 1] == '\n')) clean[--length] = '\0';
    if (length == 0) return false;
    const char *scheme_end = strstr(clean, "://");
    if (scheme_end != NULL) snprintf(out->url, sizeof out->url, "%s", clean);
    else snprintf(out->url, sizeof out->url, "https://%s", clean);
    /* The authority: after "scheme://" and any "user@", up to '/', '?' or '#'. */
    const char *host = scheme_end != NULL ? scheme_end + 3 : clean;
    const char *end = host + strcspn(host, "/?#");
    const char *at = memchr(host, '@', (size_t)(end - host));
    if (at != NULL) host = at + 1;
    char authority[300];
    size_t n = (size_t)(end - host);
    if (n == 0 || n >= sizeof authority) return false;
    memcpy(authority, host, n);
    authority[n] = '\0';
    char *port = NULL;
    if (authority[0] == '[') {  /* [2001:db8::1]:443 */
        char *close = strchr(authority, ']');
        if (close == NULL) return false;
        *close = '\0';
        snprintf(out->host, sizeof out->host, "%s", authority + 1);
        if (close[1] == ':') port = close + 2;
    } else if (strchr(authority, ':') != strrchr(authority, ':')) {
        snprintf(out->host, sizeof out->host, "%s", authority);  /* a bare IPv6 address */
    } else {
        char *colon = strchr(authority, ':');
        if (colon != NULL) {
            *colon = '\0';
            port = colon + 1;
        }
        snprintf(out->host, sizeof out->host, "%s", authority);
    }
    if (port != NULL && *port != '\0') {
        char *stop;
        long value = strtol(port, &stop, 10);
        if (*stop != '\0' || value < 1 || value > 65535) return false;
        out->port = (int)value;
    }
    if (out->port == 0 && scheme_end != NULL) {
        if (strncasecmp(clean, "http://", 7) == 0) out->port = 80;
        else if (strncasecmp(clean, "https://", 8) == 0) out->port = 443;
    }
    return out->host[0] != '\0';
}

/* Resolves with the system resolver; prefers IPv4 unless the text is an IPv6 address. */
static bool resolve(const char *host, int socktype, struct sockaddr_storage *out, socklen_t *length, double *ms)
{
    struct addrinfo hints = { 0 }, *list = NULL;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = socktype;
    hints.ai_flags = AI_ADDRCONFIG;
    double start = now_ms();
    int error = getaddrinfo(host, NULL, &hints, &list);
    if (ms != NULL) *ms = now_ms() - start;
    if (error != 0 || list == NULL) {
        out_line(OUT_BAD, "Cannot resolve %s: %s", host, gai_strerror(error));
        return false;
    }
    const struct addrinfo *pick = list;
    for (const struct addrinfo *a = list; a != NULL; a = a->ai_next)
        if (a->ai_family == AF_INET) {
            pick = a;
            break;
        }
    memcpy(out, pick->ai_addr, pick->ai_addrlen);
    *length = pick->ai_addrlen;
    freeaddrinfo(list);
    return true;
}

static int wait_for(int fd, short events, int timeout_ms)
{
    struct pollfd p = { fd, events, 0 };
    int r;
    do r = poll(&p, 1, timeout_ms);
    while (r < 0 && errno == EINTR);
    return r > 0 ? p.revents : r;
}

/* ---------------------------------------------------------------- DNS */

bool dns_query(const char *server, const char *name, int type, int timeout_ms, dns_message *out, double *ms, bool *tcp,
               char *error, size_t error_size)
{
    struct sockaddr_storage to = { 0 };
    socklen_t to_length;
    if (inet_pton(AF_INET, server, &((struct sockaddr_in *)&to)->sin_addr) == 1) {
        ((struct sockaddr_in *)&to)->sin_family = AF_INET;
        ((struct sockaddr_in *)&to)->sin_port = htons(53);
        to_length = sizeof(struct sockaddr_in);
    } else if (inet_pton(AF_INET6, server, &((struct sockaddr_in6 *)&to)->sin6_addr) == 1) {
        ((struct sockaddr_in6 *)&to)->sin6_family = AF_INET6;
        ((struct sockaddr_in6 *)&to)->sin6_port = htons(53);
        to_length = sizeof(struct sockaddr_in6);
    } else {
        snprintf(error, error_size, "%s is not an IP address", server);
        return false;
    }
    uint8_t query[512], answer[4096];
    uint16_t id;
    arc4random_buf(&id, sizeof id);  /* a random ID, so a stray packet cannot pass for the answer */
    size_t query_length = dns_build_query(query, sizeof query, id, name, (uint16_t)type, true);
    if (query_length == 0) {
        snprintf(error, error_size, "\"%s\" is not a valid domain name", name);
        return false;
    }
    *tcp = false;
    double start = now_ms();
    ssize_t got = -1;
    int fd = socket(to.ss_family, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        snprintf(error, error_size, "socket: %s", strerror(errno));
        return false;
    }
    /* connect() makes the kernel drop datagrams from anyone but the server. */
    if (connect(fd, (struct sockaddr *)&to, to_length) != 0) {
        snprintf(error, error_size, "%s: %s", server, strerror(errno));
        close(fd);
        return false;
    }
    for (int attempt = 0; attempt < 2 && got < 0 && !job_cancelled(); attempt++) {
        send(fd, query, query_length, 0);
        double until = now_ms() + timeout_ms;
        while (got < 0 && now_ms() < until && !job_cancelled()) {
            int ready = wait_for(fd, POLLIN, (int)fmin(until - now_ms(), 250) + 1);
            if (ready <= 0) continue;
            ssize_t n = recv(fd, answer, sizeof answer, 0);
            if (n >= 2 && (answer[0] << 8 | answer[1]) == id) got = n;
        }
    }
    close(fd);
    if (got < 0) {
        snprintf(error, error_size, job_cancelled() ? "stopped" : "no answer from %s after 2 tries", server);
        return false;
    }
    if (got >= 3 && (answer[2] & 0x02) != 0) {
        /* TC: the answer did not fit in a datagram. Ask again over TCP (RFC 7766). */
        *tcp = true;
        fd = socket(to.ss_family, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        uint8_t framed[514];
        framed[0] = (uint8_t)(query_length >> 8);
        framed[1] = (uint8_t)query_length;
        memcpy(framed + 2, query, query_length);
        bool ok = fd >= 0 && (connect(fd, (struct sockaddr *)&to, to_length) == 0 || errno == EINPROGRESS) &&
                  (wait_for(fd, POLLOUT, timeout_ms) & POLLOUT) && send(fd, framed, query_length + 2, MSG_NOSIGNAL) == (ssize_t)(query_length + 2);
        size_t have = 0, want = 2;
        double until = now_ms() + timeout_ms;
        while (ok && have < want && now_ms() < until && !job_cancelled()) {
            if (!(wait_for(fd, POLLIN, 250) & POLLIN)) continue;
            uint8_t *into = have < 2 ? framed + have : answer + (have - 2);
            size_t room = have < 2 ? 2 - have : sizeof answer - (have - 2);
            ssize_t n = recv(fd, into, room, 0);
            if (n <= 0) break;
            have += (size_t)n;
            if (have == 2) want = 2 + (size_t)(framed[0] << 8 | framed[1]);
            if (want - 2 > sizeof answer) break;
        }
        if (fd >= 0) close(fd);
        if (have < want || want <= 2) {
            snprintf(error, error_size, "truncated over UDP and TCP failed");
            return false;
        }
        got = (ssize_t)(want - 2);
    }
    *ms = now_ms() - start;
    if (!dns_parse(answer, (size_t)got, out)) {
        snprintf(error, error_size, "malformed answer: %s", out->error);
        return false;
    }
    return true;
}

void run_dns(const char *name, int type, const char *server)
{
    char reverse[128], type_buffer[16];
    /* An address with type PTR (or A) asks for its reverse name, like dig -x. */
    if ((type == DNS_PTR || type == DNS_A) && dns_reverse_name(name, reverse, sizeof reverse)) {
        name = reverse;
        type = DNS_PTR;
    }
    out_line(OUT_TITLE, "; <<>> Tracer DNS <<>> %s %s @%s", name, dns_type_name((uint16_t)type, type_buffer, sizeof type_buffer), server);
    static dns_message answer;  /* 30 KB: not on the job thread's stack */
    double ms = 0;
    bool tcp = false;
    char error[160];
    if (!dns_query(server, name, type, 2000, &answer, &ms, &tcp, error, sizeof error)) {
        out_line(OUT_BAD, ";; %s", error);
        return;
    }
    out_line(OUT_DIM, ";; ->>HEADER<<- opcode: QUERY, status: %s, id: %u", dns_rcode_name(answer.rcode), answer.id);
    out_line(OUT_DIM, ";; flags:%s%s%s%s%s; QUERY: %d, ANSWER: %d, AUTHORITY: %d, ADDITIONAL: %d",
             answer.flags & 0x8000 ? " qr" : "", answer.flags & 0x0400 ? " aa" : "", answer.flags & 0x0200 ? " tc" : "",
             answer.flags & 0x0100 ? " rd" : "", answer.flags & 0x0080 ? " ra" : "", answer.questions, answer.answers,
             answer.authorities, answer.additionals);
    if (answer.flags & 0x0020) out_line(OUT_GOOD, ";; ad: the server validated this answer with DNSSEC");
    static const char *const sections[] = { "ANSWER", "AUTHORITY", "ADDITIONAL" };
    int shown = -1;
    for (int i = 0; i < answer.count; i++) {
        const dns_record *r = &answer.records[i];
        if ((int)r->section != shown) {
            shown = (int)r->section;
            out_line(OUT_TITLE, ";; %s SECTION:", sections[shown]);
        }
        out_line(r->type == (uint16_t)type ? OUT_ACCENT : OUT_TEXT, "%s %u IN %s %s", r->name, r->ttl,
                 dns_type_name(r->type, type_buffer, sizeof type_buffer), r->data);
    }
    if (answer.rcode == 3) out_line(OUT_WARN, ";; NXDOMAIN: the name does not exist");
    else if (answer.answers == 0) out_line(OUT_WARN, ";; no %s records (NODATA)", dns_type_name((uint16_t)type, type_buffer, sizeof type_buffer));
    out_line(OUT_DIM, ";; Query time: %.0f msec, SERVER: %s#53 (%s), EDNS UDP %u", ms, server, tcp ? "TCP" : "UDP",
             answer.has_edns ? answer.edns_size : 512);
}

/* ---------------------------------------------------------------- ping */

typedef struct {
    int fd;
    int family;
    struct sockaddr_storage to;
    socklen_t to_length;
} icmp_socket;

static bool open_icmp(const char *host, icmp_socket *s, bool for_trace)
{
    if (!resolve(host, SOCK_DGRAM, &s->to, &s->to_length, NULL)) return false;
    s->family = s->to.ss_family;
    s->fd = socket(s->family, SOCK_DGRAM | SOCK_CLOEXEC, s->family == AF_INET6 ? IPPROTO_ICMPV6 : IPPROTO_ICMP);
    if (s->fd < 0) {
        out_line(OUT_BAD, "No ICMP socket: %s", strerror(errno));
        out_line(OUT_DIM, "This device does not let apps ping (net.ipv4.ping_group_range). The Ports tool tests reachability over TCP.");
        return false;
    }
    int on = 1;
    if (s->family == AF_INET) {
        setsockopt(s->fd, IPPROTO_IP, IP_RECVTTL, &on, sizeof on);
        if (for_trace) setsockopt(s->fd, IPPROTO_IP, IP_RECVERR, &on, sizeof on);
    } else {
        setsockopt(s->fd, IPPROTO_IPV6, IPV6_RECVHOPLIMIT, &on, sizeof on);
        if (for_trace) setsockopt(s->fd, IPPROTO_IPV6, IPV6_RECVERR, &on, sizeof on);
    }
    return true;
}

static bool send_echo(icmp_socket *s, uint16_t sequence)
{
    uint8_t packet[64] = { 0 };
    packet[0] = s->family == AF_INET6 ? ICMP6_ECHO_REQUEST : ICMP_ECHO;
    packet[6] = (uint8_t)(sequence >> 8);
    packet[7] = (uint8_t)sequence;
    for (size_t i = 8; i < sizeof packet; i++) packet[i] = (uint8_t)i;  /* the kernel sets the id and checksum */
    return sendto(s->fd, packet, sizeof packet, 0, (struct sockaddr *)&s->to, s->to_length) == (ssize_t)sizeof packet;
}

/* Waits for the echo reply with this sequence; returns its TTL (or 0 if unknown), -1 on timeout. */
static int receive_echo(icmp_socket *s, uint16_t sequence, double until)
{
    while (!job_cancelled()) {
        double left = until - now_ms();
        if (left <= 0) return -1;
        if (!(wait_for(s->fd, POLLIN, (int)fmin(left, 250) + 1) & POLLIN)) continue;
        uint8_t packet[1500], control[256];
        struct iovec io = { packet, sizeof packet };
        struct msghdr m = { 0 };
        m.msg_iov = &io;
        m.msg_iovlen = 1;
        m.msg_control = control;
        m.msg_controllen = sizeof control;
        ssize_t n = recvmsg(s->fd, &m, 0);
        if (n < 8) continue;
        bool reply = packet[0] == (s->family == AF_INET6 ? ICMP6_ECHO_REPLY : ICMP_ECHOREPLY);
        if (!reply || (packet[6] << 8 | packet[7]) != sequence) continue;  /* an old, late reply */
        int ttl = 0;
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c != NULL; c = CMSG_NXTHDR(&m, c))
            if ((c->cmsg_level == IPPROTO_IP && c->cmsg_type == IP_TTL) || (c->cmsg_level == IPPROTO_IPV6 && c->cmsg_type == IPV6_HOPLIMIT))
                memcpy(&ttl, CMSG_DATA(c), sizeof ttl);
        return ttl;
    }
    return -1;
}

void run_ping(const char *host, int count)
{
    icmp_socket s;
    if (!open_icmp(host, &s, false)) return;
    char address[64];
    address_text((struct sockaddr *)&s.to, address, sizeof address);
    out_line(OUT_TITLE, "PING %s (%s): 56 data bytes", host, address);
    int sent = 0, received = 0;
    double min = INFINITY, max = 0, sum = 0, squares = 0;
    for (uint16_t sequence = 1; (count == 0 || sent < count) && !job_cancelled(); sequence++) {
        double start = now_ms();
        if (!send_echo(&s, sequence)) {
            out_line(OUT_BAD, "send: %s", strerror(errno));
            break;
        }
        sent++;
        int ttl = receive_echo(&s, sequence, start + 1000);
        double rtt = now_ms() - start;
        if (ttl >= 0) {
            received++;
            min = fmin(min, rtt);
            max = fmax(max, rtt);
            sum += rtt;
            squares += rtt * rtt;
            out_line(rtt < 100 ? OUT_TEXT : OUT_WARN, "64 bytes from %s: icmp_seq=%u ttl=%d time=%.1f ms", address, sequence, ttl, rtt);
            out_rtt(rtt);
            /* One echo a second. */
            while (!job_cancelled() && now_ms() < start + 1000) usleep(20000);
        } else if (!job_cancelled()) {
            out_line(OUT_BAD, "Request timeout for icmp_seq %u", sequence);
            out_rtt(-1);
        }
    }
    close(s.fd);
    out_line(OUT_TITLE, "--- %s ping statistics ---", host);
    out_line(received == sent ? OUT_GOOD : OUT_WARN, "%d packets transmitted, %d received, %.1f%% packet loss", sent, received,
             sent ? 100.0 * (sent - received) / sent : 0.0);
    if (received > 0) {
        double mean = sum / received;
        out_line(OUT_TEXT, "round-trip min/avg/max/stddev = %.1f/%.1f/%.1f/%.1f ms", min, mean, max, sqrt(fmax(0, squares / received - mean * mean)));
    }
}

/* ---------------------------------------------------------------- traceroute */

typedef enum { HOP_NONE, HOP_ROUTER, HOP_ARRIVED, HOP_UNREACHABLE } hop_kind;

/* One probe: the router that answered (or the destination), its address and the time. */
static hop_kind probe_hop(icmp_socket *s, uint16_t sequence, int ttl, struct sockaddr_storage *from, double *rtt, char *note)
{
    if (s->family == AF_INET) setsockopt(s->fd, IPPROTO_IP, IP_TTL, &ttl, sizeof ttl);
    else setsockopt(s->fd, IPPROTO_IPV6, IPV6_UNICAST_HOPS, &ttl, sizeof ttl);
    double start = now_ms(), until = start + 1500;
    note[0] = '\0';
    if (!send_echo(s, sequence)) return HOP_NONE;
    while (!job_cancelled() && now_ms() < until) {
        int ready = wait_for(s->fd, POLLIN | POLLERR, (int)fmin(until - now_ms(), 250) + 1);
        if (ready <= 0) continue;
        if (ready & POLLERR) {
            uint8_t packet[1500], control[512];
            struct iovec io = { packet, sizeof packet };
            struct msghdr m = { 0 };
            m.msg_iov = &io;
            m.msg_iovlen = 1;
            m.msg_control = control;
            m.msg_controllen = sizeof control;
            ssize_t n = recvmsg(s->fd, &m, MSG_ERRQUEUE);
            if (n < 8 || (packet[6] << 8 | packet[7]) != sequence) continue;  /* the error of an older probe */
            for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c != NULL; c = CMSG_NXTHDR(&m, c)) {
                bool v4 = c->cmsg_level == IPPROTO_IP && c->cmsg_type == IP_RECVERR;
                bool v6 = c->cmsg_level == IPPROTO_IPV6 && c->cmsg_type == IPV6_RECVERR;
                if (!v4 && !v6) continue;
                struct sock_extended_err *e = (struct sock_extended_err *)CMSG_DATA(c);
                const struct sockaddr *offender = SO_EE_OFFENDER(e);
                if (offender->sa_family == AF_INET || offender->sa_family == AF_INET6)
                    memcpy(from, offender, offender->sa_family == AF_INET ? sizeof(struct sockaddr_in) : sizeof(struct sockaddr_in6));
                *rtt = now_ms() - start;
                bool exceeded = (e->ee_origin == SO_EE_ORIGIN_ICMP && e->ee_type == ICMP_TIME_EXCEEDED) ||
                                (e->ee_origin == SO_EE_ORIGIN_ICMP6 && e->ee_type == ICMP6_TIME_EXCEEDED);
                if (exceeded) return HOP_ROUTER;
                if (e->ee_origin == SO_EE_ORIGIN_ICMP || e->ee_origin == SO_EE_ORIGIN_ICMP6) {
                    static const char *const codes[] = { "!N", "!H", "!P", "!P", "!F", "!S" };
                    snprintf(note, 8, "%s", v4 && e->ee_code < 6 ? codes[e->ee_code] : "!X");
                    return HOP_UNREACHABLE;
                }
            }
            continue;
        }
        if (ready & POLLIN) {
            int got = receive_echo(s, sequence, now_ms() + 1);
            if (got >= 0) {
                memcpy(from, &s->to, s->to_length);
                *rtt = now_ms() - start;
                return HOP_ARRIVED;
            }
        }
    }
    return HOP_NONE;
}

void run_trace(const char *host, bool names, const char *dns_server)
{
    icmp_socket s;
    if (!open_icmp(host, &s, true)) return;
    char address[64];
    address_text((struct sockaddr *)&s.to, address, sizeof address);
    out_line(OUT_TITLE, "traceroute to %s (%s), 30 hops max, 3 probes each", host, address);
    uint16_t sequence = 1;
    static dns_message ptr;
    bool arrived = false;
    for (int ttl = 1; ttl <= 30 && !arrived && !job_cancelled(); ttl++) {
        char line[512], last[64] = "";
        int used = snprintf(line, sizeof line, "%2d  ", ttl);
        int answers = 0;
        for (int probe = 0; probe < 3 && !job_cancelled(); probe++) {
            struct sockaddr_storage from = { 0 };
            double rtt = 0;
            char note[8];
            hop_kind kind = probe_hop(&s, sequence++, ttl, &from, &rtt, note);
            if (kind == HOP_NONE) {
                used += snprintf(line + used, sizeof line - (size_t)used, "* ");
                continue;
            }
            answers++;
            char hop[64];
            address_text((struct sockaddr *)&from, hop, sizeof hop);
            if (strcmp(hop, last) != 0) {
                /* A new router for this TTL (load balancing shows several): name it once. */
                char name[300] = "";
                if (names) {
                    char reverse[128], error[96];
                    double ms;
                    bool tcp;
                    if (dns_reverse_name(hop, reverse, sizeof reverse) &&
                        dns_query(dns_server, reverse, DNS_PTR, 700, &ptr, &ms, &tcp, error, sizeof error))
                        for (int i = 0; i < ptr.count; i++)
                            if (ptr.records[i].type == DNS_PTR) {
                                snprintf(name, sizeof name, " %s", ptr.records[i].data);
                                break;
                            }
                }
                used += snprintf(line + used, sizeof line - (size_t)used, "%s%s  ", hop, name);
                snprintf(last, sizeof last, "%s", hop);
            }
            used += snprintf(line + used, sizeof line - (size_t)used, "%.1f ms%s%s ", rtt, note[0] ? " " : "", note);
            if (kind == HOP_ARRIVED || kind == HOP_UNREACHABLE) arrived = true;
            if (used >= (int)sizeof line - 1) used = (int)sizeof line - 1;
        }
        out_line(answers == 0 ? OUT_DIM : arrived ? OUT_GOOD : OUT_TEXT, "%s", line);
    }
    close(s.fd);
    if (!arrived && !job_cancelled()) out_line(OUT_WARN, "Did not reach %s within 30 hops", address);
}

/* ---------------------------------------------------------------- TCP ports */

const char *service_name(int port)
{
    static const struct {
        int port;
        const char *name;
    } names[] = {
        { 21, "ftp" }, { 22, "ssh" }, { 23, "telnet" }, { 25, "smtp" }, { 53, "dns" }, { 80, "http" }, { 110, "pop3" },
        { 123, "ntp" }, { 143, "imap" }, { 179, "bgp" }, { 389, "ldap" }, { 443, "https" }, { 445, "smb" },
        { 465, "smtps" }, { 554, "rtsp" }, { 587, "submission" }, { 631, "ipp" }, { 853, "dns-over-tls" },
        { 993, "imaps" }, { 995, "pop3s" }, { 1433, "mssql" }, { 1883, "mqtt" }, { 2049, "nfs" }, { 3000, "dev-http" },
        { 3306, "mysql" }, { 3389, "rdp" }, { 5000, "upnp/dev" }, { 5222, "xmpp" }, { 5353, "mdns" }, { 5432, "postgres" },
        { 5900, "vnc" }, { 6379, "redis" }, { 8000, "http-alt" }, { 8080, "http-proxy" }, { 8443, "https-alt" },
        { 8883, "mqtts" }, { 9000, "php-fpm" }, { 9200, "elasticsearch" }, { 11211, "memcached" }, { 27017, "mongodb" },
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (names[i].port == port) return names[i].name;
    return "";
}

int parse_ports(const char *text, uint16_t *ports, int max)
{
    int count = 0;
    const char *p = text;
    while (*p != '\0') {
        while (*p == ' ' || *p == ',') p++;
        if (*p == '\0') break;
        char *stop;
        long first = strtol(p, &stop, 10), last = first;
        if (stop == p) return -1;
        p = stop;
        if (*p == '-') {
            last = strtol(p + 1, &stop, 10);
            if (stop == p + 1) return -1;
            p = stop;
        }
        if (first < 1 || last > 65535 || last < first) return -1;
        for (long port = first; port <= last && count < max; port++) ports[count++] = (uint16_t)port;
        while (*p == ' ') p++;
        if (*p != ',' && *p != '\0') return -1;
    }
    return count;
}

void run_ports(const char *host, const char *list)
{
    static uint16_t ports[1024];
    int count = parse_ports(list, ports, 1024);
    if (count <= 0) {
        out_line(OUT_BAD, "Ports: write them like 22,80,443 or 8000-8100 (1024 at most)");
        return;
    }
    struct sockaddr_storage to;
    socklen_t to_length;
    double dns_ms;
    if (!resolve(host, SOCK_STREAM, &to, &to_length, &dns_ms)) return;
    char address[64];
    address_text((struct sockaddr *)&to, address, sizeof address);
    out_line(OUT_TITLE, "TCP connect to %s (%s), %d ports; resolved in %.0f ms", host, address, count, dns_ms);
    /* Up to 64 connections in flight, each with 2 seconds to answer. */
    enum { BATCH = 64 };
    int open = 0, closed = 0, filtered = 0;
    for (int first = 0; first < count && !job_cancelled(); first += BATCH) {
        int n = count - first < BATCH ? count - first : BATCH;
        struct pollfd fds[BATCH];
        double started[BATCH];
        for (int i = 0; i < n; i++) {
            fds[i].fd = socket(to.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
            fds[i].events = POLLOUT;
            fds[i].revents = 0;
            if (to.ss_family == AF_INET) ((struct sockaddr_in *)&to)->sin_port = htons(ports[first + i]);
            else ((struct sockaddr_in6 *)&to)->sin6_port = htons(ports[first + i]);
            started[i] = now_ms();
            if (fds[i].fd >= 0 && connect(fds[i].fd, (struct sockaddr *)&to, to_length) != 0 && errno != EINPROGRESS) {
                if (errno == ECONNREFUSED) closed++;
                close(fds[i].fd);
                fds[i].fd = -1;
            }
        }
        double until = now_ms() + 2000;
        int pending = 0;
        for (int i = 0; i < n; i++) pending += fds[i].fd >= 0;
        while (pending > 0 && now_ms() < until && !job_cancelled()) {
            if (poll(fds, (nfds_t)n, 200) <= 0) continue;
            for (int i = 0; i < n; i++) {
                if (fds[i].fd < 0 || fds[i].revents == 0) continue;
                int error = 0;
                socklen_t length = sizeof error;
                getsockopt(fds[i].fd, SOL_SOCKET, SO_ERROR, &error, &length);
                int port = ports[first + i];
                if (error == 0) {
                    open++;
                    out_line(OUT_GOOD, "%5d/tcp  open      %-14s %.0f ms", port, service_name(port), now_ms() - started[i]);
                } else if (error == ECONNREFUSED) {
                    closed++;
                    if (count <= 16) out_line(OUT_DIM, "%5d/tcp  closed    %s", port, service_name(port));
                } else {
                    filtered++;
                    if (count <= 16) out_line(OUT_WARN, "%5d/tcp  %-9s %s", port, strerror(error), service_name(port));
                }
                close(fds[i].fd);
                fds[i].fd = -1;
                pending--;
            }
        }
        for (int i = 0; i < n; i++) {
            if (fds[i].fd < 0) continue;
            close(fds[i].fd);
            filtered++;  /* no answer: a firewall dropped the SYN */
            if (count <= 16) out_line(OUT_WARN, "%5d/tcp  filtered  %s", ports[first + i], service_name(ports[first + i]));
        }
    }
    out_line(OUT_TITLE, "%d open, %d closed, %d filtered or unreachable", open, closed, filtered);
}

/* ---------------------------------------------------------------- whois */

/* Sends the query to server:43 and keeps the answer (up to size - 1 bytes). */
static bool whois_ask(const char *server, const char *query, char *out, size_t size)
{
    struct sockaddr_storage to;
    socklen_t to_length;
    out[0] = '\0';
    if (!resolve(server, SOCK_STREAM, &to, &to_length, NULL)) return false;
    ((struct sockaddr_in *)&to)->sin_port = htons(43);  /* same offset in sockaddr_in6 */
    int fd = socket(to.ss_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    bool ok = (connect(fd, (struct sockaddr *)&to, to_length) == 0 || errno == EINPROGRESS) && (wait_for(fd, POLLOUT, 5000) & POLLOUT);
    if (ok) {
        char line[300];
        int n = snprintf(line, sizeof line, "%s\r\n", query);
        ok = send(fd, line, (size_t)n, MSG_NOSIGNAL) == n;
    }
    size_t used = 0;
    double until = now_ms() + 10000;
    while (ok && used + 1 < size && now_ms() < until && !job_cancelled()) {
        int ready = wait_for(fd, POLLIN, 250);
        if (ready <= 0) continue;
        ssize_t got = recv(fd, out + used, size - 1 - used, 0);
        if (got <= 0) break;
        used += (size_t)got;
    }
    out[used] = '\0';
    close(fd);
    if (!ok) out_line(OUT_BAD, "%s:43 did not answer", server);
    return ok && used > 0;
}

/* The next server to ask, from "refer:", "whois:" or "Registrar WHOIS Server:" lines. */
static bool whois_referral(const char *answer, char *server, size_t size)
{
    static const char *const keys[] = { "refer:", "whois:", "Registrar WHOIS Server:", "ReferralServer:" };
    for (const char *line = answer; line != NULL && *line != '\0';) {
        while (*line == ' ') line++;
        for (size_t k = 0; k < sizeof keys / sizeof keys[0]; k++) {
            size_t n = strlen(keys[k]);
            if (strncasecmp(line, keys[k], n) != 0) continue;
            const char *v = line + n;
            while (*v == ' ' || *v == '\t') v++;
            if (strncasecmp(v, "whois://", 8) == 0) v += 8;
            size_t length = strcspn(v, " \t\r\n:/");
            if (length > 0 && length < size) {
                memcpy(server, v, length);
                server[length] = '\0';
                return true;
            }
        }
        line = strchr(line, '\n');
        if (line != NULL) line++;
    }
    return false;
}

static void print_whois(const char *answer, bool full)
{
    int lines = 0;
    for (const char *line = answer; *line != '\0' && lines < 400;) {
        size_t n = strcspn(line, "\r\n");
        if (n > 0 && (full || (line[0] != '%' && line[0] != '#'))) {
            bool comment = line[0] == '%' || line[0] == '#' || line[0] == '>';
            const char *colon = memchr(line, ':', n);
            out_line(comment ? OUT_DIM : colon != NULL ? OUT_TEXT : OUT_ACCENT, "%.*s", (int)n, line);
            lines++;
        }
        line += n;
        while (*line == '\r' || *line == '\n') line++;
    }
    if (lines == 400) out_line(OUT_DIM, "(cut after 400 lines)");
}

void run_whois(const char *query)
{
    static char answer[65536];
    char server[256] = "whois.iana.org", previous[256] = "";
    for (int hop = 0; hop < 3 && !job_cancelled(); hop++) {
        out_line(OUT_TITLE, "whois -h %s %s", server, query);
        if (!whois_ask(server, query, answer, sizeof answer)) {
            if (!job_cancelled()) out_line(OUT_BAD, "No answer from %s", server);
            return;
        }
        char next[256];
        bool refer = whois_referral(answer, next, sizeof next) && strcasecmp(next, server) != 0 && strcasecmp(next, previous) != 0;
        /* Intermediate answers (IANA, the registry) only briefly; the last one in full. */
        print_whois(answer, !refer);
        if (!refer) return;
        snprintf(previous, sizeof previous, "%s", server);
        snprintf(server, sizeof server, "%s", next);
    }
}
