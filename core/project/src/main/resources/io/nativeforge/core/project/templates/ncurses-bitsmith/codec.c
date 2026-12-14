/*
 * Text encodings (RFC 4648 Base64/Base32, hex, URL percent-encoding), one-time passwords
 * (RFC 4226 HOTP, RFC 6238 TOTP) and a small JSON indenter for JWT payloads.
 */
#include "bitsmith.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- byte strings */

void bytes_free(bytes *b)
{
    free(b->data);
    b->data = NULL;
    b->size = b->capacity = 0;
}

void bytes_clear(bytes *b)
{
    b->size = 0;
    if (b->data != NULL) b->data[0] = '\0';
}

static void bytes_reserve(bytes *b, size_t extra)
{
    if (b->size + extra + 1 <= b->capacity) return;
    size_t capacity = b->capacity ? b->capacity : 64;
    while (capacity < b->size + extra + 1) capacity *= 2;
    char *grown = realloc(b->data, capacity);
    if (grown == NULL) abort();  /* out of memory: nothing sensible left to do */
    b->data = grown;
    b->capacity = capacity;
}

void bytes_append(bytes *b, const void *data, size_t size)
{
    bytes_reserve(b, size);
    if (size > 0) memcpy(b->data + b->size, data, size);
    b->size += size;
    b->data[b->size] = '\0';
}

void bytes_appendf(bytes *b, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int needed = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (needed <= 0) return;
    bytes_reserve(b, (size_t)needed);
    va_start(args, format);
    vsnprintf(b->data + b->size, (size_t)needed + 1, format, args);
    va_end(args);
    b->size += (size_t)needed;
}

static void bytes_push(bytes *b, char c) { bytes_append(b, &c, 1); }

/* ---------------------------------------------------------------- hex */

void hex_encode(bytes *out, const uint8_t *data, size_t size, bool upper)
{
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    bytes_reserve(out, size * 2);
    for (size_t i = 0; i < size; i++) {
        bytes_push(out, digits[data[i] >> 4]);
        bytes_push(out, digits[data[i] & 15]);
    }
}

