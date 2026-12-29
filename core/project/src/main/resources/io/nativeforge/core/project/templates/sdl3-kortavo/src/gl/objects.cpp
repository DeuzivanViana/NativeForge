#include "gl/objects.h"

#include <algorithm>
#include <cstdio>

#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace kortavo::gl {
namespace {

constexpr size_t kMostFree = 8;

void logError(const char* text) {
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_ERROR, "kortavo", "%s", text);
#else
    std::fprintf(stderr, "%s\n", text);
#endif
}

GLuint compile(GLenum kind, std::string_view source) {
    const GLuint shader = glCreateShader(kind);
    const char* text = source.data();
    const auto length = static_cast<GLint>(source.size());
    glShaderSource(shader, 1, &text, &length);
    glCompileShader(shader);
    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
        char message[2048] = "";
        glGetShaderInfoLog(shader, sizeof message, nullptr, message);
        logError(message);
    }
    return shader;
}

}  // namespace

Program::Program(std::string_view vertex, const std::string& fragment) : id_(glCreateProgram()) {
    const GLuint shaders[] = {compile(GL_VERTEX_SHADER, vertex), compile(GL_FRAGMENT_SHADER, fragment)};
    for (const GLuint shader : shaders) glAttachShader(id_, shader);
    glLinkProgram(id_);
    for (const GLuint shader : shaders) glDeleteShader(shader);
    GLint linked = GL_FALSE;
    glGetProgramiv(id_, GL_LINK_STATUS, &linked);
    valid_ = linked == GL_TRUE;
}

GLint Program::at(const char* name) const {
    const auto [place, isNew] = places_.try_emplace(name, -1);
    if (isNew) place->second = glGetUniformLocation(id_, name);
    return place->second;
}

const Program& Program::use() const {
    glUseProgram(valid_ ? id_ : 0);
    return *this;
}

const Program& Program::set(const char* name, float value) const { return glUniform1f(at(name), value), *this; }
const Program& Program::set(const char* name, float x, float y) const { return glUniform2f(at(name), x, y), *this; }
const Program& Program::set(const char* name, float x, float y, float z) const { return glUniform3f(at(name), x, y, z), *this; }
const Program& Program::set(const char* name, float x, float y, float z, float w) const { return glUniform4f(at(name), x, y, z, w), *this; }
const Program& Program::setInt(const char* name, int value) const { return glUniform1i(at(name), value), *this; }

const Program& Program::setTexture(const char* name, int slot, GLuint texture, GLenum kind) const {
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(slot));
    glBindTexture(kind, texture);
    return setInt(name, slot);
}

void Program::draw() const {
    if (valid_) glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

Texture::Texture(int w, int h) : width(w), height(h) {
    glGenTextures(1, &id_);
    glBindTexture(GL_TEXTURE_2D, id_);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

Texture::Texture(const Pixels& pixels) : width(pixels.width), height(pixels.height) {
    std::vector<uint8_t> premultiplied = pixels.rgba;
    for (size_t i = 0; i < premultiplied.size(); i += 4) {
        const unsigned alpha = premultiplied[i + 3];
        if (alpha == 255) continue;
        for (size_t c = 0; c < 3; c++) premultiplied[i + c] = static_cast<uint8_t>((premultiplied[i + c] * alpha + 127) / 255);
    }
    glGenTextures(1, &id_);
    glBindTexture(GL_TEXTURE_2D, id_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, premultiplied.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

Texture::Texture(const std::vector<float>& numbers) : width(kNumbersWide) {
    const size_t row = static_cast<size_t>(kNumbersWide) * 4;
    height = static_cast<int>(std::max<size_t>((numbers.size() + row - 1) / row, 1));
    std::vector<float> whole = numbers;
    whole.resize(row * static_cast<size_t>(height));
    glGenTextures(1, &id_);
    glBindTexture(GL_TEXTURE_2D, id_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, width, height, 0, GL_RGBA, GL_FLOAT, whole.data());
    // Nothing between two numbers means anything.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
}

Target::Target(int width, int height) : texture_(width, height) {
    glGenFramebuffers(1, &framebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_.id(), 0);
}

void Target::bind() const {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glViewport(0, 0, width(), height());
}

void Target::clear(float r, float g, float b, float a) const {
    bind();
    glClearColor(r, g, b, a);
    glClear(GL_COLOR_BUFFER_BIT);
}

TargetPool::Lent TargetPool::take(int width, int height) {
    const auto fits = [&](const auto& target) { return target->width() == width && target->height() == height; };
    const auto found = std::find_if(free_.begin(), free_.end(), fits);
    if (found == free_.end()) {
        // Sizes of a canvas that is no longer used pile up otherwise.
        if (free_.size() >= kMostFree) free_.erase(free_.begin());
        return Lent(new Target(width, height), Return{this});
    }
    Lent target(found->release(), Return{this});
    free_.erase(found);
    return target;
}

}  // namespace kortavo::gl
