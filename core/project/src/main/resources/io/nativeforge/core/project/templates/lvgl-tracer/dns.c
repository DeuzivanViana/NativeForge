/*
 * DNS messages (RFC 1035, 3596, 6891, 8659, 9460): building a query and parsing whatever comes
 * back. Every read is checked against the message's length, and compressed names may only
 * point backwards, so a malformed or hostile answer ends in an error, never a crash or a loop.
 */
#include "tracer.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

static const struct {
    uint16_t type;
    const char *name;
} TYPES[] = {
    { DNS_A, "A" }, { DNS_NS, "NS" }, { DNS_CNAME, "CNAME" }, { DNS_SOA, "SOA" }, { DNS_PTR, "PTR" },
    { 13, "HINFO" }, { DNS_MX, "MX" }, { DNS_TXT, "TXT" }, { DNS_AAAA, "AAAA" }, { DNS_SRV, "SRV" },
    { 35, "NAPTR" }, { 39, "DNAME" }, { DNS_OPT, "OPT" }, { DNS_DS, "DS" }, { 46, "RRSIG" },
    { 47, "NSEC" }, { 48, "DNSKEY" }, { 50, "NSEC3" }, { 52, "TLSA" }, { 64, "SVCB" },
    { DNS_HTTPS, "HTTPS" }, { 99, "SPF" }, { DNS_ANY, "ANY" }, { DNS_CAA, "CAA" },
};

const char *dns_type_name(uint16_t type, char *buffer, size_t size)
{
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++)
        if (TYPES[i].type == type) return TYPES[i].name;
    snprintf(buffer, size, "TYPE%u", type);  /* RFC 3597 */
    return buffer;
}

int dns_type_from_name(const char *name)
{
    for (size_t i = 0; i < sizeof TYPES / sizeof TYPES[0]; i++)
        if (strcasecmp(TYPES[i].name, name) == 0) return TYPES[i].type;
    return -1;
}

const char *dns_rcode_name(int rcode)
{
    static const char *const names[] = { "NOERROR", "FORMERR", "SERVFAIL", "NXDOMAIN", "NOTIMP", "REFUSED",
                                         "YXDOMAIN", "YXRRSET", "NXRRSET", "NOTAUTH", "NOTZONE" };
    if (rcode >= 0 && rcode < (int)(sizeof names / sizeof names[0])) return names[rcode];
    return rcode == 16 ? "BADVERS" : "UNKNOWN";
}

/* ---------------------------------------------------------------- building */

size_t dns_build_query(uint8_t *out, size_t capacity, uint16_t id, const char *name, uint16_t type, bool edns)
{
    if (capacity < 12) return 0;
    memset(out, 0, 12);
    out[0] = (uint8_t)(id >> 8);
    out[1] = (uint8_t)id;
    out[2] = 0x01;  /* RD: recursion desired */
    out[5] = 1;     /* one question */
    if (edns) out[11] = 1;
    size_t at = 12;
    /* The name as labels; "." or "" is the root. */
    const char *p = name;
    while (*p != '\0') {
        const char *dot = strchr(p, '.');
        size_t length = dot != NULL ? (size_t)(dot - p) : strlen(p);
        if (length == 0) {
            if (dot != NULL && dot[1] == '\0') break;  /* a trailing dot */
            return 0;                                  /* "a..b" */
        }
        if (length > 63 || at + 1 + length + 1 > capacity || at - 12 + length + 2 > 255) return 0;
        out[at++] = (uint8_t)length;
        memcpy(out + at, p, length);
        at += length;
        if (dot == NULL) break;
        p = dot + 1;
    }
    if (at + 5 > capacity) return 0;
    out[at++] = 0;
    out[at++] = (uint8_t)(type >> 8);
    out[at++] = (uint8_t)type;
    out[at++] = 0;
    out[at++] = 1;  /* class IN */
    if (edns) {
        /* OPT: root name, type 41, class = UDP size 1232 (the DNS flag day advice), TTL 0. */
        static const uint8_t opt[] = { 0, 0, 41, 0x04, 0xd0, 0, 0, 0, 0, 0, 0 };
        if (at + sizeof opt > capacity) return 0;
        memcpy(out + at, opt, sizeof opt);
        at += sizeof opt;
    }
    return at;
}

/* ---------------------------------------------------------------- parsing */

typedef struct {
    const uint8_t *data;
    size_t length;
    size_t at;
    bool failed;
    char *error;
} reader;

static void fail(reader *r, const char *why)
{
    if (!r->failed) snprintf(r->error, 96, "%s at byte %zu", why, r->at);
    r->failed = true;
}

static bool need(reader *r, size_t bytes)
{
    if (r->failed) return false;
    if (r->at + bytes > r->length) {
        fail(r, "message cut short");
        return false;
    }
    return true;
}

