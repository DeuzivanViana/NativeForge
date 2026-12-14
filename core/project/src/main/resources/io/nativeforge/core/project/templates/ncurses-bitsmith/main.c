/*
 * Bitsmith: hashes, encodings, JWTs, one-time codes, passwords, dates and numbers in the
 * terminal. Every result is a row: tap it to copy it, or tap the tabs at the top.
 *
 * Keys: TAB next field, ESC next tab (Alt+1..8 or F1..F8 for a tab), arrows move the cursor,
 * up/down and PGUP/PGDN scroll, Enter runs the tab's action, Ctrl-R shows a hidden secret,
 * Ctrl-U clears the field, Ctrl-L redraws the screen, Ctrl-C quits. The algorithms are in crypto.c, codec.c and tools.c.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#define NCURSES_WIDECHAR 1  /* get_wch(): keys as Unicode characters */
#include <ncurses.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bitsmith.h"
#include "ui.h"

enum { TAB_HASH, TAB_CODEC, TAB_JWT, TAB_TOTP, TAB_GEN, TAB_TIME, TAB_BASE, TAB_TEST, TAB_COUNT };
static const char *const TAB_NAMES[TAB_COUNT] = { "HASH", "CODEC", "JWT", "TOTP", "GEN", "TIME", "BASE", "TEST" };

enum {
    ACT_NONE, ACT_HEX_INPUT, ACT_HASH_FILE, ACT_CANCEL_FILE, ACT_TOTP_ALG, ACT_TOTP_DIGITS, ACT_TOTP_PERIOD,
    ACT_REVEAL, ACT_CLASS_LOWER, ACT_CLASS_UPPER, ACT_CLASS_DIGITS, ACT_CLASS_SYMBOLS, ACT_CLASS_LOOKALIKES,
    ACT_REGENERATE, ACT_BENCHMARK,
};

typedef struct {
    field fields[2];
    int field_count;
    int active;
    int scroll;
} tab_state;

static tab_state tabs[TAB_COUNT];
static int current;
static rows list;

static bool hex_input;
static int totp_alg = 0, totp_digits = 6, totp_period = 30;
static const hash_alg TOTP_ALGS[3] = { HASH_SHA1, HASH_SHA256, HASH_SHA512 };

static int gen_classes = CHARSET_LOWER | CHARSET_UPPER | CHARSET_DIGITS | CHARSET_SYMBOLS | CHARSET_NO_LOOKALIKES;
static bool gen_dirty = true;
#define GEN_COUNT 5
static char gen_passwords[GEN_COUNT][257];
static double gen_bits;
static char gen_uuid4[37], gen_uuid7[37], gen_hex128[33], gen_hex256[65], gen_b64[48], gen_pin[8];

static self_test_result tests[64];
static int test_count;
static double bench_mbps[HASH_COUNT + 1];
static bool bench_done;

static char toast[160];
static uint64_t toast_until;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void show_toast(const char *text)
{
    snprintf(toast, sizeof toast, "%s", text);
    toast_until = now_ms() + 2200;
}

/* ---------------------------------------------------------------- file hashing (worker thread) */

enum { JOB_IDLE, JOB_RUNNING, JOB_DONE, JOB_FAILED };

static struct {
    pthread_t thread;
    bool started;
    char path[4096];
    atomic_int state;
    atomic_bool cancel;
    atomic_llong done;
    long long total;
    char error[160];
    uint8_t md5[16], sha1[20], sha256[32], sha512[64];
    uint32_t crc;
    double seconds;
} job;

static void *hash_file_thread(void *unused)
{
    (void)unused;
    FILE *file = fopen(job.path, "rb");
    if (file == NULL) {
        snprintf(job.error, sizeof job.error, "cannot open: %s", strerror(errno));
        atomic_store(&job.state, JOB_FAILED);
        return NULL;
    }
    fseeko(file, 0, SEEK_END);
    job.total = ftello(file);
    fseeko(file, 0, SEEK_SET);
    hash_ctx md5, sha1, sha256, sha512;
    hash_init(&md5, HASH_MD5);
    hash_init(&sha1, HASH_SHA1);
    hash_init(&sha256, HASH_SHA256);
    hash_init(&sha512, HASH_SHA512);
    uint32_t crc = 0;
    static uint8_t chunk[1 << 20];
    uint64_t start = now_ms();
    size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, file)) > 0) {
        if (atomic_load(&job.cancel)) break;
        /* One pass over the file feeds every algorithm: reading is the slow part on a phone. */
        hash_update(&md5, chunk, got);
        hash_update(&sha1, chunk, got);
        hash_update(&sha256, chunk, got);
        hash_update(&sha512, chunk, got);
        crc = crc32_update(crc, chunk, got);
        atomic_fetch_add(&job.done, (long long)got);
    }
    bool failed = ferror(file);
    fclose(file);
    if (atomic_load(&job.cancel) || failed) {
        snprintf(job.error, sizeof job.error, failed ? "read error" : "cancelled");
        atomic_store(&job.state, JOB_FAILED);
        return NULL;
    }
    hash_final(&md5, job.md5);
    hash_final(&sha1, job.sha1);
    hash_final(&sha256, job.sha256);
    hash_final(&sha512, job.sha512);
    job.crc = crc;
    job.seconds = (double)(now_ms() - start) / 1000.0;
    atomic_store(&job.state, JOB_DONE);
    return NULL;
}

static void stop_file_job(void)
{
    if (!job.started) return;
    atomic_store(&job.cancel, true);
    pthread_join(job.thread, NULL);
    job.started = false;
}

static void start_file_job(const char *path)
{
    stop_file_job();
    snprintf(job.path, sizeof job.path, "%s", path);
    atomic_store(&job.cancel, false);
    atomic_store(&job.done, 0);
    job.total = 0;
    job.error[0] = '\0';
    atomic_store(&job.state, JOB_RUNNING);
    job.started = pthread_create(&job.thread, NULL, hash_file_thread, NULL) == 0;
    if (!job.started) {
        snprintf(job.error, sizeof job.error, "could not start a thread");
        atomic_store(&job.state, JOB_FAILED);
    }
}

/* ---------------------------------------------------------------- helpers */

static tab_state *tab(void) { return &tabs[current]; }

static void add_hex(const char *label, const uint8_t *data, size_t size, int style)
{
    bytes hex = { 0 };
    hex_encode(&hex, data, size, false);
    rows_add(&list, style, label, "%s", hex.data ? hex.data : "");
    bytes_free(&hex);
}

/* Shows decoded bytes as text when they are text, otherwise as hex. */
static void add_decoded(const char *label, const bytes *b)
{
    if (b->size == 0) {
        rows_add(&list, STYLE_DIM, label, "(empty)");
    } else if (is_printable_utf8((const uint8_t *)b->data, b->size)) {
        rows_add(&list, STYLE_VALUE, label, "%s", b->data);
    } else {
        bytes hex = { 0 };
        hex_encode(&hex, (const uint8_t *)b->data, b->size, false);
        rows_add(&list, STYLE_VALUE, label, "%zu bytes, hex: %s", b->size, hex.data);
        bytes_free(&hex);
    }
}

