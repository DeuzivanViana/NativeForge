/*
 * The line editor: one line at a time in raw mode, redrawn after every key with the input
 * coloured by token. A line longer than the screen scrolls sideways (‹ and › mark the hidden
 * parts) instead of wrapping, so redrawing never has to track several screen rows.
 *
 * Keys: ← → Home End, Ctrl-A/E/B/F, Alt-B/F and Ctrl-←/→ by word, Backspace, Delete,
 * Ctrl-W/U/K delete a word / to the start / to the end, ↑ ↓ history (only entries that
 * start with what is typed), Tab completes, Ctrl-L clears, Ctrl-C drops the line, Ctrl-D
 * on an empty line ends input.
 */
#define _GNU_SOURCE
#include "term.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "host.h"

#define LINE_MAX_BYTES 4096
#define HISTORY_MAX 500
#define CANDIDATES_MAX 256

enum {
    KEY_NONE = -1, KEY_CTRL_A = 1, KEY_CTRL_B = 2, KEY_CTRL_C = 3, KEY_CTRL_D = 4, KEY_CTRL_E = 5,
    KEY_CTRL_F = 6, KEY_TAB = 9, KEY_LF = 10, KEY_CTRL_K = 11, KEY_CTRL_L = 12, KEY_CR = 13,
    KEY_CTRL_N = 14, KEY_CTRL_P = 16, KEY_CTRL_U = 21, KEY_CTRL_W = 23, KEY_ESC = 27,
    KEY_BACKSPACE = 127,
    KEY_LEFT = 1000, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_HOME, KEY_END, KEY_DELETE,
    KEY_WORD_LEFT, KEY_WORD_RIGHT, KEY_WORD_BACKSPACE, KEY_RESIZE,
};

/* Arctic: ice blue for names, gold numbers, orchid constants, coral errors. */
static const char *const STYLE_SGR[QS_COUNT] = {
    [QS_PLAIN] = "0", [QS_RESULT] = "1;97", [QS_EXACT] = "1;97", [QS_APPROX] = "38;5;80",
    [QS_DIM] = "38;5;244", [QS_ERROR] = "38;5;203", [QS_ACCENT] = "38;5;117",
    [QS_TITLE] = "1;38;5;117", [QS_GOOD] = "38;5;114", [QS_PLOT1] = "38;5;117",
    [QS_PLOT2] = "38;5;215", [QS_PLOT3] = "38;5;176",
};
static const char *const TOKEN_SGR[QT_COUNT] = {
    [QT_SPACE] = "0", [QT_NUMBER] = "38;5;222", [QT_NAME] = "38;5;252", [QT_FUNC] = "38;5;117",
    [QT_CONST] = "38;5;176", [QT_VAR] = "38;5;150", [QT_OP] = "38;5;246", [QT_PAREN] = "38;5;250",
    [QT_COMMAND] = "1;38;5;215", [QT_ERROR] = "4;38;5;203",
};

static struct {
    term_highlighter highlight;
    term_completer complete;
    int interactive, colour, raw;
    struct termios saved;

    char buf[LINE_MAX_BYTES];
    size_t len, pos;            /* bytes; pos is always on a character boundary */
    int scroll;                 /* first visible column */

    char *history[HISTORY_MAX];
    int history_len;
    int browse;                 /* history entry shown, history_len when editing */
    char draft[LINE_MAX_BYTES]; /* the line being typed when browsing started */

    char *plain;                /* line returned by the non-interactive reader */
    size_t plain_cap;
} T;

static volatile sig_atomic_t resized;

/* ------------------------------------------------------------------------------------- */
/* Output                                                                                */
/* ------------------------------------------------------------------------------------- */

void term_flush(void) { fflush(stdout); }

void term_write(int style, const char *text) {
    if (T.colour && style > QS_PLAIN && style < QS_COUNT) {
        printf("\x1b[%sm%s\x1b[0m", STYLE_SGR[style], text);
    } else {
        fputs(text, stdout);
    }
}

