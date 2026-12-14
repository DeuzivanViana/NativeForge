/*
 * Bitsmith: a crypto and encoding bench for the terminal.
 *
 * crypto.c  hashes (MD5, SHA-1, SHA-2, CRC-32) and HMAC, written from the standards
 * codec.c   Base64, Base32, hex, URL encoding, HOTP/TOTP, JSON pretty printing
 * tools.c   random data, passwords, UUIDs, numbers, dates, the self-test
 * ui.c      ncurses screen: tabs, input fields, result rows, copy to the clipboard
 * main.c    the eight tabs and the event loop
 *
 * Nothing here depends on ncurses except ui.c and main.c, so crypto.c, codec.c and tools.c
 * also build on a computer (for example to check them against the RFC test vectors).
 */
#ifndef BITSMITH_H
#define BITSMITH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/* ------------------------------------------------------------------ crypto.c */

typedef enum { HASH_MD5, HASH_SHA1, HASH_SHA224, HASH_SHA256, HASH_SHA384, HASH_SHA512, HASH_COUNT } hash_alg;

#define HASH_MAX_DIGEST 64
#define HASH_MAX_BLOCK 128

typedef struct {
    hash_alg alg;
    uint64_t length;            /* bytes hashed so far */
    union {
        uint32_t w32[8];
        uint64_t w64[8];
    } state;
    uint8_t buffer[HASH_MAX_BLOCK];
    size_t used;                /* bytes waiting in buffer */
} hash_ctx;

const char *hash_name(hash_alg alg);
size_t hash_digest_size(hash_alg alg);
size_t hash_block_size(hash_alg alg);
void hash_init(hash_ctx *ctx, hash_alg alg);
void hash_update(hash_ctx *ctx, const void *data, size_t size);
void hash_final(hash_ctx *ctx, uint8_t *digest);
void hash_buffer(hash_alg alg, const void *data, size_t size, uint8_t *digest);
/* HMAC (RFC 2104) with any of the hashes; out gets hash_digest_size(alg) bytes. */
void hmac(hash_alg alg, const void *key, size_t key_size, const void *data, size_t size, uint8_t *out);

/* CRC-32 as in zip, PNG and Ethernet (reflected 0xEDB88320). Start with crc = 0. */
uint32_t crc32_update(uint32_t crc, const void *data, size_t size);
/* Adler-32 as in zlib. Start with adler = 1. */
uint32_t adler32_update(uint32_t adler, const void *data, size_t size);

/* ------------------------------------------------------------------ codec.c */

/* A growable byte string; data is always followed by a '\0' that size does not count. */
typedef struct {
    char *data;
    size_t size;
    size_t capacity;
} bytes;

void bytes_free(bytes *b);
void bytes_clear(bytes *b);
void bytes_append(bytes *b, const void *data, size_t size);
void bytes_appendf(bytes *b, const char *format, ...) __attribute__((format(printf, 2, 3)));

void hex_encode(bytes *out, const uint8_t *data, size_t size, bool upper);
/* Spaces, ':' and '-' between digits and a leading 0x are accepted. False on anything else. */
bool hex_decode(bytes *out, const char *text);
void base64_encode(bytes *out, const uint8_t *data, size_t size, bool url);
/* Standard and URL alphabets, with or without '=' padding; whitespace is skipped. */
bool base64_decode(bytes *out, const char *text);
void base32_encode(bytes *out, const uint8_t *data, size_t size);
/* RFC 4648 alphabet, case-insensitive, padding and spaces optional (as in TOTP secrets). */
bool base32_decode(bytes *out, const char *text);
void url_encode(bytes *out, const uint8_t *data, size_t size);
bool url_decode(bytes *out, const char *text);

/* True when the bytes are valid UTF-8 text without control characters (tab and newline allowed). */
bool is_printable_utf8(const uint8_t *data, size_t size);
/* Number of code points in valid UTF-8 (bytes that are not continuation bytes). */
size_t utf8_length(const char *text);

/* HOTP (RFC 4226) with SHA-1, SHA-256 or SHA-512; TOTP (RFC 6238) is hotp(secret, time / step). */
uint32_t hotp(hash_alg alg, const uint8_t *secret, size_t size, uint64_t counter, int digits);

/* Indents JSON for reading. Returns false (and copies the text) if it is not valid JSON. */
bool json_pretty(bytes *out, const char *json, size_t size);

/* ------------------------------------------------------------------ tools.c */

void random_bytes(void *out, size_t size);
/* Uniform in [0, bound) without modulo bias. */
uint32_t random_below(uint32_t bound);

void uuid_v4(char out[37]);
/* Version 7: 48-bit Unix time in ms, then random bits, so they sort by creation time. */
void uuid_v7(char out[37], uint64_t unix_ms);

enum { CHARSET_LOWER = 1, CHARSET_UPPER = 2, CHARSET_DIGITS = 4, CHARSET_SYMBOLS = 8, CHARSET_NO_LOOKALIKES = 16 };
/* Fills out (length + 1 bytes) with a password using at least one character of each chosen
 * class. Returns the entropy in bits (log2 of the number of possible passwords, roughly). */
double password_generate(char *out, int length, int classes);
/* An estimate for a password someone typed: character pool, length and common weaknesses. */
typedef struct {
    double bits;
    int pool;                   /* size of the character pool its characters come from */
    const char *verdict;        /* "very weak" ... "excellent" */
    char notes[160];            /* what lowered the score */
} strength;
strength password_strength(const char *password);
/* "instantly", "3 hours", "4e12 years": time to try half of 2^bits at guesses_per_second. */
void crack_time(char *out, size_t size, double bits, double guesses_per_second);

/* Integers as people type them: 255, -1, 0xff, 0b1010, 0o17, 1_000_000. */
bool parse_integer(const char *text, uint64_t *value, bool *negative);
/* "1010 1111" style binary of the lowest `bits` bits, grouped by 4. */
void format_binary(char *out, size_t size, uint64_t value, int bits);

/* Accepts a Unix time in s, ms, us or ns (picked by magnitude), 0x hex seconds, or an ISO 8601
 * date ("2026-12-14", "2026-12-14T10:30", "...:05Z", "...+02:00"). Result in ns since 1970. */
bool parse_time(const char *text, int64_t *unix_ns, char *how, size_t how_size);

typedef struct {
    const char *name;
    bool passed;
    char detail[96];
} self_test_result;
/* Runs every known-answer test; returns the number of results written (at most max). */
int self_test(self_test_result *results, int max);

#endif
