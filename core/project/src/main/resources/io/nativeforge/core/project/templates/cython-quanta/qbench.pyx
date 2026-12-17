# cython: language_level=3, boundscheck=False, wraparound=False, cdivision=True
"""
Why Cython: one algorithm three ways, timed on this phone.

The task is the Collatz problem: for every n below a limit, count the steps of
n -> n/2 (even) or 3n+1 (odd) until 1, and report the n with the longest chain.

1. Interpreted: the Python source below, compiled to bytecode at run time and run by CPython.
2. Cython, untyped: the same code compiled to C, but every value is still a Python object.
3. Cython, typed: C integers and no GIL; what `cdef` buys.
All three work in chunks, so Ctrl-C stops them between chunks.
"""
cimport cython
from libc.stdint cimport uint64_t
import qnum

cdef extern from "host.h" nogil:
    uint64_t host_now_ns()
    int host_interrupted()

CHUNK = 4096

PYTHON_SOURCE = '''
def collatz_chunk(start, stop, best, best_n):
    for n in range(start, stop):
        x = n
        steps = 0
        while x != 1:
            x = x // 2 if x % 2 == 0 else 3 * x + 1
            steps += 1
        if steps > best:
            best = steps
            best_n = n
    return best, best_n
'''


@cython.infer_types(False)
def collatz_untyped(start, stop, best, best_n):
    for n in range(start, stop):
        x = n
        steps = 0
        while x != 1:
            x = x // 2 if x % 2 == 0 else 3 * x + 1
            steps += 1
        if steps > best:
            best = steps
            best_n = n
    return best, best_n


cdef void collatz_typed(uint64_t start, uint64_t stop, long *best, uint64_t *best_n) noexcept nogil:
    cdef uint64_t n, x
    cdef long steps
    for n in range(start, stop):
        x = n
        steps = 0
        while x != 1:
            x = (x >> 1) if (x & 1) == 0 else 3 * x + 1
            steps += 1
        if steps > best[0]:
            best[0] = steps
            best_n[0] = n


def typed_chunk(uint64_t start, uint64_t stop, long best, uint64_t best_n):
    with nogil:
        collatz_typed(start, stop, &best, &best_n)
    return best, best_n


def run_variant(chunk_fn, long limit):
    """(seconds, (steps, n)) for one variant, polling Ctrl-C between chunks."""
    cdef uint64_t t0 = host_now_ns()
    best, best_n = 0, 1
    for start in range(1, limit, CHUNK):
        best, best_n = chunk_fn(start, min(start + CHUNK, limit), best, best_n)
        if host_interrupted():
            raise qnum.Interrupted()
    return (host_now_ns() - t0) / 1e9, (best, best_n)


def variants():
    namespace = {}
    exec(compile(PYTHON_SOURCE, "<interpreted>", "exec"), namespace)
    return [
        ("Python, interpreted", namespace["collatz_chunk"]),
        ("Cython, untyped", collatz_untyped),
        ("Cython, typed + nogil", typed_chunk),
    ]
