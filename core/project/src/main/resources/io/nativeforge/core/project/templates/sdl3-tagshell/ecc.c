/*
 * The originality signature of NXP tags.
 *
 * NTAG21x and MIFARE Ultralight EV1 chips answer READ_SIG (3C 00) with 32 bytes: an ECDSA
 * signature (r, s) on the curve secp128r1, made by NXP over the chip's UID at the factory. Anyone
 * can check it with NXP's public key; a clone with a copied UID cannot sign its own UID. The UID
 * itself is the number that is signed (no hash), read as a big-endian integer.
 *
 * Plain C with 32-bit limbs, so it also builds for 32-bit ARM (no __int128). Slow but simple:
 * a check takes a few milliseconds and only runs once per tag, on the tag thread.
 */
#include "tagshell.h"

#define LIMBS 5 /* 160 bits: 128 plus room for a carry */

typedef struct {
    Uint32 w[LIMBS]; /* least significant limb first */
} Big;

typedef struct {
    Big x, y;
    bool infinity;
} Point;

/* secp128r1 (SEC 2): y^2 = x^3 + ax + b over the prime p, base point G of order n. */
static Big P, A, B, N;
static Point G;

static void big_from_hex_n(Big *out, const char *hex, size_t length)
{
    SDL_zerop(out);
    for (size_t i = 0; i < length; i++) {
        char c = hex[length - 1 - i];
        Uint32 digit = (Uint32)(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
        out->w[i / 8] |= digit << (4 * (i % 8));
    }
}

static void big_from_hex(Big *out, const char *hex)
{
    big_from_hex_n(out, hex, SDL_strlen(hex));
}

static void big_from_bytes(Big *out, const Uint8 *bytes, int length)
{
    SDL_zerop(out);
    for (int i = 0; i < length && i < 16; i++) {
        int bit = 8 * (length - 1 - i);
        out->w[bit / 32] |= (Uint32)bytes[i] << (bit % 32);
    }
}

static int big_cmp(const Big *a, const Big *b)
{
    for (int i = LIMBS - 1; i >= 0; i--) {
        if (a->w[i] != b->w[i]) return a->w[i] > b->w[i] ? 1 : -1;
    }
    return 0;
}

static bool big_zero(const Big *a)
{
    for (int i = 0; i < LIMBS; i++) {
        if (a->w[i] != 0) return false;
    }
    return true;
}

static bool big_bit(const Big *a, int bit)
{
    return (a->w[bit / 32] >> (bit % 32)) & 1;
}

static void big_add(Big *r, const Big *a, const Big *b)
{
    Uint64 carry = 0;
    for (int i = 0; i < LIMBS; i++) {
        carry += (Uint64)a->w[i] + b->w[i];
        r->w[i] = (Uint32)carry;
        carry >>= 32;
    }
}

static void big_sub(Big *r, const Big *a, const Big *b)
{
    Uint64 borrow = 0;
    for (int i = 0; i < LIMBS; i++) {
        Uint64 d = (Uint64)a->w[i] - b->w[i] - borrow;
        r->w[i] = (Uint32)d;
        borrow = (d >> 63) & 1;
    }
}

/* Arithmetic modulo m, for numbers already below m. */
static void add_mod(Big *r, const Big *a, const Big *b, const Big *m)
{
    big_add(r, a, b);
    if (big_cmp(r, m) >= 0) big_sub(r, r, m);
}

static void sub_mod(Big *r, const Big *a, const Big *b, const Big *m)
{
    if (big_cmp(a, b) >= 0) {
        big_sub(r, a, b);
    } else {
        Big t;
        big_add(&t, a, m);
        big_sub(r, &t, b);
    }
}

static void mul_mod(Big *r, const Big *a, const Big *b, const Big *m)
{
    Big acc;
    SDL_zero(acc);
    for (int bit = 127; bit >= 0; bit--) {
        add_mod(&acc, &acc, &acc, m);
        if (big_bit(b, bit)) add_mod(&acc, &acc, a, m);
    }
    *r = acc;
}

/* a^(m-2) mod m: the inverse when m is prime (Fermat). */
static void inv_mod(Big *r, const Big *a, const Big *m)
{
    Big e, two, acc;
    big_from_hex(&two, "2");
    big_sub(&e, m, &two);
    big_from_hex(&acc, "1");
    for (int bit = 127; bit >= 0; bit--) {
        mul_mod(&acc, &acc, &acc, m);
        if (big_bit(&e, bit)) mul_mod(&acc, &acc, a, m);
    }
    *r = acc;
}

/*
 * Points are kept in Jacobian coordinates (X, Y, Z) = (x Z^2, y Z^3, Z) while multiplying, so
 * each step needs a few multiplications instead of an inverse; one inverse at the end.
 */
typedef struct {
    Big x, y, z;
    bool infinity;
} Jacobian;

static void jacobian_double(Jacobian *r, const Jacobian *p)
{
    if (p->infinity || big_zero(&p->y)) {
        r->infinity = true;
        return;
    }
    Big yy, s, m, t, z2;
    mul_mod(&yy, &p->y, &p->y, &P);  /* Y^2 */
    mul_mod(&s, &p->x, &yy, &P);
    add_mod(&s, &s, &s, &P);
    add_mod(&s, &s, &s, &P);         /* S = 4 X Y^2 */
    mul_mod(&z2, &p->z, &p->z, &P);
    mul_mod(&z2, &z2, &z2, &P);      /* Z^4 */
    mul_mod(&t, &A, &z2, &P);        /* a Z^4 */
    mul_mod(&m, &p->x, &p->x, &P);
    Big m3;
    add_mod(&m3, &m, &m, &P);
    add_mod(&m3, &m3, &m, &P);
    add_mod(&m, &m3, &t, &P);        /* M = 3 X^2 + a Z^4 */
    Jacobian out = {0};
    mul_mod(&t, &m, &m, &P);
    sub_mod(&t, &t, &s, &P);
    sub_mod(&out.x, &t, &s, &P);     /* X' = M^2 - 2S */
    mul_mod(&yy, &yy, &yy, &P);      /* Y^4 */
    add_mod(&yy, &yy, &yy, &P);
    add_mod(&yy, &yy, &yy, &P);
    add_mod(&yy, &yy, &yy, &P);      /* 8 Y^4 */
    sub_mod(&t, &s, &out.x, &P);
    mul_mod(&t, &m, &t, &P);
    sub_mod(&out.y, &t, &yy, &P);    /* Y' = M (S - X') - 8 Y^4 */
    mul_mod(&t, &p->y, &p->z, &P);
    add_mod(&out.z, &t, &t, &P);     /* Z' = 2 Y Z */
    *r = out;
}

/* p (Jacobian) + q (affine). */
static void jacobian_add(Jacobian *r, const Jacobian *p, const Point *q)
{
    if (q->infinity) {
        *r = *p;
        return;
    }
    if (p->infinity) {
        r->x = q->x;
        r->y = q->y;
        big_from_hex(&r->z, "1");
        r->infinity = false;
        return;
    }
    Big z2, u2, s2, h, rr, hh, hhh, t;
    mul_mod(&z2, &p->z, &p->z, &P);
    mul_mod(&u2, &q->x, &z2, &P);       /* U2 = x2 Z1^2 */
    mul_mod(&s2, &z2, &p->z, &P);
    mul_mod(&s2, &q->y, &s2, &P);       /* S2 = y2 Z1^3 */
    sub_mod(&h, &u2, &p->x, &P);        /* H = U2 - X1 */
    sub_mod(&rr, &s2, &p->y, &P);       /* R = S2 - Y1 */
    if (big_zero(&h)) {
        if (big_zero(&rr)) jacobian_double(r, p);
        else r->infinity = true;
        return;
    }
    Jacobian out = {0};
    mul_mod(&hh, &h, &h, &P);
    mul_mod(&hhh, &hh, &h, &P);
    Big v;
    mul_mod(&v, &p->x, &hh, &P);        /* X1 H^2 */
    mul_mod(&t, &rr, &rr, &P);
    sub_mod(&t, &t, &hhh, &P);
    sub_mod(&t, &t, &v, &P);
    sub_mod(&out.x, &t, &v, &P);        /* X3 = R^2 - H^3 - 2 X1 H^2 */
    sub_mod(&t, &v, &out.x, &P);
    mul_mod(&t, &rr, &t, &P);
    mul_mod(&v, &p->y, &hhh, &P);
    sub_mod(&out.y, &t, &v, &P);        /* Y3 = R (X1 H^2 - X3) - Y1 H^3 */
    mul_mod(&out.z, &p->z, &h, &P);     /* Z3 = Z1 H */
    *r = out;
}

static void to_affine(Point *r, const Jacobian *p)
{
    if (p->infinity) {
        r->infinity = true;
        return;
    }
    Big zi, zi2, zi3;
    inv_mod(&zi, &p->z, &P);
    mul_mod(&zi2, &zi, &zi, &P);
    mul_mod(&zi3, &zi2, &zi, &P);
    mul_mod(&r->x, &p->x, &zi2, &P);
    mul_mod(&r->y, &p->y, &zi3, &P);
    r->infinity = false;
}

static void point_mul(Jacobian *r, const Big *k, const Point *p)
{
    Jacobian acc = {.infinity = true};
    for (int bit = 127; bit >= 0; bit--) {
        jacobian_double(&acc, &acc);
        if (big_bit(k, bit)) jacobian_add(&acc, &acc, p);
    }
    *r = acc;
}

static void curve_init(void)
{
    static bool ready = false;
    if (ready) return;
    big_from_hex(&P, "FFFFFFFDFFFFFFFFFFFFFFFFFFFFFFFF");
    big_from_hex(&A, "FFFFFFFDFFFFFFFFFFFFFFFFFFFFFFFC");
    big_from_hex(&B, "E87579C11079F43DD824993C2CEE5ED3");
    big_from_hex(&N, "FFFFFFFE0000000075A30D1B9038A115");
    big_from_hex(&G.x, "161FF7528B899B2D0C28607CA52C5B86");
    big_from_hex(&G.y, "CF5AC8395BAFEB13C02DA292DDED7A83");
    G.infinity = false;
    ready = true;
}

/* ECDSA verification: with w = s^-1, the x of (e*w)G + (r*w)Q must equal r (mod n). */
static bool ecdsa_verify(const char *key_hex, const Uint8 *message, int length, const Uint8 signature[32])
{
    curve_init();
    Point q = {0};
    big_from_hex_n(&q.x, key_hex, 32);
    big_from_hex_n(&q.y, key_hex + 32, 32);
    Big r, s, e, w, u1, u2;
    big_from_bytes(&r, signature, 16);
    big_from_bytes(&s, signature + 16, 16);
    if (big_zero(&r) || big_zero(&s) || big_cmp(&r, &N) >= 0 || big_cmp(&s, &N) >= 0) return false;
    big_from_bytes(&e, message, length);
    if (big_cmp(&e, &N) >= 0) big_sub(&e, &e, &N);
    inv_mod(&w, &s, &N);
    mul_mod(&u1, &e, &w, &N);
    mul_mod(&u2, &r, &w, &N);
    Jacobian a, b, total;
    Point b_affine, sum;
    point_mul(&a, &u1, &G);
    point_mul(&b, &u2, &q);
    to_affine(&b_affine, &b);
    jacobian_add(&total, &a, &b_affine);
    to_affine(&sum, &total);
    if (sum.infinity) return false;
    Big x = sum.x;
    if (big_cmp(&x, &N) >= 0) big_sub(&x, &x, &N);
    return big_cmp(&x, &r) == 0;
}

/* NXP's published public keys (uncompressed, without the leading 04). */
static const struct {
    const char *name;
    const char *key;
} nxp_keys[] = {
    {"NTAG21x", "494E1A386D3D3CFE3DC10E5DE68A499B1C202DB5B132393E89ED19FE5BE8BC61"},
    {"Ultralight EV1", "90933BDCD6E99B4E255E3DA55389A827564E11718E017292FAF23226A96614B8"},
};

const char *signature_check(const Uint8 *uid, int uid_length, const Uint8 signature[32])
{
    bool blank = true;
    for (int i = 0; i < 32; i++) {
        if (signature[i] != 0) blank = false;
    }
    if (blank || uid_length <= 0 || uid_length > 16) return NULL;
    for (size_t i = 0; i < SDL_arraysize(nxp_keys); i++) {
        if (ecdsa_verify(nxp_keys[i].key, uid, uid_length, signature)) return nxp_keys[i].name;
    }
    return NULL;
}
