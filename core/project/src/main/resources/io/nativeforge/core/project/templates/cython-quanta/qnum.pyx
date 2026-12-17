# cython: language_level=3, boundscheck=False, wraparound=False, cdivision=True
"""
Number theory for Quanta: primality, factorization and prime sieves.

Numbers that fit in 64 bits take a C path (typed `uint64_t`, no GIL, the modular multiply
from mulmod.h). Larger ones fall back to Python integers, which have no size limit; the
algorithms are the same, only slower. Long loops poll host_interrupted() so Ctrl-C stops them.
"""
from libc.stdint cimport uint64_t, uint8_t
from libc.string cimport memset
from libc.stdlib cimport malloc, free
from math import gcd, isqrt

cdef extern from "mulmod.h" nogil:
    uint64_t qm_mulmod(uint64_t a, uint64_t b, uint64_t m)
    uint64_t qm_powmod(uint64_t b, uint64_t e, uint64_t m)
    uint64_t qm_addmod(uint64_t a, uint64_t b, uint64_t m)

cdef extern from "host.h" nogil:
    uint64_t host_now_ns()
    int host_interrupted()


class Interrupted(Exception):
    """Ctrl-C during a long computation."""


cdef inline void check_interrupt() except *:
    if host_interrupted():
        raise Interrupted()


def check_interrupt_py():
    """check_interrupt() for the other modules."""
    check_interrupt()


# Bases that make Miller-Rabin exact below 3.3e24 (Sorenson and Webster, 2015).
cdef uint64_t[12] BASES_U64 = [2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37]
DETERMINISTIC_LIMIT = 3317044064679887385961981
BASES_BIG = (2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41)
cdef uint64_t U64_MAX = <uint64_t>0xFFFFFFFFFFFFFFFF

SMALL_PRIMES = []          # primes below 2^16, for trial division


cdef void sieve_small():
    cdef int limit = 1 << 16
    cdef bytearray flags = bytearray(b"\x01") * limit
    cdef unsigned char[:] f = flags
    cdef int i, j
    f[0] = 0
    f[1] = 0
    i = 2
    while i * i < limit:
        if f[i]:
            j = i * i
            while j < limit:
                f[j] = 0
                j += i
        i += 1
    SMALL_PRIMES.extend(i for i in range(limit) if f[i])


sieve_small()
PM1_PRIMES = [p for p in SMALL_PRIMES if p <= 200_000]


# ---------------------------------------------------------------------------------------
# 64-bit path
# ---------------------------------------------------------------------------------------

cdef bint is_prime_u64(uint64_t n) noexcept nogil:
    """Deterministic Miller-Rabin for every 64-bit n."""
    cdef uint64_t d, x, a
    cdef int s, i, r
    if n < 2:
        return False
    for i in range(12):
        if n == BASES_U64[i]:
            return True
        if n % BASES_U64[i] == 0:
            return False
    d = n - 1
    s = 0
    while (d & 1) == 0:
        d >>= 1
        s += 1
    for i in range(12):
        a = BASES_U64[i]
        x = qm_powmod(a, d, n)
        if x == 1 or x == n - 1:
            continue
        for r in range(1, s):
            x = qm_mulmod(x, x, n)
            if x == n - 1:
                break
        else:
            return False
    return True


cdef inline uint64_t gcd_u64(uint64_t a, uint64_t b) noexcept nogil:
    cdef uint64_t t
    while b:
        t = a % b
        a = b
        b = t
    return a


cdef uint64_t brent_u64(uint64_t n, uint64_t c) noexcept nogil:
    """
    Pollard's rho with Brent's cycle finding and batched gcds: a nontrivial factor of the
    composite n, or n when this c failed (the caller tries another c). 0 when interrupted.
    """
    cdef uint64_t y = 2, x = 2, ys = 2, q = 1, g = 1, diff
    cdef uint64_t r = 1, k, i, m = 128, lim
    while g == 1:
        x = y
        for i in range(r):
            y = qm_addmod(qm_mulmod(y, y, n), c, n)
        k = 0
        while k < r and g == 1:
            ys = y
            lim = m if m < r - k else r - k
            for i in range(lim):
                y = qm_addmod(qm_mulmod(y, y, n), c, n)
                diff = x - y if x > y else y - x
                q = qm_mulmod(q, diff, n)
            g = gcd_u64(q, n)
            k += m
        r <<= 1
        if host_interrupted():
            return 0
    if g == n:
        g = 1
        while g == 1:
            ys = qm_addmod(qm_mulmod(ys, ys, n), c, n)
            diff = x - ys if x > ys else ys - x
            g = gcd_u64(diff, n)
    return g


