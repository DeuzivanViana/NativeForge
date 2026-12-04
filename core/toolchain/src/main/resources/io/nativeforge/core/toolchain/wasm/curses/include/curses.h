/*
 * NativeForge web curses: the ncurses API for WebAssembly (WASI) builds.
 *
 * The bundled ncurses library is built for Android, so web exports link this small
 * implementation instead. It draws with ANSI escape sequences on standard output and
 * reads keys, mouse taps and screen size reports from standard input, which is what the
 * terminal of NativeForge's web page sends. Programs written for ncurses build unchanged;
 * the menu and form libraries are not available.
 *
 * zlib license (NativeForge runtime exception, see LICENSE.runtime in the NativeForge sources).
 */
#ifndef NATIVEFORGE_WEB_CURSES_H
#define NATIVEFORGE_WEB_CURSES_H

#define NATIVEFORGE_WEB_CURSES 1
#define NCURSES_VERSION_MAJOR 6
#define NCURSES_VERSION_MINOR 6
#define NCURSES_VERSION_PATCH 0
#define NCURSES_VERSION "6.6"
#define NCURSES_MOUSE_VERSION 2
#define NCURSES_WIDECHAR 1
#define NCURSES_EXT_FUNCS 1
#define NCURSES_OPAQUE 1

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t chtype;
typedef uint32_t attr_t;
typedef uint32_t mmask_t;
typedef struct nf_window WINDOW;
typedef struct nf_screen SCREEN;
typedef int (*NCURSES_OUTC)(int);

#define CCHARW_MAX 5
typedef struct {
    attr_t attr;
    wchar_t chars[CCHARW_MAX];
    int ext_color;
} cchar_t;

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif
#define ERR (-1)
#define OK 0

/* ---- Attributes: the character in bits 0-7, the color pair in bits 8-15. ---- */
#define NCURSES_ATTR_SHIFT 8
#define NCURSES_BITS(mask, shift) ((chtype)(mask) << ((shift) + NCURSES_ATTR_SHIFT))
#define A_NORMAL ((attr_t)0)
#define A_ATTRIBUTES NCURSES_BITS(~(1U - 1U), 0)
#define A_CHARTEXT ((chtype)0xff)
#define A_COLOR NCURSES_BITS(0xffU, 0)
#define A_STANDOUT NCURSES_BITS(1U, 8)
#define A_UNDERLINE NCURSES_BITS(1U, 9)
#define A_REVERSE NCURSES_BITS(1U, 10)
#define A_BLINK NCURSES_BITS(1U, 11)
#define A_DIM NCURSES_BITS(1U, 12)
#define A_BOLD NCURSES_BITS(1U, 13)
#define A_ALTCHARSET NCURSES_BITS(1U, 14)
#define A_INVIS NCURSES_BITS(1U, 15)
#define A_PROTECT NCURSES_BITS(1U, 16)
#define A_HORIZONTAL NCURSES_BITS(1U, 17)
#define A_LEFT NCURSES_BITS(1U, 18)
#define A_LOW NCURSES_BITS(1U, 19)
#define A_RIGHT NCURSES_BITS(1U, 20)
#define A_TOP NCURSES_BITS(1U, 21)
#define A_VERTICAL NCURSES_BITS(1U, 22)
#define A_ITALIC NCURSES_BITS(1U, 23)

#define WA_ATTRIBUTES A_ATTRIBUTES
#define WA_NORMAL A_NORMAL
#define WA_STANDOUT A_STANDOUT
#define WA_UNDERLINE A_UNDERLINE
#define WA_REVERSE A_REVERSE
#define WA_BLINK A_BLINK
#define WA_DIM A_DIM
#define WA_BOLD A_BOLD
#define WA_ALTCHARSET A_ALTCHARSET
#define WA_INVIS A_INVIS
#define WA_PROTECT A_PROTECT
#define WA_ITALIC A_ITALIC

#define COLOR_PAIR(n) (NCURSES_BITS((chtype)(n), 0) & A_COLOR)
#define PAIR_NUMBER(a) ((int)(((chtype)(a) & A_COLOR) >> NCURSES_ATTR_SHIFT))

