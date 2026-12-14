/*
 * Tracer: network diagnostics for people who read packets. A dig-style DNS client, ping and
 * traceroute over unprivileged ICMP sockets, a TCP port check, the TLS certificate chain,
 * HTTP headers with the redirect chain, and whois.
 *
 * dns.c    DNS messages: building queries, parsing answers (compression, every common type)
 * probe.c  the network tools: DNS over UDP/TCP, ping, traceroute, ports, whois (POSIX sockets)
 * java.c   TLS and HTTP through Android's Java stack (JNI), which knows the trusted CAs
 * ui.c     the LVGL screen: target, tools, options, the output log and the ping chart
 * main.c   the job thread, the output queue between it and the UI, settings, main()
 */
#ifndef TRACER_H
#define TRACER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ------------------------------------------------------------------ dns.c */

enum {
    DNS_A = 1, DNS_NS = 2, DNS_CNAME = 5, DNS_SOA = 6, DNS_PTR = 12, DNS_MX = 15, DNS_TXT = 16,
    DNS_AAAA = 28, DNS_SRV = 33, DNS_OPT = 41, DNS_DS = 43, DNS_HTTPS = 65, DNS_ANY = 255, DNS_CAA = 257,
};

typedef enum { DNS_ANSWER, DNS_AUTHORITY, DNS_ADDITIONAL } dns_section;

typedef struct {
    dns_section section;
    char name[256];
    uint16_t type, cls;
    uint32_t ttl;
    char data[640];             /* the record's data in zone file syntax */
} dns_record;

#define DNS_MAX_RECORDS 48

typedef struct {
    uint16_t id, flags;
    int rcode;                  /* with the EDNS extended bits */
    int questions, answers, authorities, additionals;
    bool truncated, has_edns;
    uint16_t edns_size;
    int count;                  /* records kept, at most DNS_MAX_RECORDS */
    dns_record records[DNS_MAX_RECORDS];
    char error[96];
} dns_message;

/* A query with recursion desired and, if edns, an OPT record asking for 1232-byte answers.
 * Returns its length, or 0 if the name is not a valid domain name or does not fit. */
size_t dns_build_query(uint8_t *out, size_t capacity, uint16_t id, const char *name, uint16_t type, bool edns);
/* Parses a whole message. False, with out->error set, when it is malformed or cut short. */
bool dns_parse(const uint8_t *message, size_t length, dns_message *out);
const char *dns_type_name(uint16_t type, char *buffer, size_t size);  /* "MX", or "TYPE64" */
int dns_type_from_name(const char *name);                               /* -1 if unknown */
const char *dns_rcode_name(int rcode);
/* "1.2.3.4" -> "4.3.2.1.in-addr.arpa", IPv6 -> nibbles in ip6.arpa. False if not an address. */
bool dns_reverse_name(const char *address, char *out, size_t size);

/* ------------------------------------------------------------------ main.c: output and jobs */

typedef enum { OUT_TEXT, OUT_TITLE, OUT_DIM, OUT_GOOD, OUT_WARN, OUT_BAD, OUT_ACCENT } out_style;

/* Thread-safe: the job thread queues lines, the UI shows them on its next timer tick. */
void out_line(out_style style, const char *format, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
void out_rtt(double ms);        /* a point on the ping chart; negative for a lost reply */
bool job_cancelled(void);

typedef enum { TOOL_DNS, TOOL_PING, TOOL_TRACE, TOOL_PORTS, TOOL_TLS, TOOL_HTTP, TOOL_WHOIS, TOOL_COUNT } tool_id;

typedef struct {
    tool_id tool;
    char target[512];
    int dns_type;               /* DNS_A... */
    int dns_server;             /* index into DNS_SERVERS */
    int ping_count;             /* 0: until stopped */
    bool trace_names;
    char ports[256];
} job_request;

extern const char *const DNS_SERVERS[];  /* "1.1.1.1", ..., NULL */
extern const char *const DNS_SERVER_NAMES[];

bool job_start(const job_request *request);
void job_cancel(void);
bool job_running(void);

/* ------------------------------------------------------------------ probe.c */

typedef struct {
    char host[256];
    int port;                   /* 0 when the text gave none */
    char url[512];              /* the text as a URL, https:// added when it had no scheme */
} target;

/* Accepts "host", "host:port", "[v6]:port", "user@host" or a URL. */
bool parse_target(const char *text, target *out);
/* One DNS query to server:53 over UDP, retried over TCP when the answer is truncated. */
bool dns_query(const char *server, const char *name, int type, int timeout_ms, dns_message *out, double *ms, bool *tcp,
               char *error, size_t error_size);

void run_dns(const char *name, int type, const char *server);
void run_ping(const char *host, int count);
void run_trace(const char *host, bool names, const char *dns_server);
void run_ports(const char *host, const char *ports);
void run_whois(const char *query);
/* Parses "22,80,443,8000-8010" into ports (at most max); returns the count, or -1 if malformed. */
int parse_ports(const char *text, uint16_t *ports, int max);
const char *service_name(int port);

/* ------------------------------------------------------------------ java.c */

void run_tls(const char *host, int port);
void run_http(const char *url);

/* ------------------------------------------------------------------ ui.c */

void ui_build(const char *data_dir);
void ui_job_finished(void);
/* Called by main.c's timer with the queued output. */
void ui_append(out_style style, const char *text);
void ui_add_rtt(double ms);
void ui_flush(void);           /* after a batch: keeps the log scrolled to the end */

#endif
