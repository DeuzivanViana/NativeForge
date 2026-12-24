/*
 * Lets programs in the app's data directory start other programs from there.
 *
 * Android 10 and newer refuse execve() on such files to apps that target API 29 or newer. The
 * system's dynamic linker may be executed, and it runs the program it is given:
 *
 *     /system/bin/linker64 /data/.../usr/bin/clang args...
 *
 * This library is preloaded (LD_PRELOAD) into the processes the IDE starts and wraps the libc
 * functions that start programs, so make, ninja, CMake, shells and clang's own children follow
 * the same rule. The IDE's side of it is LinkerExec.kt; keep the two in step.
 *
 * These functions run in the child of a fork() or vfork(): no malloc, no locks, no stdio.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#define EXPORT __attribute__((visibility("default")))

/* The host test (src/test/native) builds this file with glibc's loader and another root. */
#ifndef NF_LINKER64
#define NF_LINKER64 "/system/bin/linker64"
#define NF_LINKER32 "/system/bin/linker"
#define NF_LINKER_NAME "linker"
#define NF_SHELL "/system/bin/sh"
#define NF_DEFAULT_PATH "/system/bin"
#define NF_IS_APP_FILE(p) \
    ((starts_with(p, "/data/") && !starts_with(p, "/data/app/")) || starts_with(p, "/mnt/expand/"))
#endif

/* What /proc/self/exe should have named: the program, not the linker. */
#define SELF_EXE "NF_SELF_EXE="
#define PRELOAD "LD_PRELOAD="

enum {
    HEADER = 1024,    /* read from the start of a file: the kernel looks at 256 bytes of a #! line */
    MAX_SCRIPTS = 3,  /* scripts run by scripts; the kernel stops at a similar depth */
    MAX_HEAD = 2 + 3 * MAX_SCRIPTS,
};

extern char **environ;

/* How to start one program. head replaces argv[0]; the rest of the caller's argv follows it. */
struct launch {
    const char *path;            /* the file for execve() */
    const char *head[MAX_HEAD];
    int head_count;
    int linked;                  /* started through the linker */
    char program[PATH_MAX];      /* absolute, as given: argv[0] of a linked program, so symlinks keep their name */
    char self[sizeof SELF_EXE + PATH_MAX];
    char scripts[MAX_SCRIPTS][HEADER];
};

static int starts_with(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

static int absolute(const char *path, char out[PATH_MAX]) {
    size_t used = 0;
    if (path[0] != '/') {
        if (getcwd(out, PATH_MAX) == NULL) return -1;
        used = strlen(out);
        if (used + 1 >= PATH_MAX) { errno = ENAMETOOLONG; return -1; }
        out[used++] = '/';
    }
    size_t length = strlen(path);
    if (used + length >= PATH_MAX) { errno = ENAMETOOLONG; return -1; }
    memcpy(out + used, path, length + 1);
    return 0;
}

static char *(*real_realpath)(const char *, char *);
typedef int (*spawn_fn)(pid_t *, const char *, const void *, const void *, char *const[], char *const[]);
static spawn_fn real_spawn;
static const char *own_path;

/* Before main(), so that nothing is looked up between fork() and exec. */
__attribute__((constructor)) static void setup(void) {
    if (own_path != NULL) return;
    real_realpath = (char *(*)(const char *, char *)) dlsym(RTLD_NEXT, "realpath");
    real_spawn = (spawn_fn) dlsym(RTLD_NEXT, "posix_spawn"); /* Android 9 and newer */
    Dl_info info;
    if (dladdr((void *) &setup, &info) != 0) own_path = info.dli_fname;
}

/* Asks the kernel: Android's readlink() calls readlinkat(), which would come back to this library. */
static ssize_t kernel_readlinkat(int fd, const char *path, char *out, size_t size) {
    return (ssize_t) syscall(SYS_readlinkat, fd, path, out, size);
}

static int is_linker(const char *path) {
    return strcmp(path, NF_LINKER64) == 0 || strcmp(path, NF_LINKER32) == 0;
}

/* Reads up to HEADER - 1 bytes and terminates them. */
static ssize_t read_header(const char *path, char out[HEADER]) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    ssize_t total = 0;
    while (total < HEADER - 1) {
        ssize_t n = read(fd, out + total, (size_t) (HEADER - 1 - total));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        total += n;
    }
    close(fd);
    out[total] = '\0';
    return total;
}

