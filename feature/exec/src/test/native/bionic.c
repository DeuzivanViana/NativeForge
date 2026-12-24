/* Stands in for the parts of Android's libc that call their own public functions, which a preloaded
   library then receives. glibc uses private names inside, so it cannot show those calls. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>
#include <sys/syscall.h>

ssize_t readlinkat(int fd, const char *path, char *out, size_t size) {
    return syscall(SYS_readlinkat, fd, path, out, size);
}

ssize_t readlink(const char *path, char *out, size_t size) { return readlinkat(AT_FDCWD, path, out, size); }

int posix_spawn(pid_t *pid, const char *path, const posix_spawn_file_actions_t *actions,
                const posix_spawnattr_t *attributes, char *const argv[], char *const envp[]) {
    (void) actions;
    (void) attributes;
    pid_t child = fork();
    if (child < 0) return errno;
    if (child == 0) { execve(path, argv, envp); _exit(127); }
    *pid = child;
    return 0;
}
