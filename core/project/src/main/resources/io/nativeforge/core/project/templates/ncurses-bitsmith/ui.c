/*
 * The ncurses side of Bitsmith. Colours come from the 256-colour palette when the terminal has
 * it (NativeForge's terminal does) and fall back to the eight basic colours elsewhere.
 */
#define _GNU_SOURCE  /* vasprintf */
#include "ui.h"

#include <limits.h>
#include <locale.h>
#define NCURSES_WIDECHAR 1  /* get_wch(): keys as Unicode characters */
#include <ncurses.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bitsmith.h"

enum {
    PAIR_TITLE = 1, PAIR_TAB, PAIR_TAB_ACTIVE, PAIR_LABEL, PAIR_VALUE, PAIR_DIM, PAIR_ACCENT,
    PAIR_OK, PAIR_BAD, PAIR_FIELD, PAIR_FIELD_ACTIVE, PAIR_HINT, PAIR_STATUS, PAIR_TOAST, PAIR_RULE,
};

#define MAX_LINES 1024
#define MAX_TABS 16

static int tabs_y = -1, fields_y = -1, field_count, rows_top, rows_bottom;
static int tab_start[MAX_TABS], tab_end[MAX_TABS], tab_count;
static int line_row[MAX_LINES];   /* which row each screen line of the list shows, -1 for none */

/* ---------------------------------------------------------------- rows */

void rows_clear(rows *list)
{
    for (int i = 0; i < list->count; i++) free(list->items[i].value);
    list->count = 0;
}

static void rows_push(rows *list, int style, int action, const char *label, const char *format, va_list args)
{
    if (list->count == list->capacity) {
        list->capacity = list->capacity ? list->capacity * 2 : 32;
        list->items = realloc(list->items, sizeof(row) * (size_t)list->capacity);
        if (list->items == NULL) abort();
    }
    row *r = &list->items[list->count++];
    snprintf(r->label, sizeof r->label, "%s", label);
    r->style = style;
    r->action = action;
    if (vasprintf(&r->value, format, args) < 0) r->value = NULL;
}

void rows_add(rows *list, int style, const char *label, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    rows_push(list, style, 0, label, format, args);
    va_end(args);
}

void rows_action(rows *list, int style, int action, const char *label, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    rows_push(list, style, action, label, format, args);
    va_end(args);
}

void rows_heading(rows *list, const char *title) { rows_add(list, STYLE_HEADING, title, "%s", ""); }

/* ---------------------------------------------------------------- UTF-8 helpers */

