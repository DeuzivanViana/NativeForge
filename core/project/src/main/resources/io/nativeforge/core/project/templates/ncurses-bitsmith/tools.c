/*
 * Random data, passwords, UUIDs, number and date parsing, and the self-test that checks every
 * algorithm of Bitsmith against the published test vectors.
 */
#define _GNU_SOURCE  /* timegm on glibc */
#include "bitsmith.h"

#include <ctype.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

/* ---------------------------------------------------------------- randomness */

void random_bytes(void *out, size_t size)
{
#if defined(__ANDROID__) || defined(__APPLE__) || defined(__OpenBSD__) || defined(__FreeBSD__)
    arc4random_buf(out, size);  /* the kernel's CSPRNG, never blocks */
#else
    static int fd = -1;
    if (fd < 0) fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    uint8_t *p = out;
    while (size > 0) {
        ssize_t got = fd >= 0 ? read(fd, p, size) : -1;
        if (got <= 0) abort();  /* no randomness: refuse to make weak keys */
        p += got;
        size -= (size_t)got;
    }
#endif
}

uint32_t random_below(uint32_t bound)
{
    if (bound < 2) return 0;
    /* Reject the top values that would make some results more likely than others. */
    uint32_t limit = UINT32_MAX - UINT32_MAX % bound;
    for (;;) {
        uint32_t value;
        random_bytes(&value, sizeof value);
        if (value < limit) return value % bound;
    }
}

