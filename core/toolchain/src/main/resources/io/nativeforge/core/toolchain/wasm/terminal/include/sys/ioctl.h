/*
 * wasi-libc's ioctl() plus TIOCGWINSZ for programs exported to the web: the page gives the
 * size of its terminal in LINES and COLUMNS.
 * zlib license (see LICENSE.runtime in the NativeForge sources).
 */
#ifndef NATIVEFORGE_WEB_IOCTL_H
#define NATIVEFORGE_WEB_IOCTL_H

#include_next <sys/ioctl.h>

#ifndef TIOCGWINSZ
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

#define TIOCGWINSZ 0x5413

struct winsize {
    unsigned short ws_row, ws_col, ws_xpixel, ws_ypixel;
};

static inline int nativeforge_ioctl(int fd, int request, ...) {
    va_list args;
    va_start(args, request);
    void *arg = va_arg(args, void *);
    va_end(args);
    if (request != TIOCGWINSZ) return ioctl(fd, request, arg);
    if (!isatty(fd)) return -1; /* errno is set */
    const char *rows = getenv("LINES"), *cols = getenv("COLUMNS");
    struct winsize *size = (struct winsize *)arg;
    size->ws_row = (unsigned short)(rows ? atoi(rows) : 0);
    size->ws_col = (unsigned short)(cols ? atoi(cols) : 0);
    size->ws_xpixel = size->ws_ypixel = 0;
    if (size->ws_row == 0) size->ws_row = 24;
    if (size->ws_col == 0) size->ws_col = 80;
    return 0;
}
#define ioctl nativeforge_ioctl
#endif
#endif
