/*
 * NativeForge web curses: the ncurses API for WebAssembly (WASI) builds. See curses.h.
 *
 * Windows keep cells in memory. wnoutrefresh() copies their changed lines to a virtual
 * screen and doupdate() sends the cells that differ from what the terminal shows, as
 * ANSI sequences (alternate screen, cursor position, SGR colors) in one write. Input is
 * read from standard input with poll() and a timeout, and decoded from xterm sequences:
 * keys, SGR mouse reports and "CSI 8 ; rows ; cols t" screen size reports.
 *
 * zlib license (NativeForge runtime exception, see LICENSE.runtime in the NativeForge sources).
 */
/* Library code: the project's warning flags (-Wconversion -Werror...) are not meant for it. */
#pragma clang diagnostic ignored "-Weverything"
/* POSIX functions (poll, nanosleep, clock_gettime) also under strict -std=c99/c11/c17. */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1

#include "curses.h"

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    uint32_t ch; /* Unicode code point, or the VT100 character with A_ALTCHARSET */
    attr_t attr; /* attributes and color pair, without the character */
} Cell;

struct nf_window {
    int begy, begx;  /* on the screen */
    int lines, cols;
    int cury, curx;
    Cell *cells;
    int stride;
    bool owns;
    struct nf_window *parent;
    int pary, parx;
    attr_t attrs;
    chtype bkgd;
    bool keypad, scroll, leave, clear, immed, sync, pad, moved;
    int delay; /* -1 blocks, 0 never waits, otherwise milliseconds */
    int top, bot;
    unsigned char *touched;
    uint32_t u8cp;
    int u8need;
};

struct nf_screen {
    int unused;
};

WINDOW *stdscr;
WINDOW *curscr;
WINDOW *newscr;
int LINES;
int COLS;
int COLORS;
int COLOR_PAIRS;
int TABSIZE = 8;
int ESCDELAY = 50;
const char *ttytype = "xterm-256color";

static struct nf_window phys_win, virt_win;
static Cell *vscr; /* what the next doupdate() shows */
static Cell *pscr; /* what the terminal shows */
static bool started, on_screen, full_redraw;
static int vcury, vcurx;
static int cursor_visibility = 1;
static bool echo_on = true, nl_on = true;
static mmask_t mouse_mask;
static bool colors_started;
static short pair_fg[256], pair_bg[256];
static int default_fg = -1, default_bg = -1;

/* ---------------------------------------------------------------- output buffer */

static char *out_buf;
static size_t out_len, out_cap;

static void out_bytes(const char *s, size_t n)
{
    if (out_len + n > out_cap) {
        size_t cap = out_cap ? out_cap : 4096;
        while (cap < out_len + n) cap *= 2;
        char *grown = realloc(out_buf, cap);
        if (!grown) return;
        out_buf = grown;
        out_cap = cap;
    }
    memcpy(out_buf + out_len, s, n);
    out_len += n;
}

static void out_str(const char *s) { out_bytes(s, strlen(s)); }

static void out_fmt(const char *fmt, int a, int b)
{
    char tmp[48];
    int n = snprintf(tmp, sizeof tmp, fmt, a, b);
    if (n > 0) out_bytes(tmp, (size_t)n);
}

