#include "platform/gl_canvas.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#include "platform/icon_art.h"

namespace claquete::platform {
namespace {

constexpr uint64_t kKeepFrames = 240;  // about four seconds
constexpr float kSizes[] = {11.5f, 14, 19};  // of ui::Font, in units

constexpr char kVertex[] = R"(#version 300 es
layout(location = 0) in vec2 place;
layout(location = 1) in vec4 localIn;
layout(location = 2) in vec2 shapeIn;
layout(location = 3) in vec3 textureIn;
layout(location = 4) in vec4 colorIn;
uniform vec2 screen;
out vec4 local;
out vec2 form;
out vec3 picture;
out vec4 color;
void main() {
    local = localIn;
    form = shapeIn;
    picture = textureIn;
    color = vec4(colorIn.rgb * colorIn.a, colorIn.a);
    gl_Position = vec4(place / screen * vec2(2.0, -2.0) + vec2(-1.0, 1.0), 0.0, 1.0);
})";

// A rectangle with round corners by the distance to its edge: smooth at any size, filled or as a line.
constexpr char kFragment[] = R"(#version 300 es
precision highp float;
uniform sampler2D image;
in vec4 local;
in vec2 form;
in vec3 picture;
in vec4 color;
out vec4 result;
void main() {
    vec2 d = abs(local.xy) - local.zw + form.x;
    float edge = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - form.x;
    float cover = clamp(0.5 - edge, 0.0, 1.0);
    if (form.y > 0.0) cover *= clamp(0.5 + edge + form.y, 0.0, 1.0);
    vec4 paint = color;
    if (picture.z > 0.5) paint *= texture(image, picture.xy);
    result = paint * cover;
})";

Pixels pixelsOf(const SDL_Surface& surface) {
    Pixels pixels = Pixels::blank(surface.w, surface.h);
    for (int y = 0; y < surface.h; y++) std::memcpy(pixels.at(0, y), static_cast<const uint8_t*>(surface.pixels) + y * surface.pitch, static_cast<size_t>(surface.w) * 4);
    return pixels;
}

const void* offset(size_t bytes) { return reinterpret_cast<const void*>(bytes); }

}  // namespace

GlCanvas::GlCanvas(float unit) : program_(kVertex, kFragment) {
    for (size_t i = 0; i < std::size(faces_); i++) {
        faces_[i].pixels = std::max(8, static_cast<int>(std::lround(kSizes[i] * unit)));
        faces_[i].bold = static_cast<ui::Font>(i) == ui::Font::Title;
        heights_[i] = static_cast<float>(fonts_.height(faces_[i]));
    }
    glGenVertexArrays(1, &layout_);
    glGenBuffers(1, &buffer_);
    glBindVertexArray(layout_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    constexpr GLsizei kStride = sizeof(Vertex);
    const auto floats = [](GLuint place, GLint count, size_t at) {
        glEnableVertexAttribArray(place);
        glVertexAttribPointer(place, count, GL_FLOAT, GL_FALSE, kStride, offset(at));
    };
    floats(0, 2, offsetof(Vertex, x));
    floats(1, 4, offsetof(Vertex, localX));
    floats(2, 2, offsetof(Vertex, radius));
    floats(3, 3, offsetof(Vertex, u));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, kStride, offset(offsetof(Vertex, color)));
    glBindVertexArray(0);
}

GlCanvas::~GlCanvas() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &layout_);
}

// ---------------------------------------------------------------- frames

void GlCanvas::beginFrame(int width, int height) {
    width_ = width;
    height_ = height;
    frame_++;
    vertices_.clear();
    parts_.clear();
    clip_.reset();
}

