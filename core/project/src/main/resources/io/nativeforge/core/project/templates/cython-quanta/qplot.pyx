# cython: language_level=3, boundscheck=False, wraparound=False, cdivision=True
"""
Terminal plots in Braille characters: each cell holds 2 x 4 dots, so a 40 x 16 cell area is
an 80 x 64 dot canvas. Up to three curves, each in its own colour; axes are dotted.

Sampling runs on compiled FNode trees without the GIL, four samples per dot column, and a
segment is drawn only between samples that both lie near the visible range, so tan(x) does
not get vertical lines at its poles.
"""
from libc.math cimport isfinite, floor, fabs, INFINITY
from libc.stdlib cimport malloc, free, qsort
from qexpr cimport FNode
import qnum

cdef extern from "host.h" nogil:
    int host_interrupted()

# Dot (column, row) inside a cell -> bit of U+2800 + bits.
cdef int[2][4] DOT = [[0x01, 0x02, 0x04, 0x40], [0x08, 0x10, 0x20, 0x80]]
cdef enum:
    SUB = 4        # samples per dot column


cdef int compare_doubles(const void *a, const void *b) noexcept nogil:
    cdef double x = (<const double *>a)[0], y = (<const double *>b)[0]
    return (x > y) - (x < y)


cdef void sample(FNode f, double a, double b, int n, double *out) noexcept nogil:
    cdef int k
    cdef double step = (b - a) / n
    for k in range(n):
        out[k] = f.fv(a + (k + 0.5) * step)


def nice_number(double v):
    """A short label for an axis value."""
    if v == 0 or fabs(v) < 1e-12:
        return "0"
    text = "%.4g" % v
    return text.replace("e+0", "e").replace("e-0", "e-").replace("e+", "e")


def plot(list fns, double a, double b, int cols, int rows, double ylo=INFINITY, double yhi=INFINITY):
    """
    Draws the FNodes in fns over [a, b] on a cols x rows grid. Returns (rows, ymin, ymax,
    samples) where rows is a list of lines, each a list of (owner, text) with owner -1 for
    axes and blanks and k for the k-th curve; samples are the raw values per curve, for
    finding roots.
    """
    cdef int W = cols * 2, H = rows * 4, n = W * SUB, k, j, i, px, py, p0, p1, lo_px, hi_px
    cdef int nf = len(fns), count = 0
    cdef double *ys = <double *>malloc(sizeof(double) * n * nf)
    cdef double *finite = <double *>malloc(sizeof(double) * n * nf)
    cdef double ymin, ymax, span, y0, y1, slack
    cdef FNode f
    if ys == NULL or finite == NULL:
        free(ys)
        free(finite)
        raise MemoryError()
    try:
        for k in range(nf):
            f = <FNode>fns[k]
            with nogil:
                sample(f, a, b, n, ys + k * n)
            if host_interrupted():
                raise qnum.Interrupted()
        for i in range(n * nf):
            if isfinite(ys[i]):
                finite[count] = ys[i]
                count += 1
        if ylo != INFINITY and yhi != INFINITY:
            ymin, ymax = ylo, yhi
        elif count == 0:
            ymin, ymax = -1.0, 1.0
        else:
            qsort(finite, count, sizeof(double), compare_doubles)
            ymin = finite[0]
            ymax = finite[count - 1]
            # Poles and spikes: when the extremes dwarf the bulk of the curve, show the bulk.
            p0 = <int>(count * 0.05)
            p1 = count - 1 - p0
            if p1 > p0 and (ymax - ymin) > 4 * (finite[p1] - finite[p0]) and finite[p1] > finite[p0]:
                ymin = finite[p0]
                ymax = finite[p1]
            span = ymax - ymin
            if span <= 0:
                span = fabs(ymax) if ymax != 0 else 1.0
                ymin -= span / 2
                ymax += span / 2
            else:
                ymin -= span * 0.06
                ymax += span * 0.06
        span = ymax - ymin
        slack = span * 1.5

        bits = bytearray(rows * cols)
        owner = bytearray(b"\xff") * (rows * cols)
        cells = bits
        owners = owner

        def dot(int x, int y, int who):
            if 0 <= x < W and 0 <= y < H:
                c = (y // 4) * cols + x // 2
                cells[c] |= DOT[x % 2][y % 4]
                if who >= 0:
                    owners[c] = who

        # Axes first, so curves take the colour of shared cells.
        if ymin < 0 < ymax:
            py = <int>((ymax - 0) / span * H)
            for px in range(0, W, 2):
                dot(px, py, -1)
        if a < 0 < b:
            px = <int>((0 - a) / (b - a) * W)
            for py in range(0, H, 2):
                dot(px, py, -1)

        for k in range(nf):
            for j in range(n):
                y1 = ys[k * n + j]
                if not isfinite(y1):
                    continue
                px = j // SUB
                p1 = <int>floor((ymax - y1) / span * H)
                if j > 0 and isfinite(ys[k * n + j - 1]):
                    y0 = ys[k * n + j - 1]
                    # Connect only samples that stay near the window: a pole jumps far out.
                    if ymin - slack < y0 < ymax + slack and ymin - slack < y1 < ymax + slack:
                        p0 = <int>floor((ymax - y0) / span * H)
                        lo_px = min(p0, p1)
                        hi_px = max(p0, p1)
                        lo_px = max(lo_px, -1)
                        hi_px = min(hi_px, H)
                        for py in range(lo_px, hi_px + 1):
                            dot(px, py, k)
                        continue
                dot(px, p1, k)

        lines = []
        for i in range(rows):
            line = []
            current = -2
            text = []
            for j in range(cols):
                c = i * cols + j
                who = owner[c] if owner[c] != 0xff else -1
                ch = chr(0x2800 + bits[c]) if bits[c] else " "
                if who != current and text:
                    line.append((current, "".join(text)))
                    text = []
                current = who
                text.append(ch)
            if text:
                line.append((current, "".join(text)))
            lines.append(line)
        samples = [[ys[k * n + j] for j in range(n)] for k in range(nf)]
        return lines, ymin, ymax, samples
    finally:
        free(ys)
        free(finite)