static void out_utf8(uint32_t cp)
{
    char b[4];
    if (cp < 0x80) { b[0] = (char)cp; out_bytes(b, 1); }
    else if (cp < 0x800) { b[0] = (char)(0xC0 | (cp >> 6)); b[1] = (char)(0x80 | (cp & 0x3F)); out_bytes(b, 2); }
    else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | (cp >> 12)); b[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[2] = (char)(0x80 | (cp & 0x3F));
        out_bytes(b, 3);
    } else {
        b[0] = (char)(0xF0 | (cp >> 18)); b[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        b[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[3] = (char)(0x80 | (cp & 0x3F));
        out_bytes(b, 4);
    }
}

static void out_flush(void)
{
    if (!out_len) return;
    fflush(stdout);
    size_t at = 0;
    while (at < out_len) {
        ssize_t n = write(1, out_buf + at, out_len - at);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        at += (size_t)n;
    }
    out_len = 0;
}

static void mouse_modes(void)
{
    out_str("\x1b[?1000l\x1b[?1003l\x1b[?1006l");
    if (mouse_mask) {
        out_str("\x1b[?1000h\x1b[?1006h");
        if (mouse_mask & REPORT_MOUSE_POSITION) out_str("\x1b[?1003h");
    }
}

static void enter_screen(void)
{
    out_str("\x1b[?1049h\x1b[0m\x1b[H\x1b[2J");
    out_str(cursor_visibility ? "\x1b[?25h" : "\x1b[?25l");
    mouse_modes();
    on_screen = true;
    full_redraw = true;
}

/* ---------------------------------------------------------------- cells and windows */

static const uint32_t ACS_UNICODE[128] = {
    ['l'] = 0x250C, ['m'] = 0x2514, ['k'] = 0x2510, ['j'] = 0x2518, ['t'] = 0x251C, ['u'] = 0x2524,
    ['v'] = 0x2534, ['w'] = 0x252C, ['q'] = 0x2500, ['x'] = 0x2502, ['n'] = 0x253C, ['o'] = 0x23BA,
    ['s'] = 0x23BD, ['`'] = 0x25C6, ['a'] = 0x2592, ['f'] = 0x00B0, ['g'] = 0x00B1, ['~'] = 0x00B7,
    [','] = 0x2190, ['+'] = 0x2192, ['.'] = 0x2193, ['-'] = 0x2191, ['h'] = 0x2591, ['i'] = 0x240B,
    ['0'] = 0x2588, ['p'] = 0x23BB, ['r'] = 0x23BC, ['y'] = 0x2264, ['z'] = 0x2265, ['{'] = 0x03C0,
    ['|'] = 0x2260, ['}'] = 0x00A3,
};

static uint32_t display_char(const Cell *c)
{
    if ((c->attr & A_ALTCHARSET) && c->ch < 128 && ACS_UNICODE[c->ch]) return ACS_UNICODE[c->ch];
    if (c->ch < 0x20 || c->ch == 0x7F) return ' ';
    return c->ch;
}

static Cell *cell_at(WINDOW *w, int y, int x) { return &w->cells[y * w->stride + x]; }

static void touch_line(WINDOW *w, int y)
{
    /* A subwindow shares its parent's cells, so the parent's line changed too. */
    while (w) {
        if (y >= 0 && y < w->lines) w->touched[y] = 1;
        if (!w->parent) break;
        y += w->pary;
        w = w->parent;
    }
}

static Cell blank_cell(const WINDOW *w)
{
    Cell c;
    c.ch = (w->bkgd & A_CHARTEXT) ? (w->bkgd & A_CHARTEXT) : ' ';
    c.attr = w->bkgd & A_ATTRIBUTES;
    return c;
}

static attr_t merge_attr(const WINDOW *w, attr_t a)
{
    attr_t color = a & A_COLOR;
    if (!color) color = w->attrs & A_COLOR;
    if (!color) color = w->bkgd & A_COLOR;
    return ((a | w->attrs | (w->bkgd & A_ATTRIBUTES)) & ~A_COLOR) | color;
}

static WINDOW *alloc_window(int lines, int cols, int y, int x)
{
    if (lines <= 0 || cols <= 0) return NULL;
    WINDOW *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->cells = calloc((size_t)lines * (size_t)cols, sizeof(Cell));
    w->touched = calloc((size_t)lines, 1);
    if (!w->cells || !w->touched) {
        free(w->cells);
        free(w->touched);
        free(w);
        return NULL;
    }
    w->lines = lines;
    w->cols = cols;
    w->stride = cols;
    w->begy = y;
    w->begx = x;
    w->owns = true;
    w->delay = -1;
    w->bot = lines - 1;
    w->bkgd = ' ';
    Cell b = blank_cell(w);
    for (int i = 0; i < lines * cols; i++) w->cells[i] = b;
    memset(w->touched, 1, (size_t)lines);
    return w;
}

static void scroll_region(WINDOW *w, int top, int bot, int n)
{
    if (n == 0 || top > bot) return;
    Cell b = blank_cell(w);
    int height = bot - top + 1;
    if (n >= height || -n >= height) {
        for (int y = top; y <= bot; y++)
            for (int x = 0; x < w->cols; x++) *cell_at(w, y, x) = b;
    } else if (n > 0) {
        for (int y = top; y <= bot - n; y++) memmove(cell_at(w, y, 0), cell_at(w, y + n, 0), sizeof(Cell) * (size_t)w->cols);
        for (int y = bot - n + 1; y <= bot; y++)
            for (int x = 0; x < w->cols; x++) *cell_at(w, y, x) = b;
    } else {
        n = -n;
        for (int y = bot; y >= top + n; y--) memmove(cell_at(w, y, 0), cell_at(w, y - n, 0), sizeof(Cell) * (size_t)w->cols);
        for (int y = top; y < top + n; y++)
            for (int x = 0; x < w->cols; x++) *cell_at(w, y, x) = b;
    }
    for (int y = top; y <= bot; y++) touch_line(w, y);
}

static void immediate(WINDOW *w)
{
    if (w->immed) wrefresh(w);
}

/* Moves to the next line after a newline or a wrap; false when the window cannot scroll. */
static bool next_line(WINDOW *w)
{
    if (w->cury == w->bot) {
        if (!w->scroll) return false;
        scroll_region(w, w->top, w->bot, 1);
    } else if (w->cury < w->lines - 1) {
        w->cury++;
    } else {
        return false;
    }
    return true;
}

static int put_cell(WINDOW *w, uint32_t cp, attr_t attr)
{
    if (cp == ' ' && (w->bkgd & A_CHARTEXT) && (w->bkgd & A_CHARTEXT) != ' ') cp = w->bkgd & A_CHARTEXT;
    Cell *c = cell_at(w, w->cury, w->curx);
    c->ch = cp;
    c->attr = merge_attr(w, attr);
    touch_line(w, w->cury);
    if (++w->curx >= w->cols) {
        w->curx = 0;
        if (!next_line(w)) {
            w->curx = w->cols - 1;
            return ERR;
        }
    }
    return OK;
}

static void clear_to_eol(WINDOW *w)
{
    Cell b = blank_cell(w);
    for (int x = w->curx; x < w->cols; x++) *cell_at(w, w->cury, x) = b;
    touch_line(w, w->cury);
}

static int add_codepoint(WINDOW *w, uint32_t cp, attr_t attr)
{
    switch (cp) {
    case '\n':
        clear_to_eol(w);
        w->curx = 0;
        if (!next_line(w)) return ERR;
        return OK;
    case '\r':
        w->curx = 0;
        return OK;
    case '\b':
        if (w->curx > 0) w->curx--;
        return OK;
    case '\t': {
        int next = (w->curx / TABSIZE + 1) * TABSIZE;
        while (w->curx < next) {
            int start = w->cury;
            if (put_cell(w, ' ', attr) == ERR) return ERR;
            if (w->cury != start) break;
        }
        return OK;
    }
    default:
        break;
    }
    if (cp < 0x20 || cp == 0x7F) {
        const char *text = unctrl(cp);
        for (; *text; text++)
            if (put_cell(w, (unsigned char)*text, attr) == ERR) return ERR;
        return OK;
    }
    return put_cell(w, cp, attr);
}

/* waddch() takes bytes: multi-byte UTF-8 characters are collected first. */
static int add_byte(WINDOW *w, unsigned char byte, attr_t attr)
{
    if (w->u8need > 0 && (byte & 0xC0) == 0x80) {
        w->u8cp = (w->u8cp << 6) | (byte & 0x3F);
        if (--w->u8need == 0) return add_codepoint(w, w->u8cp, attr);
        return OK;
    }
    w->u8need = 0;
    if (byte >= 0xF0 && byte < 0xF8) { w->u8cp = byte & 0x07; w->u8need = 3; return OK; }
    if (byte >= 0xE0) { w->u8cp = byte & 0x0F; w->u8need = 2; return OK; }
    if (byte >= 0xC2 && byte < 0xE0) { w->u8cp = byte & 0x1F; w->u8need = 1; return OK; }
    return add_codepoint(w, byte, attr);
}

int waddch(WINDOW *w, const chtype ch)
{
    if (!w) return ERR;
    int r;
    if (ch & A_ALTCHARSET) r = put_cell(w, ch & A_CHARTEXT, ch & A_ATTRIBUTES);
    else r = add_byte(w, (unsigned char)(ch & A_CHARTEXT), ch & A_ATTRIBUTES);
    immediate(w);
    return r;
}

static int add_utf8(WINDOW *w, const char *s, int n, attr_t attr)
{
    if (!w || !s) return ERR;
    int r = OK;
    for (int i = 0; s[i] && (n < 0 || i < n); i++)
        if (add_byte(w, (unsigned char)s[i], attr) == ERR) { r = ERR; break; }
    immediate(w);
    return r;
}

int waddnstr(WINDOW *w, const char *s, int n) { return add_utf8(w, s, n, 0); }
int waddstr(WINDOW *w, const char *s) { return add_utf8(w, s, -1, 0); }
int addch(const chtype ch) { return waddch(stdscr, ch); }
int addstr(const char *s) { return waddstr(stdscr, s); }
int addnstr(const char *s, int n) { return waddnstr(stdscr, s, n); }
int mvaddch(int y, int x, const chtype ch) { return move(y, x) == ERR ? ERR : addch(ch); }
int mvwaddch(WINDOW *w, int y, int x, const chtype ch) { return wmove(w, y, x) == ERR ? ERR : waddch(w, ch); }
int mvaddstr(int y, int x, const char *s) { return move(y, x) == ERR ? ERR : addstr(s); }
int mvaddnstr(int y, int x, const char *s, int n) { return move(y, x) == ERR ? ERR : addnstr(s, n); }
int mvwaddstr(WINDOW *w, int y, int x, const char *s) { return wmove(w, y, x) == ERR ? ERR : waddstr(w, s); }
int mvwaddnstr(WINDOW *w, int y, int x, const char *s, int n) { return wmove(w, y, x) == ERR ? ERR : waddnstr(w, s, n); }
int wechochar(WINDOW *w, const chtype ch) { int r = waddch(w, ch); wrefresh(w); return r; }
int echochar(const chtype ch) { return wechochar(stdscr, ch); }

int waddchnstr(WINDOW *w, const chtype *s, int n)
{
    if (!w || !s) return ERR;
    for (int i = 0, x = w->curx; s[i] && (n < 0 || i < n) && x < w->cols; i++, x++) {
        Cell *c = cell_at(w, w->cury, x);
        c->ch = s[i] & A_CHARTEXT;
        c->attr = s[i] & A_ATTRIBUTES;
    }
    touch_line(w, w->cury);
    return OK;
}
int waddchstr(WINDOW *w, const chtype *s) { return waddchnstr(w, s, -1); }
int addchstr(const chtype *s) { return waddchstr(stdscr, s); }
int addchnstr(const chtype *s, int n) { return waddchnstr(stdscr, s, n); }
int mvaddchstr(int y, int x, const chtype *s) { return move(y, x) == ERR ? ERR : addchstr(s); }
int mvwaddchstr(WINDOW *w, int y, int x, const chtype *s) { return wmove(w, y, x) == ERR ? ERR : waddchstr(w, s); }

int vw_printw(WINDOW *w, const char *fmt, va_list args)
{
    char small[512];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(small, sizeof small, fmt, copy);
    va_end(copy);
    if (n < 0) return ERR;
    if ((size_t)n < sizeof small) return waddstr(w, small);
    char *big = malloc((size_t)n + 1);
    if (!big) return ERR;
    vsnprintf(big, (size_t)n + 1, fmt, args);
    int r = waddstr(w, big);
    free(big);
    return r;
}
int vwprintw(WINDOW *w, const char *fmt, va_list args) { return vw_printw(w, fmt, args); }

int printw(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    int r = vw_printw(stdscr, fmt, a);
    va_end(a);
    return r;
}

int wprintw(WINDOW *w, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    int r = vw_printw(w, fmt, a);
    va_end(a);
    return r;
}

int mvprintw(int y, int x, const char *fmt, ...)
{
    if (move(y, x) == ERR) return ERR;
    va_list a;
    va_start(a, fmt);
    int r = vw_printw(stdscr, fmt, a);
    va_end(a);
    return r;
}

int mvwprintw(WINDOW *w, int y, int x, const char *fmt, ...)
{
    if (wmove(w, y, x) == ERR) return ERR;
    va_list a;
    va_start(a, fmt);
    int r = vw_printw(w, fmt, a);
    va_end(a);
    return r;
}

int wmove(WINDOW *w, int y, int x)
{
    if (!w || y < 0 || x < 0 || y >= w->lines || x >= w->cols) return ERR;
    w->cury = y;
    w->curx = x;
    w->u8need = 0;
    w->moved = true;
    return OK;
}
int move(int y, int x) { return wmove(stdscr, y, x); }

int winsch(WINDOW *w, chtype ch)
{
    if (!w) return ERR;
    memmove(cell_at(w, w->cury, w->curx + 1), cell_at(w, w->cury, w->curx), sizeof(Cell) * (size_t)(w->cols - w->curx - 1));
    Cell *c = cell_at(w, w->cury, w->curx);
    c->ch = ch & A_CHARTEXT;
    c->attr = merge_attr(w, ch & A_ATTRIBUTES);
    touch_line(w, w->cury);
    return OK;
}
int insch(chtype ch) { return winsch(stdscr, ch); }
int mvinsch(int y, int x, chtype ch) { return move(y, x) == ERR ? ERR : insch(ch); }
int mvwinsch(WINDOW *w, int y, int x, chtype ch) { return wmove(w, y, x) == ERR ? ERR : winsch(w, ch); }

int winsstr(WINDOW *w, const char *s)
{
    if (!w || !s) return ERR;
    size_t n = strlen(s);
    for (size_t i = n; i > 0; i--) winsch(w, (unsigned char)s[i - 1]);
    return OK;
}
int insstr(const char *s) { return winsstr(stdscr, s); }
int mvinsstr(int y, int x, const char *s) { return move(y, x) == ERR ? ERR : insstr(s); }
int mvwinsstr(WINDOW *w, int y, int x, const char *s) { return wmove(w, y, x) == ERR ? ERR : winsstr(w, s); }

int wdelch(WINDOW *w)
{
    if (!w) return ERR;
    memmove(cell_at(w, w->cury, w->curx), cell_at(w, w->cury, w->curx + 1), sizeof(Cell) * (size_t)(w->cols - w->curx - 1));
    *cell_at(w, w->cury, w->cols - 1) = blank_cell(w);
    touch_line(w, w->cury);
    return OK;
}
int delch(void) { return wdelch(stdscr); }
int mvdelch(int y, int x) { return move(y, x) == ERR ? ERR : delch(); }
int mvwdelch(WINDOW *w, int y, int x) { return wmove(w, y, x) == ERR ? ERR : wdelch(w); }

int winsdelln(WINDOW *w, int n)
{
    if (!w) return ERR;
    scroll_region(w, w->cury, w->bot >= w->cury ? w->bot : w->lines - 1, -n);
    return OK;
}
int insdelln(int n) { return winsdelln(stdscr, n); }
int winsertln(WINDOW *w) { return winsdelln(w, 1); }
int insertln(void) { return winsertln(stdscr); }
int wdeleteln(WINDOW *w) { return winsdelln(w, -1); }
int deleteln(void) { return wdeleteln(stdscr); }

int wscrl(WINDOW *w, int n)
{
    if (!w || !w->scroll) return ERR;
    scroll_region(w, w->top, w->bot, n);
    return OK;
}
int scroll(WINDOW *w) { return wscrl(w, 1); }
int scrl(int n) { return wscrl(stdscr, n); }

int werase(WINDOW *w)
{
    if (!w) return ERR;
    Cell b = blank_cell(w);
    for (int y = 0; y < w->lines; y++) {
        for (int x = 0; x < w->cols; x++) *cell_at(w, y, x) = b;
        touch_line(w, y);
    }
    w->cury = w->curx = 0;
    return OK;
}
int erase(void) { return werase(stdscr); }
int wclear(WINDOW *w)
{
    if (werase(w) == ERR) return ERR;
    w->clear = true;
    return OK;
}
int clear(void) { return wclear(stdscr); }
int wclrtoeol(WINDOW *w)
{
    if (!w) return ERR;
    clear_to_eol(w);
    return OK;
}
int clrtoeol(void) { return wclrtoeol(stdscr); }
int wclrtobot(WINDOW *w)
{
    if (!w) return ERR;
    clear_to_eol(w);
    Cell b = blank_cell(w);
    for (int y = w->cury + 1; y < w->lines; y++) {
        for (int x = 0; x < w->cols; x++) *cell_at(w, y, x) = b;
        touch_line(w, y);
    }
    return OK;
}
int clrtobot(void) { return wclrtobot(stdscr); }

chtype winch(WINDOW *w)
{
    if (!w) return (chtype)ERR;
    Cell *c = cell_at(w, w->cury, w->curx);
    return (c->ch <= 0xFF ? c->ch : '?') | c->attr;
}
chtype inch(void) { return winch(stdscr); }
chtype mvinch(int y, int x) { return move(y, x) == ERR ? (chtype)ERR : inch(); }
chtype mvwinch(WINDOW *w, int y, int x) { return wmove(w, y, x) == ERR ? (chtype)ERR : winch(w); }

int winnstr(WINDOW *w, char *s, int n)
{
    if (!w || !s) return ERR;
    int i = 0;
    for (int x = w->curx; x < w->cols && (n < 0 || i < n); x++) {
        uint32_t cp = display_char(cell_at(w, w->cury, x));
        s[i++] = cp < 0x80 ? (char)cp : '?';
    }
    s[i] = 0;
    return i;
}
int winstr(WINDOW *w, char *s) { return winnstr(w, s, -1); }
int instr(char *s) { return winstr(stdscr, s); }
int innstr(char *s, int n) { return winnstr(stdscr, s, n); }
int mvinstr(int y, int x, char *s) { return move(y, x) == ERR ? ERR : instr(s); }
int mvinnstr(int y, int x, char *s, int n) { return move(y, x) == ERR ? ERR : innstr(s, n); }
int mvwinstr(WINDOW *w, int y, int x, char *s) { return wmove(w, y, x) == ERR ? ERR : winstr(w, s); }
int mvwinnstr(WINDOW *w, int y, int x, char *s, int n) { return wmove(w, y, x) == ERR ? ERR : winnstr(w, s, n); }

/* ---------------------------------------------------------------- lines and borders */

int whline(WINDOW *w, chtype ch, int n)
{
    if (!w) return ERR;
    if ((ch & A_CHARTEXT) == 0) ch |= ACS_HLINE;
    for (int x = w->curx; x < w->cols && n-- > 0; x++) {
        Cell *c = cell_at(w, w->cury, x);
        c->ch = ch & A_CHARTEXT;
        c->attr = merge_attr(w, ch & A_ATTRIBUTES);
    }
    touch_line(w, w->cury);
    return OK;
}

int wvline(WINDOW *w, chtype ch, int n)
{
    if (!w) return ERR;
    if ((ch & A_CHARTEXT) == 0) ch |= ACS_VLINE;
    for (int y = w->cury; y < w->lines && n-- > 0; y++) {
        Cell *c = cell_at(w, y, w->curx);
        c->ch = ch & A_CHARTEXT;
        c->attr = merge_attr(w, ch & A_ATTRIBUTES);
        touch_line(w, y);
    }
    return OK;
}
int hline(chtype ch, int n) { return whline(stdscr, ch, n); }
int vline(chtype ch, int n) { return wvline(stdscr, ch, n); }
int mvhline(int y, int x, chtype ch, int n) { return move(y, x) == ERR ? ERR : hline(ch, n); }
int mvwhline(WINDOW *w, int y, int x, chtype ch, int n) { return wmove(w, y, x) == ERR ? ERR : whline(w, ch, n); }
int mvvline(int y, int x, chtype ch, int n) { return move(y, x) == ERR ? ERR : vline(ch, n); }
int mvwvline(WINDOW *w, int y, int x, chtype ch, int n) { return wmove(w, y, x) == ERR ? ERR : wvline(w, ch, n); }

static void set_cell(WINDOW *w, int y, int x, chtype ch)
{
    Cell *c = cell_at(w, y, x);
    c->ch = ch & A_CHARTEXT;
    c->attr = merge_attr(w, ch & A_ATTRIBUTES);
    touch_line(w, y);
}

int wborder(WINDOW *w, chtype ls, chtype rs, chtype ts, chtype bs, chtype tl, chtype tr, chtype bl, chtype br)
{
    if (!w) return ERR;
    if (!(ls & A_CHARTEXT)) ls |= ACS_VLINE;
    if (!(rs & A_CHARTEXT)) rs |= ACS_VLINE;
    if (!(ts & A_CHARTEXT)) ts |= ACS_HLINE;
    if (!(bs & A_CHARTEXT)) bs |= ACS_HLINE;
    if (!(tl & A_CHARTEXT)) tl |= ACS_ULCORNER;
    if (!(tr & A_CHARTEXT)) tr |= ACS_URCORNER;
    if (!(bl & A_CHARTEXT)) bl |= ACS_LLCORNER;
    if (!(br & A_CHARTEXT)) br |= ACS_LRCORNER;
    int r = w->lines - 1, c = w->cols - 1;
    for (int x = 1; x < c; x++) {
        set_cell(w, 0, x, ts);
        set_cell(w, r, x, bs);
    }
    for (int y = 1; y < r; y++) {
        set_cell(w, y, 0, ls);
        set_cell(w, y, c, rs);
    }
    set_cell(w, 0, 0, tl);
    set_cell(w, 0, c, tr);
    set_cell(w, r, 0, bl);
    set_cell(w, r, c, br);
    return OK;
}
int border(chtype ls, chtype rs, chtype ts, chtype bs, chtype tl, chtype tr, chtype bl, chtype br)
{
    return wborder(stdscr, ls, rs, ts, bs, tl, tr, bl, br);
}
int box(WINDOW *w, chtype verch, chtype horch) { return wborder(w, verch, verch, horch, horch, 0, 0, 0, 0); }

/* ---------------------------------------------------------------- attributes and colors */

int wattron(WINDOW *w, int a)
{
    if (!w) return ERR;
    attr_t add = (attr_t)a;
    if (add & A_COLOR) w->attrs &= ~A_COLOR;
    w->attrs |= add & A_ATTRIBUTES;
    return OK;
}
int wattroff(WINDOW *w, int a)
{
    if (!w) return ERR;
    attr_t off = (attr_t)a;
    if (off & A_COLOR) w->attrs &= ~A_COLOR;
    w->attrs &= ~(off & A_ATTRIBUTES & ~A_COLOR);
    return OK;
}
int wattrset(WINDOW *w, int a)
{
    if (!w) return ERR;
    w->attrs = (attr_t)a & A_ATTRIBUTES;
    return OK;
}
int attron(int a) { return wattron(stdscr, a); }
int attroff(int a) { return wattroff(stdscr, a); }
int attrset(int a) { return wattrset(stdscr, a); }
int wattr_on(WINDOW *w, attr_t a, void *o) { (void)o; return wattron(w, (int)a); }
int wattr_off(WINDOW *w, attr_t a, void *o) { (void)o; return wattroff(w, (int)a); }
int wattr_set(WINDOW *w, attr_t a, short pair, void *o)
{
    (void)o;
    return wattrset(w, (int)((a & ~A_COLOR) | COLOR_PAIR(pair)));
}
int wattr_get(WINDOW *w, attr_t *a, short *pair, void *o)
{
    (void)o;
    if (!w) return ERR;
    if (a) *a = w->attrs;
    if (pair) *pair = (short)PAIR_NUMBER(w->attrs);
    return OK;
}
int attr_on(attr_t a, void *o) { return wattr_on(stdscr, a, o); }
int attr_off(attr_t a, void *o) { return wattr_off(stdscr, a, o); }
int attr_set(attr_t a, short pair, void *o) { return wattr_set(stdscr, a, pair, o); }
int attr_get(attr_t *a, short *pair, void *o) { return wattr_get(stdscr, a, pair, o); }
int wcolor_set(WINDOW *w, short pair, void *o)
{
    (void)o;
    if (!w) return ERR;
    w->attrs = (w->attrs & ~A_COLOR) | COLOR_PAIR(pair);
    return OK;
}
int color_set(short pair, void *o) { return wcolor_set(stdscr, pair, o); }
int wstandout(WINDOW *w) { return wattron(w, (int)A_STANDOUT); }
int wstandend(WINDOW *w) { return wattrset(w, A_NORMAL); }
int standout(void) { return wstandout(stdscr); }
int standend(void) { return wstandend(stdscr); }
attr_t getattrs(const WINDOW *w) { return w ? w->attrs : A_NORMAL; }

int wchgat(WINDOW *w, int n, attr_t a, short pair, const void *o)
{
    (void)o;
    if (!w) return ERR;
    for (int x = w->curx; x < w->cols && (n < 0 || n-- > 0); x++)
        cell_at(w, w->cury, x)->attr = (a & ~A_COLOR) | COLOR_PAIR(pair);
    touch_line(w, w->cury);
    return OK;
}
int chgat(int n, attr_t a, short pair, const void *o) { return wchgat(stdscr, n, a, pair, o); }
int mvchgat(int y, int x, int n, attr_t a, short pair, const void *o) { return move(y, x) == ERR ? ERR : chgat(n, a, pair, o); }
int mvwchgat(WINDOW *w, int y, int x, int n, attr_t a, short pair, const void *o)
{
    return wmove(w, y, x) == ERR ? ERR : wchgat(w, n, a, pair, o);
}

void wbkgdset(WINDOW *w, chtype ch)
{
    if (!w) return;
    if (!(ch & A_CHARTEXT)) ch |= ' ';
    w->bkgd = ch;
}
int wbkgd(WINDOW *w, chtype ch)
{
    if (!w) return ERR;
    chtype old = w->bkgd;
    wbkgdset(w, ch);
    /* Cells drawn with the old background take the new one. */
    for (int y = 0; y < w->lines; y++) {
        for (int x = 0; x < w->cols; x++) {
            Cell *c = cell_at(w, y, x);
            if (c->ch == (old & A_CHARTEXT)) c->ch = w->bkgd & A_CHARTEXT;
            attr_t color = c->attr & A_COLOR;
            if (!color || color == (old & A_COLOR)) color = w->bkgd & A_COLOR;
            c->attr = ((c->attr & ~(old & A_ATTRIBUTES)) & ~A_COLOR) | (w->bkgd & A_ATTRIBUTES & ~A_COLOR) | color;
        }
        touch_line(w, y);
    }
    return OK;
}
void bkgdset(chtype ch) { wbkgdset(stdscr, ch); }
int bkgd(chtype ch) { return wbkgd(stdscr, ch); }
chtype getbkgd(WINDOW *w) { return w ? w->bkgd : 0; }

int start_color(void)
{
    colors_started = true;
    COLORS = 256;
    COLOR_PAIRS = 256;
    pair_fg[0] = (short)default_fg;
    pair_bg[0] = (short)default_bg;
    return OK;
}
bool has_colors(void) { return TRUE; }
bool can_change_color(void) { return FALSE; }
int use_default_colors(void) { return assume_default_colors(-1, -1); }
int assume_default_colors(int fg, int bg)
{
    default_fg = fg;
    default_bg = bg;
    pair_fg[0] = (short)fg;
    pair_bg[0] = (short)bg;
    full_redraw = true;
    return OK;
}
int init_pair(short pair, short fg, short bg)
{
    if (pair < 1 || pair >= 256 || fg < -1 || fg > 255 || bg < -1 || bg > 255) return ERR;
    if (pair_fg[pair] != fg || pair_bg[pair] != bg) full_redraw = true;
    pair_fg[pair] = fg;
    pair_bg[pair] = bg;
    return OK;
}
int init_extended_pair(int pair, int fg, int bg) { return init_pair((short)pair, (short)fg, (short)bg); }
int pair_content(short pair, short *fg, short *bg)
{
    if (pair < 0 || pair >= 256) return ERR;
    if (fg) *fg = pair_fg[pair];
    if (bg) *bg = pair_bg[pair];
    return OK;
}
int extended_pair_content(int pair, int *fg, int *bg)
{
    short f, b;
    if (pair_content((short)pair, &f, &b) == ERR) return ERR;
    if (fg) *fg = f;
    if (bg) *bg = b;
    return OK;
}
static int next_free_pair = 1;
int find_pair(int fg, int bg)
{
    for (int p = 1; p < 256; p++)
        if (pair_fg[p] == fg && pair_bg[p] == bg && p < next_free_pair) return p;
    return -1;
}
int alloc_pair(int fg, int bg)
{
    int p = find_pair(fg, bg);
    if (p > 0) return p;
    if (next_free_pair >= 256) return -1;
    p = next_free_pair++;
    init_pair((short)p, (short)fg, (short)bg);
    return p;
}
int free_pair(int pair) { return pair > 0 && pair < 256 ? OK : ERR; }
void reset_color_pairs(void)
{
    for (int p = 1; p < 256; p++) pair_fg[p] = pair_bg[p] = 0;
    next_free_pair = 1;
    full_redraw = true;
}
int init_color(short color, short r, short g, short b)
{
    (void)color; (void)r; (void)g; (void)b;
    return ERR;
}
int color_content(short color, short *r, short *g, short *b)
{
    static const short base[16][3] = {
        {0, 0, 0}, {800, 0, 0}, {0, 800, 0}, {800, 800, 0}, {0, 0, 800}, {800, 0, 800}, {0, 800, 800}, {800, 800, 800},
        {500, 500, 500}, {1000, 0, 0}, {0, 1000, 0}, {1000, 1000, 0}, {0, 0, 1000}, {1000, 0, 1000}, {0, 1000, 1000},
        {1000, 1000, 1000},
    };
    if (color < 0 || color >= COLORS) return ERR;
    short v[3];
    if (color < 16) { v[0] = base[color][0]; v[1] = base[color][1]; v[2] = base[color][2]; }
    else if (color >= 232) { v[0] = v[1] = v[2] = (short)((8 + (color - 232) * 10) * 1000 / 255); }
    else {
        int n = color - 16;
        int levels[3] = { n / 36, (n / 6) % 6, n % 6 };
        for (int i = 0; i < 3; i++) v[i] = (short)((levels[i] ? 55 + levels[i] * 40 : 0) * 1000 / 255);
    }
    if (r) *r = v[0];
    if (g) *g = v[1];
    if (b) *b = v[2];
    return OK;
}
attr_t termattrs(void) { return A_STANDOUT | A_UNDERLINE | A_REVERSE | A_BLINK | A_DIM | A_BOLD | A_ALTCHARSET | A_INVIS | A_ITALIC; }

/* ---------------------------------------------------------------- screen */

static Cell *alloc_screen(int lines, int cols, Cell fill)
{
    Cell *s = malloc(sizeof(Cell) * (size_t)lines * (size_t)cols);
    if (s)
        for (int i = 0; i < lines * cols; i++) s[i] = fill;
    return s;
}

static void bind_screens(void)
{
    phys_win.lines = virt_win.lines = LINES;
    phys_win.cols = virt_win.cols = COLS;
    phys_win.stride = virt_win.stride = COLS;
    phys_win.cells = pscr;
    virt_win.cells = vscr;
    phys_win.bot = virt_win.bot = LINES - 1;
    phys_win.delay = virt_win.delay = -1;
    phys_win.bkgd = virt_win.bkgd = ' ';
    static unsigned char *touched;
    free(touched);
    touched = calloc((size_t)LINES, 1);
    phys_win.touched = virt_win.touched = touched;
    curscr = &phys_win;
    newscr = &virt_win;
}

static int env_size(const char *name, int fallback)
{
    const char *v = getenv(name);
    int n = v ? atoi(v) : 0;
    return n > 0 && n < 1000 ? n : fallback;
}

WINDOW *initscr(void)
{
    if (started) return stdscr;
    LINES = env_size("LINES", 24);
    COLS = env_size("COLUMNS", 80);
    Cell blank = { ' ', 0 };
    vscr = alloc_screen(LINES, COLS, blank);
    pscr = alloc_screen(LINES, COLS, blank);
    stdscr = alloc_window(LINES, COLS, 0, 0);
    if (!vscr || !pscr || !stdscr) {
        fputs("initscr: out of memory\n", stderr);
        exit(1);
    }
    bind_screens();
    pair_fg[0] = pair_bg[0] = -1;
    started = true;
    enter_screen();
    out_flush();
    return stdscr;
}

SCREEN *newterm(const char *type, FILE *out, FILE *in)
{
    (void)type; (void)out; (void)in;
    static SCREEN screen;
    initscr();
    return &screen;
}
SCREEN *set_term(SCREEN *s) { return s; }
void delscreen(SCREEN *s) { (void)s; }

int endwin(void)
{
    if (!started) return ERR;
    if (on_screen) {
        out_str("\x1b[0m\x1b[?1000l\x1b[?1003l\x1b[?1006l\x1b[?25h\x1b[?1049l");
        on_screen = false;
    }
    out_flush();
    return OK;
}
bool isendwin(void) { return started && !on_screen; }

static void emit_attr(attr_t a)
{
    char tmp[64];
    out_str("\x1b[0");
    if (a & A_BOLD) out_str(";1");
    if (a & A_DIM) out_str(";2");
    if (a & A_ITALIC) out_str(";3");
    if (a & A_UNDERLINE) out_str(";4");
    if (a & A_BLINK) out_str(";5");
    if (a & (A_REVERSE | A_STANDOUT)) out_str(";7");
    if (a & A_INVIS) out_str(";8");
    int pair = PAIR_NUMBER(a);
    int fg = pair_fg[pair], bg = pair_bg[pair];
    if (pair == 0) { fg = default_fg; bg = default_bg; }
    if (fg >= 0) {
        if (fg < 8) snprintf(tmp, sizeof tmp, ";%d", 30 + fg);
        else if (fg < 16) snprintf(tmp, sizeof tmp, ";%d", 90 + fg - 8);
        else snprintf(tmp, sizeof tmp, ";38;5;%d", fg);
        out_str(tmp);
    }
    if (bg >= 0) {
        if (bg < 8) snprintf(tmp, sizeof tmp, ";%d", 40 + bg);
        else if (bg < 16) snprintf(tmp, sizeof tmp, ";%d", 100 + bg - 8);
        else snprintf(tmp, sizeof tmp, ";48;5;%d", bg);
        out_str(tmp);
    }
    out_str("m");
}

int doupdate(void)
{
    if (!started) return ERR;
    if (!on_screen) enter_screen();
    if (full_redraw) {
        out_str("\x1b[0m\x1b[H\x1b[2J");
        /* Blank cells are drawn too, so cells drawn with colors are repainted. */
        for (int i = 0; i < LINES * COLS; i++) pscr[i] = (Cell){ 0xFFFFFFFFu, 0 };
        full_redraw = false;
    }
    int ty = -1, tx = -1;
    attr_t tattr = (attr_t)-1;
    for (int y = 0; y < LINES; y++) {
        for (int x = 0; x < COLS; x++) {
            Cell *v = &vscr[y * COLS + x], *p = &pscr[y * COLS + x];
            if (v->ch == p->ch && v->attr == p->attr) continue;
            if (p->ch == 0xFFFFFFFFu && v->ch == ' ' && v->attr == 0) {
                *p = *v; /* the screen was just cleared to this */
                continue;
            }
            if (ty != y || tx != x) out_fmt("\x1b[%d;%dH", y + 1, x + 1);
            if (v->attr != tattr) {
                emit_attr(v->attr);
                tattr = v->attr;
            }
            out_utf8(display_char(v));
            *p = *v;
            ty = y;
            tx = x + 1;
            if (tx >= COLS) ty = -1;
        }
    }
    if (tattr != (attr_t)-1) out_str("\x1b[0m");
    if (vcury >= 0 && vcury < LINES && vcurx >= 0 && vcurx < COLS) out_fmt("\x1b[%d;%dH", vcury + 1, vcurx + 1);
    out_flush();
    return OK;
}

static void copy_to_screen(WINDOW *w, int fromy, int fromx, int toy, int tox, int rows, int cols, bool only_touched)
{
    for (int y = 0; y < rows; y++) {
        int sy = toy + y;
        if (sy < 0 || sy >= LINES) continue;
        if (only_touched && !w->touched[fromy + y]) continue;
        for (int x = 0; x < cols; x++) {
            int sx = tox + x;
            if (sx < 0 || sx >= COLS) continue;
            vscr[sy * COLS + sx] = *cell_at(w, fromy + y, fromx + x);
        }
    }
}

int wnoutrefresh(WINDOW *w)
{
    if (!w || !started || w->pad) return ERR;
    if (w == curscr) {
        full_redraw = true;
        return OK;
    }
    if (w == newscr) return OK;
    if (w->clear) {
        full_redraw = true;
        w->clear = false;
        memset(w->touched, 1, (size_t)w->lines);
    }
    copy_to_screen(w, 0, 0, w->begy, w->begx, w->lines, w->cols, true);
    memset(w->touched, 0, (size_t)w->lines);
    w->moved = false;
    if (!w->leave) {
        vcury = w->begy + w->cury;
        vcurx = w->begx + w->curx;
    }
    return OK;
}

int wrefresh(WINDOW *w)
{
    if (wnoutrefresh(w) == ERR) return ERR;
    return doupdate();
}
int refresh(void) { return wrefresh(stdscr); }
int redrawwin(WINDOW *w) { return touchwin(w); }
int wredrawln(WINDOW *w, int beg, int num) { return wtouchln(w, beg, num, 1); }
int clearok(WINDOW *w, bool flag)
{
    if (!w) return ERR;
    if (w == curscr) full_redraw = flag;
    else w->clear = flag;
    return OK;
}

int pnoutrefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow, int smaxcol)
{
    if (!pad || !pad->pad || !started) return ERR;
    if (pminrow < 0) pminrow = 0;
    if (pmincol < 0) pmincol = 0;
    if (sminrow < 0) sminrow = 0;
    if (smincol < 0) smincol = 0;
    if (smaxrow >= LINES) smaxrow = LINES - 1;
    if (smaxcol >= COLS) smaxcol = COLS - 1;
    int rows = smaxrow - sminrow + 1, cols = smaxcol - smincol + 1;
    if (rows > pad->lines - pminrow) rows = pad->lines - pminrow;
    if (cols > pad->cols - pmincol) cols = pad->cols - pmincol;
    if (rows <= 0 || cols <= 0) return ERR;
    copy_to_screen(pad, pminrow, pmincol, sminrow, smincol, rows, cols, false);
    memset(pad->touched, 0, (size_t)pad->lines);
    pad->begy = sminrow - pminrow;
    pad->begx = smincol - pmincol;
    if (!pad->leave) {
        vcury = sminrow + pad->cury - pminrow;
        vcurx = smincol + pad->curx - pmincol;
    }
    return OK;
}
int prefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow, int smaxcol)
{
    if (pnoutrefresh(pad, pminrow, pmincol, sminrow, smincol, smaxrow, smaxcol) == ERR) return ERR;
    return doupdate();
}

