#pragma once

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "gl/objects.h"
#include "render/frame_painter.h"

namespace kortavo::gl {

// Draws frame plans with OpenGL ES 3. Every layer becomes a plain texture first; what is done to it then is the same
// for videos, photos, text and stickers.
class Compositor final : public render::FramePainter {
public:
    explicit Compositor(render::TextPainter& text);
    ~Compositor() override;

    void paint(const render::FramePlan& plan, media::FrameProvider& frames, int width, int height) override;
    unsigned texture() const override { return canvas_ ? canvas_->texture() : 0; }
    Pixels copy(int width, int height) override;
    void copyTo(unsigned framebuffer, int width, int height) override;
    const std::vector<render::Outline>& outlines() const override { return outlines_; }

private:
    // The texture of a frame or a text, kept while the same object is drawn again.
    struct Kept {
        std::weak_ptr<const void> of;
        TargetPool::Lent target;  // of a frame of a video
        Texture texture;          // of pixels
        bool used = true;
    };
    // A shape that stands still is not drawn again.
    struct KeptShape {
        render::ShapeSource source;
        float density = 0;
        TargetPool::Lent target;
        bool used = true;
    };
    struct Picture {
        GLuint texture = 0;
        float width = 0, height = 0;  // in canvas heights
        TargetPool::Lent target;      // when it was drawn for this one time
        float seenWidth = 0, seenHeight = 0;  // without the room around it, for the frame a finger takes hold of; 0: the same
    };

    void carryOut(const render::DrawLayer& step) { drawLayer(step.layer, *canvas_); }
    void carryOut(const render::DrawTransition& step);
    void carryOut(const render::ApplyEffect& step);

    void drawLayer(const render::Layer& layer, Target& target);
    void drawBackdrop(const render::Layer& layer, const Picture& picture, Target& target);
    void drawPicture(const render::Layer& layer, const Picture& picture, float opacity, Target& target, timeline::Blend blend);
    void drawCopy(GLuint texture, float opacity, timeline::Blend blend);
    // A picture with a whole stack of effects. `middle` and `extent`: where it is, and half its size, from 0 to 1.
    struct Place {
        float x = 0.5f, y = 0.5f, width = 0.5f, height = 0.5f;
    };
    TargetPool::Lent withEffects(const std::vector<render::EffectNow>& effects, TargetPool::Lent picture, const Place& place);

    std::optional<Picture> pictureOf(const render::Layer& layer);
    std::optional<Picture> mediaPicture(const render::Layer& layer, const render::MediaSource& source);
    std::optional<Picture> textPicture(const render::Layer& layer, const render::TextSource& source);
    Kept& keep(const std::shared_ptr<const Pixels>& pixels);
    // The same text with its words and letters where they are in this moment.
    Picture movedPieces(const render::Layer& layer, const render::TextSource& source);
    std::optional<Picture> shapePicture(const render::Layer& layer, const render::ShapeSource& source);
    TargetPool::Lent drawShape(const render::ShapeSource& source, float density);
    std::optional<Picture> patternPicture(const render::Layer& layer, const render::PatternSource& source);
    bool import(const media::Frame& frame, Kept& kept);

    void setLook(const Program& program, const timeline::Adjustments& adjust, const timeline::Styled& filter) const;
    void setTools(const Program& program, float seconds, const Target& target) const;
    // The program of an entry of the catalog, compiled when it is first used.
    template <typename Entry>
    const Program& programOf(const char* kind, const Entry& entry, std::string (*source)(const Entry&));

    float aspect() const { return static_cast<float>(width_) / static_cast<float>(height_); }

    render::TextPainter& text_;
    GLuint vertices_ = 0;
    Program layer_, copy_, blur_, import_, importExternal_, piece_, shape_;
    std::map<std::string, std::unique_ptr<Program>, std::less<>> programs_;
    TargetPool pool_;
    std::map<const void*, Kept> kept_;
    std::map<timeline::ClipId, KeptShape> keptShapes_;
    std::deque<std::vector<media::FramePtr>> reading_;  // frames the GPU may still read
    TargetPool::Lent canvas_;
    media::FrameProvider* frames_ = nullptr;
    Color background_;
    int width_ = 0, height_ = 0;
    std::vector<render::Outline> outlines_;
};

}  // namespace kortavo::gl
