#pragma once

#include <EGL/egl.h>

#include <memory>

#include "engine/devices.h"

namespace kortavo::platform {

// An OpenGL ES 3 context besides the one of the window, current on the thread that makes it until it is destroyed there.
class EglContext {
public:
    // Draws into `window`, such as the input of a video encoder; without one, only into framebuffers.
    static std::unique_ptr<EglContext> create(EGLNativeWindowType window = {});
    ~EglContext();
    EglContext(const EglContext&) = delete;
    EglContext& operator=(const EglContext&) = delete;

    // Hands the finished picture over, with its time in nanoseconds.
    bool present(int64_t nanoseconds) const;

private:
    EglContext() = default;

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLSurface surface_ = EGL_NO_SURFACE;
    EGLContext context_ = EGL_NO_CONTEXT;
};

class EglGraphics final : public engine::Graphics {
public:
    std::unique_ptr<render::FramePainter> makePainter() override;
    std::unique_ptr<engine::OffscreenPainter> makeOffscreen() override;
    std::string name() const override;
};

}  // namespace kortavo::platform