int resize_term(int lines, int cols)
{
    if (!started || lines <= 0 || cols <= 0) return ERR;
    Cell blank = { ' ', 0 };
    Cell *v = alloc_screen(lines, cols, blank), *p = alloc_screen(lines, cols, blank);
    if (!v || !p) {
        free(v);
        free(p);
        return ERR;
    }
    free(vscr);
    free(pscr);
    vscr = v;
    pscr = p;
    LINES = lines;
    COLS = cols;
    bind_screens();
    wresize(stdscr, lines, cols);
    full_redraw = true;
    return OK;
}
int resizeterm(int lines, int cols)
{
    if (lines == LINES && cols == COLS) return OK;
    return resize_term(lines, cols);
}
bool is_term_resized(int lines, int cols) { return lines != LINES || cols != COLS; }
void use_env(bool flag) { (void)flag; }

const char *curses_version(void) { return "ncurses 6.6 (NativeForge web curses)"; }
const char *longname(void) { return "xterm with 256 colors (NativeForge web page)"; }
const char *termname(void) { return "xterm-256color"; }
int baudrate(void) { return 38400; }
char erasechar(void) { return 0x7F; }
char killchar(void) { return 0x15; }
int beep(void) { return OK; }
int flash(void) { return OK; }

int napms(int ms)
{
    if (ms <= 0) return OK;
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
    return OK;
}

