#pragma once

#include <GLES3/gl3.h>

namespace claquete::gl {

// Lets OpenGL read a buffer of the phone's video hardware where it is, as an external texture. Only for Android; empty
// elsewhere and when the phone refuses.
class HardwareTexture {
public:
    explicit HardwareTexture(void* hardwareBuffer);
    ~HardwareTexture();
    HardwareTexture(const HardwareTexture&) = delete;
    HardwareTexture& operator=(const HardwareTexture&) = delete;

    static constexpr GLenum kKind = 0x8D65;  // GL_TEXTURE_EXTERNAL_OES
    GLuint id() const { return id_; }

private:
    GLuint id_ = 0;
    [[maybe_unused]] void* image_ = nullptr;
};

}  // namespace claquete::gl
