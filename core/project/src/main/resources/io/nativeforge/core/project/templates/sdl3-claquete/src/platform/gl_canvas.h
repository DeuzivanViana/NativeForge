#pragma once

#include <GLES3/gl3.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "gl/objects.h"
#include "platform/font_book.h"
#include "ui/canvas.h"

namespace claquete::platform {

// Draws the screens with OpenGL ES 3. Everything is noted first and drawn at the end of the frame in as few calls as
// possible, so the movie can be painted in between.
class GlCanvas final : public ui::Canvas {
public:
    explicit GlCanvas(float unit);
    ~GlCanvas() override;

    void beginFrame(int width, int height);
    void endFrame();

    void fill(const ui::Rect& rect, Color color, float radius) override;
    void outline(const ui::Rect& rect, Color color, float radius, float thickness) override;
    void line(ui::Point from, ui::Point to, Color color, float thickness) override;
    void icon(ui::Icon icon, const ui::Rect& rect, Color color) override;
    void text(ui::Font font, std::string_view text, ui::Point topLeft, Color color) override;
    float textWidth(ui::Font font, std::string_view text) override;
    float textHeight(ui::Font font) const override;
    size_t fitLength(ui::Font font, std::string_view text, float width) override;
    void picture(const std::shared_ptr<const Pixels>& pixels, const ui::Rect& rect, float radius) override;
    void movie(unsigned texture, const ui::Rect& rect) override;
    void setClip(const std::optional<ui::Rect>& clip) override { clip_ = clip; }

private:
    struct Vertex {
        float x, y;            // in pixels
        float localX, localY;  // from the middle of the shape
        float halfX, halfY, radius, thickness;
        float u, v, textured;
        uint8_t color[4];
    };
    struct Part {
        GLuint texture;  // 0: any
        std::optional<ui::Rect> clip;
        size_t first, count;
    };
    // A texture made from something else, dropped when it has not been drawn for a while.
    struct Kept {
        gl::Texture texture;
        uint64_t lastUse = 0;
        std::weak_ptr<const Pixels> of;  // of pictures
    };
    struct Look {
        float radius = 0, thickness = 0;
        Color color{255, 255, 255};
        GLuint texture = 0;
        float left = 0, top = 0, right = 1, bottom = 1;  // of the texture
    };

    void add(ui::Point middle, float halfX, float halfY, ui::Point along, const Look& look);
    void add(const ui::Rect& rect, const Look& look) { add(rect.center(), rect.w / 2, rect.h / 2, {1, 0}, look); }
    const FontBook::Face& faceOf(ui::Font font) const { return faces_[static_cast<size_t>(font)]; }
    template <typename Key>
    void forgetOld(std::map<Key, Kept>& kept);

    gl::Program program_;
    GLuint buffer_ = 0, layout_ = 0;
    FontBook fonts_;
    FontBook::Face faces_[3];
    float heights_[3] = {};
    std::vector<Vertex> vertices_;
    std::vector<Part> parts_;
    std::optional<ui::Rect> clip_;
    std::map<std::pair<ui::Font, std::string>, Kept> texts_;
    std::map<std::pair<ui::Icon, int>, Kept> icons_;
    std::map<const Pixels*, Kept> pictures_;
    uint64_t frame_ = 0;
    int width_ = 0, height_ = 0;
};

}  // namespace claquete::platform