/* Splits "#! interpreter [argument]" in place, as the kernel does: one argument at most. */
static int parse_script(char *line, const char **interpreter, const char **argument) {
    char *end = strchr(line, '\n');
    if (end != NULL) *end = '\0';
    else if (strlen(line) >= HEADER - 1) return -1; /* cut off: not the real path */
    char *p = line + 2;
    p += strspn(p, " \t\r");
    if (*p == '\0') return -1;
    *interpreter = p;
    *argument = NULL;
    p += strcspn(p, " \t\r");
    if (*p == '\0') return 0;
    *p++ = '\0';
    p += strspn(p, " \t\r");
    size_t length = strlen(p);
    while (length > 0 && strchr(" \t\r", p[length - 1]) != NULL) p[--length] = '\0';
    if (length > 0) *argument = p;
    return 0;
}

/* Decides how to start [path]. Returns 0, or -1 with errno set as execve() would. */
static int resolve(const char *path, char *const argv[], struct launch *out) {
    int named = argv != NULL && argv[0] != NULL;
    out->path = path;
    out->linked = 0;
    out->head[0] = named ? argv[0] : path;
    out->head_count = 1;
    memcpy(out->self, SELF_EXE, strlen(SELF_EXE));
    /* Already a linker command: Android's posix_spawn() ends in execve(), so ours come by twice. */
    if (is_linker(path) && named && argv[1] != NULL) {
        out->linked = real_realpath != NULL && real_realpath(argv[1], out->self + strlen(SELF_EXE)) != NULL;
        return 0;
    }
    const char *current = path;
    for (int depth = 0;; depth++) {
        if (strcmp(current, "/proc/self/exe") == 0) {
            const char *self = getenv("NF_SELF_EXE");
            if (self != NULL) current = self;
        }
        char *real = out->self + strlen(SELF_EXE);
        out->path = current;
        if (real_realpath == NULL || real_realpath(current, real) == NULL) {
            /* Outside the app's files the kernel knows better, for example a path only root can walk. */
            if (current[0] == '/' && !(NF_IS_APP_FILE(current))) return 0;
            if (real_realpath == NULL) errno = ENOSYS;
            return -1;
        }
        if (!NF_IS_APP_FILE(real)) return 0; /* a system program: the kernel runs it */

        struct stat info;
        if (stat(real, &info) != 0) return -1;
        if (!S_ISREG(info.st_mode)) { errno = EACCES; return -1; }
        if (access(real, X_OK) != 0) return -1;

        char probe[HEADER];
        ssize_t size = read_header(real, probe);
        if (size < 0) return -1;
        if (size >= (ssize_t) sizeof(Elf32_Ehdr) && memcmp(probe, ELFMAG, SELFMAG) == 0) {
            /* e_type sits at the same offset in both classes. A static program has no use for a linker. */
            Elf32_Half type;
            memcpy(&type, probe + offsetof(Elf32_Ehdr, e_type), sizeof type);
            if (type != ET_DYN) return 0;
            if (absolute(current, out->program) != 0) return -1;
            out->linked = 1;
            out->path = probe[EI_CLASS] == ELFCLASS64 ? NF_LINKER64 : NF_LINKER32;
            /* The linker drops its own name, so the program sees its path as argv[0]. */
            memmove(out->head + 2, out->head + 1, (size_t) (out->head_count - 1) * sizeof(char *));
            out->head[0] = out->path;
            out->head[1] = out->program;
            out->head_count++;
            return 0;
        }
        if (size < 2 || probe[0] != '#' || probe[1] != '!') { errno = ENOEXEC; return -1; }
        if (depth == MAX_SCRIPTS) { errno = ELOOP; return -1; }

        char *line = out->scripts[depth];
        memcpy(line, probe, HEADER);
        const char *interpreter, *argument;
        if (parse_script(line, &interpreter, &argument) != 0) { errno = ENOEXEC; return -1; }
        /* [argv0, rest...] becomes [interpreter, argument?, script, rest...]. */
        int added = argument != NULL ? 2 : 1;
        memmove(out->head + 1 + added, out->head + 1, (size_t) (out->head_count - 1) * sizeof(char *));
        out->head[0] = interpreter;
        if (argument != NULL) out->head[1] = argument;
        out->head[added] = current;
        out->head_count += added;
        current = interpreter;
    }
}