int term_columns(void) {
    struct winsize ws;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) return ws.ws_col;
    const char *env = getenv("COLUMNS");
    int cols = env ? atoi(env) : 0;
    return cols > 0 ? cols : 80;
}

void term_clear(void) {
    if (T.colour) fputs("\x1b[H\x1b[2J", stdout);
    term_flush();
}

/* ------------------------------------------------------------------------------------- */
/* Raw mode                                                                              */
/* ------------------------------------------------------------------------------------- */

static void raw_off(void) {
    if (!T.raw) return;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &T.saved);
    T.raw = 0;
}

static int raw_on(void) {
    if (T.raw) return 0;
    struct termios raw = T.saved;
    raw.c_iflag &= ~(tcflag_t)(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_cflag |= CS8;
    raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) < 0) return -1;
    T.raw = 1;
    return 0;
}

static void on_resize(int sig) {
    (void)sig;
    resized = 1;
}

void term_setup(term_highlighter highlight, term_completer complete) {
    T.highlight = highlight;
    T.complete = complete;
    T.interactive = isatty(STDIN_FILENO) && isatty(STDOUT_FILENO) && tcgetattr(STDIN_FILENO, &T.saved) == 0;
    T.colour = isatty(STDOUT_FILENO) && getenv("NO_COLOR") == NULL;
    if (T.interactive) {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_resize;      /* no SA_RESTART: read() returns so we redraw */
        sigaction(SIGWINCH, &sa, NULL);
        atexit(raw_off);
    }
}

int term_interactive(void) { return T.interactive; }

/* ------------------------------------------------------------------------------------- */
/* Keys                                                                                  */
/* ------------------------------------------------------------------------------------- */

/* One byte, or -1 after `wait_ms` without input (-1 waits forever); -2 at end of input. */
static int read_byte(int wait_ms) {
    if (wait_ms >= 0) {
        struct pollfd p = { .fd = STDIN_FILENO, .events = POLLIN };
        if (poll(&p, 1, wait_ms) <= 0) return -1;
    }
    unsigned char c;
    for (;;) {
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n == 1) return c;
        if (n == 0) return -2;
        if (errno == EINTR) {
            if (resized) return -3;
            continue;
        }
        return -2;
    }
}

static int read_key(void) {
    int c = read_byte(-1);
    if (c == -3) return KEY_RESIZE;
    if (c == -2) return KEY_CTRL_D;
    if (c != KEY_ESC) return c == 8 ? KEY_BACKSPACE : c;
    int c1 = read_byte(50);
    if (c1 < 0) return KEY_ESC;
    if (c1 == 'b') return KEY_WORD_LEFT;
    if (c1 == 'f') return KEY_WORD_RIGHT;
    if (c1 == 127 || c1 == 8) return KEY_WORD_BACKSPACE;
    if (c1 != '[' && c1 != 'O') return KEY_NONE;
    /* CSI: parameters then a final byte. ESC [ 1 ; 5 D is Ctrl-Left. */
    char params[16];
    int n = 0, fin;
    for (;;) {
        fin = read_byte(50);
        if (fin < 0) return KEY_NONE;
        if (fin >= 0x40 && fin <= 0x7e) break;
        if (n < (int)sizeof params - 1) params[n++] = (char)fin;
    }
    params[n] = 0;
    int ctrl = strstr(params, ";5") != NULL || strstr(params, ";3") != NULL;
    switch (fin) {
    case 'A': return KEY_UP;
    case 'B': return KEY_DOWN;
    case 'C': return ctrl ? KEY_WORD_RIGHT : KEY_RIGHT;
    case 'D': return ctrl ? KEY_WORD_LEFT : KEY_LEFT;
    case 'H': return KEY_HOME;
    case 'F': return KEY_END;
    case '~':
        switch (atoi(params)) {
        case 1: case 7: return KEY_HOME;
        case 4: case 8: return KEY_END;
        case 3: return KEY_DELETE;
        default: return KEY_NONE;
        }
    default: return KEY_NONE;
    }
}