static void uuid_format(char out[37], const uint8_t b[16])
{
    snprintf(out, 37, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
}

void uuid_v4(char out[37])
{
    uint8_t b[16];
    random_bytes(b, sizeof b);
    b[6] = (b[6] & 0x0f) | 0x40;  /* version 4 */
    b[8] = (b[8] & 0x3f) | 0x80;  /* RFC 9562 variant */
    uuid_format(out, b);
}

void uuid_v7(char out[37], uint64_t unix_ms)
{
    uint8_t b[16];
    random_bytes(b, sizeof b);
    for (int i = 0; i < 6; i++) b[i] = (uint8_t)(unix_ms >> (40 - 8 * i));
    b[6] = (b[6] & 0x0f) | 0x70;
    b[8] = (b[8] & 0x3f) | 0x80;
    uuid_format(out, b);
}

/* ---------------------------------------------------------------- passwords */

static const char LOWER[] = "abcdefghijklmnopqrstuvwxyz";
static const char UPPER[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char DIGITS[] = "0123456789";
/* No quotes, backslash or backtick: the password survives being pasted into a shell or JSON. */
static const char SYMBOLS[] = "!#$%&()*+,-./:;<=>?@[]^_{|}~";
static const char LOOKALIKES[] = "Il1O0o|";

static size_t class_pool(char *pool, const char *set, bool skip_lookalikes)
{
    size_t n = 0;
    for (const char *p = set; *p; p++) {
        if (skip_lookalikes && strchr(LOOKALIKES, *p) != NULL) continue;
        pool[n++] = *p;
    }
    pool[n] = '\0';
    return n;
}

double password_generate(char *out, int length, int classes)
{
    if ((classes & (CHARSET_LOWER | CHARSET_UPPER | CHARSET_DIGITS | CHARSET_SYMBOLS)) == 0) classes |= CHARSET_LOWER;
    bool skip = classes & CHARSET_NO_LOOKALIKES;
    char sets[4][64];
    int used[4] = { CHARSET_LOWER, CHARSET_UPPER, CHARSET_DIGITS, CHARSET_SYMBOLS };
    const char *sources[4] = { LOWER, UPPER, DIGITS, SYMBOLS };
    char pool[160] = "";
    int wanted = 0;
    for (int i = 0; i < 4; i++) {
        sets[i][0] = '\0';
        if (!(classes & used[i])) continue;
        class_pool(sets[i], sources[i], skip);
        strcat(pool, sets[i]);
        wanted++;
    }
    size_t pool_size = strlen(pool);
    if (length < wanted) length = wanted;
    /* Draw whole passwords until one has every class: still uniform over the valid ones. */
    for (int attempt = 0; attempt < 1000; attempt++) {
        for (int i = 0; i < length; i++) out[i] = pool[random_below((uint32_t)pool_size)];
        out[length] = '\0';
        bool ok = true;
        for (int s = 0; s < 4 && ok; s++) {
            if (sets[s][0] != '\0' && strpbrk(out, sets[s]) == NULL) ok = false;
        }
        if (ok) break;
    }
    return length * log2((double)pool_size);
}

static bool contains_ci(const char *haystack, const char *needle)
{
    size_t n = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        if (strncasecmp(p, needle, n) == 0) return true;
    }
    return false;
}

strength password_strength(const char *password)
{
    strength s = { 0, 0, "empty", "" };
    size_t length = utf8_length(password);
    if (length == 0) return s;
    bool lower = false, upper = false, digit = false, symbol = false, other = false;
    for (const unsigned char *p = (const unsigned char *)password; *p; p++) {
        if (*p >= 0x80) other = true;
        else if (islower(*p)) lower = true;
        else if (isupper(*p)) upper = true;
        else if (isdigit(*p)) digit = true;
        else symbol = true;
    }
    s.pool = lower * 26 + upper * 26 + digit * 10 + symbol * 33 + other * 100;
    s.bits = length * log2((double)s.pool);

    /* Patterns that cracking tools try first cost most of their apparent entropy. */
    static const char *const common[] = {
        "password", "passw0rd", "qwerty", "123456", "111111", "abc123", "letmein", "admin", "welcome",
        "iloveyou", "monkey", "dragon", "master", "senha", "login", "princess", "football", "secret",
    };
    size_t notes = 0;
    for (size_t i = 0; i < sizeof common / sizeof common[0]; i++) {
        if (contains_ci(password, common[i])) {
            s.bits -= 8.0 * (double)strlen(common[i]) / 2.0;
            notes += (size_t)snprintf(s.notes + notes, sizeof s.notes - notes, "contains \"%s\"; ", common[i]);
            break;
        }
    }
    int runs = 0, sequences = 0;
    for (const char *p = password; p[0] && p[1] && p[2]; p++) {
        if (p[0] == p[1] && p[1] == p[2]) runs++;
        if (p[1] - p[0] == 1 && p[2] - p[1] == 1) sequences++;
        if (p[0] - p[1] == 1 && p[1] - p[2] == 1) sequences++;
    }
    if (runs > 0) {
        s.bits -= runs * log2((double)s.pool);
        notes += (size_t)snprintf(s.notes + notes, sizeof s.notes - notes, "repeated characters; ");
    }
    if (sequences > 0) {
        s.bits -= sequences * log2((double)s.pool);
        notes += (size_t)snprintf(s.notes + notes, sizeof s.notes - notes, "sequences like abc/123; ");
    }
    for (const char *p = password; p[0] && p[1] && p[2] && p[3]; p++) {
        if ((p[0] == '1' && p[1] == '9') || (p[0] == '2' && p[1] == '0')) {
            if (isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3])) {
                s.bits -= 6;
                notes += (size_t)snprintf(s.notes + notes, sizeof s.notes - notes, "looks like a year; ");
                break;
            }
        }
    }
    if (length < 12) notes += (size_t)snprintf(s.notes + notes, sizeof s.notes - notes, "shorter than 12; ");
    if (notes >= 2 && notes < sizeof s.notes) s.notes[notes - 2] = '\0';
    if (s.bits < 0) s.bits = 0;
    s.verdict = s.bits < 28 ? "very weak" : s.bits < 36 ? "weak" : s.bits < 60 ? "fair" : s.bits < 80 ? "strong" : "excellent";
    return s;
}

void crack_time(char *out, size_t size, double bits, double guesses_per_second)
{
    double seconds = pow(2.0, bits - 1) / guesses_per_second;  /* on average, half the space */
    static const struct { double seconds; const char *unit; } units[] = {
        { 31557600.0 * 1e9, "billion years" }, { 31557600.0 * 1e6, "million years" }, { 31557600.0, "years" },
        { 86400.0, "days" }, { 3600.0, "hours" }, { 60.0, "minutes" }, { 1.0, "seconds" },
    };
    if (seconds < 1) {
        snprintf(out, size, "instantly");
        return;
    }
    for (size_t i = 0; i < sizeof units / sizeof units[0]; i++) {
        if (seconds >= units[i].seconds) {
            double value = seconds / units[i].seconds;
            if (value >= 1e6) snprintf(out, size, "%.1e %s", value, units[i].unit);
            else snprintf(out, size, "%.0f %s", value, units[i].unit);
            return;
        }
    }
}