int curs_set(int visibility)
{
    if (visibility < 0 || visibility > 2) return ERR;
    int old = cursor_visibility;
    cursor_visibility = visibility;
    if (on_screen) {
        out_str(visibility ? "\x1b[?25h" : "\x1b[?25l");
        out_flush();
    }
    return old;
}

int def_prog_mode(void) { return OK; }
int def_shell_mode(void) { return OK; }
int reset_prog_mode(void) { return OK; }
int reset_shell_mode(void) { return OK; }
int savetty(void) { return OK; }
int resetty(void) { return OK; }
int typeahead(int fd) { (void)fd; return OK; }
bool has_ic(void) { return TRUE; }
bool has_il(void) { return TRUE; }
int ripoffline(int line, int (*init)(WINDOW *, int)) { (void)line; (void)init; return ERR; }
int set_escdelay(int ms) { ESCDELAY = ms; return OK; }
int get_escdelay(void) { return ESCDELAY; }
int set_tabsize(int size) { if (size <= 0) return ERR; TABSIZE = size; return OK; }

/* ---------------------------------------------------------------- modes */

int cbreak(void) { return OK; }
int nocbreak(void) { return OK; }
int raw(void) { return OK; }
int noraw(void) { return OK; }
int echo(void) { echo_on = true; return OK; }
int noecho(void) { echo_on = false; return OK; }
int nl(void) { nl_on = true; return OK; }
int nonl(void) { nl_on = false; return OK; }
int halfdelay(int tenths) { if (tenths < 1 || tenths > 255) return ERR; if (stdscr) stdscr->delay = tenths * 100; return OK; }
int intrflush(WINDOW *w, bool flag) { (void)w; (void)flag; return OK; }
int keypad(WINDOW *w, bool flag) { if (!w) return ERR; w->keypad = flag; return OK; }
int meta(WINDOW *w, bool flag) { (void)w; (void)flag; return OK; }
int nodelay(WINDOW *w, bool flag) { if (!w) return ERR; w->delay = flag ? 0 : -1; return OK; }
int notimeout(WINDOW *w, bool flag) { (void)w; (void)flag; return OK; }
void wtimeout(WINDOW *w, int delay) { if (w) w->delay = delay < 0 ? -1 : delay; }
void timeout(int delay) { wtimeout(stdscr, delay); }
int qiflush(void) { return OK; }
int noqiflush(void) { return OK; }

