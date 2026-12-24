/* Reports how it was started, and starts other programs in every way nf_exec.c wraps. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static void report(int argc, char **argv) {
    char kernel[PATH_MAX] = "", seen[PATH_MAX] = "", at[PATH_MAX] = "", real[PATH_MAX] = "";
    syscall(SYS_readlink, "/proc/self/exe", kernel, sizeof kernel - 1); /* the truth, past any wrapper */
    readlink("/proc/self/exe", seen, sizeof seen - 1);
    readlinkat(AT_FDCWD, "/proc/self/exe", at, sizeof at - 1);
    realpath("/proc/self/exe", real);
    printf("kernel=%s\nreadlink=%s\nreadlinkat=%s\nrealpath=%s\n", kernel, seen, at, real);
    for (int i = 0; i < argc; i++) printf("arg%d=%s\n", i, argv[i]);
    printf("preload=%s\nmark=%s\n", getenv("LD_PRELOAD") ? getenv("LD_PRELOAD") : "", getenv("MARK") ? getenv("MARK") : "");
}

int main(int argc, char **argv) {
    const char *how = getenv("HOW");
    if (how == NULL || argc < 2) { report(argc, argv); return 0; }
    char **rest = argv + 1;
    const char *file = argv[1];
    unsetenv("HOW");
    char *empty[] = {"MARK=envp", NULL};
    if (!strcmp(how, "execv")) execv(file, rest);
    else if (!strcmp(how, "execve")) execve(file, rest, empty);
    else if (!strcmp(how, "execvp")) execvp(file, rest);
    else if (!strcmp(how, "execvpe")) execvpe(file, rest, empty);
    else if (!strcmp(how, "execl")) execl(file, file, "one", "two words", (char *) NULL);
    else if (!strcmp(how, "execlp")) execlp(file, file, "one", "two words", (char *) NULL);
    else if (!strcmp(how, "execle")) execle(file, file, "one", "two words", (char *) NULL, empty);
    else if (!strcmp(how, "fexecve")) fexecve(open(file, O_RDONLY | O_CLOEXEC), rest, environ);
    else if (!strcmp(how, "vfork")) {
        pid_t pid = vfork();
        if (pid == 0) { execvp(file, rest); _exit(errno); }
        int status;
        waitpid(pid, &status, 0);
        return WEXITSTATUS(status);
    } else if (!strncmp(how, "spawn", 5)) {
        pid_t pid;
        posix_spawn_file_actions_t actions;
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions, 1, 2); /* passed through to the real one */
        int error = !strcmp(how, "spawnp") ? posix_spawnp(&pid, file, &actions, NULL, rest, environ)
                                           : posix_spawn(&pid, file, &actions, NULL, rest, environ);
        if (error) { printf("errno=%d\n", error); return 1; }
        int status;
        waitpid(pid, &status, 0);
        return WEXITSTATUS(status);
    } else if (!strcmp(how, "system")) return WEXITSTATUS(system(file));
    printf("errno=%d\n", errno);
    return 1;
}
