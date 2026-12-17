# Cython: Python syntax, C speed where you add types.
#
# mandel_typed() declares C types with cdef, so Cython compiles its loop to plain C.
# mandel_python() is the same code without types: it runs as ordinary Python.
# The timings at the end show the difference on this phone.

from libc.stdlib cimport malloc, free
from time import perf_counter

# A C function from stats.c, declared here so Cython can call it directly.
cdef extern from "stats.h":
    double stats_mean(const double *values, int count)
    double stats_stddev(const double *values, int count)

SHADES = " .:-=+*#%@"


cdef int mandel_typed(double cr, double ci, int limit) noexcept:
    cdef double zr = 0.0, zi = 0.0, t
    cdef int i
    for i in range(limit):
        t = zr * zr - zi * zi + cr
        zi = 2.0 * zr * zi + ci
        zr = t
        if zr * zr + zi * zi > 4.0:
            return i
    return limit


def mandel_python(cr, ci, limit):
    zr = 0.0
    zi = 0.0
    for i in range(limit):
        zr, zi = zr * zr - zi * zi + cr, 2.0 * zr * zi + ci
        if zr * zr + zi * zi > 4.0:
            return i
    return limit


cdef str render(int width, int height, int limit):
    cdef int x, y, n
    cdef double cr, ci
    rows = []
    for y in range(height):
        ci = -1.2 + 2.4 * y / (height - 1)
        row = []
        for x in range(width):
            cr = -2.1 + 3.0 * x / (width - 1)
            n = mandel_typed(cr, ci, limit)
            row.append(SHADES[n * (len(SHADES) - 1) // limit])
        rows.append("".join(row))
    return "\n".join(rows)


def grid_typed(int size, int limit):
    cdef long total = 0
    cdef int x, y
    for y in range(size):
        for x in range(size):
            total += mandel_typed(-2.1 + 3.0 * x / size, -1.2 + 2.4 * y / size, limit)
    return total


def grid_python(size, limit):
    total = 0
    for y in range(size):
        for x in range(size):
            total += mandel_python(-2.1 + 3.0 * x / size, -1.2 + 2.4 * y / size, limit)
    return total


def timed(function, *args):
    """Seconds per call: the best of a few runs."""
    best = None
    for _ in range(3):
        start = perf_counter()
        function(*args)
        elapsed = perf_counter() - start
        best = elapsed if best is None or elapsed < best else best
    return best


def summary(samples):
    """Mean and standard deviation computed by the C code in stats.c."""
    cdef int count = len(samples)
    cdef double *values = <double *> malloc(count * sizeof(double))
    if values == NULL:
        raise MemoryError()
    try:
        for i in range(count):
            values[i] = samples[i]
        return stats_mean(values, count), stats_stddev(values, count)
    finally:
        free(values)


def main():
    print(render(64, 24, 80))
    print()
    size, limit = 120, 120
    typed = timed(grid_typed, size, limit)
    python = timed(grid_python, size, limit)
    print(f"{size}x{size} points, {limit} iterations at most")
    print(f"  typed (cdef):   {typed * 1000:8.2f} ms")
    print(f"  plain Python:   {python * 1000:8.2f} ms")
    print(f"  speed-up:       {python / typed:8.1f}x")

    rows = [sum(mandel_typed(-2.1 + 3.0 * x / 64, -1.2 + 2.4 * y / 64, 80) for x in range(64)) for y in range(64)]
    mean, stddev = summary(rows)
    print(f"iterations per row: mean {mean:.1f}, deviation {stddev:.1f} (computed in C)")


main()