/* ------------------------------------------------------------------------------------- */
/* Editing                                                                               */
/* ------------------------------------------------------------------------------------- */

static int is_continuation(unsigned char c) { return (c & 0xC0) == 0x80; }

static size_t prev_char(size_t pos) {
    if (pos == 0) return 0;
    do pos--; while (pos > 0 && is_continuation((unsigned char)T.buf[pos]));
    return pos;
}

static size_t next_char(size_t pos) {
    if (pos >= T.len) return T.len;
    do pos++; while (pos < T.len && is_continuation((unsigned char)T.buf[pos]));
    return pos;
}

static int columns_between(size_t from, size_t to) {
    int cols = 0;
    for (size_t i = from; i < to; i++) cols += !is_continuation((unsigned char)T.buf[i]);
    return cols;
}

static int is_word(unsigned char c) { return c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z'); }

static size_t word_left(size_t pos) {
    while (pos > 0 && !is_word((unsigned char)T.buf[prev_char(pos)])) pos = prev_char(pos);
    while (pos > 0 && is_word((unsigned char)T.buf[prev_char(pos)])) pos = prev_char(pos);
    return pos;
}

static size_t word_right(size_t pos) {
    while (pos < T.len && !is_word((unsigned char)T.buf[pos])) pos = next_char(pos);
    while (pos < T.len && is_word((unsigned char)T.buf[pos])) pos = next_char(pos);
    return pos;
}

static void delete_range(size_t from, size_t to) {
    if (to <= from) return;
    memmove(T.buf + from, T.buf + to, T.len - to);
    T.len -= to - from;
    T.buf[T.len] = 0;
    if (T.pos > to) T.pos -= to - from;
    else if (T.pos > from) T.pos = from;
}

static void insert_bytes(const char *s, size_t n) {
    if (T.len + n >= LINE_MAX_BYTES) return;
    memmove(T.buf + T.pos + n, T.buf + T.pos, T.len - T.pos);
    memcpy(T.buf + T.pos, s, n);
    T.len += n;
    T.pos += n;
    T.buf[T.len] = 0;
}

static void set_line(const char *s) {
    size_t n = strlen(s);
    if (n >= LINE_MAX_BYTES) n = LINE_MAX_BYTES - 1;
    memcpy(T.buf, s, n);
    T.buf[n] = 0;
    T.len = T.pos = n;
}

/* ------------------------------------------------------------------------------------- */
/* Drawing                                                                               */
/* ------------------------------------------------------------------------------------- */

static void put_coloured(size_t from, size_t to, const unsigned char *classes) {
    int current = -1;
    for (size_t i = from; i < to; i++) {
        int cls = classes[i] < QT_COUNT ? classes[i] : QT_NAME;
        if (T.colour && cls != current && !is_continuation((unsigned char)T.buf[i])) {
            printf("\x1b[0;%sm", TOKEN_SGR[cls]);
            current = cls;
        }
        putchar(T.buf[i]);
    }
    if (T.colour) fputs("\x1b[0m", stdout);
}

static void prompt(void) {
    if (T.colour) fputs("\x1b[1;38;5;117m" TERM_PROMPT "\x1b[0m", stdout);
    else fputs(TERM_PROMPT, stdout);
}

/* Draws the visible window of the line and puts the cursor in place. */
static void refresh(void) {
    static unsigned char classes[LINE_MAX_BYTES];
    memset(classes, QT_NAME, T.len);
    if (T.highlight && T.len) T.highlight(T.buf, classes, T.len);
    int room = term_columns() - TERM_PROMPT_COLUMNS - 1;
    if (room < 4) room = 4;
    int cursor = columns_between(0, T.pos), total = columns_between(0, T.len);
    if (cursor - T.scroll > room - 1) T.scroll = cursor - (room - 1);
    if (T.scroll > 0 && total - T.scroll < room - 1) T.scroll = total > room - 1 ? total - (room - 1) : 0;
    /* The first visible column shows ‹ when scrolled: keep the cursor right of it. */
    if (T.scroll > 0 && cursor <= T.scroll) T.scroll = cursor > 0 ? cursor - 1 : 0;
    /* Byte range of the visible columns. */
    size_t from = 0, to;
    for (int c = 0; c < T.scroll; c++) from = next_char(from);
    to = from;
    int shown = 0;
    while (to < T.len && shown < room - (T.scroll > 0)) {
        to = next_char(to);
        shown++;
    }
    fputs("\r", stdout);
    prompt();
    if (T.scroll > 0) {
        term_write(QS_DIM, "\xe2\x80\xb9");    /* ‹ */
        from = next_char(from);
    }
    put_coloured(from, to, classes);
    if (to < T.len) term_write(QS_DIM, "\xe2\x80\xba");   /* › */
    fputs("\x1b[K\r", stdout);
    int at = TERM_PROMPT_COLUMNS + cursor - T.scroll;
    if (at > 0) printf("\x1b[%dC", at);
    term_flush();
}

/* After Enter: the whole line, coloured, so the scrollback shows what ran. */
static void finish_line(void) {
    static unsigned char classes[LINE_MAX_BYTES];
    memset(classes, QT_NAME, T.len);
    if (T.highlight && T.len) T.highlight(T.buf, classes, T.len);
    fputs("\r", stdout);
    prompt();
    put_coloured(0, T.len, classes);
    fputs("\x1b[K\r\n", stdout);
    term_flush();
}

/* ------------------------------------------------------------------------------------- */
/* Completion                                                                            */
/* ------------------------------------------------------------------------------------- */

struct candidates {
    char *words[CANDIDATES_MAX];
    int functions[CANDIDATES_MAX];
    int count;
};

static void add_candidate(void *ctx, int is_function, const char *word) {
    struct candidates *c = ctx;
    if (c->count >= CANDIDATES_MAX) return;
    c->words[c->count] = strdup(word);
    c->functions[c->count] = is_function;
    c->count++;
}

static void complete(void) {
    if (!T.complete) return;
    struct candidates c = { .count = 0 };
    size_t start = T.complete(T.buf, T.pos, add_candidate, &c);
    if (start > T.pos) start = T.pos;
    size_t typed = T.pos - start;
    if (c.count == 1) {
        insert_bytes(c.words[0] + typed, strlen(c.words[0]) - typed);
        if (c.functions[0] && T.buf[T.pos] != '(') insert_bytes("(", 1);
    } else if (c.count > 1) {
        /* Extend to the longest common prefix; list the choices when there is none. */
        size_t common = strlen(c.words[0]);
        for (int i = 1; i < c.count; i++) {
            size_t k = 0;
            while (k < common && c.words[i][k] == c.words[0][k]) k++;
            common = k;
        }
        if (common > typed) {
            insert_bytes(c.words[0] + typed, common - typed);
        } else {
            int width = 0, cols = term_columns();
            for (int i = 0; i < c.count; i++) {
                int w = (int)strlen(c.words[i]) + 2;
                if (w > width) width = w;
            }
            int per_row = cols / width > 0 ? cols / width : 1;
            fputs("\r\n", stdout);
            for (int i = 0; i < c.count; i++) {
                term_write(c.functions[i] ? QS_ACCENT : QS_PLAIN, c.words[i]);
                printf("%*s", width - (int)strlen(c.words[i]), "");
                if ((i + 1) % per_row == 0 || i + 1 == c.count) fputs("\r\n", stdout);
            }
        }
    }
    for (int i = 0; i < c.count; i++) free(c.words[i]);
}

/* ------------------------------------------------------------------------------------- */
/* History                                                                               */
/* ------------------------------------------------------------------------------------- */

static void history_add(const char *line) {
    if (!*line) return;
    if (T.history_len && strcmp(T.history[T.history_len - 1], line) == 0) return;
    if (T.history_len == HISTORY_MAX) {
        free(T.history[0]);
        memmove(T.history, T.history + 1, sizeof(char *) * (HISTORY_MAX - 1));
        T.history_len--;
    }
    T.history[T.history_len++] = strdup(line);
}

void term_history_load(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[LINE_MAX_BYTES];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        history_add(line);
    }
    fclose(f);
}