int idlok(WINDOW *w, bool flag) { (void)w; (void)flag; return OK; }
void idcok(WINDOW *w, bool flag) { (void)w; (void)flag; }
void immedok(WINDOW *w, bool flag) { if (w) w->immed = flag; }
int leaveok(WINDOW *w, bool flag) { if (!w) return ERR; w->leave = flag; return OK; }
int scrollok(WINDOW *w, bool flag) { if (!w) return ERR; w->scroll = flag; return OK; }
int wsetscrreg(WINDOW *w, int top, int bot)
{
    if (!w || top < 0 || bot >= w->lines || top > bot) return ERR;
    w->top = top;
    w->bot = bot;
    return OK;
}
int setscrreg(int top, int bot) { return wsetscrreg(stdscr, top, bot); }
int syncok(WINDOW *w, bool flag) { if (!w) return ERR; w->sync = flag; return OK; }

/* ---------------------------------------------------------------- windows */

WINDOW *newwin(int lines, int cols, int y, int x)
{
    if (lines == 0) lines = LINES - y;
    if (cols == 0) cols = COLS - x;
    if (y < 0 || x < 0) return NULL;
    return alloc_window(lines, cols, y, x);
}

WINDOW *newpad(int lines, int cols)
{
    WINDOW *w = alloc_window(lines, cols, 0, 0);
    if (w) w->pad = true;
    return w;
}

WINDOW *derwin(WINDOW *orig, int lines, int cols, int y, int x)
{
    if (!orig || y < 0 || x < 0) return NULL;
    if (lines == 0) lines = orig->lines - y;
    if (cols == 0) cols = orig->cols - x;
    if (lines <= 0 || cols <= 0 || y + lines > orig->lines || x + cols > orig->cols) return NULL;
    WINDOW *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    w->touched = calloc((size_t)lines, 1);
    if (!w->touched) {
        free(w);
        return NULL;
    }
    w->lines = lines;
    w->cols = cols;
    w->stride = orig->stride;
    w->cells = cell_at(orig, y, x);
    w->parent = orig;
    w->pary = y;
    w->parx = x;
    w->begy = orig->begy + y;
    w->begx = orig->begx + x;
    w->attrs = orig->attrs;
    w->bkgd = orig->bkgd;
    w->delay = -1;
    w->bot = lines - 1;
    w->pad = orig->pad;
    memset(w->touched, 1, (size_t)lines);
    return w;
}

WINDOW *subwin(WINDOW *orig, int lines, int cols, int y, int x)
{
    if (!orig) return NULL;
    return derwin(orig, lines, cols, y - orig->begy, x - orig->begx);
}
WINDOW *subpad(WINDOW *orig, int lines, int cols, int y, int x) { return derwin(orig, lines, cols, y, x); }

int mvderwin(WINDOW *w, int y, int x)
{
    if (!w || !w->parent || y < 0 || x < 0 || y + w->lines > w->parent->lines || x + w->cols > w->parent->cols) return ERR;
    w->cells = cell_at(w->parent, y, x);
    w->pary = y;
    w->parx = x;
    w->begy = w->parent->begy + y;
    w->begx = w->parent->begx + x;
    return touchwin(w);
}

WINDOW *dupwin(WINDOW *w)
{
    if (!w) return NULL;
    WINDOW *d = alloc_window(w->lines, w->cols, w->begy, w->begx);
    if (!d) return NULL;
    for (int y = 0; y < w->lines; y++) memcpy(cell_at(d, y, 0), cell_at(w, y, 0), sizeof(Cell) * (size_t)w->cols);
    d->cury = w->cury;
    d->curx = w->curx;
    d->attrs = w->attrs;
    d->bkgd = w->bkgd;
    d->keypad = w->keypad;
    d->scroll = w->scroll;
    d->delay = w->delay;
    d->pad = w->pad;
    return d;
}

int delwin(WINDOW *w)
{
    if (!w || w == stdscr || w == curscr || w == newscr) return ERR;
    if (w->owns) free(w->cells);
    free(w->touched);
    free(w);
    return OK;
}

int mvwin(WINDOW *w, int y, int x)
{
    if (!w || w->pad || y < 0 || x < 0) return ERR;
    if (w->parent) return ERR;
    w->begy = y;
    w->begx = x;
    return touchwin(w);
}

int wresize(WINDOW *w, int lines, int cols)
{
    if (!w || lines <= 0 || cols <= 0 || !w->owns) return ERR;
    Cell *cells = malloc(sizeof(Cell) * (size_t)lines * (size_t)cols);
    unsigned char *touched = malloc((size_t)lines);
    if (!cells || !touched) {
        free(cells);
        free(touched);
        return ERR;
    }
    Cell b = blank_cell(w);
    for (int y = 0; y < lines; y++)
        for (int x = 0; x < cols; x++) cells[y * cols + x] = (y < w->lines && x < w->cols) ? *cell_at(w, y, x) : b;
    free(w->cells);
    free(w->touched);
    w->cells = cells;
    w->touched = touched;
    memset(touched, 1, (size_t)lines);
    w->lines = lines;
    w->cols = cols;
    w->stride = cols;
    w->top = 0;
    w->bot = lines - 1;
    if (w->cury >= lines) w->cury = lines - 1;
    if (w->curx >= cols) w->curx = cols - 1;
    return OK;
}

void wsyncup(WINDOW *w)
{
    for (int y = 0; w && y < w->lines; y++) touch_line(w, y);
}
void wsyncdown(WINDOW *w) { (void)w; }
void wcursyncup(WINDOW *w)
{
    for (WINDOW *p = w; p && p->parent; p = p->parent) wmove(p->parent, p->pary + p->cury, p->parx + p->curx);
}

int touchwin(WINDOW *w)
{
    if (!w) return ERR;
    memset(w->touched, 1, (size_t)w->lines);
    return OK;
}
int untouchwin(WINDOW *w)
{
    if (!w) return ERR;
    memset(w->touched, 0, (size_t)w->lines);
    return OK;
}
int wtouchln(WINDOW *w, int y, int n, int changed)
{
    if (!w || y < 0 || y >= w->lines) return ERR;
    for (int i = y; i < y + n && i < w->lines; i++) w->touched[i] = changed ? 1 : 0;
    return OK;
}
int touchline(WINDOW *w, int start, int count) { return wtouchln(w, start, count, 1); }
bool is_linetouched(WINDOW *w, int line) { return w && line >= 0 && line < w->lines && w->touched[line]; }
bool is_wintouched(WINDOW *w)
{
    for (int y = 0; w && y < w->lines; y++)
        if (w->touched[y]) return TRUE;
    return FALSE;
}

int copywin(const WINDOW *src, WINDOW *dst, int sminrow, int smincol, int dminrow, int dmincol, int dmaxrow, int dmaxcol,
    int over)
{
    if (!src || !dst) return ERR;
    for (int y = dminrow; y <= dmaxrow; y++) {
        int sy = sminrow + y - dminrow;
        if (y < 0 || y >= dst->lines || sy < 0 || sy >= src->lines) continue;
        for (int x = dmincol; x <= dmaxcol; x++) {
            int sx = smincol + x - dmincol;
            if (x < 0 || x >= dst->cols || sx < 0 || sx >= src->cols) continue;
            const Cell *c = &src->cells[sy * src->stride + sx];
            if (over && c->ch == ' ') continue;
            *cell_at(dst, y, x) = *c;
        }
        touch_line(dst, y);
    }
    return OK;
}

static int overlap_copy(const WINDOW *src, WINDOW *dst, int over)
{
    if (!src || !dst) return ERR;
    int top = src->begy > dst->begy ? src->begy : dst->begy;
    int left = src->begx > dst->begx ? src->begx : dst->begx;
    int bottom = (src->begy + src->lines < dst->begy + dst->lines ? src->begy + src->lines : dst->begy + dst->lines) - 1;
    int right = (src->begx + src->cols < dst->begx + dst->cols ? src->begx + src->cols : dst->begx + dst->cols) - 1;
    if (top > bottom || left > right) return OK;
    return copywin(src, dst, top - src->begy, left - src->begx, top - dst->begy, left - dst->begx, bottom - dst->begy,
        right - dst->begx, over);
}
int overlay(const WINDOW *src, WINDOW *dst) { return overlap_copy(src, dst, 1); }
int overwrite(const WINDOW *src, WINDOW *dst) { return overlap_copy(src, dst, 0); }

