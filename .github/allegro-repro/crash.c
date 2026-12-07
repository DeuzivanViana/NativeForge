/* Temporary: prints to stdout/stderr, then crashes, to check the runner's crash record. */
#include <SDL.h>
#include <stdio.h>

__attribute__((noinline)) static void crash_here(volatile int *p) { *p = 42; }

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    printf("hello from stdout\n");
    fprintf(stderr, "hello from stderr\n");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Delay(500);
    crash_here(NULL);
    return 0;
}