void GlCanvas::endFrame() {
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    program_.use().set("screen", static_cast<float>(width_), static_cast<float>(height_));
    glBindVertexArray(layout_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices_.size() * sizeof(Vertex)), vertices_.data(), GL_STREAM_DRAW);
    for (const Part& part : parts_) {
        if (part.clip) {
            const float left = std::round(part.clip->x), bottom = std::round(part.clip->bottom());
            glEnable(GL_SCISSOR_TEST);
            glScissor(static_cast<GLint>(left), height_ - static_cast<GLint>(bottom), static_cast<GLsizei>(std::max(std::round(part.clip->right()) - left, 0.0f)),
                      static_cast<GLsizei>(std::max(bottom - std::round(part.clip->y), 0.0f)));
        } else {
            glDisable(GL_SCISSOR_TEST);
        }
        program_.setTexture("image", 0, part.texture);
        glDrawArrays(GL_TRIANGLES, static_cast<GLint>(part.first), static_cast<GLsizei>(part.count));
    }
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glBindVertexArray(0);
    forgetOld(texts_);
    forgetOld(icons_);
    forgetOld(pictures_);
}

template <typename Key>
void GlCanvas::forgetOld(std::map<Key, Kept>& kept) {
    std::erase_if(kept, [this](const auto& entry) { return frame_ - entry.second.lastUse > kKeepFrames; });
}

void GlCanvas::add(ui::Point middle, float halfX, float halfY, ui::Point along, const Look& look) {
    if (halfX <= 0 || halfY <= 0 || look.color.a == 0) return;
    const bool sameClip = !parts_.empty() && parts_.back().clip.has_value() == clip_.has_value() &&
                          (!clip_ || (clip_->x == parts_.back().clip->x && clip_->y == parts_.back().clip->y && clip_->w == parts_.back().clip->w && clip_->h == parts_.back().clip->h));
    if (!sameClip || (look.texture != 0 && parts_.back().texture != 0 && parts_.back().texture != look.texture)) parts_.push_back({look.texture, clip_, vertices_.size(), 0});
    if (parts_.back().texture == 0) parts_.back().texture = look.texture;
    parts_.back().count += 6;

    // Half a pixel more on each side, for the smooth edge.
    const float spareX = halfX + 0.5f, spareY = halfY + 0.5f;
    const float radius = std::min(look.radius, std::min(halfX, halfY));
    const auto corner = [&](float sx, float sy) {
        Vertex v{};
        v.localX = sx * spareX;
        v.localY = sy * spareY;
        v.x = middle.x + v.localX * along.x - v.localY * along.y;
        v.y = middle.y + v.localX * along.y + v.localY * along.x;
        v.halfX = halfX;
        v.halfY = halfY;
        v.radius = radius;
        v.thickness = look.thickness;
        const float partX = (v.localX / halfX + 1) / 2, partY = (v.localY / halfY + 1) / 2;
        v.u = look.left + (look.right - look.left) * partX;
        v.v = look.top + (look.bottom - look.top) * partY;
        v.textured = look.texture != 0 ? 1.0f : 0.0f;
        v.color[0] = look.color.r;
        v.color[1] = look.color.g;
        v.color[2] = look.color.b;
        v.color[3] = look.color.a;
        return v;
    };
    const Vertex a = corner(-1, -1), b = corner(1, -1), c = corner(-1, 1), d = corner(1, 1);
    vertices_.insert(vertices_.end(), {a, b, c, c, b, d});
}

// ---------------------------------------------------------------- shapes

void GlCanvas::fill(const ui::Rect& rect, Color color, float radius) {
    // Straight edges lie on whole pixels, so that neighbours meet.
    const float x = std::round(rect.x), y = std::round(rect.y);
    const ui::Rect whole = radius > 0 ? rect : ui::Rect{x, y, std::max(std::round(rect.right()) - x, 1.0f), std::max(std::round(rect.bottom()) - y, 1.0f)};
    add(whole, {.radius = radius, .thickness = 0, .color = color});
}

void GlCanvas::outline(const ui::Rect& rect, Color color, float radius, float thickness) { add(rect, {.radius = radius, .thickness = std::max(thickness, 1.0f), .color = color}); }