int getcury(const WINDOW *w) { return w ? w->cury : ERR; }
int getcurx(const WINDOW *w) { return w ? w->curx : ERR; }
int getbegy(const WINDOW *w) { return w ? w->begy : ERR; }
int getbegx(const WINDOW *w) { return w ? w->begx : ERR; }
int getmaxy(const WINDOW *w) { return w ? w->lines : ERR; }
int getmaxx(const WINDOW *w) { return w ? w->cols : ERR; }
int getpary(const WINDOW *w) { return w && w->parent ? w->pary : -1; }
int getparx(const WINDOW *w) { return w && w->parent ? w->parx : -1; }
WINDOW *wgetparent(const WINDOW *w) { return w ? w->parent : NULL; }
bool is_keypad(const WINDOW *w) { return w && w->keypad; }
bool is_nodelay(const WINDOW *w) { return w && w->delay == 0; }
bool is_scrollok(const WINDOW *w) { return w && w->scroll; }
bool is_leaveok(const WINDOW *w) { return w && w->leave; }
int wgetdelay(const WINDOW *w) { return w ? w->delay : 0; }

/* ---------------------------------------------------------------- input */

static unsigned char in_buf[1024];
static int in_pos, in_len;
static bool in_eof;
static int pushback[16];
static int pushback_count;

#define MOUSE_QUEUE 16
static MEVENT mouse_queue[MOUSE_QUEUE];
static int mouse_head, mouse_count;
static int mouse_pressed_button = -1;

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* Reads more input, waiting at most timeout_ms (-1: forever). False on timeout or end of input. */
static bool fill_input(int timeout_ms)
{
    if (in_eof) return false;
    if (in_pos > 0) {
        memmove(in_buf, in_buf + in_pos, (size_t)(in_len - in_pos));
        in_len -= in_pos;
        in_pos = 0;
    }
    if (in_len >= (int)sizeof in_buf) return true;
    struct pollfd p = { 0, POLLIN, 0 };
    int r = poll(&p, 1, timeout_ms);
    if (r == 0) return false;
    ssize_t n = read(0, in_buf + in_len, sizeof in_buf - (size_t)in_len);
    if (n <= 0) {
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return false;
        in_eof = true;
        return false;
    }
    in_len += (int)n;
    return true;
}

/* The byte at offset i of the unread input, waiting up to timeout_ms for it; -1 when there is none. */
static int peek_byte(int i, int timeout_ms)
{
    long long deadline = timeout_ms < 0 ? -1 : now_ms() + timeout_ms;
    while (in_len - in_pos <= i) {
        int wait = -1;
        if (deadline >= 0) {
            long long left = deadline - now_ms();
            wait = left > 0 ? (int)left : 0;
        }
        if (!fill_input(wait)) return -1;
    }
    return in_buf[in_pos + i];
}

static void queue_mouse(int button, int x, int y, mmask_t state, mmask_t mods)
{
    (void)button;
    if (mouse_count == MOUSE_QUEUE) return;
    MEVENT *e = &mouse_queue[(mouse_head + mouse_count++) % MOUSE_QUEUE];
    e->id = 0;
    e->x = x;
    e->y = y;
    e->z = 0;
    e->bstate = state | mods;
}

/* An SGR mouse report: returns true when it produced an event the program asked for. */
static bool mouse_report(int code, int x, int y, bool press)
{
    mmask_t mods = 0;
    if (code & 4) mods |= BUTTON_SHIFT;
    if (code & 8) mods |= BUTTON_ALT;
    if (code & 16) mods |= BUTTON_CTRL;
    x -= 1;
    y -= 1;
    if (code & 64) { /* wheel */
        int b = (code & 1) ? 5 : 4;
        mmask_t m = NCURSES_MOUSE_MASK(b, NCURSES_BUTTON_PRESSED);
        if (!(mouse_mask & m) || !press) return false;
        queue_mouse(b, x, y, m, mods);
        return true;
    }
    if (code & 32) { /* motion */
        if (!(mouse_mask & REPORT_MOUSE_POSITION)) return false;
        queue_mouse(0, x, y, REPORT_MOUSE_POSITION, mods);
        return true;
    }
    int b = (code & 3) + 1;
    if (b > 3) b = mouse_pressed_button > 0 ? mouse_pressed_button : 1;
    bool produced = false;
    if (press) {
        mouse_pressed_button = b;
        mmask_t m = NCURSES_MOUSE_MASK(b, NCURSES_BUTTON_PRESSED);
        if (mouse_mask & m) { queue_mouse(b, x, y, m, mods); produced = true; }
    } else {
        mmask_t clicked = NCURSES_MOUSE_MASK(b, NCURSES_BUTTON_CLICKED);
        mmask_t released = NCURSES_MOUSE_MASK(b, NCURSES_BUTTON_RELEASED);
        if ((mouse_mask & clicked) && mouse_pressed_button == b) { queue_mouse(b, x, y, clicked, mods); produced = true; }
        else if (mouse_mask & released) { queue_mouse(b, x, y, released, mods); produced = true; }
        mouse_pressed_button = -1;
    }
    return produced;
}

static int tilde_key(int n)
{
    switch (n) {
    case 1: case 7: return KEY_HOME;
    case 2: return KEY_IC;
    case 3: return KEY_DC;
    case 4: case 8: return KEY_END;
    case 5: return KEY_PPAGE;
    case 6: return KEY_NPAGE;
    case 11: case 12: case 13: case 14: case 15: return KEY_F(n - 10);
    case 17: case 18: case 19: case 20: case 21: return KEY_F(n - 11);
    case 23: case 24: return KEY_F(n - 12);
    case 25: case 26: return KEY_F(n - 12);
    case 28: case 29: return KEY_F(n - 13);
    case 31: case 32: case 33: case 34: return KEY_F(n - 14);
    default: return 0;
    }
}

#define SKIP_KEY (-2)

/*
 * Decodes the sequence after ESC. Returns a key, 27 for a lone or unknown ESC (the rest
 * stays to be read as characters), or SKIP_KEY when the sequence was consumed silently.
 */
static int escape_sequence(WINDOW *w)
{
    int wait = ESCDELAY;
    int b = peek_byte(0, wait);
    if (b != '[' && b != 'O') return 27;
    if (b == 'O') {
        int c = peek_byte(1, wait);
        int key = 0;
        switch (c) {
        case 'A': key = KEY_UP; break;
        case 'B': key = KEY_DOWN; break;
        case 'C': key = KEY_RIGHT; break;
        case 'D': key = KEY_LEFT; break;
        case 'H': key = KEY_HOME; break;
        case 'F': key = KEY_END; break;
        case 'M': key = KEY_ENTER; break;
        case 'P': case 'Q': case 'R': case 'S': key = KEY_F(c - 'P' + 1); break;
        default: return 27;
        }
        if (!w->keypad) return 27;
        in_pos += 2;
        return key;
    }
    /* CSI: parameters, intermediates and a final byte. */
    char seq[40];
    int n = 0;
    int c;
    for (;;) {
        c = peek_byte(1 + n, wait);
        if (c < 0 || n >= (int)sizeof seq - 1) return 27;
        seq[n++] = (char)c;
        if (c >= 0x40 && c <= 0x7E) break;
        if (c < 0x20) return 27;
    }
    seq[n] = 0;
    char final = seq[n - 1];
    if (seq[0] == 'M' && n == 1) { /* X10 mouse: three more bytes */
        int cb = peek_byte(2, wait), cx = peek_byte(3, wait), cy = peek_byte(4, wait);
        if (cb < 0 || cx < 0 || cy < 0) return 27;
        in_pos += 5;
        int code = cb - 32;
        bool press = (code & 3) != 3;
        return mouse_report(code, cx - 32, cy - 32, press) ? KEY_MOUSE : SKIP_KEY;
    }
    if (seq[0] == '<' && (final == 'M' || final == 'm')) {
        int code = 0, x = 0, y = 0;
        if (sscanf(seq + 1, "%d;%d;%d", &code, &x, &y) != 3) return 27;
        in_pos += 1 + n;
        return mouse_report(code, x, y, final == 'M') ? KEY_MOUSE : SKIP_KEY;
    }
    if (final == 't') {
        int kind = 0, rows = 0, cols = 0;
        if (sscanf(seq, "%d;%d;%d", &kind, &rows, &cols) == 3 && kind == 8) {
            in_pos += 1 + n;
            if (rows > 0 && cols > 0 && (rows != LINES || cols != COLS)) {
                resizeterm(rows, cols);
                return KEY_RESIZE;
            }
            return SKIP_KEY;
        }
        return 27;
    }
    if (!w->keypad) return 27;
    int p1 = 0, p2 = 0;
    sscanf(seq, "%d;%d", &p1, &p2);
    bool shift = p2 == 2;
    int key = 0;
    switch (final) {
    case 'A': key = shift ? KEY_SR : KEY_UP; break;
    case 'B': key = shift ? KEY_SF : KEY_DOWN; break;
    case 'C': key = shift ? KEY_SRIGHT : KEY_RIGHT; break;
    case 'D': key = shift ? KEY_SLEFT : KEY_LEFT; break;
    case 'H': key = shift ? KEY_SHOME : KEY_HOME; break;
    case 'F': key = shift ? KEY_SEND : KEY_END; break;
    case 'E': key = KEY_B2; break;
    case 'Z': key = KEY_BTAB; break;
    case 'P': case 'Q': case 'R': case 'S': key = KEY_F(final - 'P' + 1); break;
    case '~': key = tilde_key(p1); if (key == KEY_DC && shift) key = KEY_SDC; break;
    default: break;
    }
    in_pos += 1 + n; /* unknown sequences are dropped rather than typed */
    return key ? key : SKIP_KEY;
}

static int read_key(WINDOW *w, int timeout_ms)
{
    long long deadline = timeout_ms < 0 ? -1 : now_ms() + timeout_ms;
    for (;;) {
        int wait = -1;
        if (deadline >= 0) {
            long long left = deadline - now_ms();
            wait = left > 0 ? (int)left : 0;
        }
        int c = peek_byte(0, wait);
        if (c < 0) return ERR;
        in_pos++;
        if (c == 27) {
            int key = escape_sequence(w);
            if (key == SKIP_KEY) {
                if (deadline >= 0 && now_ms() >= deadline) return ERR;
                continue;
            }
            return key;
        }
        if (c == '\r' && nl_on) return '\n';
        if (c == 0x7F && w->keypad) return KEY_BACKSPACE;
        return c;
    }
}

