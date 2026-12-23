/*
 * termios for programs exported to the web. The page's terminal has one setting, whether it
 * shows what is typed: line editors and password prompts that turn ECHO off draw their own
 * input, and the page then stops showing it a second time. The other settings are remembered
 * but change nothing: input still arrives a line at a time, when it is sent.
 * zlib license (see LICENSE.runtime in the NativeForge sources).
 */
#ifndef NATIVEFORGE_WEB_TERMIOS_H
#define NATIVEFORGE_WEB_TERMIOS_H

#include <errno.h>
#include <stdio.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int tcflag_t;
typedef unsigned char cc_t;
typedef unsigned int speed_t;
#define NCCS 32

struct termios {
    tcflag_t c_iflag, c_oflag, c_cflag, c_lflag;
    cc_t c_line;
    cc_t c_cc[NCCS];
    speed_t c_ispeed, c_ospeed;
};

enum { VINTR, VQUIT, VERASE, VKILL, VEOF, VTIME, VMIN, VSWTC, VSTART, VSTOP, VSUSP, VEOL, VREPRINT, VDISCARD, VWERASE, VLNEXT, VEOL2 };

#define IGNBRK 0000001
#define BRKINT 0000002
#define IGNPAR 0000004
#define PARMRK 0000010
#define INPCK  0000020
#define ISTRIP 0000040
#define INLCR  0000100
#define IGNCR  0000200
#define ICRNL  0000400
#define IXON   0002000
#define IXANY  0004000
#define IXOFF  0010000
#define IUTF8  0040000
#define OPOST  0000001
#define ONLCR  0000004
#define OCRNL  0000010
#define CSIZE  0000060
#define CS5    0000000
#define CS6    0000020
#define CS7    0000040
#define CS8    0000060
#define CSTOPB 0000100
#define CREAD  0000200
#define PARENB 0000400
#define PARODD 0001000
#define HUPCL  0002000
#define CLOCAL 0004000
#define ISIG   0000001
#define ICANON 0000002
#define ECHO   0000010
#define ECHOE  0000020
#define ECHOK  0000040
#define ECHONL 0000100
#define NOFLSH 0000200
#define TOSTOP 0000400
#define IEXTEN 0100000
#define B0      0
#define B9600   0000015
#define B19200  0000016
#define B38400  0000017
#define B115200 0010002

#define TCSANOW   0
#define TCSADRAIN 1
#define TCSAFLUSH 2
#define TCIFLUSH  0
#define TCOFLUSH  1
#define TCIOFLUSH 2

/* One state for the whole program, whichever files include this header. */
__attribute__((weak)) struct termios nativeforge_termios = {
    ICRNL | IXON, OPOST | ONLCR, CS8 | CREAD, ISIG | ICANON | ECHO | ECHOE | ECHOK | IEXTEN,
    0, { 3, 28, 127, 21, 4, 0, 1 }, B38400, B38400,
};

static inline int tcgetattr(int fd, struct termios *t) {
    if (!isatty(fd)) return -1; /* errno is set */
    *t = nativeforge_termios;
    return 0;
}

static inline int tcsetattr(int fd, int when, const struct termios *t) {
    (void)when;
    if (!isatty(fd)) return -1;
    if ((nativeforge_termios.c_lflag ^ t->c_lflag) & ECHO) {
        /* A private mode of the page (page.js); other terminals ignore it. */
        fflush(stdout);
        if (isatty(STDOUT_FILENO)) {
            ssize_t n = write(STDOUT_FILENO, t->c_lflag & ECHO ? "\x1b[?7012h" : "\x1b[?7012l", 8);
            (void)n;
        }
    }
    nativeforge_termios = *t;
    return 0;
}

static inline void cfmakeraw(struct termios *t) {
    t->c_iflag &= ~(tcflag_t)(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
    t->c_oflag &= ~(tcflag_t)OPOST;
    t->c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    t->c_cflag = (t->c_cflag & ~(tcflag_t)(CSIZE | PARENB)) | CS8;
    t->c_cc[VMIN] = 1;
    t->c_cc[VTIME] = 0;
}

static inline int tcflush(int fd, int queue) { (void)queue; return isatty(fd) ? 0 : -1; }
static inline int tcdrain(int fd) { return isatty(fd) ? 0 : -1; }
static inline speed_t cfgetispeed(const struct termios *t) { return t->c_ispeed; }
static inline speed_t cfgetospeed(const struct termios *t) { return t->c_ospeed; }
static inline int cfsetispeed(struct termios *t, speed_t s) { t->c_ispeed = s; return 0; }
static inline int cfsetospeed(struct termios *t, speed_t s) { t->c_ospeed = s; return 0; }

#ifdef __cplusplus
}
#endif
#endif