/* ---------------------------------------------------------------- numbers */

bool parse_integer(const char *text, uint64_t *value, bool *negative)
{
    while (isspace((unsigned char)*text)) text++;
    *negative = false;
    if (*text == '-' || *text == '+') {
        *negative = *text == '-';
        text++;
    }
    int base = 10;
    if (text[0] == '0' && text[1] != '\0') {
        char kind = (char)tolower((unsigned char)text[1]);
        if (kind == 'x') base = 16;
        else if (kind == 'b') base = 2;
        else if (kind == 'o') base = 8;
        if (base != 10) text += 2;
    }
    uint64_t result = 0;
    int digits = 0;
    for (; *text; text++) {
        if (*text == '_' || *text == '\'' || *text == ' ') continue;  /* 1_000, 1'000, ff ff */
        int d = isdigit((unsigned char)*text) ? *text - '0'
              : isalpha((unsigned char)*text) ? tolower((unsigned char)*text) - 'a' + 10 : 99;
        if (d >= base) return false;
        if (result > (UINT64_MAX - (uint64_t)d) / (uint64_t)base) return false;  /* overflow */
        result = result * (uint64_t)base + (uint64_t)d;
        digits++;
    }
    if (digits == 0) return false;
    if (*negative && result > (uint64_t)INT64_MAX + 1) return false;
    *value = *negative ? (uint64_t)0 - result : result;  /* two's complement, as the CPU stores it */
    return true;
}

void format_binary(char *out, size_t size, uint64_t value, int bits)
{
    size_t n = 0;
    for (int i = bits - 1; i >= 0 && n + 2 < size; i--) {
        out[n++] = (value >> i & 1) ? '1' : '0';
        if (i > 0 && i % 4 == 0) out[n++] = ' ';
    }
    out[n] = '\0';
}

/* ---------------------------------------------------------------- dates */

static int read_digits(const char **p, int count)
{
    int value = 0;
    for (int i = 0; i < count; i++) {
        if (!isdigit((unsigned char)**p)) return -1;
        value = value * 10 + (*(*p)++ - '0');
    }
    return value;
}