#define COLOR_BLACK 0
#define COLOR_RED 1
#define COLOR_GREEN 2
#define COLOR_YELLOW 3
#define COLOR_BLUE 4
#define COLOR_MAGENTA 5
#define COLOR_CYAN 6
#define COLOR_WHITE 7

/* ---- Line drawing characters (VT100 alternate character set, drawn as Unicode). ---- */
#define NCURSES_ACS(c) (A_ALTCHARSET | (chtype)(unsigned char)(c))
#define ACS_ULCORNER NCURSES_ACS('l')
#define ACS_LLCORNER NCURSES_ACS('m')
#define ACS_URCORNER NCURSES_ACS('k')
#define ACS_LRCORNER NCURSES_ACS('j')
#define ACS_LTEE NCURSES_ACS('t')
#define ACS_RTEE NCURSES_ACS('u')
#define ACS_BTEE NCURSES_ACS('v')
#define ACS_TTEE NCURSES_ACS('w')
#define ACS_HLINE NCURSES_ACS('q')
#define ACS_VLINE NCURSES_ACS('x')
#define ACS_PLUS NCURSES_ACS('n')
#define ACS_S1 NCURSES_ACS('o')
#define ACS_S9 NCURSES_ACS('s')
#define ACS_DIAMOND NCURSES_ACS('`')
#define ACS_CKBOARD NCURSES_ACS('a')
#define ACS_DEGREE NCURSES_ACS('f')
#define ACS_PLMINUS NCURSES_ACS('g')
#define ACS_BULLET NCURSES_ACS('~')
#define ACS_LARROW NCURSES_ACS(',')
#define ACS_RARROW NCURSES_ACS('+')
#define ACS_DARROW NCURSES_ACS('.')
#define ACS_UARROW NCURSES_ACS('-')
#define ACS_BOARD NCURSES_ACS('h')
#define ACS_LANTERN NCURSES_ACS('i')
#define ACS_BLOCK NCURSES_ACS('0')
#define ACS_S3 NCURSES_ACS('p')
#define ACS_S7 NCURSES_ACS('r')
#define ACS_LEQUAL NCURSES_ACS('y')
#define ACS_GEQUAL NCURSES_ACS('z')
#define ACS_PI NCURSES_ACS('{')
#define ACS_NEQUAL NCURSES_ACS('|')
#define ACS_STERLING NCURSES_ACS('}')
#define ACS_BSSB ACS_ULCORNER
#define ACS_SSBB ACS_LLCORNER
#define ACS_BBSS ACS_URCORNER
#define ACS_SBBS ACS_LRCORNER
#define ACS_SBSS ACS_RTEE
#define ACS_SSSB ACS_LTEE
#define ACS_SSBS ACS_BTEE
#define ACS_BSSS ACS_TTEE
#define ACS_BSBS ACS_HLINE
#define ACS_SBSB ACS_VLINE
#define ACS_SSSS ACS_PLUS

extern cchar_t *_nc_wacs;
#define NCURSES_WACS(c) (&_nc_wacs[(unsigned char)(c)])
#define WACS_ULCORNER NCURSES_WACS('l')
#define WACS_LLCORNER NCURSES_WACS('m')
#define WACS_URCORNER NCURSES_WACS('k')
#define WACS_LRCORNER NCURSES_WACS('j')
#define WACS_LTEE NCURSES_WACS('t')
#define WACS_RTEE NCURSES_WACS('u')
#define WACS_BTEE NCURSES_WACS('v')
#define WACS_TTEE NCURSES_WACS('w')
#define WACS_HLINE NCURSES_WACS('q')
#define WACS_VLINE NCURSES_WACS('x')
#define WACS_PLUS NCURSES_WACS('n')
#define WACS_DIAMOND NCURSES_WACS('`')
#define WACS_CKBOARD NCURSES_WACS('a')
#define WACS_DEGREE NCURSES_WACS('f')
#define WACS_PLMINUS NCURSES_WACS('g')
#define WACS_BULLET NCURSES_WACS('~')
#define WACS_LARROW NCURSES_WACS(',')
#define WACS_RARROW NCURSES_WACS('+')
#define WACS_DARROW NCURSES_WACS('.')
#define WACS_UARROW NCURSES_WACS('-')
#define WACS_BOARD NCURSES_WACS('h')
#define WACS_BLOCK NCURSES_WACS('0')

