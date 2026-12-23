/*
 * wasi-libc's signal.h plus sigaction() and signal sets for programs exported to the web.
 * Nothing outside the program sends it signals; handlers run for its own raise().
 * zlib license (see LICENSE.runtime in the NativeForge sources).
 */
#ifndef NATIVEFORGE_WEB_SIGNAL_H
#define NATIVEFORGE_WEB_SIGNAL_H

#include_next <signal.h>

#if defined(_WASI_EMULATED_SIGNAL) && !defined(SA_RESTART)
/* Declares wasi-libc's own one-byte sigset_t before the name is taken over below. */
#include <sys/select.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SA_NOCLDSTOP 1
#define SA_NOCLDWAIT 2
#define SA_SIGINFO   4
#define SA_ONSTACK   0x08000000
#define SA_RESTART   0x10000000
#define SA_NODEFER   0x40000000
#define SA_RESETHAND 0x80000000
#define SIG_BLOCK    0
#define SIG_UNBLOCK  1
#define SIG_SETMASK  2

typedef unsigned long long nativeforge_sigset;
#define sigset_t nativeforge_sigset

typedef struct {
    int si_signo, si_errno, si_code;
} nativeforge_siginfo;
#define siginfo_t nativeforge_siginfo

struct sigaction {
    union {
        void (*sa_handler)(int);
        void (*sa_sigaction)(int, siginfo_t *, void *);
    } nativeforge_handler;
    sigset_t sa_mask;
    int sa_flags;
    void (*sa_restorer)(void);
};
#define sa_handler nativeforge_handler.sa_handler
#define sa_sigaction nativeforge_handler.sa_sigaction

static inline int sigemptyset(sigset_t *set) { *set = 0; return 0; }
static inline int sigfillset(sigset_t *set) { *set = ~0ULL; return 0; }
static inline int sigaddset(sigset_t *set, int sig) { *set |= 1ULL << (sig - 1); return 0; }
static inline int sigdelset(sigset_t *set, int sig) { *set &= ~(1ULL << (sig - 1)); return 0; }
static inline int sigismember(const sigset_t *set, int sig) { return (int)(*set >> (sig - 1) & 1); }
static inline int sigprocmask(int how, const sigset_t *set, sigset_t *old) {
    (void)how;
    (void)set;
    if (old) *old = 0;
    return 0;
}

static inline int sigaction(int sig, const struct sigaction *action, struct sigaction *old) {
    /* A three-argument handler cannot be called as a one-argument one in WebAssembly. */
    int plain = action && !(action->sa_flags & SA_SIGINFO);
    void (*previous)(int) = SIG_DFL;
    if (plain) {
        previous = signal(sig, action->sa_handler);
        if (previous == SIG_ERR) return -1;
    } else if (old && !action) {
        previous = signal(sig, SIG_DFL);
        if (previous == SIG_ERR) return -1;
        signal(sig, previous);
    }
    if (old) {
        old->sa_handler = previous;
        old->sa_mask = 0;
        old->sa_flags = 0;
    }
    return 0;
}

#ifdef __cplusplus
}
#endif
#endif
#endif
