/*
 * Bitsmith's screen, drawn with ncurses: a title bar, a strip of tabs, one or two input fields
 * and a scrolling list of result rows. Every row can be tapped: plain rows copy their value to
 * the clipboard (through the terminal, with the OSC 52 sequence), action rows do something.
 */
#ifndef BITSMITH_UI_H
#define BITSMITH_UI_H

#include <stdbool.h>
#include <wchar.h>

enum row_style {
    STYLE_VALUE,     /* label in violet, value in white: tap to copy */
    STYLE_DIM,       /* secondary information */
    STYLE_ACCENT,    /* the main result, in lime */
    STYLE_OK,
    STYLE_BAD,
    STYLE_HEADING,   /* a section title across the width; the label is the title */
    STYLE_ACTION,    /* a button: tapping it runs row.action */
    STYLE_ON,        /* a check box that is ticked (also an action) */
    STYLE_OFF,       /* a check box that is not */
};

typedef struct {
    char label[40];
    char *value;     /* may hold newlines; long lines wrap under the value column */
    int style;
    int action;      /* 0: tapping copies the value */
} row;

typedef struct {
    row *items;
    int count;
    int capacity;
} rows;

void rows_clear(rows *list);
void rows_add(rows *list, int style, const char *label, const char *format, ...) __attribute__((format(printf, 4, 5)));
void rows_action(rows *list, int style, int action, const char *label, const char *format, ...) __attribute__((format(printf, 5, 6)));
void rows_heading(rows *list, const char *title);

#define FIELD_SIZE 8192

/* A one-line text input that holds UTF-8; the cursor is a byte offset on a character boundary. */
typedef struct {
    const char *label;
    const char *hint;   /* shown in grey while the field is empty */
    char text[FIELD_SIZE];
    int length;
    int cursor;
    bool secret;        /* shown as dots until revealed */
    bool revealed;
} field;

void field_set(field *f, const char *text);
/* Applies a key from get_wch(); returns true when the text changed. */
bool field_key(field *f, int status, wint_t key);

void ui_start(void);
void ui_stop(void);

/* Drawing, top to bottom. Each call remembers where it drew, for ui_hit(). */
void ui_title(const char *title, const char *right);
void ui_tabs(const char *const *names, int count, int active);
void ui_fields(field *fields, int count, int active);
/* Draws rows from line `scroll` of the list; returns the number of lines the list needs. */
int ui_rows(const rows *list, int scroll);
void ui_status(const char *text, bool toast);

/* Lines available for the result rows (for page up and page down). */
int ui_row_lines(void);

typedef enum { HIT_NONE, HIT_TAB, HIT_FIELD, HIT_ROW } hit_kind;
/* What is at screen position (y, x): sets *index to the tab, field or row there. */
hit_kind ui_hit(int y, int x, int *index);

/* Puts text on the clipboard through the terminal (OSC 52). */
void ui_copy(const char *text);

#endif
