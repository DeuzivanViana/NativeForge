// Frame counter for the performance overlay.
//
// Android has no API that tells an app how many frames another library in it drew, so
// the counter redirects the program's present calls through its PLT (see plt_hook.c):
// eglSwapBuffers (raw OpenGL ES, raylib, SFML), SDL_GL_SwapWindow and SDL_RenderPresent
// (SDL2/SDL3, whose own EGL calls go through pointers it looked up itself) and
// vkQueuePresentKHR (Vulkan through the loader). Each present costs two clock reads and
// a few relaxed atomics; nothing is installed unless the overlay is on.

#include <jni.h>
#include <stdatomic.h>
#include <stdint.h>
#include <time.h>

#include "plt_hook.h"

#define HISTORY 512 // frames of history; a power of two

static atomic_uint_fast64_t frames;
static atomic_uint_fast64_t present_us;
static atomic_uint_fast64_t last_present_ns;
static _Atomic uint32_t intervals_us[HISTORY];

// Set while a present call runs on this thread, so SDL_GL_SwapWindow calling a hooked
// eglSwapBuffers inside counts once.
static __thread int presenting;

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

static void count_frame(uint64_t start, uint64_t end) {
    uint64_t previous = atomic_exchange_explicit(&last_present_ns, end, memory_order_relaxed);
    uint64_t interval = previous == 0 || end < previous ? 0 : (end - previous) / 1000;
    if (interval > UINT32_MAX) interval = UINT32_MAX;
    uint64_t index = atomic_load_explicit(&frames, memory_order_relaxed);
    atomic_store_explicit(&intervals_us[index & (HISTORY - 1)], (uint32_t)interval, memory_order_relaxed);
    atomic_fetch_add_explicit(&present_us, (end - start) / 1000, memory_order_relaxed);
    atomic_fetch_add_explicit(&frames, 1, memory_order_release);
}

// EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface)
typedef unsigned (*EglSwap)(void*, void*);
static EglSwap real_egl_swap;

static unsigned hooked_egl_swap(void* display, void* surface) {
    if (presenting) return real_egl_swap(display, surface);
    presenting = 1;
    uint64_t start = now_ns();
    unsigned result = real_egl_swap(display, surface);
    count_frame(start, now_ns());
    presenting = 0;
    return result;
}

// SDL_GL_SwapWindow and SDL_RenderPresent return void in SDL2 and bool in SDL3. The
// wrappers pass the return register through either way; SDL2 callers ignore it.
typedef uintptr_t (*SdlPresent)(void*);
static SdlPresent real_sdl_swap;
static SdlPresent real_sdl_render_present;

static uintptr_t present_sdl(SdlPresent real, void* target) {
    if (presenting) return real(target);
    presenting = 1;
    uint64_t start = now_ns();
    uintptr_t result = real(target);
    count_frame(start, now_ns());
    presenting = 0;
    return result;
}

static uintptr_t hooked_sdl_swap(void* window) { return present_sdl(real_sdl_swap, window); }

static uintptr_t hooked_sdl_render_present(void* renderer) { return present_sdl(real_sdl_render_present, renderer); }

// VkResult vkQueuePresentKHR(VkQueue, const VkPresentInfoKHR*)
typedef int32_t (*VkPresent)(void*, const void*);
static VkPresent real_vk_present;

static int32_t hooked_vk_present(void* queue, const void* info) {
    if (presenting) return real_vk_present(queue, info);
    presenting = 1;
    uint64_t start = now_ns();
    int32_t result = real_vk_present(queue, info);
    count_frame(start, now_ns());
    presenting = 0;
    return result;
}

// Hooks the libraries loaded so far (the program and the ones it brought); returns how
// many present calls were redirected. Safe to call again after more libraries load.
JNIEXPORT jint JNICALL Java_io_nativeforge_feature_runner_FrameCounter_install(JNIEnv* env, jclass clazz) {
    (void)env;
    (void)clazz;
    struct nf_plt_hook hooks[] = {
        {"eglSwapBuffers", (void*)hooked_egl_swap, (void**)&real_egl_swap},
        {"SDL_GL_SwapWindow", (void*)hooked_sdl_swap, (void**)&real_sdl_swap},
        {"SDL_RenderPresent", (void*)hooked_sdl_render_present, (void**)&real_sdl_render_present},
        {"vkQueuePresentKHR", (void*)hooked_vk_present, (void**)&real_vk_present},
    };
    return nf_plt_hook_programs(hooks, sizeof(hooks) / sizeof(hooks[0]));
}

// Fills totals[0] with the frame count and totals[1] with the microseconds spent presenting,
// and intervals with the time between the newest frames, oldest first. Returns how many
// intervals it wrote.
JNIEXPORT jint JNICALL Java_io_nativeforge_feature_runner_FrameCounter_read(
        JNIEnv* env, jclass clazz, jlongArray totals, jintArray intervals) {
    (void)clazz;
    uint64_t count = atomic_load_explicit(&frames, memory_order_acquire);
    jlong values[2] = {(jlong)count, (jlong)atomic_load_explicit(&present_us, memory_order_relaxed)};
    (*env)->SetLongArrayRegion(env, totals, 0, 2, values);

    jsize capacity = (*env)->GetArrayLength(env, intervals);
    uint64_t available = count < HISTORY ? count : HISTORY;
    jsize n = (jsize)(available < (uint64_t)capacity ? available : (uint64_t)capacity);
    jint copy[HISTORY];
    for (jsize i = 0; i < n; i++) {
        uint64_t frame = count - (uint64_t)n + (uint64_t)i;
        copy[i] = (jint)atomic_load_explicit(&intervals_us[frame & (HISTORY - 1)], memory_order_relaxed);
    }
    (*env)->SetIntArrayRegion(env, intervals, 0, n, copy);
    return n;
}