int wgetch(WINDOW *w)
{
    if (!w) return ERR;
    if (pushback_count) return pushback[--pushback_count];
    if (!w->pad && (is_wintouched(w) || w->moved)) wrefresh(w);
    else out_flush();
    int key = read_key(w, w->delay);
    if (key != ERR && echo_on && key < KEY_MIN && key >= 0x20 && key != 0x7F) {
        waddch(w, (chtype)key);
        wrefresh(w);
    }
    return key;
}
int getch(void) { return wgetch(stdscr); }
int mvgetch(int y, int x) { return move(y, x) == ERR ? ERR : getch(); }
int mvwgetch(WINDOW *w, int y, int x) { return wmove(w, y, x) == ERR ? ERR : wgetch(w); }
int ungetch(int ch)
{
    if (pushback_count >= (int)(sizeof pushback / sizeof pushback[0])) return ERR;
    pushback[pushback_count++] = ch;
    return OK;
}
int flushinp(void)
{
    in_pos = in_len = 0;
    pushback_count = 0;
    return OK;
}
bool has_key(int ch) { return ch >= KEY_MIN && ch <= KEY_MAX; }

int wgetnstr(WINDOW *w, char *s, int n)
{
    if (!w || !s) return ERR;
    if (n < 0) n = 1024;
    bool echoing = echo_on;
    echo_on = false;
    int len = 0, result = OK;
    int start_y = w->cury, start_x = w->curx;
    for (;;) {
        int c = wgetch(w);
        if (c == ERR) {
            if (in_eof) { result = len ? OK : ERR; break; }
            continue;
        }
        if (c == '\n' || c == '\r' || c == KEY_ENTER) break;
        if (c == KEY_BACKSPACE || c == 0x7F || c == '\b' || c == KEY_LEFT) {
            if (len == 0) continue;
            do len--; while (len > 0 && ((unsigned char)s[len] & 0xC0) == 0x80);
            if (echoing) {
                int y = w->cury, x = w->curx;
                if (x > 0) x--;
                else if (y > start_y) { y--; x = w->cols - 1; }
                if (y > start_y || x >= start_x) {
                    wmove(w, y, x);
                    waddch(w, ' ');
                    wmove(w, y, x);
                    wrefresh(w);
                }
            }
            continue;
        }
        if (c >= KEY_MIN || c < 0x20) continue;
        if (len < n) {
            s[len++] = (char)c;
            if (echoing) {
                waddch(w, (chtype)c);
                wrefresh(w);
            }
        }
    }
    s[len] = 0;
    echo_on = echoing;
    return result;
}
int wgetstr(WINDOW *w, char *s) { return wgetnstr(w, s, -1); }
int getstr(char *s) { return wgetstr(stdscr, s); }
int getnstr(char *s, int n) { return wgetnstr(stdscr, s, n); }
int mvgetstr(int y, int x, char *s) { return move(y, x) == ERR ? ERR : getstr(s); }
int mvgetnstr(int y, int x, char *s, int n) { return move(y, x) == ERR ? ERR : getnstr(s, n); }
int mvwgetstr(WINDOW *w, int y, int x, char *s) { return wmove(w, y, x) == ERR ? ERR : wgetstr(w, s); }
int mvwgetnstr(WINDOW *w, int y, int x, char *s, int n) { return wmove(w, y, x) == ERR ? ERR : wgetnstr(w, s, n); }

int vw_scanw(WINDOW *w, const char *fmt, va_list args)
{
    char line[1024];
    if (wgetnstr(w, line, sizeof line - 1) == ERR) return ERR;
    return vsscanf(line, fmt, args);
}
int scanw(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    int r = vw_scanw(stdscr, fmt, a);
    va_end(a);
    return r;
}
int wscanw(WINDOW *w, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    int r = vw_scanw(w, fmt, a);
    va_end(a);
    return r;
}
int mvscanw(int y, int x, const char *fmt, ...)
{
    if (move(y, x) == ERR) return ERR;
    va_list a;
    va_start(a, fmt);
    int r = vw_scanw(stdscr, fmt, a);
    va_end(a);
    return r;
}
int mvwscanw(WINDOW *w, int y, int x, const char *fmt, ...)
{
    if (wmove(w, y, x) == ERR) return ERR;
    va_list a;
    va_start(a, fmt);
    int r = vw_scanw(w, fmt, a);
    va_end(a);
    return r;
}

static const struct { int key; const char *name; } KEY_NAMES[] = {
    { KEY_DOWN, "KEY_DOWN" }, { KEY_UP, "KEY_UP" }, { KEY_LEFT, "KEY_LEFT" }, { KEY_RIGHT, "KEY_RIGHT" },
    { KEY_HOME, "KEY_HOME" }, { KEY_BACKSPACE, "KEY_BACKSPACE" }, { KEY_DL, "KEY_DL" }, { KEY_IL, "KEY_IL" },
    { KEY_DC, "KEY_DC" }, { KEY_IC, "KEY_IC" }, { KEY_SF, "KEY_SF" }, { KEY_SR, "KEY_SR" }, { KEY_NPAGE, "KEY_NPAGE" },
    { KEY_PPAGE, "KEY_PPAGE" }, { KEY_ENTER, "KEY_ENTER" }, { KEY_B2, "KEY_B2" }, { KEY_BTAB, "KEY_BTAB" },
    { KEY_END, "KEY_END" }, { KEY_SDC, "KEY_SDC" }, { KEY_SEND, "KEY_SEND" }, { KEY_SHOME, "KEY_SHOME" },
    { KEY_SLEFT, "KEY_SLEFT" }, { KEY_SRIGHT, "KEY_SRIGHT" }, { KEY_MOUSE, "KEY_MOUSE" }, { KEY_RESIZE, "KEY_RESIZE" },
};

const char *keyname(int ch)
{
    static char buf[16];
    if (ch < 0) return NULL;
    if (ch >= KEY_F0 && ch <= KEY_F(63)) {
        snprintf(buf, sizeof buf, "KEY_F(%d)", ch - KEY_F0);
        return buf;
    }
    for (size_t i = 0; i < sizeof KEY_NAMES / sizeof KEY_NAMES[0]; i++)
        if (KEY_NAMES[i].key == ch) return KEY_NAMES[i].name;
    if (ch >= KEY_MIN) return "UNKNOWN KEY";
    if (ch >= 0x80 && ch < 0x100) {
        const char *base = unctrl((chtype)(ch & 0x7F));
        snprintf(buf, sizeof buf, "M-%s", base);
        return buf;
    }
    return unctrl((chtype)ch);
}