/* ---- Keys returned by getch() with keypad(win, TRUE). ---- */
#define KEY_CODE_YES 0400
#define KEY_MIN 0401
#define KEY_BREAK 0401
#define KEY_SRESET 0530
#define KEY_RESET 0531
#define KEY_DOWN 0402
#define KEY_UP 0403
#define KEY_LEFT 0404
#define KEY_RIGHT 0405
#define KEY_HOME 0406
#define KEY_BACKSPACE 0407
#define KEY_F0 0410
#define KEY_F(n) (KEY_F0 + (n))
#define KEY_DL 0510
#define KEY_IL 0511
#define KEY_DC 0512
#define KEY_IC 0513
#define KEY_EIC 0514
#define KEY_CLEAR 0515
#define KEY_EOS 0516
#define KEY_EOL 0517
#define KEY_SF 0520
#define KEY_SR 0521
#define KEY_NPAGE 0522
#define KEY_PPAGE 0523
#define KEY_STAB 0524
#define KEY_CTAB 0525
#define KEY_CATAB 0526
#define KEY_ENTER 0527
#define KEY_PRINT 0532
#define KEY_LL 0533
#define KEY_A1 0534
#define KEY_A3 0535
#define KEY_B2 0536
#define KEY_C1 0537
#define KEY_C3 0540
#define KEY_BTAB 0541
#define KEY_BEG 0542
#define KEY_CANCEL 0543
#define KEY_CLOSE 0544
#define KEY_COMMAND 0545
#define KEY_COPY 0546
#define KEY_CREATE 0547
#define KEY_END 0550
#define KEY_EXIT 0551
#define KEY_FIND 0552
#define KEY_HELP 0553
#define KEY_MARK 0554
#define KEY_MESSAGE 0555
#define KEY_MOVE 0556
#define KEY_NEXT 0557
#define KEY_OPEN 0560
#define KEY_OPTIONS 0561
#define KEY_PREVIOUS 0562
#define KEY_REDO 0563
#define KEY_REFERENCE 0564
#define KEY_REFRESH 0565
#define KEY_REPLACE 0566
#define KEY_RESTART 0567
#define KEY_RESUME 0570
#define KEY_SAVE 0571
#define KEY_SBEG 0572
#define KEY_SCANCEL 0573
#define KEY_SCOMMAND 0574
#define KEY_SCOPY 0575
#define KEY_SCREATE 0576
#define KEY_SDC 0577
#define KEY_SDL 0600
#define KEY_SELECT 0601
#define KEY_SEND 0602
#define KEY_SEOL 0603
#define KEY_SEXIT 0604
#define KEY_SFIND 0605
#define KEY_SHELP 0606
#define KEY_SHOME 0607
#define KEY_SIC 0610
#define KEY_SLEFT 0611
#define KEY_SMESSAGE 0612
#define KEY_SMOVE 0613
#define KEY_SNEXT 0614
#define KEY_SOPTIONS 0615
#define KEY_SPREVIOUS 0616
#define KEY_SPRINT 0617
#define KEY_SREDO 0620
#define KEY_SREPLACE 0621
#define KEY_SRIGHT 0622
#define KEY_SRSUME 0623
#define KEY_SSAVE 0624
#define KEY_SSUSPEND 0625
#define KEY_SUNDO 0626
#define KEY_SUSPEND 0627
#define KEY_UNDO 0630
#define KEY_MOUSE 0631
#define KEY_RESIZE 0632
#define KEY_MAX 0777

/* ---- Mouse. ---- */
typedef struct {
    short id;
    int x, y, z;
    mmask_t bstate;
} MEVENT;