void GlCanvas::line(ui::Point from, ui::Point to, Color color, float thickness) {
    const float dx = to.x - from.x, dy = to.y - from.y, length = std::hypot(dx, dy);
    const ui::Point along = length > 0 ? ui::Point{dx / length, dy / length} : ui::Point{1, 0};
    add({(from.x + to.x) / 2, (from.y + to.y) / 2}, (length + thickness) / 2, thickness / 2, along, {.radius = thickness / 2, .thickness = 0, .color = color});
}

// ---------------------------------------------------------------- pictures

void GlCanvas::icon(ui::Icon icon, const ui::Rect& rect, Color color) {
    const int side = std::max(1, static_cast<int>(std::lround(rect.w)));
    const auto [slot, isNew] = icons_.try_emplace({icon, side});
    if (isNew) {
        const std::string svg = svgOf(icon);
        const StreamHandle source(SDL_IOFromConstMem(svg.data(), svg.size()));
        SurfaceHandle surface(source ? IMG_LoadSizedSVG_IO(source.get(), side, side) : nullptr);
        if (surface) surface.reset(SDL_ConvertSurface(surface.get(), SDL_PIXELFORMAT_RGBA32));
        if (surface) slot->second.texture = gl::Texture(pixelsOf(*surface));
    }
    slot->second.lastUse = frame_;
    if (slot->second.texture.id() == 0) return;
    const auto size = static_cast<float>(side);
    add({std::round(rect.x), std::round(rect.y), size, size}, {.color = color, .texture = slot->second.texture.id()});
}

void GlCanvas::picture(const std::shared_ptr<const Pixels>& pixels, const ui::Rect& rect, float radius) {
    if (!pixels || pixels->empty() || rect.w <= 0 || rect.h <= 0) return;
    Kept& kept = pictures_[pixels.get()];
    if (kept.of.lock() != pixels) {
        kept.texture = gl::Texture(*pixels);
        kept.of = pixels;
    }
    kept.lastUse = frame_;
    // The part from the middle that has the shape of the place.
    const float have = static_cast<float>(pixels->width) / static_cast<float>(pixels->height), want = rect.w / rect.h;
    const float marginX = have > want ? (1 - want / have) / 2 : 0, marginY = have < want ? (1 - have / want) / 2 : 0;
    add(rect, {.radius = radius, .texture = kept.texture.id(), .left = marginX, .top = marginY, .right = 1 - marginX, .bottom = 1 - marginY});
}

void GlCanvas::movie(unsigned texture, const ui::Rect& rect) {
    if (texture != 0) add(rect, {.texture = texture});
}

// ---------------------------------------------------------------- text

void GlCanvas::text(ui::Font font, std::string_view text, ui::Point topLeft, Color color) {
    if (text.empty()) return;
    const auto [slot, isNew] = texts_.try_emplace({font, std::string(text)});
    Kept& kept = slot->second;
    if (isNew) {
        if (const SurfaceHandle surface = fonts_.render(faceOf(font), text, {255, 255, 255, 255})) kept.texture = gl::Texture(pixelsOf(*surface));
    }
    kept.lastUse = frame_;
    if (kept.texture.id() == 0) return;
    const ui::Rect place{std::round(topLeft.x), std::round(topLeft.y), static_cast<float>(kept.texture.width), static_cast<float>(kept.texture.height)};
    add(place, {.color = color, .texture = kept.texture.id()});
}

float GlCanvas::textWidth(ui::Font font, std::string_view text) { return static_cast<float>(fonts_.width(faceOf(font), text)); }
float GlCanvas::textHeight(ui::Font font) const { return heights_[static_cast<size_t>(font)]; }
size_t GlCanvas::fitLength(ui::Font font, std::string_view text, float width) { return fonts_.fit(faceOf(font), text, static_cast<int>(width)); }

}  // namespace claquete::platform