static unsigned u8(reader *r) { return need(r, 1) ? r->data[r->at++] : 0; }
static unsigned u16(reader *r)
{
    if (!need(r, 2)) return 0;
    unsigned v = (unsigned)r->data[r->at] << 8 | r->data[r->at + 1];
    r->at += 2;
    return v;
}
static uint32_t u32(reader *r)
{
    uint32_t hi = u16(r);
    return hi << 16 | u16(r);
}

/* A domain name at r->at, written as "www.example.com." (escaping odd characters). */
static void read_name(reader *r, char *out, size_t size)
{
    size_t used = 0, at = r->at, end = 0;
    int jumps = 0;
    bool jumped = false;
    out[0] = '\0';
    for (;;) {
        if (at >= r->length) {
            r->at = at;
            fail(r, "name runs past the end");
            return;
        }
        unsigned length = r->data[at];
        if ((length & 0xc0) == 0xc0) {
            if (at + 1 >= r->length) {
                r->at = at;
                fail(r, "compression pointer cut short");
                return;
            }
            size_t target = (length & 0x3f) << 8 | r->data[at + 1];
            /* Only backwards, and not forever: a pointer loop is a malformed message. */
            if (target >= at || ++jumps > 32) {
                r->at = at;
                fail(r, "bad compression pointer");
                return;
            }
            if (!jumped) end = at + 2;
            jumped = true;
            at = target;
            continue;
        }
        if ((length & 0xc0) != 0) {
            r->at = at;
            fail(r, "unknown label type");
            return;
        }
        at++;
        if (length == 0) break;
        if (at + length > r->length) {
            r->at = at;
            fail(r, "label runs past the end");
            return;
        }
        for (unsigned i = 0; i < length; i++) {
            unsigned char c = r->data[at + i];
            char piece[5];
            if (c == '.' || c == '\\') snprintf(piece, sizeof piece, "\\%c", c);
            else if (c < 0x21 || c > 0x7e) snprintf(piece, sizeof piece, "\\%03u", c);
            else snprintf(piece, sizeof piece, "%c", c);
            size_t n = strlen(piece);
            if (used + n + 2 < size) {
                memcpy(out + used, piece, n);
                used += n;
            }
        }
        if (used + 2 < size) out[used++] = '.';
        at += length;
    }
    if (used == 0 && size > 1) out[used++] = '.';
    out[used] = '\0';
    r->at = jumped ? end : at;
}

static void hex(const uint8_t *data, size_t length, char *out, size_t size)
{
    size_t used = 0;
    for (size_t i = 0; i < length && used + 3 < size; i++) used += (size_t)snprintf(out + used, size - used, "%02x", data[i]);
    if (size > 0) out[used < size ? used : size - 1] = '\0';
}

/* Character strings (TXT, CAA value): quoted, with quotes, backslashes and bytes escaped. */
static size_t quoted(const uint8_t *data, size_t length, char *out, size_t size)
{
    size_t used = 0;
    if (used + 1 < size) out[used++] = '"';
    for (size_t i = 0; i < length && used + 6 < size; i++) {
        unsigned char c = data[i];
        if (c == '"' || c == '\\') used += (size_t)snprintf(out + used, size - used, "\\%c", c);
        else if (c < 0x20 || c > 0x7e) used += (size_t)snprintf(out + used, size - used, "\\%03u", c);
        else out[used++] = (char)c;
    }
    if (used + 1 < size) out[used++] = '"';
    out[used] = '\0';
    return used;
}