#define NCURSES_MOUSE_MASK(b, m) ((mmask_t)(m) << (((b) - 1) * 5))
#define NCURSES_BUTTON_RELEASED 001U
#define NCURSES_BUTTON_PRESSED 002U
#define NCURSES_BUTTON_CLICKED 004U
#define NCURSES_DOUBLE_CLICKED 010U
#define NCURSES_TRIPLE_CLICKED 020U
#define NCURSES_RESERVED_EVENT 040U
#define BUTTON1_RELEASED NCURSES_MOUSE_MASK(1, NCURSES_BUTTON_RELEASED)
#define BUTTON1_PRESSED NCURSES_MOUSE_MASK(1, NCURSES_BUTTON_PRESSED)
#define BUTTON1_CLICKED NCURSES_MOUSE_MASK(1, NCURSES_BUTTON_CLICKED)
#define BUTTON1_DOUBLE_CLICKED NCURSES_MOUSE_MASK(1, NCURSES_DOUBLE_CLICKED)
#define BUTTON1_TRIPLE_CLICKED NCURSES_MOUSE_MASK(1, NCURSES_TRIPLE_CLICKED)
#define BUTTON2_RELEASED NCURSES_MOUSE_MASK(2, NCURSES_BUTTON_RELEASED)
#define BUTTON2_PRESSED NCURSES_MOUSE_MASK(2, NCURSES_BUTTON_PRESSED)
#define BUTTON2_CLICKED NCURSES_MOUSE_MASK(2, NCURSES_BUTTON_CLICKED)
#define BUTTON2_DOUBLE_CLICKED NCURSES_MOUSE_MASK(2, NCURSES_DOUBLE_CLICKED)
#define BUTTON2_TRIPLE_CLICKED NCURSES_MOUSE_MASK(2, NCURSES_TRIPLE_CLICKED)
#define BUTTON3_RELEASED NCURSES_MOUSE_MASK(3, NCURSES_BUTTON_RELEASED)
#define BUTTON3_PRESSED NCURSES_MOUSE_MASK(3, NCURSES_BUTTON_PRESSED)
#define BUTTON3_CLICKED NCURSES_MOUSE_MASK(3, NCURSES_BUTTON_CLICKED)
#define BUTTON3_DOUBLE_CLICKED NCURSES_MOUSE_MASK(3, NCURSES_DOUBLE_CLICKED)
#define BUTTON3_TRIPLE_CLICKED NCURSES_MOUSE_MASK(3, NCURSES_TRIPLE_CLICKED)
#define BUTTON4_RELEASED NCURSES_MOUSE_MASK(4, NCURSES_BUTTON_RELEASED)
#define BUTTON4_PRESSED NCURSES_MOUSE_MASK(4, NCURSES_BUTTON_PRESSED)
#define BUTTON4_CLICKED NCURSES_MOUSE_MASK(4, NCURSES_BUTTON_CLICKED)
#define BUTTON4_DOUBLE_CLICKED NCURSES_MOUSE_MASK(4, NCURSES_DOUBLE_CLICKED)
#define BUTTON4_TRIPLE_CLICKED NCURSES_MOUSE_MASK(4, NCURSES_TRIPLE_CLICKED)
#define BUTTON5_RELEASED NCURSES_MOUSE_MASK(5, NCURSES_BUTTON_RELEASED)
#define BUTTON5_PRESSED NCURSES_MOUSE_MASK(5, NCURSES_BUTTON_PRESSED)
#define BUTTON5_CLICKED NCURSES_MOUSE_MASK(5, NCURSES_BUTTON_CLICKED)
#define BUTTON5_DOUBLE_CLICKED NCURSES_MOUSE_MASK(5, NCURSES_DOUBLE_CLICKED)
#define BUTTON5_TRIPLE_CLICKED NCURSES_MOUSE_MASK(5, NCURSES_TRIPLE_CLICKED)
#define BUTTON_CTRL NCURSES_MOUSE_MASK(6, 0001U)
#define BUTTON_SHIFT NCURSES_MOUSE_MASK(6, 0002U)
#define BUTTON_ALT NCURSES_MOUSE_MASK(6, 0004U)
#define REPORT_MOUSE_POSITION NCURSES_MOUSE_MASK(6, 0010U)
#define ALL_MOUSE_EVENTS (REPORT_MOUSE_POSITION - 1)
#define BUTTON_RELEASE(e, x) ((e) & NCURSES_MOUSE_MASK(x, 001))
#define BUTTON_PRESS(e, x) ((e) & NCURSES_MOUSE_MASK(x, 002))
#define BUTTON_CLICK(e, x) ((e) & NCURSES_MOUSE_MASK(x, 004))
#define BUTTON_DOUBLE_CLICK(e, x) ((e) & NCURSES_MOUSE_MASK(x, 010))
#define BUTTON_TRIPLE_CLICK(e, x) ((e) & NCURSES_MOUSE_MASK(x, 020))

