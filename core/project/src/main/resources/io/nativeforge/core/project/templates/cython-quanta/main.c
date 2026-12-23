/*
 * Quanta: an exact calculator and number lab whose engine is written in Cython.
 *
 * This file is the C half: it starts an embedded CPython, registers the five compiled
 * Cython modules as built-in modules (no .so files to find), and runs the read-eval-print
 * loop. The modules call back into C for the clock and for Ctrl-C (host.h); C calls them
 * through the `cdef public` functions of quanta.pyx, declared in the generated quanta.h.
 *
 *   ./main                 interactive
 *   ./main "2^100" ":factor 2^64+1"   evaluates each argument and exits
 *   echo "1/3 + 1/6" | ./main          reads lines from a pipe
 */
#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "term.h"
#include "quanta.h"     /* written by Cython next to quanta.c, in the build folder */

#ifndef QUANTA_PYTHON_HOME
#define QUANTA_PYTHON_HOME ""
#endif
#ifndef QUANTA_CYTHON_VERSION
#define QUANTA_CYTHON_VERSION ""      /* web exports compile without CMakeLists.txt */
#endif

/* Module init functions of the other Cython modules (quanta.h declares PyInit_quanta). */
PyMODINIT_FUNC PyInit_qnum(void);
PyMODINIT_FUNC PyInit_qexpr(void);
PyMODINIT_FUNC PyInit_qplot(void);
PyMODINIT_FUNC PyInit_qbench(void);

static volatile sig_atomic_t interrupted;

uint64_t host_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

int host_interrupted(void) { return interrupted; }

static void on_sigint(int sig) {
    (void)sig;
    interrupted = 1;
}

/* ------------------------------------------------------------------------------------- */
/* Glue between the editor's callbacks and the Cython API                               */
/* ------------------------------------------------------------------------------------- */

static void print_sink(void *ctx, int style, const char *text) {
    (void)ctx;
    term_write(style, text);
}

static void highlight(const char *line, unsigned char *classes, size_t n) {
    quanta_highlight(line, classes, n);
}

struct completion { term_add_candidate add; void *ctx; };

static void completion_sink(void *ctx, int style, const char *word) {
    struct completion *c = ctx;
    c->add(c->ctx, style == QT_FUNC, word);
}

static size_t complete(const char *line, size_t cursor, term_add_candidate add, void *ctx) {
    struct completion c = { add, ctx };
    int start = quanta_complete(line, cursor, completion_sink, &c);
    return start < 0 ? cursor : (size_t)start;
}

/* ------------------------------------------------------------------------------------- */
/* Python                                                                                */
/* ------------------------------------------------------------------------------------- */

static int start_python(void) {
    /* Built-in modules: `import qexpr` finds them without searching sys.path. */
    if (PyImport_AppendInittab("qnum", PyInit_qnum) < 0 || PyImport_AppendInittab("qexpr", PyInit_qexpr) < 0 ||
        PyImport_AppendInittab("qplot", PyInit_qplot) < 0 || PyImport_AppendInittab("qbench", PyInit_qbench) < 0 ||
        PyImport_AppendInittab("quanta", PyInit_quanta) < 0) {
        fputs("quanta: could not register the Cython modules\n", stderr);
        return -1;
    }
    PyConfig config;
    PyConfig_InitIsolatedConfig(&config);   /* no PYTHON* variables, no user site */
    config.install_signal_handlers = 0;     /* Ctrl-C is ours: see on_sigint */
    config.site_import = 0;                 /* only the standard library is needed */
    /* Where the standard library is: QUANTA_PYTHONHOME, else the Python CMake found. */
    const char *home = getenv("QUANTA_PYTHONHOME");
    if (!home || !*home) home = QUANTA_PYTHON_HOME;
    PyStatus status = *home ? PyConfig_SetBytesString(&config, &config.home, home) : PyStatus_Ok();
    if (!PyStatus_Exception(status)) status = Py_InitializeFromConfig(&config);
    PyConfig_Clear(&config);
    if (PyStatus_Exception(status)) {
        fprintf(stderr, "quanta: Python did not start: %s\n", status.err_msg ? status.err_msg : "unknown error");
        fprintf(stderr, "Python home: %s (set QUANTA_PYTHONHOME to override)\n", *home ? home : "(default)");
        return -1;
    }
    PyObject *module = PyImport_ImportModule("quanta");
    if (!module) {
        PyErr_Print();
        return -1;
    }
    Py_DECREF(module);
    return 0;
}

static void banner(void) {
    int cols = term_columns();
    term_write(QS_TITLE, "  Q U A N T A");
    term_write(QS_DIM, cols >= 44 ? "   exact numbers, compiled with Cython\n" : "\n");
    char line[160];
    snprintf(line, sizeof line, "  Python %.*s · Cython%s%s · :help for everything\n",
             (int)strcspn(Py_GetVersion(), " "), Py_GetVersion(), *QUANTA_CYTHON_VERSION ? " " : "", QUANTA_CYTHON_VERSION);
    term_write(QS_DIM, line);
    term_write(QS_DIM, "  try  ");
    term_write(QS_ACCENT, "1/3 + 1/6   2^128   :factor 2^67-1   :plot sin(x)/x   :bench\n\n");
    term_flush();
}

/* Runs one line with Ctrl-C delivering SIGINT; returns 0 when the program should end. */
static int run(const char *line) {
    interrupted = 0;
    if (!term_interactive() && *line) {
        /* Echo what runs, so error carets have a line to point into. */
        term_write(QS_DIM, TERM_PROMPT);
        term_write(QS_PLAIN, line);
        term_write(QS_PLAIN, "\n");
    }
    int action = quanta_run(line, term_columns(), print_sink, NULL);
    term_flush();
    if (action == QA_CLEAR) term_clear();
    return action != QA_QUIT;
}

int main(int argc, char **argv) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);

    term_setup(highlight, complete);
    if (start_python() != 0) return 1;

    if (argc > 1) {
        for (int i = 1; i < argc && run(argv[i]); i++) {}
    } else {
        char history[1024] = "";
        const char *home = getenv("HOME");
        if (home) snprintf(history, sizeof history, "%s/.quanta_history", home);
        if (term_interactive()) {
            banner();
            if (*history) term_history_load(history);
        }
        const char *line;
        while ((line = term_read_line()) != NULL && run(line)) {}
        if (term_interactive() && *history) term_history_save(history);
    }
    term_flush();
    return Py_FinalizeEx() < 0 ? 120 : 0;
}