/* The record data from rdata_start to rdata_end, in zone file syntax. */
static void read_rdata(reader *r, uint16_t type, size_t rdata_end, char *out, size_t size)
{
    size_t start = r->at, length = rdata_end - start;
    char a[256], b[256];
    out[0] = '\0';
    switch (type) {
    case DNS_A:
        if (length != 4) break;
        inet_ntop(AF_INET, r->data + start, out, (socklen_t)size);
        r->at = rdata_end;
        return;
    case DNS_AAAA:
        if (length != 16) break;
        inet_ntop(AF_INET6, r->data + start, out, (socklen_t)size);
        r->at = rdata_end;
        return;
    case DNS_NS:
    case DNS_CNAME:
    case DNS_PTR:
    case 39:  /* DNAME */
        read_name(r, out, size);
        break;
    case DNS_MX: {
        unsigned preference = u16(r);
        read_name(r, a, sizeof a);
        snprintf(out, size, "%u %s", preference, a);
        break;
    }
    case DNS_SOA: {
        read_name(r, a, sizeof a);
        read_name(r, b, sizeof b);
        uint32_t serial = u32(r), refresh = u32(r), retry = u32(r), expire = u32(r), minimum = u32(r);
        snprintf(out, size, "%s %s %u %u %u %u %u", a, b, serial, refresh, retry, expire, minimum);
        break;
    }
    case DNS_SRV: {
        unsigned priority = u16(r), weight = u16(r), port = u16(r);
        read_name(r, a, sizeof a);
        snprintf(out, size, "%u %u %u %s", priority, weight, port, a);
        break;
    }
    case DNS_TXT:
    case 99: {  /* SPF */
        size_t used = 0;
        while (r->at < rdata_end && !r->failed) {
            unsigned n = u8(r);
            if (!need(r, n) || r->at + n > rdata_end) {
                fail(r, "TXT string runs past its record");
                return;
            }
            if (used > 0 && used + 1 < size) out[used++] = ' ';
            used += quoted(r->data + r->at, n, out + used, size - used);
            r->at += n;
        }
        break;
    }
    case DNS_CAA: {
        unsigned flags = u8(r), tag_length = u8(r);
        if (!need(r, tag_length) || r->at + tag_length > rdata_end) break;
        char tag[256];
        memcpy(tag, r->data + r->at, tag_length);
        tag[tag_length] = '\0';
        r->at += tag_length;
        int used = snprintf(out, size, "%u %s ", flags, tag);
        if (used > 0 && (size_t)used < size) quoted(r->data + r->at, rdata_end - r->at, out + used, size - (size_t)used);
        r->at = rdata_end;
        break;
    }
    case DNS_DS: {
        if (length < 4) break;
        unsigned tag = u16(r), algorithm = u8(r), digest_type = u8(r);
        hex(r->data + r->at, rdata_end - r->at, a, sizeof a);
        snprintf(out, size, "%u %u %u %s", tag, algorithm, digest_type, a);
        r->at = rdata_end;
        break;
    }
    default:
        break;
    }
    if (r->failed) return;
    if (out[0] == '\0' || r->at != rdata_end) {
        /* Unknown or odd: the generic form of RFC 3597. */
        char data[400];
        hex(r->data + start, length, data, sizeof data);
        snprintf(out, size, "\\# %zu %s%s", length, data, length * 2 + 1 > sizeof data ? "..." : "");
        r->at = rdata_end;
    }
}

bool dns_parse(const uint8_t *message, size_t length, dns_message *out)
{
    memset(out, 0, sizeof *out);
    reader r = { message, length, 0, false, out->error };
    if (length < 12) {
        snprintf(out->error, sizeof out->error, "only %zu bytes: a header needs 12", length);
        return false;
    }
    out->id = (uint16_t)u16(&r);
    out->flags = (uint16_t)u16(&r);
    out->rcode = out->flags & 0x0f;
    out->truncated = (out->flags & 0x0200) != 0;
    out->questions = (int)u16(&r);
    out->answers = (int)u16(&r);
    out->authorities = (int)u16(&r);
    out->additionals = (int)u16(&r);
    for (int i = 0; i < out->questions && !r.failed; i++) {
        char name[256];
        read_name(&r, name, sizeof name);
        u16(&r);
        u16(&r);
    }
    int total = out->answers + out->authorities + out->additionals;
    for (int i = 0; i < total && !r.failed; i++) {
        dns_record record;
        memset(&record, 0, sizeof record);
        record.section = i < out->answers ? DNS_ANSWER : i < out->answers + out->authorities ? DNS_AUTHORITY : DNS_ADDITIONAL;
        read_name(&r, record.name, sizeof record.name);
        record.type = (uint16_t)u16(&r);
        record.cls = (uint16_t)u16(&r);
        record.ttl = u32(&r);
        size_t rdlength = u16(&r);
        if (!need(&r, rdlength)) break;
        size_t end = r.at + rdlength;
        if (record.type == DNS_OPT) {
            /* EDNS: the class is the sender's UDP size, the TTL carries the upper rcode bits. */
            out->has_edns = true;
            out->edns_size = record.cls;
            out->rcode |= (int)((record.ttl >> 24) & 0xff) << 4;
            r.at = end;
            continue;
        }
        read_rdata(&r, record.type, end, record.data, sizeof record.data);
        if (r.failed) break;
        r.at = end;
        if (out->count < DNS_MAX_RECORDS) out->records[out->count++] = record;
    }
    if (r.failed) {
        /* A truncated UDP answer may stop mid-record: keep what was read, say so. */
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------- reverse names */

bool dns_reverse_name(const char *address, char *out, size_t size)
{
    uint8_t bytes[16];
    if (inet_pton(AF_INET, address, bytes) == 1) {
        snprintf(out, size, "%u.%u.%u.%u.in-addr.arpa", bytes[3], bytes[2], bytes[1], bytes[0]);
        return true;
    }
    if (inet_pton(AF_INET6, address, bytes) == 1) {
        static const char digits[] = "0123456789abcdef";
        size_t used = 0;
        for (int i = 15; i >= 0 && used + 4 < size; i--) {
            out[used++] = digits[bytes[i] & 0x0f];
            out[used++] = '.';
            out[used++] = digits[bytes[i] >> 4];
            out[used++] = '.';
        }
        snprintf(out + used, size - used, "ip6.arpa");
        return true;
    }
    return false;
}