/* ---- Globals. ---- */
extern WINDOW *stdscr;
extern WINDOW *curscr;
extern WINDOW *newscr;
extern int LINES;
extern int COLS;
extern int COLORS;
extern int COLOR_PAIRS;
extern int TABSIZE;
extern int ESCDELAY;
extern const char *ttytype;

/* ---- Screen. ---- */
WINDOW *initscr(void);
SCREEN *newterm(const char *type, FILE *out, FILE *in);
SCREEN *set_term(SCREEN *screen);
void delscreen(SCREEN *screen);
int endwin(void);
bool isendwin(void);
int refresh(void);
int wrefresh(WINDOW *win);
int wnoutrefresh(WINDOW *win);
int doupdate(void);
int redrawwin(WINDOW *win);
int wredrawln(WINDOW *win, int beg, int num);
int clearok(WINDOW *win, bool flag);
int resizeterm(int lines, int cols);
int resize_term(int lines, int cols);
bool is_term_resized(int lines, int cols);
int use_default_colors(void);
int assume_default_colors(int fg, int bg);
void use_env(bool flag);
const char *curses_version(void);
const char *longname(void);
const char *termname(void);
int baudrate(void);
char erasechar(void);
char killchar(void);
int beep(void);
int flash(void);
int napms(int ms);
int curs_set(int visibility);
int def_prog_mode(void);
int def_shell_mode(void);
int reset_prog_mode(void);
int reset_shell_mode(void);
int savetty(void);
int resetty(void);
int typeahead(int fd);
bool has_ic(void);
bool has_il(void);
int ripoffline(int line, int (*init)(WINDOW *, int));
int set_escdelay(int ms);
int get_escdelay(void);
int set_tabsize(int size);

/* ---- Input modes. ---- */
int cbreak(void);
int nocbreak(void);
int raw(void);
int noraw(void);
int echo(void);
int noecho(void);
int nl(void);
int nonl(void);
int halfdelay(int tenths);
int intrflush(WINDOW *win, bool flag);
int keypad(WINDOW *win, bool flag);
int meta(WINDOW *win, bool flag);
int nodelay(WINDOW *win, bool flag);
int notimeout(WINDOW *win, bool flag);
void timeout(int delay);
void wtimeout(WINDOW *win, int delay);
int qiflush(void);
int noqiflush(void);
int flushinp(void);

/* ---- Output options. ---- */
int idlok(WINDOW *win, bool flag);
void idcok(WINDOW *win, bool flag);
void immedok(WINDOW *win, bool flag);
int leaveok(WINDOW *win, bool flag);
int scrollok(WINDOW *win, bool flag);
int setscrreg(int top, int bot);
int wsetscrreg(WINDOW *win, int top, int bot);
int syncok(WINDOW *win, bool flag);

/* ---- Windows and pads. ---- */
WINDOW *newwin(int lines, int cols, int y, int x);
int delwin(WINDOW *win);
int mvwin(WINDOW *win, int y, int x);
WINDOW *subwin(WINDOW *orig, int lines, int cols, int y, int x);
WINDOW *derwin(WINDOW *orig, int lines, int cols, int y, int x);
int mvderwin(WINDOW *win, int y, int x);
WINDOW *dupwin(WINDOW *win);
void wsyncup(WINDOW *win);
void wsyncdown(WINDOW *win);
void wcursyncup(WINDOW *win);
int wresize(WINDOW *win, int lines, int cols);
WINDOW *newpad(int lines, int cols);
WINDOW *subpad(WINDOW *orig, int lines, int cols, int y, int x);
int prefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow, int smaxcol);
int pnoutrefresh(WINDOW *pad, int pminrow, int pmincol, int sminrow, int smincol, int smaxrow, int smaxcol);
int touchwin(WINDOW *win);
int untouchwin(WINDOW *win);
int touchline(WINDOW *win, int start, int count);
int wtouchln(WINDOW *win, int y, int n, int changed);
bool is_linetouched(WINDOW *win, int line);
bool is_wintouched(WINDOW *win);
int overlay(const WINDOW *src, WINDOW *dst);
int overwrite(const WINDOW *src, WINDOW *dst);
int copywin(const WINDOW *src, WINDOW *dst, int sminrow, int smincol, int dminrow, int dmincol, int dmaxrow, int dmaxcol,
    int overlay);