bool parse_time(const char *text, int64_t *unix_ns, char *how, size_t how_size)
{
    while (isspace((unsigned char)*text)) text++;
    const char *p = text;
    /* An ISO 8601 date: YYYY-MM-DD, optionally THH:MM[:SS[.fff]] and Z or an offset. */
    if (strlen(p) >= 10 && p[4] == '-' && p[7] == '-') {
        struct tm tm = { 0 };
        int year = read_digits(&p, 4); p++;
        int month = read_digits(&p, 2); p++;
        int day = read_digits(&p, 2);
        if (year < 0 || month < 1 || month > 12 || day < 1 || day > 31) return false;
        tm.tm_year = year - 1900;
        tm.tm_mon = month - 1;
        tm.tm_mday = day;
        int64_t fraction_ns = 0;
        if (*p == 'T' || *p == 't' || *p == ' ') {
            p++;
            tm.tm_hour = read_digits(&p, 2);
            if (*p++ != ':') return false;
            tm.tm_min = read_digits(&p, 2);
            if (*p == ':') {
                p++;
                tm.tm_sec = read_digits(&p, 2);
                if (*p == '.' || *p == ',') {
                    p++;
                    int64_t scale = 100000000;
                    while (isdigit((unsigned char)*p)) {
                        fraction_ns += (*p++ - '0') * scale;
                        scale /= 10;
                    }
                }
            }
            if (tm.tm_hour < 0 || tm.tm_hour > 23 || tm.tm_min < 0 || tm.tm_min > 59 || tm.tm_sec < 0 || tm.tm_sec > 60) return false;
        }
        time_t seconds;
        if (*p == 'Z' || *p == 'z') {
            seconds = timegm(&tm);
            snprintf(how, how_size, "ISO 8601, UTC");
            p++;
        } else if (*p == '+' || *p == '-') {
            int sign = *p++ == '-' ? -1 : 1;
            int hours = read_digits(&p, 2), minutes = 0;
            if (*p == ':') p++;
            if (isdigit((unsigned char)*p)) minutes = read_digits(&p, 2);
            if (hours < 0 || minutes < 0) return false;
            seconds = timegm(&tm) - sign * (hours * 3600 + minutes * 60);
            snprintf(how, how_size, "ISO 8601, UTC%c%02d:%02d", sign < 0 ? '-' : '+', hours, minutes);
        } else {
            tm.tm_isdst = -1;
            seconds = mktime(&tm);  /* no zone: the phone's local time */
            snprintf(how, how_size, "ISO 8601, local time");
        }
        if (*p != '\0') return false;
        *unix_ns = (int64_t)seconds * 1000000000 + fraction_ns;
        return true;
    }
    uint64_t value;
    bool negative;
    if (!parse_integer(text, &value, &negative)) return false;
    bool hex = strstr(text, "0x") != NULL || strstr(text, "0X") != NULL;
    int64_t v = (int64_t)value;
    int64_t magnitude = v < 0 ? -v : v;
    /* Pick the unit from the size: seconds until the year 5138, then ms, us, ns. */
    if (hex || magnitude < 100000000000LL) {
        *unix_ns = v * 1000000000;
        snprintf(how, how_size, hex ? "Unix seconds (hex)" : "Unix seconds");
    } else if (magnitude < 100000000000000LL) {
        *unix_ns = v * 1000000;
        snprintf(how, how_size, "Unix milliseconds");
    } else if (magnitude < 100000000000000000LL) {
        *unix_ns = v * 1000;
        snprintf(how, how_size, "Unix microseconds");
    } else {
        *unix_ns = v;
        snprintf(how, how_size, "Unix nanoseconds");
    }
    return true;
}

/* ---------------------------------------------------------------- self-test */

typedef struct {
    hash_alg alg;
    const char *input;
    const char *digest;
} hash_vector;

static bool digest_is(const uint8_t *digest, size_t size, const char *expected, char *detail, size_t detail_size)
{
    bytes hex = { 0 };
    hex_encode(&hex, digest, size, false);
    bool ok = strcmp(hex.data, expected) == 0;
    if (!ok) snprintf(detail, detail_size, "got %.16s...", hex.data);
    bytes_free(&hex);
    return ok;
}

static void add(self_test_result *results, int *count, int max, const char *name, bool passed, const char *detail)
{
    if (*count >= max) return;
    results[*count].name = name;
    results[*count].passed = passed;
    snprintf(results[*count].detail, sizeof results[*count].detail, "%s", detail);
    (*count)++;
}