static size_t count(char *const list[]) {
    size_t n = 0;
    if (list != NULL) while (list[n] != NULL) n++;
    return n;
}

/* True when the colon or space separated [list] names this library. */
static int names_own_path(const char *list) {
    size_t length = strlen(own_path);
    for (const char *p = list; (p = strstr(p, own_path)) != NULL; p += length) {
        int starts = p == list || p[-1] == ':' || p[-1] == ' ';
        if (starts && (p[length] == '\0' || p[length] == ':' || p[length] == ' ')) return 1;
    }
    return 0;
}

static const char *preload_entry(char *const envp[]) {
    if (envp != NULL) for (; *envp != NULL; envp++) if (starts_with(*envp, PRELOAD)) return *envp;
    return NULL;
}

/* Bytes for the LD_PRELOAD entry of a linked program, 0 when the caller's already has this library. */
static size_t preload_size(char *const envp[]) {
    if (own_path == NULL) return 0;
    const char *entry = preload_entry(envp);
    if (entry != NULL && names_own_path(entry + strlen(PRELOAD))) return 0;
    return strlen(PRELOAD) + strlen(own_path) + 1 + (entry != NULL ? strlen(entry) : 0) + 1;
}

static void build_argv(const struct launch *launch, char *const argv[], const char **out) {
    size_t n = 0;
    for (int i = 0; i < launch->head_count; i++) out[n++] = launch->head[i];
    if (argv != NULL && argv[0] != NULL) for (size_t i = 1; argv[i] != NULL; i++) out[n++] = argv[i];
    out[n] = NULL;
}

/* The caller's environment with NF_SELF_EXE for this program, and this library preloaded into linked ones. */
static void build_env(const struct launch *launch, char *const envp[], char *preload, const char **out) {
    size_t n = 0;
    if (envp != NULL) {
        for (; *envp != NULL; envp++) {
            if (starts_with(*envp, SELF_EXE)) continue;
            if (preload != NULL && starts_with(*envp, PRELOAD)) continue;
            out[n++] = *envp;
        }
    }
    if (preload != NULL) out[n++] = preload;
    if (launch->linked) out[n++] = launch->self;
    out[n] = NULL;
}

static void write_preload(char *const envp[], char *out) {
    const char *entry = preload_entry(envp);
    strcpy(out, PRELOAD);
    strcat(out, own_path);
    if (entry != NULL && entry[strlen(PRELOAD)] != '\0') {
        strcat(out, ":");
        strcat(out, entry + strlen(PRELOAD));
    }
}

/* Resolves path and defines new_argv and new_envp on the caller's stack. */
#define PREPARE(path, argv, envp, on_error)                                                      \
    struct launch launch;                                                                        \
    if (resolve(path, argv, &launch) != 0) {                                                     \
        on_error;                                                                                \
    }                                                                                            \
    const char *new_argv[MAX_HEAD + count(argv) + 1];                                            \
    build_argv(&launch, argv, new_argv);                                                         \
    size_t preload_bytes = launch.linked ? preload_size(envp) : 0;                               \
    char preload[preload_bytes + 1];                                                             \
    if (preload_bytes > 0) write_preload(envp, preload);                                         \
    const char *new_envp[count(envp) + 3];                                                       \
    build_env(&launch, envp, preload_bytes > 0 ? preload : NULL, new_envp)