/* ---- Window state. ---- */
int getcury(const WINDOW *win);
int getcurx(const WINDOW *win);
int getbegy(const WINDOW *win);
int getbegx(const WINDOW *win);
int getmaxy(const WINDOW *win);
int getmaxx(const WINDOW *win);
int getpary(const WINDOW *win);
int getparx(const WINDOW *win);
#define getyx(win, y, x) ((y) = getcury(win), (x) = getcurx(win))
#define getbegyx(win, y, x) ((y) = getbegy(win), (x) = getbegx(win))
#define getmaxyx(win, y, x) ((y) = getmaxy(win), (x) = getmaxx(win))
#define getparyx(win, y, x) ((y) = getpary(win), (x) = getparx(win))
#define getsyx(y, x) getyx(newscr, (y), (x))
#define setsyx(y, x) wmove(newscr, (y), (x))
WINDOW *wgetparent(const WINDOW *win);
bool is_keypad(const WINDOW *win);
bool is_nodelay(const WINDOW *win);
bool is_scrollok(const WINDOW *win);
bool is_leaveok(const WINDOW *win);
int wgetdelay(const WINDOW *win);

/* ---- Cursor and drawing. ---- */
int move(int y, int x);
int wmove(WINDOW *win, int y, int x);
int addch(const chtype ch);
int waddch(WINDOW *win, const chtype ch);
int mvaddch(int y, int x, const chtype ch);
int mvwaddch(WINDOW *win, int y, int x, const chtype ch);
int echochar(const chtype ch);
int wechochar(WINDOW *win, const chtype ch);
int addchstr(const chtype *chstr);
int addchnstr(const chtype *chstr, int n);
int waddchstr(WINDOW *win, const chtype *chstr);
int waddchnstr(WINDOW *win, const chtype *chstr, int n);
int mvaddchstr(int y, int x, const chtype *chstr);
int mvwaddchstr(WINDOW *win, int y, int x, const chtype *chstr);
int addstr(const char *str);
int addnstr(const char *str, int n);
int waddstr(WINDOW *win, const char *str);
int waddnstr(WINDOW *win, const char *str, int n);
int mvaddstr(int y, int x, const char *str);
int mvaddnstr(int y, int x, const char *str, int n);
int mvwaddstr(WINDOW *win, int y, int x, const char *str);
int mvwaddnstr(WINDOW *win, int y, int x, const char *str, int n);
int printw(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int wprintw(WINDOW *win, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int mvprintw(int y, int x, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int mvwprintw(WINDOW *win, int y, int x, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
int vwprintw(WINDOW *win, const char *fmt, va_list args);
int vw_printw(WINDOW *win, const char *fmt, va_list args);
int insch(chtype ch);
int winsch(WINDOW *win, chtype ch);
int mvinsch(int y, int x, chtype ch);
int mvwinsch(WINDOW *win, int y, int x, chtype ch);
int insstr(const char *str);
int winsstr(WINDOW *win, const char *str);
int mvinsstr(int y, int x, const char *str);
int mvwinsstr(WINDOW *win, int y, int x, const char *str);
int delch(void);
int wdelch(WINDOW *win);
int mvdelch(int y, int x);
int mvwdelch(WINDOW *win, int y, int x);
int insertln(void);
int winsertln(WINDOW *win);
int deleteln(void);
int wdeleteln(WINDOW *win);
int insdelln(int n);
int winsdelln(WINDOW *win, int n);
int scroll(WINDOW *win);
int scrl(int n);
int wscrl(WINDOW *win, int n);
int clear(void);
int wclear(WINDOW *win);
int erase(void);
int werase(WINDOW *win);
int clrtobot(void);
int wclrtobot(WINDOW *win);
int clrtoeol(void);
int wclrtoeol(WINDOW *win);
chtype inch(void);
chtype winch(WINDOW *win);
chtype mvinch(int y, int x);
chtype mvwinch(WINDOW *win, int y, int x);
int instr(char *str);
int innstr(char *str, int n);
int winstr(WINDOW *win, char *str);
int winnstr(WINDOW *win, char *str, int n);
int mvinstr(int y, int x, char *str);
int mvinnstr(int y, int x, char *str, int n);
int mvwinstr(WINDOW *win, int y, int x, char *str);
int mvwinnstr(WINDOW *win, int y, int x, char *str, int n);

/* ---- Borders and lines. ---- */
int border(chtype ls, chtype rs, chtype ts, chtype bs, chtype tl, chtype tr, chtype bl, chtype br);
int wborder(WINDOW *win, chtype ls, chtype rs, chtype ts, chtype bs, chtype tl, chtype tr, chtype bl, chtype br);
int box(WINDOW *win, chtype verch, chtype horch);
int hline(chtype ch, int n);
int whline(WINDOW *win, chtype ch, int n);
int vline(chtype ch, int n);
int wvline(WINDOW *win, chtype ch, int n);
int mvhline(int y, int x, chtype ch, int n);
int mvwhline(WINDOW *win, int y, int x, chtype ch, int n);
int mvvline(int y, int x, chtype ch, int n);
int mvwvline(WINDOW *win, int y, int x, chtype ch, int n);

/* ---- Attributes and colors. ---- */
int attron(int attrs);
int attroff(int attrs);
int attrset(int attrs);
int wattron(WINDOW *win, int attrs);
int wattroff(WINDOW *win, int attrs);
int wattrset(WINDOW *win, int attrs);
int attr_on(attr_t attrs, void *opts);
int attr_off(attr_t attrs, void *opts);
int attr_set(attr_t attrs, short pair, void *opts);
int attr_get(attr_t *attrs, short *pair, void *opts);
int wattr_on(WINDOW *win, attr_t attrs, void *opts);
int wattr_off(WINDOW *win, attr_t attrs, void *opts);
int wattr_set(WINDOW *win, attr_t attrs, short pair, void *opts);
int wattr_get(WINDOW *win, attr_t *attrs, short *pair, void *opts);
int chgat(int n, attr_t attr, short pair, const void *opts);
int wchgat(WINDOW *win, int n, attr_t attr, short pair, const void *opts);
int mvchgat(int y, int x, int n, attr_t attr, short pair, const void *opts);
int mvwchgat(WINDOW *win, int y, int x, int n, attr_t attr, short pair, const void *opts);
int color_set(short pair, void *opts);
int wcolor_set(WINDOW *win, short pair, void *opts);
int standout(void);
int standend(void);
int wstandout(WINDOW *win);
int wstandend(WINDOW *win);
attr_t getattrs(const WINDOW *win);
int bkgd(chtype ch);
int wbkgd(WINDOW *win, chtype ch);
void bkgdset(chtype ch);
void wbkgdset(WINDOW *win, chtype ch);
chtype getbkgd(WINDOW *win);
int start_color(void);
bool has_colors(void);
bool can_change_color(void);
int init_pair(short pair, short fg, short bg);
int init_color(short color, short r, short g, short b);
int pair_content(short pair, short *fg, short *bg);
int color_content(short color, short *r, short *g, short *b);
int init_extended_pair(int pair, int fg, int bg);
int extended_pair_content(int pair, int *fg, int *bg);
int alloc_pair(int fg, int bg);
int find_pair(int fg, int bg);
int free_pair(int pair);
void reset_color_pairs(void);
attr_t termattrs(void);

/* ---- Input. ---- */
int getch(void);
int wgetch(WINDOW *win);
int mvgetch(int y, int x);
int mvwgetch(WINDOW *win, int y, int x);
int ungetch(int ch);
bool has_key(int ch);
int getstr(char *str);
int getnstr(char *str, int n);
int wgetstr(WINDOW *win, char *str);
int wgetnstr(WINDOW *win, char *str, int n);
int mvgetstr(int y, int x, char *str);
int mvgetnstr(int y, int x, char *str, int n);
int mvwgetstr(WINDOW *win, int y, int x, char *str);
int mvwgetnstr(WINDOW *win, int y, int x, char *str, int n);
int scanw(const char *fmt, ...);
int wscanw(WINDOW *win, const char *fmt, ...);
int mvscanw(int y, int x, const char *fmt, ...);
int mvwscanw(WINDOW *win, int y, int x, const char *fmt, ...);
int vw_scanw(WINDOW *win, const char *fmt, va_list args);
const char *keyname(int ch);
const char *key_name(wchar_t ch);
const char *unctrl(chtype ch);
const char *wunctrl(cchar_t *ch);

/* ---- Mouse. ---- */
bool has_mouse(void);
mmask_t mousemask(mmask_t mask, mmask_t *old);
int getmouse(MEVENT *event);
int ungetmouse(MEVENT *event);
int mouseinterval(int ms);
bool wenclose(const WINDOW *win, int y, int x);
bool wmouse_trafo(const WINDOW *win, int *y, int *x, bool to_screen);
bool mouse_trafo(int *y, int *x, bool to_screen);

/* ---- Wide characters (ncursesw). ---- */
int setcchar(cchar_t *wcval, const wchar_t *wch, attr_t attrs, short pair, const void *opts);
int getcchar(const cchar_t *wcval, wchar_t *wch, attr_t *attrs, short *pair, void *opts);
int add_wch(const cchar_t *wch);
int wadd_wch(WINDOW *win, const cchar_t *wch);
int mvadd_wch(int y, int x, const cchar_t *wch);
int mvwadd_wch(WINDOW *win, int y, int x, const cchar_t *wch);
int addwstr(const wchar_t *wstr);
int addnwstr(const wchar_t *wstr, int n);
int waddwstr(WINDOW *win, const wchar_t *wstr);
int waddnwstr(WINDOW *win, const wchar_t *wstr, int n);
int mvaddwstr(int y, int x, const wchar_t *wstr);
int mvaddnwstr(int y, int x, const wchar_t *wstr, int n);
int mvwaddwstr(WINDOW *win, int y, int x, const wchar_t *wstr);
int mvwaddnwstr(WINDOW *win, int y, int x, const wchar_t *wstr, int n);
int get_wch(wint_t *wch);
int wget_wch(WINDOW *win, wint_t *wch);
int mvget_wch(int y, int x, wint_t *wch);
int mvwget_wch(WINDOW *win, int y, int x, wint_t *wch);
int unget_wch(const wchar_t wch);
int hline_set(const cchar_t *wch, int n);
int whline_set(WINDOW *win, const cchar_t *wch, int n);
int vline_set(const cchar_t *wch, int n);
int wvline_set(WINDOW *win, const cchar_t *wch, int n);
int mvhline_set(int y, int x, const cchar_t *wch, int n);
int mvwhline_set(WINDOW *win, int y, int x, const cchar_t *wch, int n);
int mvvline_set(int y, int x, const cchar_t *wch, int n);
int mvwvline_set(WINDOW *win, int y, int x, const cchar_t *wch, int n);
int border_set(const cchar_t *ls, const cchar_t *rs, const cchar_t *ts, const cchar_t *bs, const cchar_t *tl,
    const cchar_t *tr, const cchar_t *bl, const cchar_t *br);
int wborder_set(WINDOW *win, const cchar_t *ls, const cchar_t *rs, const cchar_t *ts, const cchar_t *bs,
    const cchar_t *tl, const cchar_t *tr, const cchar_t *bl, const cchar_t *br);
int box_set(WINDOW *win, const cchar_t *verch, const cchar_t *horch);
int in_wch(cchar_t *wcval);
int win_wch(WINDOW *win, cchar_t *wcval);
int mvin_wch(int y, int x, cchar_t *wcval);
int mvwin_wch(WINDOW *win, int y, int x, cchar_t *wcval);
int bkgrnd(const cchar_t *wch);
int wbkgrnd(WINDOW *win, const cchar_t *wch);
void bkgrndset(const cchar_t *wch);
void wbkgrndset(WINDOW *win, const cchar_t *wch);
int getbkgrnd(cchar_t *wch);
int wgetbkgrnd(WINDOW *win, cchar_t *wch);
int ins_wch(const cchar_t *wch);
int wins_wch(WINDOW *win, const cchar_t *wch);
int ins_wstr(const wchar_t *wstr);
int wins_wstr(WINDOW *win, const wchar_t *wstr);
int get_wstr(wint_t *wstr);
int wget_wstr(WINDOW *win, wint_t *wstr);
int getn_wstr(wint_t *wstr, int n);
int wgetn_wstr(WINDOW *win, wint_t *wstr, int n);
int echo_wchar(const cchar_t *wch);
int wecho_wchar(WINDOW *win, const cchar_t *wch);

#ifdef __cplusplus
}
#endif

#endif /* NATIVEFORGE_WEB_CURSES_H */