const char *key_name(wchar_t ch)
{
    static char buf[8];
    if (ch < 0x80) return keyname((int)ch);
    char *p = buf;
    uint32_t cp = (uint32_t)ch;
    if (cp < 0x800) { *p++ = (char)(0xC0 | (cp >> 6)); *p++ = (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { *p++ = (char)(0xE0 | (cp >> 12)); *p++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *p++ = (char)(0x80 | (cp & 0x3F)); }
    else { *p++ = (char)(0xF0 | (cp >> 18)); *p++ = (char)(0x80 | ((cp >> 12) & 0x3F)); *p++ = (char)(0x80 | ((cp >> 6) & 0x3F)); *p++ = (char)(0x80 | (cp & 0x3F)); }
    *p = 0;
    return buf;
}

const char *unctrl(chtype ch)
{
    static char buf[4];
    unsigned c = ch & A_CHARTEXT;
    if (c < 0x20) { buf[0] = '^'; buf[1] = (char)(c + '@'); buf[2] = 0; }
    else if (c == 0x7F) { buf[0] = '^'; buf[1] = '?'; buf[2] = 0; }
    else { buf[0] = (char)c; buf[1] = 0; }
    return buf;
}

/* ---------------------------------------------------------------- mouse */

bool has_mouse(void) { return TRUE; }

mmask_t mousemask(mmask_t mask, mmask_t *old)
{
    if (old) *old = mouse_mask;
    mouse_mask = mask & (ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION);
    if (on_screen) {
        mouse_modes();
        out_flush();
    }
    return mouse_mask;
}

int getmouse(MEVENT *e)
{
    if (!e || mouse_count == 0) return ERR;
    *e = mouse_queue[mouse_head];
    mouse_head = (mouse_head + 1) % MOUSE_QUEUE;
    mouse_count--;
    return OK;
}

int ungetmouse(MEVENT *e)
{
    if (!e || mouse_count == MOUSE_QUEUE) return ERR;
    mouse_head = (mouse_head + MOUSE_QUEUE - 1) % MOUSE_QUEUE;
    mouse_queue[mouse_head] = *e;
    mouse_count++;
    return ungetch(KEY_MOUSE);
}

int mouseinterval(int ms) { (void)ms; return 0; }

bool wenclose(const WINDOW *w, int y, int x)
{
    return w && y >= w->begy && y < w->begy + w->lines && x >= w->begx && x < w->begx + w->cols;
}

bool wmouse_trafo(const WINDOW *w, int *y, int *x, bool to_screen)
{
    if (!w || !y || !x) return FALSE;
    if (to_screen) {
        *y += w->begy;
        *x += w->begx;
        return TRUE;
    }
    if (!wenclose(w, *y, *x)) return FALSE;
    *y -= w->begy;
    *x -= w->begx;
    return TRUE;
}
bool mouse_trafo(int *y, int *x, bool to_screen) { return wmouse_trafo(stdscr, y, x, to_screen); }

/* ---------------------------------------------------------------- wide characters */

static cchar_t wacs_table[128];
cchar_t *_nc_wacs = wacs_table;

__attribute__((constructor)) static void init_wacs(void)
{
    for (int c = 0; c < 128; c++) {
        wacs_table[c].attr = 0;
        wacs_table[c].chars[0] = ACS_UNICODE[c] ? (wchar_t)ACS_UNICODE[c] : (wchar_t)c;
    }
}

int setcchar(cchar_t *v, const wchar_t *wch, attr_t attrs, short pair, const void *opts)
{
    (void)opts;
    if (!v || !wch) return ERR;
    memset(v, 0, sizeof *v);
    v->attr = (attrs & ~A_COLOR) | COLOR_PAIR(pair);
    for (int i = 0; i < CCHARW_MAX && wch[i]; i++) v->chars[i] = wch[i];
    v->ext_color = pair;
    return OK;
}

int getcchar(const cchar_t *v, wchar_t *wch, attr_t *attrs, short *pair, void *opts)
{
    (void)opts;
    if (!v) return ERR;
    if (!wch) {
        int n = 0;
        while (n < CCHARW_MAX && v->chars[n]) n++;
        return n + 1;
    }
    int i = 0;
    for (; i < CCHARW_MAX && v->chars[i]; i++) wch[i] = v->chars[i];
    wch[i] = 0;
    if (attrs) *attrs = v->attr & ~A_COLOR;
    if (pair) *pair = (short)PAIR_NUMBER(v->attr);
    return OK;
}

int wadd_wch(WINDOW *w, const cchar_t *wch)
{
    if (!w || !wch) return ERR;
    int r = add_codepoint(w, (uint32_t)wch->chars[0], wch->attr & A_ATTRIBUTES);
    immediate(w);
    return r;
}
int add_wch(const cchar_t *wch) { return wadd_wch(stdscr, wch); }
int mvadd_wch(int y, int x, const cchar_t *wch) { return move(y, x) == ERR ? ERR : add_wch(wch); }
int mvwadd_wch(WINDOW *w, int y, int x, const cchar_t *wch) { return wmove(w, y, x) == ERR ? ERR : wadd_wch(w, wch); }
int wecho_wchar(WINDOW *w, const cchar_t *wch) { int r = wadd_wch(w, wch); wrefresh(w); return r; }
int echo_wchar(const cchar_t *wch) { return wecho_wchar(stdscr, wch); }

int waddnwstr(WINDOW *w, const wchar_t *s, int n)
{
    if (!w || !s) return ERR;
    for (int i = 0; s[i] && (n < 0 || i < n); i++)
        if (add_codepoint(w, (uint32_t)s[i], 0) == ERR) return ERR;
    immediate(w);
    return OK;
}
int waddwstr(WINDOW *w, const wchar_t *s) { return waddnwstr(w, s, -1); }
int addwstr(const wchar_t *s) { return waddwstr(stdscr, s); }
int addnwstr(const wchar_t *s, int n) { return waddnwstr(stdscr, s, n); }
int mvaddwstr(int y, int x, const wchar_t *s) { return move(y, x) == ERR ? ERR : addwstr(s); }
int mvaddnwstr(int y, int x, const wchar_t *s, int n) { return move(y, x) == ERR ? ERR : addnwstr(s, n); }
int mvwaddwstr(WINDOW *w, int y, int x, const wchar_t *s) { return wmove(w, y, x) == ERR ? ERR : waddwstr(w, s); }
int mvwaddnwstr(WINDOW *w, int y, int x, const wchar_t *s, int n) { return wmove(w, y, x) == ERR ? ERR : waddnwstr(w, s, n); }

int wins_wch(WINDOW *w, const cchar_t *wch)
{
    if (!w || !wch) return ERR;
    winsch(w, ' ');
    Cell *c = cell_at(w, w->cury, w->curx);
    c->ch = (uint32_t)wch->chars[0];
    c->attr = merge_attr(w, wch->attr & A_ATTRIBUTES);
    return OK;
}
int ins_wch(const cchar_t *wch) { return wins_wch(stdscr, wch); }
int wins_wstr(WINDOW *w, const wchar_t *s)
{
    if (!w || !s) return ERR;
    size_t n = wcslen(s);
    for (size_t i = n; i > 0; i--) {
        cchar_t c = { 0, { s[i - 1] }, 0 };
        wins_wch(w, &c);
    }
    return OK;
}
int ins_wstr(const wchar_t *s) { return wins_wstr(stdscr, s); }

/* Decodes UTF-8 input into one character. */
int wget_wch(WINDOW *w, wint_t *wch)
{
    if (!w || !wch) return ERR;
    bool echoing = echo_on;
    echo_on = false;
    int c = wgetch(w);
    echo_on = echoing;
    if (c == ERR) return ERR;
    if (c >= KEY_MIN) {
        *wch = (wint_t)c;
        return KEY_CODE_YES;
    }
    uint32_t cp = (uint32_t)c;
    int need = 0;
    if (c >= 0xF0 && c < 0xF8) { cp = c & 0x07; need = 3; }
    else if (c >= 0xE0 && c < 0xF0) { cp = c & 0x0F; need = 2; }
    else if (c >= 0xC2 && c < 0xE0) { cp = c & 0x1F; need = 1; }
    while (need-- > 0) {
        int next = peek_byte(0, 100);
        if (next < 0 || (next & 0xC0) != 0x80) break;
        in_pos++;
        cp = (cp << 6) | (uint32_t)(next & 0x3F);
    }
    *wch = (wint_t)cp;
    if (echoing && cp >= 0x20 && cp != 0x7F) {
        add_codepoint(w, cp, 0);
        wrefresh(w);
    }
    return OK;
}
int get_wch(wint_t *wch) { return wget_wch(stdscr, wch); }
int mvget_wch(int y, int x, wint_t *wch) { return move(y, x) == ERR ? ERR : get_wch(wch); }
int mvwget_wch(WINDOW *w, int y, int x, wint_t *wch) { return wmove(w, y, x) == ERR ? ERR : wget_wch(w, wch); }
int unget_wch(const wchar_t wch) { return ungetch((int)wch); }

int wgetn_wstr(WINDOW *w, wint_t *s, int n)
{
    char line[1024];
    if (!s) return ERR;
    if (n < 0 || n > (int)sizeof line - 1) n = (int)sizeof line - 1;
    if (wgetnstr(w, line, (int)sizeof line - 1) == ERR) return ERR;
    mbstate_t state;
    memset(&state, 0, sizeof state);
    const char *p = line;
    int i = 0;
    while (*p && i < n) {
        wchar_t wc;
        size_t used = mbrtowc(&wc, p, strlen(p), &state);
        if (used == (size_t)-1 || used == (size_t)-2 || used == 0) { wc = (unsigned char)*p; used = 1; }
        s[i++] = (wint_t)wc;
        p += used;
    }
    s[i] = 0;
    return OK;
}
int wget_wstr(WINDOW *w, wint_t *s) { return wgetn_wstr(w, s, -1); }
int get_wstr(wint_t *s) { return wget_wstr(stdscr, s); }
int getn_wstr(wint_t *s, int n) { return wgetn_wstr(stdscr, s, n); }

static chtype cchar_to_chtype(const cchar_t *c, chtype fallback)
{
    if (!c) return fallback;
    uint32_t cp = (uint32_t)c->chars[0];
    for (int i = 0; i < 128; i++)
        if (ACS_UNICODE[i] && ACS_UNICODE[i] == cp) return NCURSES_ACS(i) | (c->attr & A_ATTRIBUTES);
    if (cp < 0x80) return cp | (c->attr & A_ATTRIBUTES);
    return fallback | (c->attr & A_ATTRIBUTES);
}

static void put_wide(WINDOW *w, int y, int x, const cchar_t *c)
{
    Cell *cell = cell_at(w, y, x);
    cell->ch = (uint32_t)c->chars[0];
    cell->attr = merge_attr(w, c->attr & A_ATTRIBUTES);
    touch_line(w, y);
}

int whline_set(WINDOW *w, const cchar_t *wch, int n)
{
    if (!w) return ERR;
    if (!wch) return whline(w, 0, n);
    for (int x = w->curx; x < w->cols && n-- > 0; x++) put_wide(w, w->cury, x, wch);
    return OK;
}
int wvline_set(WINDOW *w, const cchar_t *wch, int n)
{
    if (!w) return ERR;
    if (!wch) return wvline(w, 0, n);
    for (int y = w->cury; y < w->lines && n-- > 0; y++) put_wide(w, y, w->curx, wch);
    return OK;
}
int hline_set(const cchar_t *wch, int n) { return whline_set(stdscr, wch, n); }
int vline_set(const cchar_t *wch, int n) { return wvline_set(stdscr, wch, n); }
int mvhline_set(int y, int x, const cchar_t *wch, int n) { return move(y, x) == ERR ? ERR : hline_set(wch, n); }
int mvwhline_set(WINDOW *w, int y, int x, const cchar_t *wch, int n) { return wmove(w, y, x) == ERR ? ERR : whline_set(w, wch, n); }
int mvvline_set(int y, int x, const cchar_t *wch, int n) { return move(y, x) == ERR ? ERR : vline_set(wch, n); }
int mvwvline_set(WINDOW *w, int y, int x, const cchar_t *wch, int n) { return wmove(w, y, x) == ERR ? ERR : wvline_set(w, wch, n); }

int wborder_set(WINDOW *w, const cchar_t *ls, const cchar_t *rs, const cchar_t *ts, const cchar_t *bs,
    const cchar_t *tl, const cchar_t *tr, const cchar_t *bl, const cchar_t *br)
{
    return wborder(w, cchar_to_chtype(ls, ACS_VLINE), cchar_to_chtype(rs, ACS_VLINE), cchar_to_chtype(ts, ACS_HLINE),
        cchar_to_chtype(bs, ACS_HLINE), cchar_to_chtype(tl, ACS_ULCORNER), cchar_to_chtype(tr, ACS_URCORNER),
        cchar_to_chtype(bl, ACS_LLCORNER), cchar_to_chtype(br, ACS_LRCORNER));
}
int border_set(const cchar_t *ls, const cchar_t *rs, const cchar_t *ts, const cchar_t *bs, const cchar_t *tl,
    const cchar_t *tr, const cchar_t *bl, const cchar_t *br)
{
    return wborder_set(stdscr, ls, rs, ts, bs, tl, tr, bl, br);
}
int box_set(WINDOW *w, const cchar_t *verch, const cchar_t *horch)
{
    return wborder_set(w, verch, verch, horch, horch, NULL, NULL, NULL, NULL);
}

int win_wch(WINDOW *w, cchar_t *v)
{
    if (!w || !v) return ERR;
    Cell *c = cell_at(w, w->cury, w->curx);
    memset(v, 0, sizeof *v);
    v->chars[0] = (wchar_t)display_char(c);
    v->attr = c->attr & ~A_ALTCHARSET;
    v->ext_color = PAIR_NUMBER(c->attr);
    return OK;
}
int in_wch(cchar_t *v) { return win_wch(stdscr, v); }
int mvin_wch(int y, int x, cchar_t *v) { return move(y, x) == ERR ? ERR : in_wch(v); }
int mvwin_wch(WINDOW *w, int y, int x, cchar_t *v) { return wmove(w, y, x) == ERR ? ERR : win_wch(w, v); }

void wbkgrndset(WINDOW *w, const cchar_t *wch)
{
    if (!w || !wch) return;
    uint32_t cp = (uint32_t)wch->chars[0];
    wbkgdset(w, (cp && cp < 0x100 ? cp : ' ') | (wch->attr & A_ATTRIBUTES));
}
int wbkgrnd(WINDOW *w, const cchar_t *wch)
{
    if (!w || !wch) return ERR;
    uint32_t cp = (uint32_t)wch->chars[0];
    return wbkgd(w, (cp && cp < 0x100 ? cp : ' ') | (wch->attr & A_ATTRIBUTES));
}
void bkgrndset(const cchar_t *wch) { wbkgrndset(stdscr, wch); }
int bkgrnd(const cchar_t *wch) { return wbkgrnd(stdscr, wch); }
int wgetbkgrnd(WINDOW *w, cchar_t *wch)
{
    if (!w || !wch) return ERR;
    memset(wch, 0, sizeof *wch);
    wch->chars[0] = (wchar_t)(w->bkgd & A_CHARTEXT);
    wch->attr = w->bkgd & A_ATTRIBUTES;
    return OK;
}
int getbkgrnd(cchar_t *wch) { return wgetbkgrnd(stdscr, wch); }

const char *wunctrl(cchar_t *ch)
{
    static char buf[8];
    if (!ch) return NULL;
    uint32_t cp = (uint32_t)ch->chars[0];
    if (cp < 0x80) return unctrl(cp);
    snprintf(buf, sizeof buf, "%s", key_name((wchar_t)cp));
    return buf;
}