/* The field's bytes: its text, or the bytes its hex spells when "data is hex" is on. */
static bool field_bytes(const field *f, bytes *out, bool as_hex)
{
    bytes_clear(out);
    if (as_hex) return hex_decode(out, f->text);
    bytes_append(out, f->text, (size_t)f->length);
    return true;
}

static void format_size(char *out, size_t size, double value)
{
    const char *units[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    int u = 0;
    while (value >= 1024 && u < 4) {
        value /= 1024;
        u++;
    }
    snprintf(out, size, u == 0 ? "%.0f %s" : "%.1f %s", value, units[u]);
}

static void relative_time(char *out, size_t size, int64_t seconds_from_now)
{
    int64_t s = seconds_from_now < 0 ? -seconds_from_now : seconds_from_now;
    const char *unit;
    int64_t value;
    if (s < 60) { value = s; unit = "s"; }
    else if (s < 3600) { value = s / 60; unit = "min"; }
    else if (s < 86400 * 2) { value = s / 3600; unit = "h"; }
    else if (s < 86400 * 365LL) { value = s / 86400; unit = "days"; }
    else { value = s / (86400 * 365LL); unit = "years"; }
    if (s < 1) snprintf(out, size, "now");
    else if (seconds_from_now < 0) snprintf(out, size, "%" PRId64 " %s ago", value, unit);
    else snprintf(out, size, "in %" PRId64 " %s", value, unit);
}

/* ---------------------------------------------------------------- HASH */

static void build_hash(void)
{
    field *data = &tab()->fields[0], *key = &tab()->fields[1];
    rows_action(&list, hex_input ? STYLE_ON : STYLE_OFF, ACT_HEX_INPUT, "data is hex", "(for binary input)");
    if (data->text[0] == '@') {
        const char *path = data->text + 1;
        int state = atomic_load(&job.state);
        bool ours = strcmp(job.path, path) == 0 && state != JOB_IDLE;
        rows_add(&list, STYLE_DIM, "file", "%s", path);
        if (!ours) {
            rows_action(&list, STYLE_ACTION, ACT_HASH_FILE, "hash this file", "(or press Enter)");
            return;
        }
        if (state == JOB_RUNNING) {
            char done[32], total[32];
            long long n = atomic_load(&job.done);
            format_size(done, sizeof done, (double)n);
            format_size(total, sizeof total, (double)job.total);
            int percent = job.total > 0 ? (int)(n * 100 / job.total) : 0;
            char bar[64] = "";
            for (int i = 0; i < 20; i++) strcat(bar, i < percent / 5 ? "\xe2\x96\x88" : "\xe2\x96\x91");
            rows_add(&list, STYLE_ACCENT, "reading", "%s %d%%  %s of %s", bar, percent, done, total);
            rows_action(&list, STYLE_ACTION, ACT_CANCEL_FILE, "cancel", "%s", "");
            return;
        }
        if (state == JOB_FAILED) {
            rows_add(&list, STYLE_BAD, "error", "%s", job.error);
            rows_action(&list, STYLE_ACTION, ACT_HASH_FILE, "try again", "%s", "");
            return;
        }
        char total[32];
        format_size(total, sizeof total, (double)job.total);
        rows_add(&list, STYLE_DIM, "size", "%s (%lld bytes), %.1f MB/s", total, job.total,
                 job.seconds > 0 ? job.total / job.seconds / 1e6 : 0.0);
        add_hex("MD5", job.md5, 16, STYLE_VALUE);
        add_hex("SHA-1", job.sha1, 20, STYLE_VALUE);
        add_hex("SHA-256", job.sha256, 32, STYLE_ACCENT);
        add_hex("SHA-512", job.sha512, 64, STYLE_VALUE);
        rows_add(&list, STYLE_VALUE, "CRC-32", "%08x", job.crc);
        rows_action(&list, STYLE_ACTION, ACT_HASH_FILE, "hash again", "%s", "");
        return;
    }

    bytes in = { 0 };
    if (!field_bytes(data, &in, hex_input)) {
        rows_add(&list, STYLE_BAD, "data", "not valid hex: use pairs of 0-9 a-f, spaces allowed");
        bytes_free(&in);
        return;
    }
    if (data->length == 0) {
        rows_add(&list, STYLE_DIM, "tip", "Type or paste text. Start with @ to hash a file: @/sdcard/Download/image.iso");
    }
    rows_add(&list, STYLE_DIM, "input", "%zu bytes%s", in.size, hex_input ? "" : " of UTF-8");
    uint8_t digest[HASH_MAX_DIGEST];
    for (int alg = 0; alg < HASH_COUNT; alg++) {
        hash_buffer(alg, in.data, in.size, digest);
        add_hex(hash_name(alg), digest, hash_digest_size(alg), alg == HASH_SHA256 ? STYLE_ACCENT : STYLE_VALUE);
    }
    rows_add(&list, STYLE_VALUE, "CRC-32", "%08x", crc32_update(0, in.data, in.size));
    rows_add(&list, STYLE_VALUE, "Adler-32", "%08x", adler32_update(1, in.data, in.size));
    /* Subresource Integrity, as in <script integrity="sha384-...">. */
    hash_buffer(HASH_SHA384, in.data, in.size, digest);
    bytes b64 = { 0 };
    base64_encode(&b64, digest, 48, false);
    rows_add(&list, STYLE_VALUE, "SRI", "sha384-%s", b64.data);
    bytes_free(&b64);

    if (key->length > 0) {
        rows_heading(&list, "HMAC");
        rows_add(&list, STYLE_DIM, "key", "%d bytes of text", key->length);
        static const hash_alg macs[] = { HASH_MD5, HASH_SHA1, HASH_SHA256, HASH_SHA384, HASH_SHA512 };
        static const char *const labels[] = { "HMAC-MD5", "HMAC-SHA1", "HMAC-SHA256", "HMAC-SHA384", "HMAC-SHA512" };
        for (size_t i = 0; i < sizeof macs / sizeof macs[0]; i++) {
            hmac(macs[i], key->text, (size_t)key->length, in.data, in.size, digest);
            add_hex(labels[i], digest, hash_digest_size(macs[i]), macs[i] == HASH_SHA256 ? STYLE_ACCENT : STYLE_VALUE);
        }
        hmac(HASH_SHA256, key->text, (size_t)key->length, in.data, in.size, digest);
        base64_encode(&b64, digest, 32, false);
        rows_add(&list, STYLE_VALUE, "base64", "%s", b64.data);
        bytes_free(&b64);
    }
    bytes_free(&in);
}

/* ---------------------------------------------------------------- CODEC */

static void build_codec(void)
{
    field *data = &tab()->fields[0];
    rows_action(&list, hex_input ? STYLE_ON : STYLE_OFF, ACT_HEX_INPUT, "data is hex", "(encode bytes)");
    bytes in = { 0 }, out = { 0 };
    if (!field_bytes(data, &in, hex_input)) {
        rows_add(&list, STYLE_BAD, "data", "not valid hex");
        bytes_free(&in);
        return;
    }
    rows_heading(&list, "ENCODE");
    base64_encode(&out, (const uint8_t *)in.data, in.size, false);
    rows_add(&list, STYLE_ACCENT, "Base64", "%s", out.data ? out.data : "");
    bytes_clear(&out);
    base64_encode(&out, (const uint8_t *)in.data, in.size, true);
    rows_add(&list, STYLE_VALUE, "Base64url", "%s", out.data ? out.data : "");
    bytes_clear(&out);
    base32_encode(&out, (const uint8_t *)in.data, in.size);
    rows_add(&list, STYLE_VALUE, "Base32", "%s", out.data ? out.data : "");
    bytes_clear(&out);
    hex_encode(&out, (const uint8_t *)in.data, in.size, false);
    rows_add(&list, STYLE_VALUE, "hex", "%s", out.data ? out.data : "");
    bytes_clear(&out);
    for (size_t i = 0; i < in.size; i++) bytes_appendf(&out, i ? ", 0x%02x" : "0x%02x", (uint8_t)in.data[i]);
    rows_add(&list, STYLE_VALUE, "C array", "{ %s }", out.data ? out.data : "");
    bytes_clear(&out);
    url_encode(&out, (const uint8_t *)in.data, in.size);
    rows_add(&list, STYLE_VALUE, "URL", "%s", out.data ? out.data : "");
    bytes_clear(&out);
    if (!hex_input && is_printable_utf8((const uint8_t *)in.data, in.size)) {
        /* Code points, for spotting look-alike characters and invisible ones. */
        mbstate_t state;
        memset(&state, 0, sizeof state);
        const char *p = in.data;
        wchar_t wc;
        size_t n;
        int shown = 0;
        while (*p && shown < 64 && (n = mbrtowc(&wc, p, strlen(p), &state)) > 0 && n < (size_t)-2) {
            bytes_appendf(&out, shown ? " U+%04X" : "U+%04X", (unsigned)wc);
            p += n;
            shown++;
        }
        if (*p) bytes_appendf(&out, " ...");
        rows_add(&list, STYLE_VALUE, "code points", "%s", out.data ? out.data : "");
        bytes_clear(&out);
    }

    if (data->length > 0 && !hex_input) {
        rows_heading(&list, "DECODE");
        if (base64_decode(&out, data->text)) add_decoded("Base64", &out);
        else rows_add(&list, STYLE_DIM, "Base64", "not Base64");
        if (base32_decode(&out, data->text) && out.size > 0) add_decoded("Base32", &out);
        else rows_add(&list, STYLE_DIM, "Base32", "not Base32");
        if (hex_decode(&out, data->text)) add_decoded("hex", &out);
        else rows_add(&list, STYLE_DIM, "hex", "not hex");
        if (strchr(data->text, '%') != NULL || strchr(data->text, '+') != NULL) {
            if (url_decode(&out, data->text)) add_decoded("URL", &out);
            else rows_add(&list, STYLE_DIM, "URL", "broken %% escape");
        }
    }
    bytes_free(&in);
    bytes_free(&out);
}

/* ---------------------------------------------------------------- JWT */

/* The value of "key" in a flat JSON object: a string (unquoted) or a number. Good enough for
 * JWT claims; a real program would use a JSON parser for nested ones. */
static bool json_field(const char *json, const char *key, char *out, size_t size, bool *is_string)
{
    char pattern[64];
    snprintf(pattern, sizeof pattern, "\"%s\"", key);
    const char *p = strstr(json, pattern);
    if (p == NULL) return false;
    p += strlen(pattern);
    while (*p == ' ' || *p == '\n' || *p == '\t') p++;
    if (*p++ != ':') return false;
    while (*p == ' ' || *p == '\n' || *p == '\t') p++;
    size_t n = 0;
    *is_string = *p == '"';
    if (*is_string) {
        p++;
        while (*p && *p != '"' && n + 1 < size) {
            if (*p == '\\' && p[1]) p++;
            out[n++] = *p++;
        }
    } else {
        while (*p && *p != ',' && *p != '}' && *p != '\n' && *p != ' ' && n + 1 < size) out[n++] = *p++;
    }
    out[n] = '\0';
    return n > 0 || *is_string;
}

static void add_claim_time(const char *payload, const char *claim, const char *label, int64_t now)
{
    char value[64];
    bool is_string;
    if (!json_field(payload, claim, value, sizeof value, &is_string) || is_string) return;
    time_t t = (time_t)strtoll(value, NULL, 10);
    struct tm tm;
    gmtime_r(&t, &tm);
    char date[40], rel[40];
    strftime(date, sizeof date, "%Y-%m-%d %H:%M:%SZ", &tm);
    relative_time(rel, sizeof rel, (int64_t)t - now);
    rows_add(&list, STYLE_VALUE, label, "%s (%s)", date, rel);
}

static void build_jwt(void)
{
    field *token = &tab()->fields[0], *secret = &tab()->fields[1];
    if (token->length == 0) {
        rows_add(&list, STYLE_DIM, "tip", "Paste a JSON Web Token (eyJ...). With the secret, HS256/384/512 signatures are checked.");
        return;
    }
    char *copy = strdup(token->text);
    char *start = copy;
    while (*start == ' ') start++;
    if (strncmp(start, "Bearer ", 7) == 0) start += 7;
    char *parts[6] = { 0 };
    int count = 0;
    for (char *p = start; count < 6;) {
        parts[count++] = p;
        char *dot = strchr(p, '.');
        if (dot == NULL) break;
        *dot = '\0';
        p = dot + 1;
    }
    if (count == 5) {
        rows_add(&list, STYLE_BAD, "format", "5 parts: an encrypted JWE. Only its header can be read.");
    } else if (count != 3) {
        rows_add(&list, STYLE_BAD, "format", "a JWT has 3 parts separated by dots; this has %d", count);
        free(copy);
        return;
    }
    bytes header = { 0 }, payload = { 0 }, pretty = { 0 };
    if (!base64_decode(&header, parts[0])) {
        rows_add(&list, STYLE_BAD, "header", "not Base64url");
        free(copy);
        return;
    }
    rows_heading(&list, "HEADER");
    json_pretty(&pretty, header.data, header.size);
    rows_add(&list, STYLE_VALUE, "json", "%s", pretty.data);
    char alg[32] = "", value[256];
    bool is_string;
    if (json_field(header.data, "alg", alg, sizeof alg, &is_string)) rows_add(&list, STYLE_ACCENT, "alg", "%s", alg);
    if (json_field(header.data, "kid", value, sizeof value, &is_string)) rows_add(&list, STYLE_VALUE, "key id", "%s", value);

    if (count == 3 && base64_decode(&payload, parts[1])) {
        rows_heading(&list, "PAYLOAD");
        bool ok = json_pretty(&pretty, payload.data, payload.size);
        rows_add(&list, ok ? STYLE_VALUE : STYLE_BAD, ok ? "json" : "not JSON", "%s", pretty.data);
        int64_t now = (int64_t)time(NULL);
        static const char *const strings[][2] = { { "iss", "issuer" }, { "sub", "subject" }, { "aud", "audience" }, { "jti", "token id" } };
        for (size_t i = 0; i < 4; i++) {
            if (json_field(payload.data, strings[i][0], value, sizeof value, &is_string)) rows_add(&list, STYLE_VALUE, strings[i][1], "%s", value);
        }
        add_claim_time(payload.data, "iat", "issued", now);
        add_claim_time(payload.data, "nbf", "not before", now);
        add_claim_time(payload.data, "exp", "expires", now);
        char exp[32], nbf[32];
        bool has_exp = json_field(payload.data, "exp", exp, sizeof exp, &is_string) && !is_string;
        bool has_nbf = json_field(payload.data, "nbf", nbf, sizeof nbf, &is_string) && !is_string;
        if (has_exp && strtoll(exp, NULL, 10) < now) rows_add(&list, STYLE_BAD, "status", "EXPIRED");
        else if (has_nbf && strtoll(nbf, NULL, 10) > now) rows_add(&list, STYLE_BAD, "status", "not valid yet");
        else if (has_exp) rows_add(&list, STYLE_OK, "status", "within its validity period");
        else rows_add(&list, STYLE_DIM, "status", "no exp claim: never expires");

        rows_heading(&list, "SIGNATURE");
        bytes signature = { 0 };
        base64_decode(&signature, parts[2]);
        rows_add(&list, STYLE_DIM, "size", "%zu bytes", signature.size);
        hash_alg mac_alg = HASH_COUNT;
        if (strcmp(alg, "HS256") == 0) mac_alg = HASH_SHA256;
        else if (strcmp(alg, "HS384") == 0) mac_alg = HASH_SHA384;
        else if (strcmp(alg, "HS512") == 0) mac_alg = HASH_SHA512;
        if (strcasecmp(alg, "none") == 0) {
            rows_add(&list, STYLE_BAD, "check", "alg none: unsigned. Servers must reject these tokens.");
        } else if (mac_alg == HASH_COUNT) {
            rows_add(&list, STYLE_DIM, "check", "%s needs the issuer's public key: not checked here", alg);
        } else if (secret->length == 0) {
            rows_add(&list, STYLE_DIM, "check", "type the shared secret in the field above to check it");
        } else {
            /* The MAC covers the first two parts exactly as they appear in the token. */
            bytes signed_part = { 0 };
            bytes_appendf(&signed_part, "%s.%s", parts[0], parts[1]);
            uint8_t mac[HASH_MAX_DIGEST];
            hmac(mac_alg, secret->text, (size_t)secret->length, signed_part.data, signed_part.size, mac);
            size_t size = hash_digest_size(mac_alg);
            bool match = signature.size == size;
            uint8_t diff = 0;
            for (size_t i = 0; match && i < size; i++) diff |= mac[i] ^ (uint8_t)signature.data[i];
            match = match && diff == 0;
            rows_add(&list, match ? STYLE_OK : STYLE_BAD, "check", match ? "VALID signature" : "INVALID: wrong secret or altered token");
            bytes expected = { 0 };
            base64_encode(&expected, mac, size, true);
            rows_add(&list, STYLE_DIM, "expected", "%s", expected.data);
            bytes_free(&expected);
            bytes_free(&signed_part);
        }
        bytes_free(&signature);
    }
    bytes_free(&header);
    bytes_free(&payload);
    bytes_free(&pretty);
    free(copy);
}

/* ---------------------------------------------------------------- TOTP */

typedef struct {
    char secret[512];
    char label[160];
    char issuer[80];
    int alg, digits, period;
    bool from_uri;
} otp_setup;

static void query_value(const char *query, const char *name, char *out, size_t size)
{
    size_t n = strlen(name);
    for (const char *p = query; p && *p;) {
        if (strncasecmp(p, name, n) == 0 && p[n] == '=') {
            const char *end = strchr(p + n + 1, '&');
            size_t len = end ? (size_t)(end - p - n - 1) : strlen(p + n + 1);
            char raw[512];
            snprintf(raw, sizeof raw, "%.*s", (int)len, p + n + 1);
            bytes decoded = { 0 };
            if (url_decode(&decoded, raw)) snprintf(out, size, "%s", decoded.data ? decoded.data : "");
            bytes_free(&decoded);
            return;
        }
        p = strchr(p, '&');
        if (p) p++;
    }
}

static otp_setup read_otp_setup(const char *text)
{
    otp_setup s = { .alg = totp_alg, .digits = totp_digits, .period = totp_period };
    if (strncasecmp(text, "otpauth://totp/", 15) != 0) {
        snprintf(s.secret, sizeof s.secret, "%s", text);
        return s;
    }
    /* otpauth://totp/Issuer:account?secret=...&issuer=...&algorithm=SHA256&digits=8&period=60 */
    s.from_uri = true;
    const char *label = text + 15;
    const char *query = strchr(label, '?');
    char raw[160];
    snprintf(raw, sizeof raw, "%.*s", (int)(query ? query - label : (long)strlen(label)), label);
    bytes decoded = { 0 };
    if (url_decode(&decoded, raw)) snprintf(s.label, sizeof s.label, "%s", decoded.data ? decoded.data : "");
    bytes_free(&decoded);
    if (query == NULL) return s;
    query++;
    query_value(query, "secret", s.secret, sizeof s.secret);
    query_value(query, "issuer", s.issuer, sizeof s.issuer);
    char value[32] = "";
    query_value(query, "algorithm", value, sizeof value);
    if (strcasecmp(value, "SHA256") == 0) s.alg = 1;
    else if (strcasecmp(value, "SHA512") == 0) s.alg = 2;
    else if (value[0]) s.alg = 0;
    value[0] = '\0';
    query_value(query, "digits", value, sizeof value);
    if (value[0]) s.digits = atoi(value) == 8 ? 8 : 6;
    value[0] = '\0';
    query_value(query, "period", value, sizeof value);
    if (value[0] && atoi(value) > 0) s.period = atoi(value);
    return s;
}

static void format_code(char *out, size_t size, uint32_t code, int digits)
{
    char plain[16];
    snprintf(plain, sizeof plain, "%0*u", digits, code);
    int half = digits / 2;
    snprintf(out, size, "%.*s %s", half, plain, plain + half);  /* "123 456" reads better */
}

static void build_totp(void)
{
    field *input = &tab()->fields[0];
    if (input->length == 0) {
        rows_add(&list, STYLE_DIM, "tip", "Paste a Base32 secret (JBSW Y3DP...) or an otpauth://totp/ URI from a QR code.");
        rows_add(&list, STYLE_DIM, "privacy", "Secrets stay in memory only: nothing is saved or sent.");
        return;
    }
    otp_setup s = read_otp_setup(input->text);
    bytes secret = { 0 };
    if (!base32_decode(&secret, s.secret) || secret.size == 0) {
        rows_add(&list, STYLE_BAD, "secret", "not Base32 (letters A-Z and digits 2-7)");
        bytes_free(&secret);
        return;
    }
    /* The label is often "Issuer:account"; show the issuer once. */
    size_t issuer_length = strlen(s.issuer);
    if (issuer_length > 0 && strncmp(s.label, s.issuer, issuer_length) == 0 && s.label[issuer_length] == ':') {
        memmove(s.label, s.label + issuer_length + 1, strlen(s.label + issuer_length));
    }
    if (s.issuer[0] || s.label[0]) rows_add(&list, STYLE_VALUE, "account", "%s%s%s", s.issuer, s.issuer[0] && s.label[0] ? "  " : "", s.label);
    time_t now = time(NULL);
    uint64_t counter = (uint64_t)now / (uint64_t)s.period;
    int left = s.period - (int)((uint64_t)now % (uint64_t)s.period);
    hash_alg alg = TOTP_ALGS[s.alg];
    char code[24];
    format_code(code, sizeof code, hotp(alg, (uint8_t *)secret.data, secret.size, counter, s.digits), s.digits);
    rows_add(&list, left <= 5 ? STYLE_BAD : STYLE_ACCENT, "code", "%s", code);
    char bar[96] = "";
    for (int i = 0; i < 20; i++) strcat(bar, i < left * 20 / s.period ? "\xe2\x96\x88" : "\xe2\x96\x91");
    rows_add(&list, STYLE_DIM, "expires", "%s %2d s", bar, left);
    format_code(code, sizeof code, hotp(alg, (uint8_t *)secret.data, secret.size, counter + 1, s.digits), s.digits);
    rows_add(&list, STYLE_VALUE, "next", "%s", code);
    format_code(code, sizeof code, hotp(alg, (uint8_t *)secret.data, secret.size, counter - 1, s.digits), s.digits);
    rows_add(&list, STYLE_VALUE, "previous", "%s", code);
    rows_add(&list, STYLE_DIM, "counter", "%" PRIu64 " (Unix time / %d)", counter, s.period);

    rows_heading(&list, s.from_uri ? "PARAMETERS (FROM URI)" : "PARAMETERS");
    rows_action(&list, STYLE_ACTION, s.from_uri ? ACT_NONE : ACT_TOTP_ALG, "algorithm", "%s", hash_name(alg));
    rows_action(&list, STYLE_ACTION, s.from_uri ? ACT_NONE : ACT_TOTP_DIGITS, "digits", "%d", s.digits);
    rows_action(&list, STYLE_ACTION, s.from_uri ? ACT_NONE : ACT_TOTP_PERIOD, "period", "%d s", s.period);
    rows_add(&list, secret.size < 16 ? STYLE_BAD : STYLE_DIM, "secret", "%zu bits%s", secret.size * 8,
             secret.size < 16 ? ": shorter than the 128 bits RFC 4226 asks for" : "");
    rows_action(&list, input->revealed ? STYLE_ON : STYLE_OFF, ACT_REVEAL, "show the secret", "(Ctrl-R)");
    bytes_free(&secret);
}

/* ---------------------------------------------------------------- GEN */

static void regenerate(void)
{
    int length = atoi(tabs[TAB_GEN].fields[0].text);
    if (length <= 0) length = 20;
    if (length > 256) length = 256;
    for (int i = 0; i < GEN_COUNT; i++) gen_bits = password_generate(gen_passwords[i], length, gen_classes);
    uuid_v4(gen_uuid4);
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    uuid_v7(gen_uuid7, (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
    uint8_t key[32];
    bytes text = { 0 };
    random_bytes(key, sizeof key);
    hex_encode(&text, key, 16, false);
    snprintf(gen_hex128, sizeof gen_hex128, "%s", text.data);
    bytes_clear(&text);
    random_bytes(key, sizeof key);
    hex_encode(&text, key, 32, false);
    snprintf(gen_hex256, sizeof gen_hex256, "%s", text.data);
    bytes_clear(&text);
    random_bytes(key, sizeof key);
    base64_encode(&text, key, 32, false);
    snprintf(gen_b64, sizeof gen_b64, "%s", text.data);
    bytes_free(&text);
    snprintf(gen_pin, sizeof gen_pin, "%06u", random_below(1000000));
    gen_dirty = false;
}

static void build_gen(void)
{
    if (gen_dirty) regenerate();
    static const struct { int flag, action; const char *label; } classes[] = {
        { CHARSET_LOWER, ACT_CLASS_LOWER, "a-z" }, { CHARSET_UPPER, ACT_CLASS_UPPER, "A-Z" },
        { CHARSET_DIGITS, ACT_CLASS_DIGITS, "0-9" }, { CHARSET_SYMBOLS, ACT_CLASS_SYMBOLS, "symbols !#$%..." },
        { CHARSET_NO_LOOKALIKES, ACT_CLASS_LOOKALIKES, "no look-alikes (Il1O0o|)" },
    };
    for (size_t i = 0; i < sizeof classes / sizeof classes[0]; i++) {
        rows_action(&list, gen_classes & classes[i].flag ? STYLE_ON : STYLE_OFF, classes[i].action, classes[i].label, "%s", "");
    }
    rows_action(&list, STYLE_ACTION, ACT_REGENERATE, "new batch", "(Enter)");
    rows_heading(&list, "PASSWORDS");
    rows_add(&list, STYLE_DIM, "entropy", "%.0f bits each (%s)", gen_bits, gen_bits >= 80 ? "excellent" : gen_bits >= 60 ? "strong" : "weak");
    for (int i = 0; i < GEN_COUNT; i++) {
        char label[8];
        snprintf(label, sizeof label, "#%d", i + 1);
        rows_add(&list, i == 0 ? STYLE_ACCENT : STYLE_VALUE, label, "%s", gen_passwords[i]);
    }
    rows_heading(&list, "KEYS AND IDS");
    rows_add(&list, STYLE_VALUE, "UUID v4", "%s", gen_uuid4);
    rows_add(&list, STYLE_VALUE, "UUID v7", "%s", gen_uuid7);
    rows_add(&list, STYLE_VALUE, "128-bit hex", "%s", gen_hex128);
    rows_add(&list, STYLE_VALUE, "256-bit hex", "%s", gen_hex256);
    rows_add(&list, STYLE_VALUE, "256-bit b64", "%s", gen_b64);
    rows_add(&list, STYLE_VALUE, "PIN", "%s", gen_pin);

    field *check = &tabs[TAB_GEN].fields[1];
    if (check->length > 0) {
        rows_heading(&list, "STRENGTH OF THE CHECKED PASSWORD");
        strength s = password_strength(check->text);
        int style = s.bits < 36 ? STYLE_BAD : s.bits < 60 ? STYLE_VALUE : STYLE_OK;
        rows_add(&list, style, "verdict", "%s, about %.0f bits", s.verdict, s.bits);
        rows_add(&list, STYLE_DIM, "pool", "%d possible characters, %zu long", s.pool, utf8_length(check->text));
        if (s.notes[0]) rows_add(&list, STYLE_BAD, "weakness", "%s", s.notes);
        char t[48];
        crack_time(t, sizeof t, s.bits, 1e10);
        rows_add(&list, STYLE_VALUE, "offline", "%s (fast hash, 10^10 guesses/s)", t);
        crack_time(t, sizeof t, s.bits, 1e4);
        rows_add(&list, STYLE_VALUE, "slow hash", "%s (bcrypt-like, 10^4 guesses/s)", t);
        rows_action(&list, check->revealed ? STYLE_ON : STYLE_OFF, ACT_REVEAL, "show the password", "(Ctrl-R)");
    }
}

/* ---------------------------------------------------------------- TIME */

static void build_time(void)
{
    field *input = &tab()->fields[0];
    int64_t ns;
    char how[64];
    if (input->length == 0) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ns = (int64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
        snprintf(how, sizeof how, "now (live)");
    } else if (!parse_time(input->text, &ns, how, sizeof how)) {
        rows_add(&list, STYLE_BAD, "input", "not a Unix time or an ISO 8601 date (2026-12-14T10:30Z)");
        return;
    }
    int64_t seconds = ns >= 0 ? ns / 1000000000 : -((-ns + 999999999) / 1000000000);
    int64_t fraction = ns - seconds * 1000000000;
    time_t t = (time_t)seconds;
    struct tm utc, local;
    gmtime_r(&t, &utc);
    localtime_r(&t, &local);
    char text[96], rel[48];
    rows_add(&list, STYLE_DIM, "read as", "%s", how);
    rows_add(&list, STYLE_ACCENT, "Unix", "%" PRId64, seconds);
    rows_add(&list, STYLE_VALUE, "ms", "%" PRId64, ns / 1000000);
    rows_add(&list, STYLE_VALUE, "ns", "%" PRId64, ns);
    strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%S", &utc);
    rows_add(&list, STYLE_VALUE, "ISO 8601", "%s.%03dZ", text, (int)(fraction / 1000000));
    strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S %Z (UTC%z)", &local);
    rows_add(&list, STYLE_VALUE, "local", "%s", text);
    strftime(text, sizeof text, "%a, %d %b %Y %H:%M:%S +0000", &utc);
    rows_add(&list, STYLE_VALUE, "RFC 2822", "%s", text);
    relative_time(rel, sizeof rel, seconds - (int64_t)time(NULL));
    rows_add(&list, STYLE_VALUE, "relative", "%s", rel);
    strftime(text, sizeof text, "%A, day %j, ISO week %G-W%V", &utc);
    rows_add(&list, STYLE_VALUE, "calendar", "%s (UTC)", text);
    rows_add(&list, STYLE_VALUE, "hex", "0x%" PRIx64, (uint64_t)seconds);
    /* Windows FILETIME: 100 ns ticks since 1601-01-01. */
    rows_add(&list, STYLE_VALUE, "FILETIME", "%" PRId64, (int64_t)((seconds + 11644473600LL) * 10000000 + fraction / 100));
    double days = (double)ns / 86400e9;
    rows_add(&list, STYLE_VALUE, "Julian day", "%.5f", days + 2440587.5);
    int64_t limit = 2147483647LL;
    if (seconds <= limit) {
        relative_time(rel, sizeof rel, limit - seconds);
        rows_add(&list, STYLE_DIM, "int32 limit", "2038-01-19T03:14:07Z is %s from this time", rel + 3);
    } else {
        rows_add(&list, STYLE_BAD, "int32 limit", "past 2038-01-19: a signed 32-bit time_t overflows here");
    }
}

/* ---------------------------------------------------------------- BASE */

static void float_parts(const char *label, uint64_t bits, int exponent_bits, int mantissa_bits)
{
    int bias = (1 << (exponent_bits - 1)) - 1;
    uint64_t sign = bits >> (exponent_bits + mantissa_bits);
    uint64_t exponent = (bits >> mantissa_bits) & ((1ULL << exponent_bits) - 1);
    uint64_t mantissa = bits & ((1ULL << mantissa_bits) - 1);
    const char *kind = exponent == 0 ? (mantissa ? "subnormal" : "zero")
                     : exponent == (1ULL << exponent_bits) - 1 ? (mantissa ? "NaN" : "infinity") : "normal";
    rows_add(&list, STYLE_DIM, label, "sign %d, exponent %" PRIu64 " (2^%d), mantissa 0x%" PRIx64 ", %s",
             (int)sign, exponent, exponent ? (int)exponent - bias : 1 - bias, mantissa, kind);
}

static void build_base(void)
{
    field *input = &tab()->fields[0];
    if (input->length == 0) {
        rows_add(&list, STYLE_DIM, "tip", "Type 255, -1, 0xff, 0b1010, 0o17 or 3.14 to see it in every base and as IEEE 754 bits.");
        return;
    }
    const char *text = input->text;
    bool hex_prefix = strstr(text, "0x") != NULL || strstr(text, "0X") != NULL;
    bool looks_float = !hex_prefix && (strpbrk(text, ".eE") != NULL || strcasestr(text, "inf") || strcasestr(text, "nan"));
    if (looks_float) {
        char *end;
        double d = strtod(text, &end);
        if (*end != '\0') {
            rows_add(&list, STYLE_BAD, "input", "not a number");
            return;
        }
        uint64_t bits64;
        memcpy(&bits64, &d, 8);
        float f = (float)d;
        uint32_t bits32;
        memcpy(&bits32, &f, 4);
        rows_heading(&list, "FLOAT64 (double)");
        rows_add(&list, STYLE_ACCENT, "value", "%.17g", d);
        rows_add(&list, STYLE_VALUE, "bits", "0x%016" PRIX64, bits64);
        float_parts("fields", bits64, 11, 52);
        rows_heading(&list, "FLOAT32 (float)");
        rows_add(&list, STYLE_VALUE, "value", "%.9g", (double)f);
        rows_add(&list, STYLE_VALUE, "bits", "0x%08" PRIX32, bits32);
        float_parts("fields", bits32, 8, 23);
        rows_add(&list, (double)f == d ? STYLE_OK : STYLE_DIM, "rounding", (double)f == d ? "exact in float32" : "error %.3g", (double)f - d);
        return;
    }
    uint64_t v;
    bool negative;
    if (!parse_integer(text, &v, &negative)) {
        rows_add(&list, STYLE_BAD, "input", "not an integer that fits 64 bits");
        return;
    }
    int width = negative || v > 0xffffffffULL ? 64 : v > 0xffff ? 32 : v > 0xff ? 16 : 8;
    char bin[96];
    rows_add(&list, STYLE_ACCENT, "decimal", "%" PRIu64, v);
    if (negative || v > (uint64_t)INT64_MAX) rows_add(&list, STYLE_VALUE, "signed", "%" PRId64, (int64_t)v);
    rows_add(&list, STYLE_VALUE, "hex", "0x%" PRIX64, v);
    rows_add(&list, STYLE_VALUE, "octal", "0o%" PRIo64, v);
    format_binary(bin, sizeof bin, v, width);
    rows_add(&list, STYLE_VALUE, "binary", "%s", bin);
    rows_heading(&list, "AS C TYPES");
    rows_add(&list, STYLE_VALUE, "int8", "%d  (0x%02X)", (int8_t)v, (unsigned)(uint8_t)v);
    rows_add(&list, STYLE_VALUE, "int16", "%d  (0x%04X)", (int16_t)v, (unsigned)(uint16_t)v);
    rows_add(&list, STYLE_VALUE, "int32", "%" PRId32 "  (0x%08" PRIX32 ")", (int32_t)v, (uint32_t)v);
    rows_add(&list, STYLE_VALUE, "uint32", "%" PRIu32, (uint32_t)v);
    rows_add(&list, STYLE_VALUE, "int64", "%" PRId64, (int64_t)v);
    int bytes_count = width / 8;
    char be[64] = "", le[64] = "";
    for (int i = 0; i < bytes_count; i++) {
        char part[4];
        snprintf(part, sizeof part, "%02X ", (unsigned)(v >> (8 * (bytes_count - 1 - i)) & 0xff));
        strcat(be, part);
        snprintf(part, sizeof part, "%02X ", (unsigned)(v >> (8 * i) & 0xff));
        strcat(le, part);
    }
    rows_add(&list, STYLE_VALUE, "big-endian", "%s", be);
    rows_add(&list, STYLE_VALUE, "little-end.", "%s", le);
    rows_heading(&list, "BITS");
    rows_add(&list, STYLE_VALUE, "set bits", "%d", __builtin_popcountll(v));
    rows_add(&list, STYLE_VALUE, "bit length", "%d", v ? 64 - __builtin_clzll(v) : 0);
    rows_add(&list, STYLE_VALUE, "trailing 0s", "%d", v ? __builtin_ctzll(v) : 64);
    if (v && (v & (v - 1)) == 0) rows_add(&list, STYLE_OK, "power of 2", "2^%d", __builtin_ctzll(v));
    if (!negative && v >= 0x20 && v <= 0x10ffff && !(v >= 0xd800 && v <= 0xdfff) && v != 0x7f) {
        char utf8[8] = "";
        mbstate_t state;
        memset(&state, 0, sizeof state);
        size_t n = wcrtomb(utf8, (wchar_t)v, &state);
        if (n != (size_t)-1) utf8[n] = '\0';
        rows_add(&list, STYLE_VALUE, "character", "U+%04" PRIX64 " '%s'", v, utf8);
    }
    if (v <= 0xffffffffULL) {
        uint32_t bits32 = (uint32_t)v;
        float f;
        memcpy(&f, &bits32, 4);
        rows_add(&list, STYLE_VALUE, "as float32", "%.9g", (double)f);
    }
    double d;
    memcpy(&d, &v, 8);
    rows_add(&list, STYLE_VALUE, "as float64", "%.17g", d);
}

/* ---------------------------------------------------------------- TEST */

static void run_benchmark(void)
{
    size_t size = 8u << 20;
    uint8_t *buffer = malloc(size);
    if (buffer == NULL) return;
    random_bytes(buffer, 4096);
    for (size_t i = 4096; i < size; i++) buffer[i] = (uint8_t)(buffer[i % 4096] + i);
    uint8_t digest[HASH_MAX_DIGEST];
    for (int alg = 0; alg <= HASH_COUNT; alg++) {
        uint64_t start = now_ms();
        if (alg == HASH_COUNT) crc32_update(0, buffer, size);
        else hash_buffer(alg, buffer, size, digest);
        uint64_t elapsed = now_ms() - start;
        bench_mbps[alg] = (double)size / 1e6 / ((elapsed ? (double)elapsed : 0.5) / 1000.0);
    }
    free(buffer);
    bench_done = true;
}

static void build_test(void)
{
    if (test_count == 0) test_count = self_test(tests, 64);
    int passed = 0;
    for (int i = 0; i < test_count; i++) passed += tests[i].passed;
    rows_add(&list, passed == test_count ? STYLE_OK : STYLE_BAD, "self-test", "%d of %d known-answer tests passed", passed, test_count);
    rows_heading(&list, "KNOWN ANSWERS");
    for (int i = 0; i < test_count; i++) {
        rows_add(&list, tests[i].passed ? STYLE_OK : STYLE_BAD, tests[i].passed ? "PASS" : "FAIL", "%s%s%s", tests[i].name,
                 tests[i].detail[0] ? "  " : "", tests[i].detail);
    }
    rows_heading(&list, "SPEED (8 MiB, this phone)");
    rows_action(&list, STYLE_ACTION, ACT_BENCHMARK, bench_done ? "run again" : "run the benchmark", "(Enter)");
    if (bench_done) {
        for (int alg = 0; alg <= HASH_COUNT; alg++) {
            rows_add(&list, STYLE_VALUE, alg == HASH_COUNT ? "CRC-32" : hash_name(alg), "%.0f MB/s", bench_mbps[alg]);
        }
    }
}

/* ---------------------------------------------------------------- events */

static void build(void)
{
    rows_clear(&list);
    switch (current) {
    case TAB_HASH: build_hash(); break;
    case TAB_CODEC: build_codec(); break;
    case TAB_JWT: build_jwt(); break;
    case TAB_TOTP: build_totp(); break;
    case TAB_GEN: build_gen(); break;
    case TAB_TIME: build_time(); break;
    case TAB_BASE: build_base(); break;
    default: build_test(); break;
    }
}

static void run_action(int action)
{
    switch (action) {
    case ACT_HEX_INPUT: hex_input = !hex_input; break;
    case ACT_HASH_FILE: start_file_job(tabs[TAB_HASH].fields[0].text + 1); break;
    case ACT_CANCEL_FILE: stop_file_job(); break;
    case ACT_TOTP_ALG: totp_alg = (totp_alg + 1) % 3; break;
    case ACT_TOTP_DIGITS: totp_digits = totp_digits == 6 ? 8 : 6; break;
    case ACT_TOTP_PERIOD: totp_period = totp_period == 30 ? 60 : 30; break;
    case ACT_REVEAL:
        for (int i = 0; i < tab()->field_count; i++) {
            if (tab()->fields[i].secret) tab()->fields[i].revealed = !tab()->fields[i].revealed;
        }
        break;
    case ACT_CLASS_LOWER: gen_classes ^= CHARSET_LOWER; gen_dirty = true; break;
    case ACT_CLASS_UPPER: gen_classes ^= CHARSET_UPPER; gen_dirty = true; break;
    case ACT_CLASS_DIGITS: gen_classes ^= CHARSET_DIGITS; gen_dirty = true; break;
    case ACT_CLASS_SYMBOLS: gen_classes ^= CHARSET_SYMBOLS; gen_dirty = true; break;
    case ACT_CLASS_LOOKALIKES: gen_classes ^= CHARSET_NO_LOOKALIKES; gen_dirty = true; break;
    case ACT_REGENERATE: gen_dirty = true; break;
    case ACT_BENCHMARK:
        ui_status("benchmarking...", true);
        refresh();
        run_benchmark();
        break;
    default: break;
    }
}

/* Enter: the action that fits the tab. */
static void enter_pressed(void)
{
    if (current == TAB_HASH && tabs[TAB_HASH].fields[0].text[0] == '@') run_action(ACT_HASH_FILE);
    else if (current == TAB_GEN) run_action(ACT_REGENERATE);
    else if (current == TAB_TEST) run_action(ACT_BENCHMARK);
}

static void tapped_row(int index)
{
    if (index < 0 || index >= list.count) return;
    row *r = &list.items[index];
    if (r->action != ACT_NONE) {
        run_action(r->action);
        return;
    }
    if (r->style == STYLE_ACTION || r->value == NULL || r->value[0] == '\0') return;
    /* Copy what the row shows, minus the cosmetic space inside OTP codes. */
    char *text = strdup(r->value);
    if (current == TAB_TOTP && (strcmp(r->label, "code") == 0 || strcmp(r->label, "next") == 0 || strcmp(r->label, "previous") == 0)) {
        char *w = text;
        for (char *p = text; *p; p++) if (*p != ' ') *w++ = *p;
        *w = '\0';
    }
    ui_copy(text);
    char message[96];
    snprintf(message, sizeof message, "copied %s (%zu characters)", r->label, utf8_length(text));
    show_toast(message);
    free(text);
}

static void switch_tab(int index) { current = (index + TAB_COUNT) % TAB_COUNT; }

static void setup_tabs(void)
{
    static const struct { const char *label, *hint; bool secret; } fields[TAB_COUNT][2] = {
        [TAB_HASH] = { { "data", "text, hex or @/path/to/file", false }, { "HMAC key", "optional secret key", true } },
        [TAB_CODEC] = { { "data", "text to encode or decode", false } },
        [TAB_JWT] = { { "token", "eyJhbGciOi...", false }, { "secret", "HS256 secret (optional)", true } },
        [TAB_TOTP] = { { "secret", "Base32 secret or otpauth:// URI", true } },
        [TAB_GEN] = { { "length", "20", false }, { "check", "a password to rate", true } },
        [TAB_TIME] = { { "time", "empty = now; 1797244200 or 2026-12-14T10:30Z", false } },
        [TAB_BASE] = { { "number", "255, -1, 0xff, 0b1010 or 3.14", false } },
        [TAB_TEST] = { { NULL, NULL, false } },
    };
    for (int t = 0; t < TAB_COUNT; t++) {
        for (int i = 0; i < 2; i++) {
            if (fields[t][i].label == NULL) continue;
            field *f = &tabs[t].fields[tabs[t].field_count++];
            f->label = fields[t][i].label;
            f->hint = fields[t][i].hint;
            f->secret = fields[t][i].secret;
        }
    }
    field_set(&tabs[TAB_GEN].fields[0], "20");
}

static bool handle_key(int status, wint_t key)
{
    tab_state *t = tab();
    field *active = t->field_count ? &t->fields[t->active] : NULL;
    if (status == KEY_CODE_YES) {
        switch (key) {
        case KEY_RESIZE: return true;
        case KEY_UP: if (t->scroll > 0) t->scroll--; return true;
        case KEY_DOWN: t->scroll++; return true;
        case KEY_PPAGE: t->scroll -= ui_row_lines() - 1; if (t->scroll < 0) t->scroll = 0; return true;
        case KEY_NPAGE: t->scroll += ui_row_lines() - 1; return true;
        case KEY_BTAB: if (t->field_count) t->active = (t->active + t->field_count - 1) % t->field_count; return true;
        case KEY_ENTER: enter_pressed(); return true;
        case KEY_MOUSE: {
            MEVENT event;
            if (getmouse(&event) != OK) return true;
            if (event.bstate & BUTTON4_PRESSED) {
                t->scroll = t->scroll > 3 ? t->scroll - 3 : 0;
            } else if (event.bstate & BUTTON5_PRESSED) {
                t->scroll += 3;
            } else if (event.bstate & (BUTTON1_PRESSED | BUTTON1_CLICKED)) {
                int index;
                switch (ui_hit(event.y, event.x, &index)) {
                case HIT_TAB: switch_tab(index); break;
                case HIT_FIELD: t->active = index; break;
                case HIT_ROW: tapped_row(index); break;
                default: break;
                }
            }
            return true;
        }
        default:
            if (key >= KEY_F(1) && key <= KEY_F(TAB_COUNT)) {
                switch_tab((int)(key - KEY_F(1)));
                return true;
            }
            break;
        }
    } else {
        switch (key) {
        case 3: case 17: return false;  /* Ctrl-C, Ctrl-Q */
        case '\t': if (t->field_count) t->active = (t->active + 1) % t->field_count; return true;
        case '\n': case '\r': enter_pressed(); return true;
        case 18: run_action(ACT_REVEAL); return true;  /* Ctrl-R */
        case 12: clearok(curscr, TRUE); return true;  /* Ctrl-L: redraw everything */
        case 27: {  /* ESC alone: next tab. Alt+digit arrives as ESC then the digit. */
            wint_t next;
            timeout(50);
            int got = get_wch(&next);
            timeout(0);  /* the caller drains the remaining keys without waiting */
            if (got == OK && next >= '1' && next < '1' + TAB_COUNT) switch_tab((int)(next - '1'));
            else switch_tab(current + 1);
            return true;
        }
        default: break;
        }
    }
    if (active != NULL && field_key(active, status, key)) {
        t->scroll = 0;
        if (current == TAB_GEN && t->active == 0) gen_dirty = true;
    }
    return true;
}

int main(void)
{
    crc32_update(0, "", 0);  /* builds the CRC table before the worker thread can race for it */
    setup_tabs();
    ui_start();
    bool running = true;
    while (running) {
        build();
        erase();
        char clock[32];
        time_t now = time(NULL);
        struct tm local;
        localtime_r(&now, &local);
        strftime(clock, sizeof clock, "%H:%M:%S", &local);
        char title[64];
        snprintf(title, sizeof title, "\xe2\x97\x86 BITSMITH \xe2\x96\xb8 %s", TAB_NAMES[current]);
        ui_title(title, clock);
        ui_tabs(TAB_NAMES, TAB_COUNT, current);
        tab_state *t = tab();
        ui_fields(t->fields, t->field_count, t->active);
        int total = ui_rows(&list, t->scroll);
        int max_scroll = total - ui_row_lines();
        if (max_scroll < 0) max_scroll = 0;
        if (t->scroll > max_scroll) {
            t->scroll = max_scroll;
            ui_rows(&list, t->scroll);
        }
        if (now_ms() < toast_until) {
            ui_status(toast, true);
        } else {
            char hint[160];
            snprintf(hint, sizeof hint, "tap a row to copy \xc2\xb7 TAB field \xc2\xb7 ESC next tab \xc2\xb7 ^C quit%s",
                     max_scroll > 0 ? " \xc2\xb7 \xe2\x86\x91\xe2\x86\x93 scroll" : "");
            ui_status(hint, false);
        }
        refresh();
        /* Redraw often while a file is hashed or a toast fades, else once a second for the clocks. */
        timeout(atomic_load(&job.state) == JOB_RUNNING || now_ms() < toast_until ? 150 : 1000);
        wint_t key;
        int status = get_wch(&key);
        if (status == ERR) continue;
        running = handle_key(status, key);
        /* Drain keys that arrived together (a paste) before drawing again. */
        timeout(0);
        while (running && (status = get_wch(&key)) != ERR) running = handle_key(status, key);
    }
    stop_file_job();
    ui_stop();
    rows_clear(&list);
    free(list.items);
    return 0;
}