void term_history_save(const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int i = 0; i < T.history_len; i++) fprintf(f, "%s\n", T.history[i]);
    fclose(f);
}

/* Older (dir < 0) or newer entry that starts with the draft. */
static void history_step(int dir) {
    if (T.browse == T.history_len) memcpy(T.draft, T.buf, T.len + 1);
    size_t plen = strlen(T.draft);
    for (int i = T.browse + dir; i >= 0 && i <= T.history_len; i += dir) {
        if (i == T.history_len) {
            T.browse = i;
            set_line(T.draft);
            return;
        }
        if (strncmp(T.history[i], T.draft, plen) == 0 && strcmp(T.history[i], T.buf) != 0) {
            T.browse = i;
            set_line(T.history[i]);
            return;
        }
    }
}

/* ------------------------------------------------------------------------------------- */
/* Reading a line                                                                        */
/* ------------------------------------------------------------------------------------- */

static const char *read_plain(void) {
    ssize_t n = getline(&T.plain, &T.plain_cap, stdin);
    if (n < 0) return NULL;
    T.plain[strcspn(T.plain, "\r\n")] = 0;
    return T.plain;
}

const char *term_read_line(void) {
    if (!T.interactive) return read_plain();
    if (raw_on() < 0) return read_plain();
    T.len = T.pos = 0;
    T.buf[0] = 0;
    T.scroll = 0;
    T.browse = T.history_len;
    refresh();
    for (;;) {
        int key = read_key();
        switch (key) {
        case KEY_CR:
        case KEY_LF:
            finish_line();
            raw_off();
            history_add(T.buf);
            return T.buf;
        case KEY_CTRL_C:
            fputs("^C\r\n", stdout);
            T.len = T.pos = 0;
            T.buf[0] = 0;
            T.browse = T.history_len;
            break;
        case KEY_CTRL_D:
            if (T.len == 0) {
                fputs("\r\n", stdout);
                raw_off();
                return NULL;
            }
            delete_range(T.pos, next_char(T.pos));
            break;
        case KEY_BACKSPACE: delete_range(prev_char(T.pos), T.pos); break;
        case KEY_DELETE: delete_range(T.pos, next_char(T.pos)); break;
        case KEY_LEFT: case KEY_CTRL_B: T.pos = prev_char(T.pos); break;
        case KEY_RIGHT: case KEY_CTRL_F: T.pos = next_char(T.pos); break;
        case KEY_HOME: case KEY_CTRL_A: T.pos = 0; break;
        case KEY_END: case KEY_CTRL_E: T.pos = T.len; break;
        case KEY_WORD_LEFT: T.pos = word_left(T.pos); break;
        case KEY_WORD_RIGHT: T.pos = word_right(T.pos); break;
        case KEY_CTRL_W: case KEY_WORD_BACKSPACE: delete_range(word_left(T.pos), T.pos); break;
        case KEY_CTRL_U: delete_range(0, T.pos); break;
        case KEY_CTRL_K: delete_range(T.pos, T.len); break;
        case KEY_UP: case KEY_CTRL_P: history_step(-1); break;
        case KEY_DOWN: case KEY_CTRL_N: history_step(1); break;
        case KEY_TAB: complete(); break;
        case KEY_CTRL_L: term_clear(); break;
        case KEY_RESIZE: resized = 0; break;
        default:
            if (key >= 32 && key < 256) {
                /* A whole UTF-8 sequence at once, so the cursor never sits inside one. */
                char seq[4] = { (char)key };
                int need = key >= 0xF0 ? 3 : key >= 0xE0 ? 2 : key >= 0xC0 ? 1 : 0;
                int got = 1;
                for (; need > 0; need--) {
                    int c = read_byte(100);
                    if (c < 0) break;
                    seq[got++] = (char)c;
                }
                insert_bytes(seq, (size_t)got);
            }
            break;
        }
        refresh();
    }
}
