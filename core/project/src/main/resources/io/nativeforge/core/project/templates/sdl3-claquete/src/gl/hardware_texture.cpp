#include "gl/hardware_texture.h"

#ifdef __ANDROID__

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

namespace claquete::gl {
namespace {

template <typename Function>
Function find(const char* name) {
    return reinterpret_cast<Function>(eglGetProcAddress(name));
}

}  // namespace

HardwareTexture::HardwareTexture(void* hardwareBuffer) {
    static const auto toClientBuffer = find<PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC>("eglGetNativeClientBufferANDROID");
    static const auto createImage = find<PFNEGLCREATEIMAGEKHRPROC>("eglCreateImageKHR");
    static const auto useImage = find<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>("glEGLImageTargetTexture2DOES");
    if (hardwareBuffer == nullptr || toClientBuffer == nullptr || createImage == nullptr || useImage == nullptr) return;
    const EGLClientBuffer buffer = toClientBuffer(static_cast<const AHardwareBuffer*>(hardwareBuffer));
    const EGLint attributes[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
    image_ = createImage(eglGetCurrentDisplay(), EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, buffer, attributes);
    if (image_ == EGL_NO_IMAGE_KHR) return;
    glGenTextures(1, &id_);
    glBindTexture(kKind, id_);
    useImage(kKind, image_);
    glTexParameteri(kKind, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(kKind, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(kKind, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(kKind, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

HardwareTexture::~HardwareTexture() {
    static const auto destroyImage = find<PFNEGLDESTROYIMAGEKHRPROC>("eglDestroyImageKHR");
    glDeleteTextures(1, &id_);
    if (image_ != nullptr && destroyImage != nullptr) destroyImage(eglGetCurrentDisplay(), image_);
}

}  // namespace claquete::gl

#else

namespace claquete::gl {

HardwareTexture::HardwareTexture(void*) {}
HardwareTexture::~HardwareTexture() = default;

}  // namespace claquete::gl

#endif