static int hex_value(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool hex_decode(bytes *out, const char *text)
{
    bytes_clear(out);
    if (text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text += 2;
    int high = -1;
    for (const char *p = text; *p; p++) {
        if (*p == ' ' || *p == ':' || *p == '-' || *p == '\t' || *p == '\n') {
            if (high >= 0) return false;  /* a separator in the middle of a byte */
            continue;
        }
        int v = hex_value((unsigned char)*p);
        if (v < 0) return false;
        if (high < 0) {
            high = v;
        } else {
            bytes_push(out, (char)(high << 4 | v));
            high = -1;
        }
    }
    return high < 0;
}

/* ---------------------------------------------------------------- Base64 */

void base64_encode(bytes *out, const uint8_t *data, size_t size, bool url)
{
    const char *alphabet = url ? "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
                               : "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (size_t i = 0; i < size; i += 3) {
        uint32_t v = (uint32_t)data[i] << 16;
        if (i + 1 < size) v |= (uint32_t)data[i + 1] << 8;
        if (i + 2 < size) v |= data[i + 2];
        bytes_push(out, alphabet[v >> 18 & 63]);
        bytes_push(out, alphabet[v >> 12 & 63]);
        if (i + 1 < size) bytes_push(out, alphabet[v >> 6 & 63]);
        else if (!url) bytes_push(out, '=');
        if (i + 2 < size) bytes_push(out, alphabet[v & 63]);
        else if (!url) bytes_push(out, '=');
    }
}

static int base64_value(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

bool base64_decode(bytes *out, const char *text)
{
    bytes_clear(out);
    uint32_t bits = 0;
    int count = 0, padding = 0, digits = 0;
    for (const char *p = text; *p; p++) {
        if (isspace((unsigned char)*p)) continue;
        if (*p == '=') {
            padding++;
            continue;
        }
        if (padding > 0) return false;  /* data after padding */
        int v = base64_value((unsigned char)*p);
        if (v < 0) return false;
        bits = bits << 6 | (uint32_t)v;
        count += 6;
        digits++;
        if (count >= 8) {
            count -= 8;
            bytes_push(out, (char)(bits >> count & 0xff));
        }
    }
    if (digits % 4 == 1 || padding > 2) return false;  /* a single leftover digit holds no byte */
    return digits > 0 || padding == 0;
}

/* ---------------------------------------------------------------- Base32 */

void base32_encode(bytes *out, const uint8_t *data, size_t size)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    uint64_t bits = 0;
    int count = 0;
    size_t written = 0;
    for (size_t i = 0; i < size; i++) {
        bits = bits << 8 | data[i];
        count += 8;
        while (count >= 5) {
            count -= 5;
            bytes_push(out, alphabet[bits >> count & 31]);
            written++;
        }
    }
    if (count > 0) {
        bytes_push(out, alphabet[bits << (5 - count) & 31]);
        written++;
    }
    while (written % 8 != 0) {
        bytes_push(out, '=');
        written++;
    }
}

bool base32_decode(bytes *out, const char *text)
{
    bytes_clear(out);
    uint64_t bits = 0;
    int count = 0;
    bool padded = false;
    for (const char *p = text; *p; p++) {
        int c = toupper((unsigned char)*p);
        if (c == ' ' || c == '-' || c == '\t' || c == '\n') continue;
        if (c == '=') {
            padded = true;
            continue;
        }
        if (padded) return false;
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= '2' && c <= '7') v = c - '2' + 26;
        else return false;
        bits = bits << 5 | (uint64_t)v;
        count += 5;
        if (count >= 8) {
            count -= 8;
            bytes_push(out, (char)(bits >> count & 0xff));
        }
    }
    return true;
}

/* ---------------------------------------------------------------- URL */

void url_encode(bytes *out, const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size; i++) {
        uint8_t c = data[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') bytes_push(out, (char)c);
        else bytes_appendf(out, "%%%02X", c);
    }
}

bool url_decode(bytes *out, const char *text)
{
    bytes_clear(out);
    for (const char *p = text; *p; p++) {
        if (*p == '%') {
            int high = hex_value((unsigned char)p[1]);
            int low = high >= 0 ? hex_value((unsigned char)p[2]) : -1;
            if (low < 0) return false;
            bytes_push(out, (char)(high << 4 | low));
            p += 2;
        } else {
            bytes_push(out, *p == '+' ? ' ' : *p);  /* '+' is a space in form data */
        }
    }
    return true;
}

/* ---------------------------------------------------------------- UTF-8 */

bool is_printable_utf8(const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size;) {
        uint8_t c = data[i];
        size_t extra;
        uint32_t cp;
        if (c < 0x80) {
            if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r') || c == 0x7f) return false;
            i++;
            continue;
        } else if ((c & 0xe0) == 0xc0) { extra = 1; cp = c & 0x1f; }
        else if ((c & 0xf0) == 0xe0) { extra = 2; cp = c & 0x0f; }
        else if ((c & 0xf8) == 0xf0) { extra = 3; cp = c & 0x07; }
        else return false;
        for (size_t k = 1; k <= extra; k++) {
            if (i + k >= size || (data[i + k] & 0xc0) != 0x80) return false;
            cp = cp << 6 | (data[i + k] & 0x3f);
        }
        /* overlong forms, surrogates and values past U+10FFFF are not valid UTF-8 */
        static const uint32_t smallest[4] = { 0, 0x80, 0x800, 0x10000 };
        if (cp < smallest[extra] || (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return false;
        i += extra + 1;
    }
    return true;
}

size_t utf8_length(const char *text)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) n += (*p & 0xc0) != 0x80;
    return n;
}