/* Byte length of the UTF-8 character that starts at p. */
static int char_size(const char *p)
{
    unsigned char c = (unsigned char)*p;
    if (c < 0x80) return 1;
    int n = (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
    for (int i = 1; i < n; i++) {
        if (p[i] == '\0') return i;
    }
    return n;
}

/* Bytes taken by the first `count` characters of text, stopping at a newline or the end. */
static int bytes_for_chars(const char *text, int count)
{
    int bytes = 0;
    while (count-- > 0 && text[bytes] != '\0' && text[bytes] != '\n') bytes += char_size(text + bytes);
    return bytes;
}

static int chars_in(const char *text, int bytes)
{
    int n = 0;
    for (int i = 0; i < bytes; i += char_size(text + i)) n++;
    return n;
}

/* ---------------------------------------------------------------- fields */

void field_set(field *f, const char *text)
{
    snprintf(f->text, sizeof f->text, "%s", text);
    f->length = (int)strlen(f->text);
    f->cursor = f->length;
}

static void field_insert(field *f, const char *utf8, int size)
{
    if (f->length + size >= FIELD_SIZE) return;
    memmove(f->text + f->cursor + size, f->text + f->cursor, (size_t)(f->length - f->cursor + 1));
    memcpy(f->text + f->cursor, utf8, (size_t)size);
    f->length += size;
    f->cursor += size;
}

static int previous_char(const field *f, int at)
{
    if (at <= 0) return 0;
    at--;
    while (at > 0 && ((unsigned char)f->text[at] & 0xc0) == 0x80) at--;
    return at;
}

bool field_key(field *f, int status, wint_t key)
{
    if (status == KEY_CODE_YES) {
        switch (key) {
        case KEY_LEFT: f->cursor = previous_char(f, f->cursor); return false;
        case KEY_RIGHT: if (f->cursor < f->length) f->cursor += char_size(f->text + f->cursor); return false;
        case KEY_HOME: f->cursor = 0; return false;
        case KEY_END: f->cursor = f->length; return false;
        case KEY_BACKSPACE: break;
        case KEY_DC:
            if (f->cursor >= f->length) return false;
            {
                int size = char_size(f->text + f->cursor);
                memmove(f->text + f->cursor, f->text + f->cursor + size, (size_t)(f->length - f->cursor - size + 1));
                f->length -= size;
            }
            return true;
        default: return false;
        }
    }
    if (key == KEY_BACKSPACE || key == 127 || key == 8) {
        if (f->cursor == 0) return false;
        int start = previous_char(f, f->cursor);
        memmove(f->text + start, f->text + f->cursor, (size_t)(f->length - f->cursor + 1));
        f->length -= f->cursor - start;
        f->cursor = start;
        return true;
    }
    if (key == 21) {  /* Ctrl-U: clear, as in a shell */
        field_set(f, "");
        return true;
    }
    if (key == '\n' || key == '\r') return false;  /* pasted line breaks are dropped */
    if (key < 0x20 || key == 0x7f) return false;
    char utf8[MB_LEN_MAX];
    mbstate_t state;
    memset(&state, 0, sizeof state);
    size_t size = wcrtomb(utf8, (wchar_t)key, &state);
    if (size == (size_t)-1) return false;
    field_insert(f, utf8, (int)size);
    return true;
}

/* ---------------------------------------------------------------- setup */

void ui_start(void)
{
    setlocale(LC_ALL, "");  /* UTF-8 text and box characters */
    initscr();
    raw();                  /* Ctrl-C reaches the program, which quits cleanly */
    noecho();
    keypad(stdscr, TRUE);
    set_escdelay(40);       /* ESC alone vs. Alt+key, which the terminal sends as ESC + key */
    mouseinterval(0);
    mousemask(BUTTON1_PRESSED | BUTTON1_CLICKED | BUTTON4_PRESSED | BUTTON5_PRESSED, NULL);
    timeout(1000);          /* wake up every second for the clocks and TOTP codes */
    if (has_colors()) {
        start_color();
        use_default_colors();
        bool rich = COLORS >= 256;
        int lime = rich ? 154 : COLOR_GREEN, violet = rich ? 141 : COLOR_MAGENTA;
        int dark = rich ? 236 : COLOR_BLUE, darker = rich ? 235 : COLOR_BLACK;
        init_pair(PAIR_TITLE, COLOR_BLACK, lime);
        init_pair(PAIR_TAB, rich ? 245 : COLOR_WHITE, -1);
        init_pair(PAIR_TAB_ACTIVE, COLOR_BLACK, violet);
        init_pair(PAIR_LABEL, violet, -1);
        init_pair(PAIR_VALUE, rich ? 255 : COLOR_WHITE, -1);
        init_pair(PAIR_DIM, rich ? 243 : COLOR_WHITE, -1);
        init_pair(PAIR_ACCENT, lime, -1);
        init_pair(PAIR_OK, rich ? 114 : COLOR_GREEN, -1);
        init_pair(PAIR_BAD, rich ? 203 : COLOR_RED, -1);
        init_pair(PAIR_FIELD, rich ? 252 : COLOR_WHITE, dark);
        init_pair(PAIR_FIELD_ACTIVE, rich ? 255 : COLOR_WHITE, rich ? 238 : COLOR_BLUE);
        init_pair(PAIR_HINT, rich ? 242 : COLOR_WHITE, dark);
        init_pair(PAIR_STATUS, rich ? 250 : COLOR_WHITE, darker);
        init_pair(PAIR_TOAST, COLOR_BLACK, lime);
        init_pair(PAIR_RULE, rich ? 60 : COLOR_MAGENTA, -1);
    }
}

void ui_stop(void) { endwin(); }

/* ---------------------------------------------------------------- drawing */

void ui_title(const char *title, const char *right)
{
    attron(COLOR_PAIR(PAIR_TITLE) | A_BOLD);
    mvhline(0, 0, ' ', COLS);
    mvprintw(0, 1, "%s", title);
    int width = (int)utf8_length(right);
    if ((int)utf8_length(title) + width + 3 < COLS) mvprintw(0, COLS - width - 1, "%s", right);
    attroff(COLOR_PAIR(PAIR_TITLE) | A_BOLD);
}

void ui_tabs(const char *const *names, int count, int active)
{
    tabs_y = 1;
    tab_count = count < MAX_TABS ? count : MAX_TABS;
    move(1, 0);
    clrtoeol();
    /* Spread the tabs over the width; on narrow screens they touch. */
    int total = 0;
    for (int i = 0; i < tab_count; i++) total += (int)strlen(names[i]);
    int gap = tab_count > 1 ? (COLS - total) / tab_count : 1;
    if (gap < 1) gap = 1;
    if (gap > 4) gap = 4;
    int x = 0;
    for (int i = 0; i < tab_count; i++) {
        int width = (int)strlen(names[i]) + gap;
        tab_start[i] = x;
        tab_end[i] = x + width;
        int pair = i == active ? PAIR_TAB_ACTIVE : PAIR_TAB;
        attron(COLOR_PAIR(pair) | (i == active ? A_BOLD : 0));
        mvprintw(1, x, "%*s%s%*s", gap / 2, "", names[i], gap - gap / 2, "");
        attroff(COLOR_PAIR(pair) | A_BOLD);
        x += width;
    }
}

static int label_width(void) { return COLS >= 64 ? 16 : COLS >= 44 ? 12 : 10; }

static int cursor_y = -1, cursor_x = -1;

void ui_fields(field *fields, int count, int active)
{
    fields_y = 2;
    field_count = count;
    cursor_y = cursor_x = -1;
    int lw = label_width();
    for (int i = 0; i < count; i++) {
        field *f = &fields[i];
        int y = fields_y + i;
        int x = lw + 1;
        int width = COLS - x;
        attron(COLOR_PAIR(i == active ? PAIR_ACCENT : PAIR_LABEL) | A_BOLD);
        mvprintw(y, 0, "%*s%s ", lw - (int)utf8_length(f->label), "", f->label);
        attroff(COLOR_PAIR(PAIR_ACCENT) | COLOR_PAIR(PAIR_LABEL) | A_BOLD);
        int pair = i == active ? PAIR_FIELD_ACTIVE : PAIR_FIELD;
        attron(COLOR_PAIR(pair));
        mvhline(y, x, ' ', width);
        if (f->length == 0) {
            attroff(COLOR_PAIR(pair));
            attron(COLOR_PAIR(PAIR_HINT));
            mvprintw(y, x + 1, "%.*s", width - 2, f->hint ? f->hint : "");
            attroff(COLOR_PAIR(PAIR_HINT));
            if (i == active) { cursor_y = y; cursor_x = x + 1; }
            continue;
        }
        /* Scroll horizontally so the cursor stays visible. */
        int cursor_chars = chars_in(f->text, f->cursor);
        int first = cursor_chars > width - 3 ? cursor_chars - (width - 3) : 0;
        int start = bytes_for_chars(f->text, first);
        if (f->secret && !f->revealed) {
            int shown = chars_in(f->text, f->length) - first;
            for (int k = 0; k < shown && k < width - 2; k++) mvaddstr(y, x + 1 + k, "\xe2\x80\xa2");  /* bullet */
        } else {
            int bytes = bytes_for_chars(f->text + start, width - 2);
            mvaddnstr(y, x + 1, f->text + start, bytes);
        }
        attroff(COLOR_PAIR(pair));
        if (first > 0) {
            attron(COLOR_PAIR(PAIR_HINT));
            mvaddstr(y, x, "\xe2\x80\xb9");  /* the text goes on to the left */
            attroff(COLOR_PAIR(PAIR_HINT));
        }
        if (i == active) { cursor_y = y; cursor_x = x + 1 + cursor_chars - first; }
    }
    rows_top = fields_y + count + 1;
    attron(COLOR_PAIR(PAIR_RULE));
    mvhline_set(rows_top - 1, 0, WACS_HLINE, COLS);
    attroff(COLOR_PAIR(PAIR_RULE));
}

int ui_row_lines(void) { return rows_bottom - rows_top; }

/* Screen lines a row's value takes: its own lines, each wrapped at `width` characters. */
static int value_lines(const char *value, int width)
{
    if (value == NULL || *value == '\0') return 1;
    int lines = 0;
    const char *p = value;
    for (;;) {
        const char *end = strchr(p, '\n');
        int chars = chars_in(p, end ? (int)(end - p) : (int)strlen(p));
        lines += chars == 0 ? 1 : (chars + width - 1) / width;
        if (end == NULL) break;
        p = end + 1;
    }
    return lines;
}

static int row_style_pair(int style)
{
    switch (style) {
    case STYLE_DIM: return PAIR_DIM;
    case STYLE_ACCENT: return PAIR_ACCENT;
    case STYLE_OK: return PAIR_OK;
    case STYLE_BAD: return PAIR_BAD;
    default: return PAIR_VALUE;
    }
}

int ui_rows(const rows *list, int scroll)
{
    rows_bottom = LINES - 1;
    for (int y = rows_top; y < rows_bottom; y++) {
        move(y, 0);
        clrtoeol();
    }
    for (int i = 0; i < MAX_LINES; i++) line_row[i] = -1;
    int lw = label_width();
    int vx = lw + 1, vw = COLS - vx - 1;
    if (vw < 8) vw = 8;
    int line = 0;
    for (int r = 0; r < list->count; r++) {
        const row *item = &list->items[r];
        int y = rows_top + line - scroll;
        if (item->style == STYLE_HEADING) {
            if (y >= rows_top && y < rows_bottom) {
                attron(COLOR_PAIR(PAIR_RULE));
                mvhline_set(y, 0, WACS_HLINE, COLS);
                attroff(COLOR_PAIR(PAIR_RULE));
                attron(COLOR_PAIR(PAIR_LABEL) | A_BOLD);
                mvprintw(y, 2, " %s ", item->label);
                attroff(COLOR_PAIR(PAIR_LABEL) | A_BOLD);
            }
            line++;
            continue;
        }
        if (item->style == STYLE_ACTION || item->style == STYLE_ON || item->style == STYLE_OFF) {
            if (y >= rows_top && y < rows_bottom) {
                line_row[y] = r;
                const char *box = item->style == STYLE_ACTION ? "\xe2\x96\xb8" : item->style == STYLE_ON ? "[x]" : "[ ]";
                attron(COLOR_PAIR(item->style == STYLE_OFF ? PAIR_DIM : PAIR_ACCENT) | A_BOLD);
                mvprintw(y, 1, "%s %s", box, item->label);
                attroff(COLOR_PAIR(PAIR_ACCENT) | COLOR_PAIR(PAIR_DIM) | A_BOLD);
                int used = 2 + (int)utf8_length(box) + (int)utf8_length(item->label);
                if (item->value && *item->value && used + 2 < COLS) {
                    attron(COLOR_PAIR(PAIR_DIM));
                    mvaddnstr(y, used + 1, item->value, bytes_for_chars(item->value, COLS - used - 2));
                    attroff(COLOR_PAIR(PAIR_DIM));
                }
            }
            line++;
            continue;
        }
        int lines = value_lines(item->value, vw);
        if (y >= rows_top && y < rows_bottom) {
            attron(COLOR_PAIR(PAIR_LABEL));
            int len = (int)utf8_length(item->label);
            if (len > lw - 1) len = lw - 1;
            mvprintw(y, lw - len - 1 > 0 ? lw - len - 1 : 0, "%.*s", bytes_for_chars(item->label, len), item->label);
            attroff(COLOR_PAIR(PAIR_LABEL));
        }
        int pair = row_style_pair(item->style);
        attron(COLOR_PAIR(pair) | (item->style == STYLE_ACCENT ? A_BOLD : 0));
        const char *p = item->value ? item->value : "";
        int k = 0;
        do {
            int take = bytes_for_chars(p, vw);
            int ly = y + k;
            if (ly >= rows_top && ly < rows_bottom) {
                line_row[ly] = r;
                mvaddnstr(ly, vx, p, take);
            }
            p += take;
            if (*p == '\n') p++;
            k++;
        } while (*p != '\0' && k < lines);
        attroff(COLOR_PAIR(pair) | A_BOLD);
        line += lines;
    }
    return line;
}

void ui_status(const char *text, bool toast)
{
    int pair = toast ? PAIR_TOAST : PAIR_STATUS;
    attron(COLOR_PAIR(pair));
    mvhline(LINES - 1, 0, ' ', COLS);
    mvaddnstr(LINES - 1, 1, text, bytes_for_chars(text, COLS - 2));
    attroff(COLOR_PAIR(pair));
    if (cursor_y >= 0) {
        curs_set(1);
        move(cursor_y, cursor_x < COLS ? cursor_x : COLS - 1);
    } else {
        curs_set(0);
    }
}

hit_kind ui_hit(int y, int x, int *index)
{
    if (y == tabs_y) {
        for (int i = 0; i < tab_count; i++) {
            if (x >= tab_start[i] && x < tab_end[i]) {
                *index = i;
                return HIT_TAB;
            }
        }
        return HIT_NONE;
    }
    if (fields_y >= 0 && y >= fields_y && y < fields_y + field_count) {
        *index = y - fields_y;
        return HIT_FIELD;
    }
    if (y >= rows_top && y < rows_bottom && y < MAX_LINES && line_row[y] >= 0) {
        *index = line_row[y];
        return HIT_ROW;
    }
    return HIT_NONE;
}

void ui_copy(const char *text)
{
    bytes encoded = { 0 };
    base64_encode(&encoded, (const uint8_t *)text, strlen(text), false);
    /* OSC 52 "set clipboard": the terminal app puts the text on Android's clipboard. */
    printf("\033]52;c;%s\a", encoded.data ? encoded.data : "");
    fflush(stdout);
    bytes_free(&encoded);
}
