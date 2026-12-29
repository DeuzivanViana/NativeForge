#include "platform/egl_context.h"

#include <EGL/eglext.h>
#include <GLES3/gl3.h>

#include <algorithm>

#include "gl/compositor.h"
#include "platform/text_artist.h"

namespace freecut::platform {
namespace {

EGLDisplay openDisplay() {
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display != EGL_NO_DISPLAY && eglInitialize(display, nullptr, nullptr) == EGL_TRUE) return display;
#ifndef __ANDROID__
    // A computer without a screen, such as a build server.
    display = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (display != EGL_NO_DISPLAY && eglInitialize(display, nullptr, nullptr) == EGL_TRUE) return display;
#endif
    return EGL_NO_DISPLAY;
}

// A compositor with the text painter it needs.
class Painter final : public render::FramePainter {
public:
    void paint(const render::FramePlan& plan, media::FrameProvider& frames, int width, int height) override { compositor_.paint(plan, frames, width, height); }
    unsigned texture() const override { return compositor_.texture(); }
    void copyTo(unsigned framebuffer, int width, int height) override { compositor_.copyTo(framebuffer, width, height); }
    const std::vector<render::Outline>& outlines() const override { return compositor_.outlines(); }

private:
    TextArtist text_;
    gl::Compositor compositor_{text_};
};

class Offscreen final : public engine::OffscreenPainter {
public:
    explicit Offscreen(std::unique_ptr<EglContext> context) : context_(std::move(context)) {}

    Pixels paint(const render::FramePlan& plan, media::FrameProvider& frames, int width, int height) override {
        painter_.paint(plan, frames, width, height);
        const gl::Target target(width, height);
        painter_.copyTo(target.framebuffer(), width, height);
        glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer());
        Pixels pixels = Pixels::blank(width, height);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.rgba.data());
        // OpenGL gives the lowest row first.
        for (int y = 0; y < height / 2; y++) std::swap_ranges(pixels.at(0, y), pixels.at(0, y) + width * 4, pixels.at(0, height - 1 - y));
        return pixels;
    }

private:
    std::unique_ptr<EglContext> context_;  // destroyed last
    Painter painter_;
};

}  // namespace

std::unique_ptr<EglContext> EglContext::create(EGLNativeWindowType window) {
    std::unique_ptr<EglContext> made(new EglContext);
    made->display_ = openDisplay();
    if (made->display_ == EGL_NO_DISPLAY) return nullptr;
    eglBindAPI(EGL_OPENGL_ES_API);
    constexpr EGLint kRecordable = 0x3142;  // EGL_RECORDABLE_ANDROID
    const bool toWindow = window != EGLNativeWindowType{};
    const EGLint wanted[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, toWindow ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                             EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, toWindow ? 0 : 8, toWindow ? kRecordable : EGL_NONE, EGL_TRUE, EGL_NONE};
    EGLConfig config = nullptr;
    EGLint found = 0;
    if (eglChooseConfig(made->display_, wanted, &config, 1, &found) != EGL_TRUE || found == 0) return nullptr;
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    made->context_ = eglCreateContext(made->display_, config, EGL_NO_CONTEXT, version);
    if (made->context_ == EGL_NO_CONTEXT) return nullptr;
    const EGLint tiny[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    made->surface_ = toWindow ? eglCreateWindowSurface(made->display_, config, window, nullptr) : eglCreatePbufferSurface(made->display_, config, tiny);
    if (made->surface_ == EGL_NO_SURFACE || eglMakeCurrent(made->display_, made->surface_, made->surface_, made->context_) != EGL_TRUE) return nullptr;
    return made;
}

EglContext::~EglContext() {
    // The display itself stays: the window uses it as well.
    if (display_ == EGL_NO_DISPLAY) return;
    if (context_ != EGL_NO_CONTEXT && eglGetCurrentContext() == context_) eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
    if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
}

bool EglContext::present(int64_t nanoseconds) const {
#ifdef __ANDROID__
    static const auto setTime = reinterpret_cast<PFNEGLPRESENTATIONTIMEANDROIDPROC>(eglGetProcAddress("eglPresentationTimeANDROID"));
    if (setTime != nullptr) setTime(display_, surface_, nanoseconds);
#else
    (void)nanoseconds;
#endif
    return eglSwapBuffers(display_, surface_) == EGL_TRUE;
}

std::unique_ptr<render::FramePainter> EglGraphics::makePainter() { return std::make_unique<Painter>(); }

std::unique_ptr<engine::OffscreenPainter> EglGraphics::makeOffscreen() {
    std::unique_ptr<EglContext> context = EglContext::create();
    if (!context) return nullptr;
    return std::make_unique<Offscreen>(std::move(context));
}

std::string EglGraphics::name() const {
    const auto* name = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    return name == nullptr ? "" : name;
}

}  // namespace freecut::platform