int self_test(self_test_result *results, int max)
{
    int count = 0;
    char detail[96];
    static const hash_vector vectors[] = {
        { HASH_MD5, "", "d41d8cd98f00b204e9800998ecf8427e" },
        { HASH_MD5, "message digest", "f96b697d7cb7938d525a2f31aaf161d0" },
        { HASH_SHA1, "abc", "a9993e364706816aba3e25717850c26c9cd0d89d" },
        { HASH_SHA1, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "84983e441c3bd26ebaae4aa1f95129e5e54670f1" },
        { HASH_SHA224, "abc", "23097d223405d8228642a477bda255b32aadbce4bda0b3f7e36c9da7" },
        { HASH_SHA256, "", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" },
        { HASH_SHA256, "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" },
        { HASH_SHA384, "abc", "cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7" },
        { HASH_SHA512, "abc", "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f" },
    };
    static const char *const names[] = {
        "MD5 \"\" (RFC 1321)", "MD5 \"message digest\"", "SHA-1 \"abc\" (FIPS 180)", "SHA-1 two blocks",
        "SHA-224 \"abc\"", "SHA-256 \"\"", "SHA-256 two blocks", "SHA-384 \"abc\"", "SHA-512 \"abc\"",
    };
    uint8_t digest[HASH_MAX_DIGEST];
    for (size_t i = 0; i < sizeof vectors / sizeof vectors[0]; i++) {
        detail[0] = '\0';
        hash_buffer(vectors[i].alg, vectors[i].input, strlen(vectors[i].input), digest);
        add(results, &count, max, names[i], digest_is(digest, hash_digest_size(vectors[i].alg), vectors[i].digest, detail, sizeof detail), detail);
    }

    /* One million 'a' fed in odd-sized pieces: exercises the buffering across blocks. */
    {
        hash_ctx ctx;
        hash_init(&ctx, HASH_SHA256);
        char chunk[997];
        memset(chunk, 'a', sizeof chunk);
        size_t left = 1000000;
        while (left > 0) {
            size_t n = left < sizeof chunk ? left : sizeof chunk;
            hash_update(&ctx, chunk, n);
            left -= n;
        }
        hash_final(&ctx, digest);
        detail[0] = '\0';
        add(results, &count, max, "SHA-256 1M x 'a', streamed", digest_is(digest, 32, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", detail, sizeof detail), detail);
    }

    static const char jefe_data[] = "what do ya want for nothing?";
    struct { hash_alg alg; const char *name; const char *mac; } macs[] = {
        { HASH_MD5, "HMAC-MD5 (RFC 2104)", "750c783e6ab0b503eaa86e310a5db738" },
        { HASH_SHA1, "HMAC-SHA1 (RFC 2202)", "effcdf6ae5eb2fa2d27416d5f184df9c259a7c79" },
        { HASH_SHA256, "HMAC-SHA256 (RFC 4231 #2)", "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843" },
        { HASH_SHA512, "HMAC-SHA512 (RFC 4231 #2)", "164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea2505549758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737" },
    };
    for (size_t i = 0; i < sizeof macs / sizeof macs[0]; i++) {
        hmac(macs[i].alg, "Jefe", 4, jefe_data, strlen(jefe_data), digest);
        detail[0] = '\0';
        add(results, &count, max, macs[i].name, digest_is(digest, hash_digest_size(macs[i].alg), macs[i].mac, detail, sizeof detail), detail);
    }
    {
        uint8_t key[131];
        memset(key, 0xaa, sizeof key);
        const char *data = "Test Using Larger Than Block-Size Key - Hash Key First";
        hmac(HASH_SHA256, key, sizeof key, data, strlen(data), digest);
        detail[0] = '\0';
        add(results, &count, max, "HMAC-SHA256 long key (#6)", digest_is(digest, 32, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", detail, sizeof detail), detail);
    }

    uint32_t crc = crc32_update(0, "123456789", 9);
    snprintf(detail, sizeof detail, "%08x", crc);
    add(results, &count, max, "CRC-32 \"123456789\"", crc == 0xcbf43926u, detail);
    uint32_t adler = adler32_update(1, "Wikipedia", 9);
    snprintf(detail, sizeof detail, "%08x", adler);
    add(results, &count, max, "Adler-32 \"Wikipedia\"", adler == 0x11e60398u, detail);

    /* RFC 4648 section 10. */
    bytes b = { 0 };
    static const char *const plain[] = { "", "f", "fo", "foo", "foob", "fooba", "foobar" };
    static const char *const b64[] = { "", "Zg==", "Zm8=", "Zm9v", "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy" };
    static const char *const b32[] = { "", "MY======", "MZXQ====", "MZXW6===", "MZXW6YQ=", "MZXW6YTB", "MZXW6YTBOI======" };
    bool b64_ok = true, b32_ok = true;
    for (int i = 0; i < 7; i++) {
        bytes_clear(&b);
        base64_encode(&b, (const uint8_t *)plain[i], strlen(plain[i]), false);
        b64_ok &= strcmp(b.data ? b.data : "", b64[i]) == 0;
        b64_ok &= base64_decode(&b, b64[i]) && strcmp(b.data ? b.data : "", plain[i]) == 0;
        bytes_clear(&b);
        base32_encode(&b, (const uint8_t *)plain[i], strlen(plain[i]));
        b32_ok &= strcmp(b.data ? b.data : "", b32[i]) == 0;
        b32_ok &= base32_decode(&b, b32[i]) && strcmp(b.data ? b.data : "", plain[i]) == 0;
    }
    add(results, &count, max, "Base64 (RFC 4648 #10)", b64_ok, "");
    add(results, &count, max, "Base32 (RFC 4648 #10)", b32_ok, "");
    bool url_ok = url_decode(&b, "a%20b+c%2F") && strcmp(b.data, "a b c/") == 0;
    bytes_clear(&b);
    url_encode(&b, (const uint8_t *)"a b/~", 5);
    url_ok &= strcmp(b.data, "a%20b%2F~") == 0;
    add(results, &count, max, "URL encoding", url_ok, "");
    bytes_free(&b);

    /* RFC 4226 appendix D and RFC 6238 appendix B. */
    const uint8_t *s20 = (const uint8_t *)"12345678901234567890";
    const uint8_t *s32 = (const uint8_t *)"12345678901234567890123456789012";
    const uint8_t *s64 = (const uint8_t *)"1234567890123456789012345678901234567890123456789012345678901234";
    bool hotp_ok = hotp(HASH_SHA1, s20, 20, 0, 6) == 755224 && hotp(HASH_SHA1, s20, 20, 9, 6) == 520489;
    add(results, &count, max, "HOTP (RFC 4226)", hotp_ok, "");
    struct { hash_alg alg; const uint8_t *secret; size_t size; uint64_t time; uint32_t code; } totps[] = {
        { HASH_SHA1, s20, 20, 59, 94287082 },
        { HASH_SHA256, s32, 32, 59, 46119246 },
        { HASH_SHA512, s64, 64, 59, 90693936 },
        { HASH_SHA1, s20, 20, 1111111109, 7081804 },
        { HASH_SHA1, s20, 20, 20000000000ULL, 65353130 },
    };
    bool totp_ok = true;
    for (size_t i = 0; i < sizeof totps / sizeof totps[0]; i++) {
        totp_ok &= hotp(totps[i].alg, totps[i].secret, totps[i].size, totps[i].time / 30, 8) == totps[i].code;
    }
    add(results, &count, max, "TOTP SHA-1/256/512 (RFC 6238)", totp_ok, "");

    char uuid[37];
    uuid_v7(uuid, 0x017f22e279b0ULL);
    add(results, &count, max, "UUID v7 layout (RFC 9562)", strncmp(uuid, "017f22e2-79b0-7", 15) == 0 && strchr("89ab", uuid[19]) != NULL, uuid);

    bytes json = { 0 };
    bool json_ok = json_pretty(&json, "{\"a\":[1,2,{\"b\":\"x\\\"y\"}],\"c\":true}", 33) &&
                   strcmp(json.data, "{\n  \"a\": [\n    1,\n    2,\n    {\n      \"b\": \"x\\\"y\"\n    }\n  ],\n  \"c\": true\n}") == 0;
    json_ok &= !json_pretty(&json, "{\"a\":", 5);
    add(results, &count, max, "JSON indenter", json_ok, "");
    bytes_free(&json);

    uint64_t value;
    bool negative;
    bool numbers_ok = parse_integer("0xff", &value, &negative) && value == 255 &&
                      parse_integer("-1", &value, &negative) && value == UINT64_MAX &&
                      parse_integer("0b1010_1010", &value, &negative) && value == 0xaa &&
                      !parse_integer("18446744073709551616", &value, &negative);
    add(results, &count, max, "Integer parsing", numbers_ok, "");

    int64_t ns;
    char how[48];
    bool dates_ok = parse_time("2026-12-14T10:30:00Z", &ns, how, sizeof how) && ns == 1797244200LL * 1000000000 &&
                    parse_time("2026-12-14T12:30:00+02:00", &ns, how, sizeof how) && ns == 1797244200LL * 1000000000 &&
                    parse_time("1797244200000", &ns, how, sizeof how) && ns == 1797244200LL * 1000000000;
    add(results, &count, max, "ISO 8601 and Unix dates", dates_ok, "");
    return count;
}