/* ---------------------------------------------------------------- HOTP / TOTP */

uint32_t hotp(hash_alg alg, const uint8_t *secret, size_t size, uint64_t counter, int digits)
{
    uint8_t message[8];
    for (int i = 7; i >= 0; i--) {
        message[i] = (uint8_t)counter;
        counter >>= 8;
    }
    uint8_t mac[HASH_MAX_DIGEST];
    hmac(alg, secret, size, message, sizeof message, mac);
    size_t length = hash_digest_size(alg);
    /* Dynamic truncation: the last nibble picks where 31 bits are taken from. */
    int offset = mac[length - 1] & 0x0f;
    uint32_t code = (uint32_t)(mac[offset] & 0x7f) << 24 | (uint32_t)mac[offset + 1] << 16 |
                    (uint32_t)mac[offset + 2] << 8 | mac[offset + 3];
    uint32_t modulo = 1;
    for (int i = 0; i < digits; i++) modulo *= 10;
    return code % modulo;
}

/* ---------------------------------------------------------------- JSON */

typedef struct {
    const char *p, *end;
    bytes *out;
    int depth;
} json_writer;

static void json_skip(json_writer *w)
{
    while (w->p < w->end && (*w->p == ' ' || *w->p == '\t' || *w->p == '\n' || *w->p == '\r')) w->p++;
}

static void json_newline(json_writer *w)
{
    bytes_push(w->out, '\n');
    for (int i = 0; i < w->depth; i++) bytes_append(w->out, "  ", 2);
}

static bool json_value(json_writer *w);

static bool json_string(json_writer *w)
{
    const char *start = w->p++;
    while (w->p < w->end && *w->p != '"') {
        if (*w->p == '\\') w->p++;
        if ((unsigned char)*w->p < 0x20) return false;
        w->p++;
    }
    if (w->p >= w->end) return false;
    w->p++;
    bytes_append(w->out, start, (size_t)(w->p - start));
    return true;
}

static bool json_container(json_writer *w, char open, char close)
{
    bytes_push(w->out, open);
    w->p++;
    json_skip(w);
    if (w->p < w->end && *w->p == close) {
        w->p++;
        bytes_push(w->out, close);
        return true;
    }
    w->depth++;
    for (;;) {
        json_newline(w);
        json_skip(w);
        if (open == '{') {
            if (w->p >= w->end || *w->p != '"' || !json_string(w)) return false;
            json_skip(w);
            if (w->p >= w->end || *w->p != ':') return false;
            w->p++;
            bytes_append(w->out, ": ", 2);
            json_skip(w);
        }
        if (!json_value(w)) return false;
        json_skip(w);
        if (w->p >= w->end) return false;
        if (*w->p == ',') {
            w->p++;
            bytes_push(w->out, ',');
            continue;
        }
        if (*w->p != close) return false;
        w->p++;
        w->depth--;
        json_newline(w);
        bytes_push(w->out, close);
        return true;
    }
}

static bool json_value(json_writer *w)
{
    json_skip(w);
    if (w->p >= w->end || w->depth > 64) return false;
    char c = *w->p;
    if (c == '{') return json_container(w, '{', '}');
    if (c == '[') return json_container(w, '[', ']');
    if (c == '"') return json_string(w);
    const char *start = w->p;
    while (w->p < w->end && (isalnum((unsigned char)*w->p) || *w->p == '-' || *w->p == '+' || *w->p == '.')) w->p++;
    if (w->p == start) return false;
    bytes_append(w->out, start, (size_t)(w->p - start));
    return true;
}

bool json_pretty(bytes *out, const char *json, size_t size)
{
    bytes_clear(out);
    json_writer w = { json, json + size, out, 0 };
    bool ok = json_value(&w);
    json_skip(&w);
    if (ok && w.p == w.end) return true;
    bytes_clear(out);
    bytes_append(out, json, size);
    return false;
}
