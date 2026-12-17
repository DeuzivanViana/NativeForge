/*
 * 64-bit modular arithmetic for qnum.pyx. Cython reads these through `cdef extern`, so the
 * fast path is plain C: one 128-bit multiply where the compiler has it (arm64, x86_64), and
 * an overflow-free double-and-add elsewhere (32-bit ARM has no __int128).
 */
#ifndef QUANTA_MULMOD_H
#define QUANTA_MULMOD_H

#include <stdint.h>

static inline uint64_t qm_addmod(uint64_t a, uint64_t b, uint64_t m) {
    /* a, b < m: a + b may not fit, a - (m - b) never wraps the wrong way. */
    return a >= m - b ? a - (m - b) : a + b;
}

static inline uint64_t qm_mulmod(uint64_t a, uint64_t b, uint64_t m) {
#ifdef __SIZEOF_INT128__
    return (uint64_t)((unsigned __int128)a * b % m);
#else
    uint64_t r = 0;
    a %= m;
    b %= m;
    if (m < (UINT64_C(1) << 32)) return a * b % m;
    while (b) {
        if (b & 1) r = qm_addmod(r, a, m);
        a = qm_addmod(a, a, m);
        b >>= 1;
    }
    return r;
#endif
}

static inline uint64_t qm_powmod(uint64_t base, uint64_t e, uint64_t m) {
    uint64_t r = 1 % m;
    base %= m;
    while (e) {
        if (e & 1) r = qm_mulmod(r, base, m);
        base = qm_mulmod(base, base, m);
        e >>= 1;
    }
    return r;
}

#endif
