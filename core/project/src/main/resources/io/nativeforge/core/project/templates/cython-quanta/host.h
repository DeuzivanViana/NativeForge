/*
 * What the C side offers the Cython modules, and what they hand back. Cython includes this
 * header with `cdef extern from "host.h"`, so both languages agree on every number here.
 */
#ifndef QUANTA_HOST_H
#define QUANTA_HOST_H

#include <stddef.h>
#include <stdint.h>

/* Styles of output text; term.c turns them into colours. */
enum quanta_style {
    QS_PLAIN, QS_RESULT, QS_EXACT, QS_APPROX, QS_DIM, QS_ERROR, QS_ACCENT, QS_TITLE,
    QS_GOOD, QS_PLOT1, QS_PLOT2, QS_PLOT3, QS_COUNT
};

/* Classes of input characters, one per byte, for colouring the line being typed. */
enum quanta_token {
    QT_SPACE, QT_NUMBER, QT_NAME, QT_FUNC, QT_CONST, QT_VAR, QT_OP, QT_PAREN, QT_COMMAND,
    QT_ERROR, QT_COUNT
};

/* What quanta_run() asks the C side to do after a line. */
enum quanta_action { QA_CONTINUE, QA_QUIT, QA_CLEAR };

/*
 * Receives output a piece at a time: each piece has one style, and a piece that ends in
 * '\n' ends the line. Completion candidates arrive the same way, one per call.
 */
typedef void (*quanta_sink)(void *ctx, int style, const char *text);

/* Monotonic clock for timings. */
uint64_t host_now_ns(void);

/* Nonzero once Ctrl-C was pressed while a computation runs; long loops poll it. */
int host_interrupted(void);

#endif