EXPORT int execve(const char *path, char *const argv[], char *const envp[]) {
    if (path == NULL) { errno = EFAULT; return -1; }
    setup();
    PREPARE(path, argv, envp, return -1);
    return (int) syscall(SYS_execve, launch.path, new_argv, new_envp);
}

/* A file without #! that the kernel would not run: execvp() and friends give it to the shell. */
static int run_with_shell(const char *path, char *const argv[], char *const envp[]) {
    size_t n = count(argv);
    const char *shell_argv[n + 3];
    size_t out = 0;
    shell_argv[out++] = "sh";
    shell_argv[out++] = path;
    for (size_t i = 1; i < n; i++) shell_argv[out++] = argv[i];
    shell_argv[out] = NULL;
    return execve(NF_SHELL, (char *const *) shell_argv, envp);
}

/* Writes the next place on PATH where [file] could be; false when there is none left. */
static int next_candidate(const char **path, const char *file, char out[PATH_MAX]) {
    while (*path != NULL) {
        const char *start = *path;
        size_t length = strcspn(start, ":");
        *path = start[length] == ':' ? start + length + 1 : NULL;
        size_t name = strlen(file);
        if (length + 1 + name + 1 > PATH_MAX) continue;
        size_t used = 0;
        if (length == 0) out[used++] = '.'; /* an empty entry is the current directory */
        else { memcpy(out, start, length); used = length; }
        out[used++] = '/';
        if (used + name >= PATH_MAX) continue;
        memcpy(out + used, file, name + 1);
        return 1;
    }
    return 0;
}

static const char *search_path(void) {
    const char *path = getenv("PATH");
    return path != NULL ? path : NF_DEFAULT_PATH;
}

EXPORT int execvpe(const char *file, char *const argv[], char *const envp[]) {
    if (file == NULL || *file == '\0') { errno = ENOENT; return -1; }
    if (strchr(file, '/') != NULL) {
        execve(file, argv, envp);
        return errno == ENOEXEC ? run_with_shell(file, argv, envp) : -1;
    }
    const char *path = search_path();
    char candidate[PATH_MAX];
    int denied = 0;
    while (next_candidate(&path, file, candidate)) {
        execve(candidate, argv, envp);
        if (errno == ENOEXEC) return run_with_shell(candidate, argv, envp);
        if (errno == EACCES) denied = 1;
        else if (errno != ENOENT && errno != ENOTDIR && errno != ELOOP && errno != ENAMETOOLONG) return -1;
    }
    errno = denied ? EACCES : ENOENT;
    return -1;
}

EXPORT int execv(const char *path, char *const argv[]) { return execve(path, argv, environ); }

EXPORT int execvp(const char *file, char *const argv[]) { return execvpe(file, argv, environ); }

EXPORT int fexecve(int fd, char *const argv[], char *const envp[]) {
    char link[32] = "/proc/self/fd/";
    char digits[12];
    int n = 0;
    if (fd < 0) { errno = EBADF; return -1; }
    do digits[n++] = (char) ('0' + fd % 10); while ((fd /= 10) > 0);
    size_t used = strlen(link);
    while (n > 0) link[used++] = digits[--n];
    return execve(link, argv, envp);
}

/* execl(), execlp() and execle(): count the arguments, copy them, then use the calls above. */
#define COLLECT(argv, first)                              \
    va_list args;                                         \
    size_t total = 1;                                     \
    va_start(args, first);                                \
    while (va_arg(args, char *) != NULL) total++;         \
    va_end(args);                                         \
    char *argv[total + 1];                                \
    va_start(args, first);                                \
    argv[0] = (char *) (first);                           \
    for (size_t i = 1; i <= total; i++) argv[i] = va_arg(args, char *)

EXPORT int execl(const char *path, const char *first, ...) {
    COLLECT(argv, first);
    va_end(args);
    return execve(path, argv, environ);
}

EXPORT int execlp(const char *file, const char *first, ...) {
    COLLECT(argv, first);
    va_end(args);
    return execvpe(file, argv, environ);
}

