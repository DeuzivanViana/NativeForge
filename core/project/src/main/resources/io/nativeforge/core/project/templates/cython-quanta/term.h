/*
 * A small line editor for the terminal: raw mode, UTF-8, history with prefix search, Tab
 * completion and colouring of the line as it is typed. It knows nothing about Python:
 * main.c connects it to the Cython code through the two callbacks below.
 */
#ifndef QUANTA_TERM_H
#define QUANTA_TERM_H

#include <stddef.h>

/* The prompt is "› ": two columns, which error carets in quanta.pyx line up with. */
#define TERM_PROMPT "\xe2\x80\xba "
#define TERM_PROMPT_COLUMNS 2

/* Fills one class (enum quanta_token) per byte of line. */
typedef void (*term_highlighter)(const char *line, unsigned char *classes, size_t n);

/* Reports candidates through add(ctx, is_function, word); returns where the word starts. */
typedef void (*term_add_candidate)(void *ctx, int is_function, const char *word);
typedef size_t (*term_completer)(const char *line, size_t cursor, term_add_candidate add, void *ctx);

void term_setup(term_highlighter highlight, term_completer complete);

/* Whether input and output are a terminal; otherwise lines are read plainly. */
int term_interactive(void);

/* The next line (owned by the editor, valid until the next call), or NULL at end of input. */
const char *term_read_line(void);

void term_history_load(const char *path);
void term_history_save(const char *path);

/* Output in a style (enum quanta_style); colours only on a terminal. */
void term_write(int style, const char *text);
void term_flush(void);
int term_columns(void);
void term_clear(void);

#endif
