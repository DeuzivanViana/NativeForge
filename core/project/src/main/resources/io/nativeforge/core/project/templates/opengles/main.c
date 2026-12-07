#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <math.h>
#include <time.h>

typedef struct {
    EGLDisplay display;
    EGLSurface surface;
    EGLContext context;
} Renderer;

static int renderer_init(Renderer* r, ANativeWindow* window) {
    const EGLint attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8,
                                 EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    const EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLConfig config;
    EGLint count;

    r->display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(r->display, NULL, NULL);
    eglChooseConfig(r->display, attributes, &config, 1, &count);
    r->surface = eglCreateWindowSurface(r->display, config, window, NULL);
    r->context = eglCreateContext(r->display, config, EGL_NO_CONTEXT, context_attributes);
    return eglMakeCurrent(r->display, r->surface, r->surface, r->context) == EGL_TRUE;
}

static void renderer_destroy(Renderer* r) {
    if (r->display == EGL_NO_DISPLAY) return;
    eglMakeCurrent(r->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(r->display, r->context);
    eglDestroySurface(r->display, r->surface);
    eglTerminate(r->display);
    r->display = EGL_NO_DISPLAY;
}

static void handle_command(struct android_app* app, int32_t command) {
    Renderer* renderer = (Renderer*)app->userData;
    if (command == APP_CMD_INIT_WINDOW && app->window != NULL) renderer_init(renderer, app->window);
    if (command == APP_CMD_TERM_WINDOW) renderer_destroy(renderer);
}

void android_main(struct android_app* app) {
    Renderer renderer = {EGL_NO_DISPLAY, EGL_NO_SURFACE, EGL_NO_CONTEXT};
    app->userData = &renderer;
    app->onAppCmd = handle_command;

    while (!app->destroyRequested) {
        int events;
        struct android_poll_source* source;
        while (ALooper_pollOnce(0, NULL, &events, (void**)&source) >= 0) {
            if (source != NULL) source->process(app, source);
        }
        if (renderer.display == EGL_NO_DISPLAY) continue;

        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        const float t = now.tv_sec + now.tv_nsec / 1e9f;
        glClearColor(0.5f + 0.5f * sinf(t), 0.3f, 0.5f + 0.5f * cosf(t), 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        eglSwapBuffers(renderer.display, renderer.surface);
    }
    renderer_destroy(&renderer);
}
