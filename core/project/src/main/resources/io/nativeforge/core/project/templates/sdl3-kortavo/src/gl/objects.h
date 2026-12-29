// Owners of OpenGL objects, which free them on their own.
#pragma once

#include <GLES3/gl3.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "base/pixels.h"

namespace kortavo::gl {

class Program {
public:
    // Every program draws one rectangle: vertices come from gl_VertexID. A mistake in the source goes to the log, and
    // the program then draws nothing.
    Program(std::string_view vertex, const std::string& fragment);
    ~Program() { glDeleteProgram(id_); }
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    bool valid() const { return valid_; }
    // Makes it the current one; set() goes to the current one.
    const Program& use() const;
    const Program& set(const char* name, float value) const;
    const Program& set(const char* name, float x, float y) const;
    const Program& set(const char* name, float x, float y, float z) const;
    const Program& set(const char* name, float x, float y, float z, float w) const;
    const Program& setInt(const char* name, int value) const;
    // A texture in one of the slots.
    const Program& setTexture(const char* name, int slot, GLuint texture, GLenum kind = GL_TEXTURE_2D) const;
    void draw() const;

private:
    GLint at(const char* name) const;

    GLuint id_ = 0;
    bool valid_ = false;
    mutable std::unordered_map<std::string, GLint> places_;
};

class Texture {
public:
    Texture() = default;
    Texture(int width, int height);  // empty, to draw into
    explicit Texture(const Pixels& pixels);  // smooth when drawn small; colors are multiplied by their alpha
    // Numbers for texelFetch(), four in each texel, kNumbersWide texels in a row.
    explicit Texture(const std::vector<float>& numbers);
    static constexpr int kNumbersWide = 512;
    ~Texture() { glDeleteTextures(1, &id_); }
    Texture(Texture&& other) noexcept { *this = std::move(other); }
    Texture& operator=(Texture&& other) noexcept {
        std::swap(id_, other.id_);
        std::swap(width, other.width);
        std::swap(height, other.height);
        return *this;
    }

    GLuint id() const { return id_; }
    int width = 0, height = 0;

private:
    GLuint id_ = 0;
};

// A texture to draw into.
class Target {
public:
    Target(int width, int height);
    ~Target() { glDeleteFramebuffers(1, &framebuffer_); }
    Target(const Target&) = delete;
    Target& operator=(const Target&) = delete;

    // What is drawn next goes here.
    void bind() const;
    void clear(float r, float g, float b, float a) const;
    GLuint texture() const { return texture_.id(); }
    GLuint framebuffer() const { return framebuffer_; }
    int width() const { return texture_.width; }
    int height() const { return texture_.height; }

private:
    Texture texture_;
    GLuint framebuffer_ = 0;
};

// Targets are used for a moment and needed again with the next frame, so they come back here instead of being freed.
class TargetPool {
public:
    struct Return {
        TargetPool* pool = nullptr;
        void operator()(Target* target) const { pool->free_.emplace_back(target); }
    };
    using Lent = std::unique_ptr<Target, Return>;

    Lent take(int width, int height);
    void clear() { free_.clear(); }

private:
    std::vector<std::unique_ptr<Target>> free_;
};

}  // namespace kortavo::gl