cdef int factor_u64(uint64_t n, uint64_t *out, int cap) noexcept nogil:
    """
    Prime factors of n (with repeats, unsorted) into out. Returns how many, or -1 when
    interrupted. n must have no prime factor below 2^16 except those trial division removes.
    """
    cdef int count = 0, got
    cdef uint64_t d, c
    if n == 1:
        return 0
    if is_prime_u64(n):
        out[0] = n
        return 1
    c = 1
    while True:
        d = brent_u64(n, c)
        if d == 0:
            return -1
        if d != n:
            break
        c += 1
    got = factor_u64(d, out, cap)
    if got < 0:
        return -1
    count = got
    got = factor_u64(n // d, out + count, cap - count)
    if got < 0:
        return -1
    return count + got


# ---------------------------------------------------------------------------------------
# Arbitrary size
# ---------------------------------------------------------------------------------------

cdef int jacobi(object a, object n):
    cdef int result = 1
    a %= n
    while a != 0:
        while a % 2 == 0:
            a //= 2
            if n % 8 in (3, 5):
                result = -result
        a, n = n, a
        if a % 4 == 3 and n % 4 == 3:
            result = -result
        a %= n
    return result if n == 1 else 0


cdef bint strong_probable_prime(object n, object a):
    d = n - 1
    s = 0
    while d % 2 == 0:
        d //= 2
        s += 1
    x = pow(a, d, n)
    if x == 1 or x == n - 1:
        return True
    for _ in range(s - 1):
        x = x * x % n
        if x == n - 1:
            return True
    return False


cdef bint strong_lucas(object n):
    """Strong Lucas probable prime test with Selfridge's parameters (half of BPSW)."""
    r = isqrt(n)
    if r * r == n:
        return False
    D = 5
    while True:
        j = jacobi(D, n)
        if j == -1:
            break
        if j == 0 and abs(D) != n:
            return False
        D = -D - 2 if D > 0 else -D + 2
    P = 1
    Q = (1 - D) // 4
    d = n + 1
    s = 0
    while d % 2 == 0:
        d //= 2
        s += 1
    U = 1
    V = P
    Qk = Q % n
    for bit in bin(d)[3:]:
        U = U * V % n
        V = (V * V - 2 * Qk) % n
        Qk = Qk * Qk % n
        if bit == "1":
            U, V = P * U + V, D * U + P * V
            if U & 1:
                U += n
            U = (U // 2) % n
            if V & 1:
                V += n
            V = (V // 2) % n
            Qk = Qk * Q % n
    if U == 0 or V == 0:
        return True
    for _ in range(s - 1):
        V = (V * V - 2 * Qk) % n
        if V == 0:
            return True
        Qk = Qk * Qk % n
    return False


def primality(n):
    """
    (is_prime, proven): proven is False only above 3.3e24, where the answer comes from the
    Baillie-PSW test (Miller-Rabin to 13 bases plus a strong Lucas test). No composite is
    known to pass it.
    """
    n = int(n)
    if n < 2:
        return False, True
    if n <= U64_MAX:
        return bool(is_prime_u64(<uint64_t>n)), True
    for p in SMALL_PRIMES[:60]:
        if n % p == 0:
            return False, True
    for a in BASES_BIG:
        if not strong_probable_prime(n, a):
            return False, True
    if n < DETERMINISTIC_LIMIT:
        return True, True
    return strong_lucas(n), False


def is_prime(n):
    return primality(n)[0]


cdef object brent_big(object n, object c, uint64_t deadline):
    """Pollard-Brent on Python integers. n when it failed, None when time ran out."""
    y = 2
    x = 2
    ys = 2
    q = 1
    g = 1
    r = 1
    m = 256
    while g == 1:
        x = y
        for _ in range(r):
            y = (y * y + c) % n
        k = 0
        while k < r and g == 1:
            ys = y
            for _ in range(min(m, r - k)):
                y = (y * y + c) % n
                q = q * abs(x - y) % n
            g = gcd(q, n)
            k += m
            check_interrupt()
            if host_now_ns() > deadline:
                return None
        r *= 2
    if g == n:
        g = 1
        while g == 1:
            ys = (ys * ys + c) % n
            g = gcd(abs(x - ys), n)
    return g


cdef object pollard_pm1(object n, uint64_t deadline):
    """
    Pollard's p - 1, stage 1 with B1 = 200 000: finds a prime factor p when p - 1 has only
    small prime factors, however large p is. None when it finds nothing.
    """
    a = 2
    cdef long count = 0
    for p in PM1_PRIMES:
        pk = p
        while pk * p <= 200_000:
            pk *= p
        a = pow(a, pk, n)
        count += 1
        if count % 512 == 0:
            g = gcd(a - 1, n)
            if 1 < g < n:
                return g
            if g == n:
                return None
            check_interrupt()
            if host_now_ns() > deadline:
                return None
    g = gcd(a - 1, n)
    return g if 1 < g < n else None


def factorize(n, double budget_s=8.0):
    """
    Factors n. Returns (sign, factors, rest, stats): factors maps each prime to its exponent;
    rest is 1, or a composite cofactor that the time budget did not split; stats counts
    the work done by each method.
    """
    cdef uint64_t buf[128]
    cdef int count, i
    cdef uint64_t small
    cdef uint64_t deadline = host_now_ns() + <uint64_t>(budget_s * 1e9)
    n = int(n)
    if n == 0:
        raise ValueError("0 has no factorization")
    sign = -1 if n < 0 else 1
    n = abs(n)
    factors = {}
    stats = {"trial": 0, "rho64": 0, "pm1": 0, "rho": 0, "probable": False}

    def add(p, e=1):
        factors[p] = factors.get(p, 0) + e

    for p in SMALL_PRIMES:
        if p * p > n:
            break
        if n % p == 0:
            e = 0
            while n % p == 0:
                n //= p
                e += 1
            add(p, e)
            stats["trial"] += 1
    # No factor below 2^16 is left, so anything under 65537^2 (> 2^32) is prime.
    if 1 < n < (1 << 32):
        add(n)
        n = 1
    pending = [n] if n > 1 else []
    rest = 1
    while pending:
        m = pending.pop()
        if m <= U64_MAX:
            small = m
            with nogil:
                count = factor_u64(small, buf, 128)
            if count < 0:
                raise Interrupted()
            for i in range(count):
                add(buf[i])
            stats["rho64"] += max(count - 1, 0)
            continue
        prime, proven = primality(m)
        if prime:
            add(m)
            if not proven:
                stats["probable"] = True
            continue
        root = isqrt(m)
        if root * root == m:
            pending += [root, root]
            continue
        d = pollard_pm1(m, deadline)
        if d is not None:
            stats["pm1"] += 1
            pending += [d, m // d]
            continue
        c = 1
        d = m
        while d == m and c < 20:
            d = brent_big(m, c, deadline)
            if d is None:
                break
            c += 1
        if d is None or d == m:
            rest *= m
            continue
        stats["rho"] += 1
        pending += [d, m // d]
    return sign, dict(sorted(factors.items())), rest, stats


def divisor_functions(n):
    """(phi, sigma, tau, mobius) of n > 0, from its factorization."""
    sign, factors, rest, _ = factorize(n)
    if rest != 1:
        raise ValueError("could not factor %d in time" % n)
    phi = 1
    sigma = 1
    tau = 1
    mu = 1
    for p, e in factors.items():
        phi *= (p - 1) * p ** (e - 1)
        sigma *= (p ** (e + 1) - 1) // (p - 1)
        tau *= e + 1
        mu = 0 if e > 1 else -mu
    return phi, sigma, tau, mu


def next_prime(n):
    n = int(n)
    if n < 2:
        return 2
    n += 1
    if n % 2 == 0 and n != 2:
        n += 1
    while not is_prime(n):
        n += 2
        check_interrupt()
    return n


def prev_prime(n):
    n = int(n)
    if n <= 2:
        raise ValueError("there is no prime below 2")
    if n == 3:
        return 2
    n -= 1 if n % 2 == 0 else 2
    while not is_prime(n):
        n -= 2
        check_interrupt()
    return n


# ---------------------------------------------------------------------------------------
# Segmented sieve
# ---------------------------------------------------------------------------------------

cdef enum:
    SEGMENT = 1 << 16


cdef long sieve_segment(uint8_t *seg, uint64_t lo, uint64_t hi, const uint64_t *primes, long nprimes) noexcept nogil:
    """Marks seg[i] = 1 when lo + i is prime, for lo <= lo + i < hi; returns the count."""
    cdef uint64_t p, start, j
    cdef long i, count = 0
    memset(seg, 1, hi - lo)
    for i in range(nprimes):
        p = primes[i]
        if p * p >= hi:
            break
        start = (lo + p - 1) // p * p
        if start < p * p:
            start = p * p
        j = start
        while j < hi:
            seg[j - lo] = 0
            j += p
    if lo < 2:
        for j in range(lo, 2 if hi > 2 else hi):
            seg[j - lo] = 0
    for i in range(<long>(hi - lo)):
        count += seg[i]
    return count


cdef object base_primes(uint64_t hi):
    """Primes up to sqrt(hi), as a malloc'd array (caller frees) and its length."""
    cdef uint64_t limit = isqrt(hi) + 1
    cdef bytearray flags = bytearray(b"\x01") * (limit + 1)
    cdef unsigned char[:] f = flags
    cdef uint64_t i, j
    cdef long n = 0
    for i in range(2, limit + 1):
        if f[i]:
            n += 1
            j = i * i
            while j <= limit:
                f[j] = 0
                j += i
    cdef uint64_t *primes = <uint64_t *>malloc(sizeof(uint64_t) * (n + 1))
    if primes == NULL:
        raise MemoryError()
    n = 0
    for i in range(2, limit + 1):
        if f[i]:
            primes[n] = i
            n += 1
    return <size_t>primes, n


def prime_count(n):
    """pi(n), the number of primes <= n, with a segmented sieve (n up to 10^11)."""
    n = int(n)
    if n < 2:
        return 0
    if n > 10 ** 11:
        raise ValueError("pi(n) is limited to n <= 10^11 here")
    cdef uint64_t hi = <uint64_t>n + 1, lo = 0, top
    addr, np = base_primes(hi)
    cdef uint64_t *primes = <uint64_t *><size_t>addr
    cdef long nprimes = np
    cdef uint8_t *seg = <uint8_t *>malloc(SEGMENT)
    cdef long total = 0
    cdef bint stopped = False
    try:
        with nogil:
            while lo < hi:
                top = lo + SEGMENT if lo + SEGMENT < hi else hi
                total += sieve_segment(seg, lo, top, primes, nprimes)
                lo = top
                if host_interrupted():
                    stopped = True
                    break
    finally:
        free(seg)
        free(primes)
    if stopped:
        raise Interrupted()
    return total


def primes_in(a, b, int keep=400):
    """
    Primes in [a, b] (b - a up to 10^9). Returns (count, first `keep` primes, twin pairs,
    widest gap as (gap, start)).
    """
    a = max(int(a), 0)
    b = int(b)
    if b < a:
        return 0, [], 0, (0, 0)
    if b - a > 10 ** 9:
        raise ValueError("the range is limited to 10^9 numbers")
    if b >= 1 << 62:
        raise ValueError("the range must end below 2^62")
    cdef uint64_t lo = a, hi = <uint64_t>b + 1, top, j, last = 0, gap = 0, gap_at = 0
    addr, np = base_primes(hi)
    cdef uint64_t *primes = <uint64_t *><size_t>addr
    cdef long nprimes = np
    cdef uint8_t *seg = <uint8_t *>malloc(SEGMENT)
    cdef long total = 0, twins = 0
    found = []
    try:
        while lo < hi:
            top = lo + SEGMENT if lo + SEGMENT < hi else hi
            with nogil:
                total += sieve_segment(seg, lo, top, primes, nprimes)
            for j in range(top - lo):
                if seg[j]:
                    if last:
                        if lo + j - last == 2:
                            twins += 1
                        if lo + j - last > gap:
                            gap = lo + j - last
                            gap_at = last
                    last = lo + j
                    if len(found) < keep:
                        found.append(lo + j)
            lo = top
            check_interrupt()
    finally:
        free(seg)
        free(primes)
    return total, found, twins, (gap, gap_at)