EXPORT int execle(const char *path, const char *first, ...) {
    COLLECT(argv, first);
    char *const *envp = va_arg(args, char *const *);
    va_end(args);
    return execve(path, argv, envp);
}

/* Not <spawn.h>'s types: Termux programs may bring their own posix_spawn (libandroid-spawn), and
   its attributes are only passed on, to the implementation they were made with. */
EXPORT int posix_spawn(pid_t *pid, const char *path, const void *actions, const void *attributes,
                       char *const argv[], char *const envp[]) {
    setup();
    if (real_spawn == NULL) return ENOSYS;
    PREPARE(path, argv, envp, return errno);
    return real_spawn(pid, launch.path, actions, attributes, (char *const *) new_argv, (char *const *) new_envp);
}

EXPORT int posix_spawnp(pid_t *pid, const char *file, const void *actions, const void *attributes,
                        char *const argv[], char *const envp[]) {
    if (strchr(file, '/') != NULL) return posix_spawn(pid, file, actions, attributes, argv, envp);
    const char *path = search_path();
    char candidate[PATH_MAX];
    int denied = 0;
    while (next_candidate(&path, file, candidate)) {
        struct stat info;
        if (stat(candidate, &info) != 0 || !S_ISREG(info.st_mode)) continue;
        if (access(candidate, X_OK) == 0) return posix_spawn(pid, candidate, actions, attributes, argv, envp);
        denied = 1;
    }
    return denied ? EACCES : ENOENT;
}

/* The program's own path when [path] is its /proc/<pid>/exe and that names the linker, else NULL. */
static const char *own_exe(const char *path) {
    if (path == NULL || !starts_with(path, "/proc/")) return NULL;
    const char *p = path + strlen("/proc/");
    if (starts_with(p, "self/")) {
        p += strlen("self/");
    } else {
        long pid = 0;
        while (*p >= '0' && *p <= '9' && pid < INT_MAX) pid = pid * 10 + (*p++ - '0');
        if (pid != getpid() || *p++ != '/') return NULL;
    }
    if (strcmp(p, "exe") != 0) return NULL;
    const char *self = getenv("NF_SELF_EXE");
    if (self == NULL) return NULL;
    char actual[PATH_MAX];
    ssize_t length = kernel_readlinkat(AT_FDCWD, "/proc/self/exe", actual, sizeof actual - 1);
    if (length <= 0) return NULL;
    actual[length] = '\0';
    const char *name = strrchr(actual, '/');
    return name != NULL && starts_with(name + 1, NF_LINKER_NAME) ? self : NULL;
}

static ssize_t copy_link(const char *target, char *out, size_t size) {
    size_t length = strlen(target);
    if (length > size) length = size; /* readlink() cuts silently and adds no terminator */
    memcpy(out, target, length);
    return (ssize_t) length;
}

EXPORT ssize_t readlink(const char *path, char *out, size_t size) {
    int saved = errno;
    const char *self = own_exe(path);
    errno = saved;
    if (self != NULL) return copy_link(self, out, size);
    return kernel_readlinkat(AT_FDCWD, path, out, size);
}

EXPORT ssize_t readlinkat(int fd, const char *path, char *out, size_t size) {
    int saved = errno;
    const char *self = own_exe(path);
    errno = saved;
    if (self != NULL) return copy_link(self, out, size);
    return kernel_readlinkat(fd, path, out, size);
}

/* What _FORTIFY_SOURCE turns readlink() into when it cannot check the size while compiling. */
EXPORT ssize_t __readlink_chk(const char *path, char *out, size_t size, size_t capacity) {
    if (size > capacity) abort();
    return readlink(path, out, size);
}

EXPORT char *realpath(const char *path, char *resolved) {
    setup();
    int saved = errno;
    const char *self = own_exe(path);
    errno = saved;
    if (self != NULL) {
        if (resolved == NULL) return strdup(self);
        if (strlen(self) >= PATH_MAX) { errno = ENAMETOOLONG; return NULL; }
        return strcpy(resolved, self);
    }
    if (real_realpath == NULL) { errno = ENOSYS; return NULL; }
    return real_realpath(path, resolved);
}
