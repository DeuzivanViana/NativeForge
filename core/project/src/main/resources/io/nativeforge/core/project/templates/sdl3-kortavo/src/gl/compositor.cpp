#include "gl/compositor.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "gl/hardware_texture.h"
#include "gl/shape_bands.h"
#include "gl/shaders.h"

namespace kortavo::gl {
namespace {

using render::Layer;
using timeline::Blend;

constexpr float kRadians = std::numbers::pi_v<float> / 180;
constexpr float kZoomRoom = 1.5f;    // frames are kept this much larger than the canvas, for zooming in
constexpr float kBlurReach = 0.08f;  // of the strongest blur, in canvas heights
constexpr int kBackdropShare = 8;    // the blurred backdrop is drawn this much smaller
constexpr size_t kFramesInFlight = 3;
constexpr int kLargestPicture = 2048;  // of a shape or a text whose letters move
constexpr float kPieceRoom = 1.6f;    // around a text, in its size, for letters that fly

float unit(uint8_t value) { return static_cast<float>(value) / 255.0f; }

// Colors in textures are multiplied by their alpha, so one function per blend does it.
void setBlend(Blend blend) {
    glEnable(GL_BLEND);
    glBlendEquationSeparate(blend == Blend::Lighten ? GL_MAX : blend == Blend::Darken ? GL_MIN : GL_FUNC_ADD, GL_FUNC_ADD);
    switch (blend) {
        case Blend::Add: glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
        case Blend::Screen: glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_COLOR, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
        case Blend::Multiply: glBlendFuncSeparate(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
        default: glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
    }
}

// GL_MIN knows no transparency: where a layer has nothing, it must be white to change nothing.
float groundOf(Blend blend) { return blend == Blend::Darken ? 1 : 0; }

bool isPlain(const timeline::Adjustments& adjust, const timeline::Styled& filter) { return adjust == timeline::Adjustments{} && filter.id.empty(); }

int even(float value) { return std::max(2, static_cast<int>(std::lround(value / 2)) * 2); }

}  // namespace

Compositor::Compositor(render::TextPainter& text)
    : text_(text), layer_(kQuadVertex, layerShader()), copy_(kCanvasVertex, copyShader()), blur_(kCanvasVertex, blurShader()),
      import_(kCanvasVertex, importShader(false)),
#ifdef __ANDROID__
      importExternal_(kCanvasVertex, importShader(true)),
#else
      importExternal_(kCanvasVertex, importShader(false)),
#endif
      piece_(kQuadVertex, pieceShader()), shape_(kCanvasVertex, shapeShader()) {
    glGenVertexArrays(1, &vertices_);
}

Compositor::~Compositor() { glDeleteVertexArrays(1, &vertices_); }

void Compositor::paint(const render::FramePlan& plan, media::FrameProvider& frames, int width, int height) {
    if (width != width_ || height != height_) {
        kept_.clear();
        keptShapes_.clear();
        pool_.clear();
        width_ = width;
        height_ = height;
    }
    frames_ = &frames;
    background_ = plan.background;
    outlines_.clear();
    for (auto& [key, kept] : kept_) kept.used = false;
    for (auto& [key, kept] : keptShapes_) kept.used = false;
    reading_.emplace_back();
    if (reading_.size() > kFramesInFlight) reading_.pop_front();

    glBindVertexArray(vertices_);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    canvas_ = pool_.take(width, height);
    canvas_->clear(unit(background_.r), unit(background_.g), unit(background_.b), 1);
    for (const render::Step& step : plan.steps) std::visit([this](const auto& what) { carryOut(what); }, step);

    std::erase_if(kept_, [](const auto& entry) { return !entry.second.used; });
    std::erase_if(keptShapes_, [](const auto& entry) { return !entry.second.used; });
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Compositor::copyTo(unsigned framebuffer, int width, int height) {
    if (!canvas_) return;
    glBindVertexArray(vertices_);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, width, height);
    glDisable(GL_BLEND);
    copy_.use().setTexture("picture", 0, canvas_->texture()).set("opacity", 1).set("ground", 0).set("upsideDown", 1).draw();
}

Pixels Compositor::copy(int width, int height) {
    if (!canvas_) return {};
    Target small(width, height);
    copyTo(small.framebuffer(), width, height);
    Pixels pixels = Pixels::blank(width, height);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.rgba.data());
    // OpenGL gives the lowest row first.
    for (int y = 0; y < height / 2; y++) std::swap_ranges(pixels.at(0, y), pixels.at(0, y) + width * 4, pixels.at(0, height - 1 - y));
    return pixels;
}

// ---------------------------------------------------------------- steps

void Compositor::carryOut(const render::DrawTransition& step) {
    const auto before = pool_.take(width_, height_), after = pool_.take(width_, height_);
    const std::pair<const Layer*, Target*> sides[] = {{&step.from, before.get()}, {&step.to, after.get()}};
    for (const auto& [layer, target] : sides) {
        target->clear(unit(background_.r), unit(background_.g), unit(background_.b), 1);
        drawLayer(*layer, *target);
    }
    canvas_->bind();
    glDisable(GL_BLEND);
    const Program& program = programOf("transition", *render::findTransition(step.id), transitionShader);
    setTools(program.use(), 0, *canvas_);
    program.setTexture("before", 0, before->texture()).setTexture("after", 1, after->texture()).set("progress", step.progress).draw();
}

void Compositor::carryOut(const render::ApplyEffect& step) {
    if (!isPlain(step.adjust, step.filter)) {
        Layer all;
        all.x = all.y = 0;
        all.adjust = step.adjust;
        all.filter = step.filter;
        all.seconds = step.seconds;
        const auto copy = pool_.take(width_, height_);
        copy->clear(0, 0, 0, 0);
        drawCopy(canvas_->texture(), 1, Blend::Normal);
        drawPicture(all, {copy->texture(), aspect(), 1, nullptr, 0, 0}, step.opacity, *canvas_, Blend::Normal);
    }
    if (step.effects.empty()) return;
    auto before = pool_.take(width_, height_);
    before->clear(0, 0, 0, 0);
    drawCopy(canvas_->texture(), 1, Blend::Normal);
    const auto changed = withEffects(step.effects, std::move(before), {});
    // Where an effect leaves nothing, the background is seen, not what was there before.
    const auto whole = pool_.take(width_, height_);
    whole->clear(unit(background_.r), unit(background_.g), unit(background_.b), 1);
    drawCopy(changed->texture(), 1, Blend::Normal);
    canvas_->bind();
    drawCopy(whole->texture(), step.opacity, Blend::Normal);
}

void Compositor::drawLayer(const Layer& layer, Target& target) {
    const std::optional<Picture> picture = pictureOf(layer);
    if (!picture) return;
    const float width = picture->seenWidth > 0 ? picture->seenWidth : picture->width, height = picture->seenHeight > 0 ? picture->seenHeight : picture->height;
    outlines_.push_back({layer.clip, layer.x, layer.y, width * layer.scale, height * layer.scale, layer.rotation});
    if (layer.backdrop > 0) drawBackdrop(layer, *picture, target);
    if (layer.effects.empty()) {
        drawPicture(layer, *picture, layer.opacity, target, layer.blend);
        return;
    }
    // The effect sees the layer alone on an empty canvas, so it can reach over its edges.
    auto alone = pool_.take(width_, height_);
    alone->clear(0, 0, 0, 0);
    drawPicture(layer, *picture, layer.opacity, *alone, Blend::Normal);
    const auto changed = withEffects(layer.effects, std::move(alone), {layer.x / aspect() + 0.5f, layer.y + 0.5f, width * layer.scale / aspect() / 2, height * layer.scale / 2});
    target.bind();
    drawCopy(changed->texture(), 1, layer.blend);
}

void Compositor::drawPicture(const Layer& layer, const Picture& picture, float opacity, Target& target, Blend blend) {
    const float width = picture.width * std::fabs(layer.scale), height = picture.height * std::fabs(layer.scale);
    if (width <= 0 || height <= 0 || opacity <= 0) return;
    target.bind();
    setBlend(blend);
    const Program& p = layer_.use();
    setTools(p, layer.seconds, target);
    setLook(p, layer.adjust, layer.filter);
    p.setTexture("picture", 0, picture.texture);
    p.set("center", layer.x, layer.y).set("extent", width / 2, height / 2).set("angle", layer.rotation * kRadians).set("tilt", layer.tiltX * kRadians, layer.tiltY * kRadians).set("shape", width, height);
    p.set("crop", layer.crop.left, layer.crop.top, 1 - layer.crop.left - layer.crop.right, 1 - layer.crop.top - layer.crop.bottom);
    p.set("hold", layer.hold.x, layer.hold.y, layer.hold.turn, layer.hold.zoom).set("whole", layer.aspect);
    p.set("flip", layer.flipX ? 1 : 0, layer.flipY ? 1 : 0).set("opacity", opacity).set("shown", layer.shown >= 1 ? 2 : layer.shown);
    p.set("size", width * static_cast<float>(height_), height * static_cast<float>(height_));
    // A photo keeps its edges. A shape or a text has none, so its blur needs room around it.
    const bool melts = !std::holds_alternative<render::MediaSource>(layer.source);
    const float blur = layer.blur * kBlurReach, around = melts ? 2 * blur : 0;
    p.set("blur", blur).set("melts", melts ? 1 : 0).set("more", around / width, around / height);
    const timeline::Mask& mask = layer.mask;
    p.setInt("maskShape", static_cast<int>(mask.shape)).set("maskPlace", mask.x, mask.y, mask.size, mask.rotation * kRadians);
    p.set("maskFeather", mask.feather).set("maskInverted", mask.inverted ? 1 : 0);
    const Color key = layer.chroma.color;
    p.set("key", unit(key.r), unit(key.g), unit(key.b)).set("keyReach", layer.chroma.on ? layer.chroma.reach : 0, layer.chroma.softness);
    p.set("ground", groundOf(blend)).draw();
}

// The picture itself, much too large and blurred, behind it.
void Compositor::drawBackdrop(const Layer& layer, const Picture& picture, Target& target) {
    const int width = even(static_cast<float>(width_) / kBackdropShare), height = even(static_cast<float>(height_) / kBackdropShare);
    auto small = pool_.take(width, height), other = pool_.take(width, height);
    Layer cover;
    cover.crop = layer.crop;
    cover.hold = layer.hold;
    cover.aspect = layer.aspect;
    cover.scale = std::max(aspect() / picture.width, 1 / picture.height) * 1.1f;
    small->clear(0, 0, 0, 1);
    drawPicture(cover, picture, 1, *small, Blend::Normal);
    glDisable(GL_BLEND);
    const float reach = 0.6f + layer.backdrop * 2.4f;
    for (int pass = 0; pass < 3; pass++) {
        for (const bool across : {true, false}) {
            other->bind();
            blur_.use().setTexture("picture", 0, small->texture()).set("upsideDown", 0);
            blur_.set("reach", across ? reach / static_cast<float>(width) : 0, across ? 0 : reach / static_cast<float>(height)).draw();
            std::swap(small, other);
        }
    }
    target.bind();
    drawCopy(small->texture(), layer.opacity, Blend::Normal);
}

// All of a texture over all of what is bound.
void Compositor::drawCopy(GLuint texture, float opacity, Blend blend) {
    setBlend(blend);
    copy_.use().setTexture("picture", 0, texture).set("opacity", opacity).set("ground", groundOf(blend)).set("upsideDown", 0).draw();
}

TargetPool::Lent Compositor::withEffects(const std::vector<render::EffectNow>& effects, TargetPool::Lent picture, const Place& place) {
    for (const render::EffectNow& effect : effects) {
        const render::EffectEntry* entry = render::findEffect(effect.id);
        if (entry == nullptr) continue;
        auto changed = pool_.take(width_, height_);
        changed->clear(0, 0, 0, 0);
        glDisable(GL_BLEND);
        const Program& program = programOf("effect", *entry, effectShader);
        setTools(program.use(), effect.seconds, *changed);
        program.setTexture("picture", 0, picture->texture()).set("amount", effect.amount).set("left", effect.left);
        program.set("dial1", effect.dials[0]).set("dial2", effect.dials[1]).set("dial3", effect.dials[2]);
        program.set("ink", unit(effect.color.r), unit(effect.color.g), unit(effect.color.b));
        program.set("middle", place.x, place.y).set("extent", place.width, place.height).draw();
        picture = std::move(changed);
    }
    return picture;
}

// ---------------------------------------------------------------- pictures

std::optional<Compositor::Picture> Compositor::pictureOf(const Layer& layer) {
    return std::visit([&](const auto& source) -> std::optional<Picture> {
        using Kind = std::decay_t<decltype(source)>;
        if constexpr (std::is_same_v<Kind, render::MediaSource>) return mediaPicture(layer, source);
        else if constexpr (std::is_same_v<Kind, render::TextSource>) return textPicture(layer, source);
        else if constexpr (std::is_same_v<Kind, render::ShapeSource>) return shapePicture(layer, source);
        else return patternPicture(layer, source);
    }, layer.source);
}

std::optional<Compositor::Picture> Compositor::mediaPicture(const Layer& layer, const render::MediaSource& source) {
    const media::FramePtr frame = frames_->frame(layer.clip, source.asset, source.time);
    if (!frame) return std::nullopt;
    Kept& kept = kept_[frame.get()];
    kept.used = true;
    // The address may be that of a frame that is gone.
    if (kept.of.lock() != frame) {
        if (!import(*frame, kept)) return std::nullopt;
        kept.of = frame;
        reading_.back().push_back(frame);
    }
    return Picture{kept.target->texture(), layer.width, layer.height, nullptr, 0, 0};
}

bool Compositor::import(const media::Frame& frame, Kept& kept) {
    const float most = static_cast<float>(std::max(width_, height_)) * kZoomRoom;
    const auto width = static_cast<float>(frame.shownWidth()), height = static_cast<float>(frame.shownHeight());
    const float scale = std::min(1.0f, most / std::max(width, height));
    if (!kept.target || kept.target->width() != even(width * scale) || kept.target->height() != even(height * scale)) kept.target = pool_.take(even(width * scale), even(height * scale));
    kept.target->bind();
    glDisable(GL_BLEND);
    const auto draw = [&](const Program& program, GLuint texture, GLenum kind) {
        program.use().setTexture("picture", 0, texture, kind).setInt("quarterTurns", frame.rotation / 90);
        program.set("used", frame.usedWidth, frame.usedHeight).set("upsideDown", 0).draw();
        glBindTexture(kind, 0);
    };
    if (const Pixels* pixels = frame.pixels()) {
        const Texture texture(*pixels);
        kept.target->bind();
        draw(import_, texture.id(), GL_TEXTURE_2D);
        return true;
    }
    const HardwareTexture texture(frame.hardwareBuffer());
    if (texture.id() == 0) return false;
    draw(importExternal_, texture.id(), HardwareTexture::kKind);
    return true;
}

Compositor::Kept& Compositor::keep(const std::shared_ptr<const Pixels>& pixels) {
    Kept& kept = kept_[pixels.get()];
    kept.used = true;
    if (kept.of.lock() != pixels) {
        kept.texture = Texture(*pixels);
        kept.of = pixels;
    }
    return kept;
}

std::optional<Compositor::Picture> Compositor::textPicture(const Layer& layer, const render::TextSource& source) {
    if (!layer.words.empty() || !layer.letters.empty()) return movedPieces(layer, source);
    const std::shared_ptr<const Pixels> pixels = text_.paint(source, height_);
    if (!pixels || pixels->empty()) return std::nullopt;
    const float scale = 1 / static_cast<float>(height_ * source.detail);
    return Picture{keep(pixels).texture.id(), static_cast<float>(pixels->width) * scale, static_cast<float>(pixels->height) * scale, nullptr, 0, 0};
}

Compositor::Picture Compositor::movedPieces(const Layer& layer, const render::TextSource& source) {
    render::TextSource part = source;
    part.part = render::TextSource::Part::Letters;
    const std::shared_ptr<const Pixels> letters = text_.paint(part, height_);
    if (!letters || letters->empty()) return {};
    const auto wide = static_cast<float>(letters->width), high = static_cast<float>(letters->height);
    const float size = source.style.size * static_cast<float>(height_ * source.detail), room = size * kPieceRoom;
    auto target = pool_.take(std::min(even(wide + 2 * room), kLargestPicture), std::min(even(high + 2 * room), kLargestPicture));
    const auto width = static_cast<float>(target->width()), height = static_cast<float>(target->height());
    target->clear(0, 0, 0, 0);
    setBlend(Blend::Normal);
    // Everything in heights of the target, from its middle.
    const auto draw = [&](GLuint texture, const render::TextPiece& piece, const render::Pose& pose) {
        const float w = piece.right - piece.left, h = piece.bottom - piece.top;
        const float x = piece.x - wide / 2 + pose.x * size, y = piece.y - high / 2 + pose.y * size;
        // A piece turns around the middle of its letters, which is not that of its place in the picture.
        const float angle = pose.rotation * kRadians, dx = ((piece.left + piece.right) / 2 - piece.x) * pose.scale, dy = ((piece.top + piece.bottom) / 2 - piece.y) * pose.scale;
        const Program& p = piece_.use().setTexture("picture", 0, texture).set("aspect", width / height).set("angle", angle);
        p.set("center", (x + dx * std::cos(angle) - dy * std::sin(angle)) / height, (y + dx * std::sin(angle) + dy * std::cos(angle)) / height);
        p.set("extent", w * pose.scale / height / 2, h * pose.scale / height / 2).set("tilt", pose.tiltX * kRadians, pose.tiltY * kRadians);
        p.set("part", piece.left / wide, piece.top / high, w / wide, h / high).set("opacity", std::clamp(pose.opacity, 0.0f, 1.0f));
        p.set("blur", pose.blur * size * 0.5f / std::max(w, 1.0f), pose.blur * size * 0.5f / std::max(h, 1.0f)).draw();
    };
    if (source.style.box.a > 0) {
        part.part = render::TextSource::Part::Box;
        const std::shared_ptr<const Pixels> box = text_.paint(part, height_);
        if (box && !box->empty()) draw(keep(box).texture.id(), {0, 0, 0, 0, wide, high, wide / 2, high / 2}, {});
        target->bind();
    }
    const GLuint texture = keep(letters).texture.id();
    target->bind();
    setBlend(Blend::Normal);
    for (const render::TextPiece& piece : text_.pieces(source, height_, !layer.letters.empty())) {
        render::Pose pose;
        if (const auto word = static_cast<size_t>(piece.word); word < layer.words.size()) pose = layer.words[word];
        if (const auto letter = static_cast<size_t>(piece.letter); piece.letter >= 0 && letter < layer.letters.size()) {
            const render::Pose& own = layer.letters[letter];
            pose = {pose.x + own.x, pose.y + own.y, pose.scale * own.scale, pose.rotation + own.rotation, pose.opacity * own.opacity, std::max(pose.blur, own.blur), 1, 1,
                    pose.tiltX + own.tiltX, pose.tiltY + own.tiltY};
        }
        if (pose.opacity > 0 && pose.scale > 0) draw(texture, piece, pose);
    }
    const float scale = 1 / static_cast<float>(height_ * source.detail);
    const GLuint drawn = target->texture();
    return Picture{drawn, width * scale, height * scale, std::move(target), wide * scale, high * scale};
}

TargetPool::Lent Compositor::drawShape(const render::ShapeSource& source, float density) {
    const auto side = [density](float length) { return std::clamp(even(length * density), 8, kLargestPicture); };
    auto single = pool_.take(side(source.width), side(source.height));
    single->clear(0, 0, 0, 0);
    glDisable(GL_BLEND);
    const ShapeBands bands(source, density);
    const Texture numbers(bands.numbers);
    single->bind();
    const Program& p = shape_.use().set("extent", source.width / 2, source.height / 2).set("upsideDown", 0).setTexture("edges", 0, numbers.id());
    p.setInt("fill", static_cast<int>(source.fill)).setInt("hasArea", bands.edges.empty() ? 0 : 1).setInt("hasLine", bands.line.empty() ? 0 : 1);
    const auto setColor = [&p](const char* name, Color c) { p.set(name, unit(c.r), unit(c.g), unit(c.b), unit(c.a)); };
    setColor("first", source.color);
    setColor("second", source.second);
    setColor("strokeColor", source.strokeColor);
    p.set("direction", std::sin(source.gradient * kRadians), std::cos(source.gradient * kRadians));
    p.set("stroke", source.stroke).set("dash", source.dash).set("glow", source.glow).set("glowReach", render::kGlowReach);
    glEnable(GL_SCISSOR_TEST);
    for (size_t i = 0; i < bands.all.size(); i++) {
        const ShapeBands::Band& band = bands.all[i];
        const auto rowOf = [&](size_t number) { return static_cast<int>(static_cast<size_t>(single->height()) * number / bands.all.size()); };
        glScissor(0, rowOf(i), single->width(), rowOf(i + 1) - rowOf(i));
        p.setInt("areaFrom", band.areaFrom).setInt("areaCount", band.areaCount).setInt("lineFrom", band.lineFrom).setInt("lineCount", band.lineCount).draw();
    }
    glDisable(GL_SCISSOR_TEST);
    if (source.isSingle()) return single;

    auto all = pool_.take(side(source.allWidth), side(source.allHeight));
    all->clear(0, 0, 0, 0);
    setBlend(Blend::Normal);
    const float height = source.allHeight;
    piece_.use().setTexture("picture", 0, single->texture()).set("aspect", source.allWidth / height).set("tilt", 0, 0).set("part", 0, 0, 1, 1).set("blur", 0, 0);
    // The first copy lies on top.
    for (auto copy = source.copies.rbegin(); copy != source.copies.rend(); ++copy) {
        if (copy->scale <= 0 || copy->opacity <= 0) continue;
        piece_.set("center", copy->x / height, copy->y / height).set("extent", source.width * copy->scale / height / 2, source.height * copy->scale / height / 2);
        piece_.set("angle", copy->turn * kRadians).set("opacity", copy->opacity).draw();
    }
    return all;
}

std::optional<Compositor::Picture> Compositor::shapePicture(const Layer& layer, const render::ShapeSource& source) {
    if (source.area.empty() && source.line.empty()) return std::nullopt;
    const float density = std::max(layer.scale, 0.01f) * static_cast<float>(height_);
    KeptShape& kept = keptShapes_[layer.clip];
    kept.used = true;
    if (!kept.target || kept.density != density || !(kept.source == source)) {
        kept.target.reset();
        kept.target = drawShape(source, density);
        kept.source = source;
        kept.density = density;
    }
    return Picture{kept.target->texture(), source.allWidth, source.allHeight, nullptr, 0, 0};
}

std::optional<Compositor::Picture> Compositor::patternPicture(const Layer& layer, const render::PatternSource& source) {
    const render::PatternEntry* entry = render::findPattern(source.pattern);
    if (entry == nullptr) return std::nullopt;
    auto target = pool_.take(width_, height_);
    target->bind();
    glDisable(GL_BLEND);
    const Program& program = programOf("pattern", *entry, patternShader);
    setTools(program.use(), source.seconds, *target);
    program.set("first", unit(source.first.r), unit(source.first.g), unit(source.first.b));
    program.set("second", unit(source.second.r), unit(source.second.g), unit(source.second.b)).draw();
    const GLuint texture = target->texture();
    return Picture{texture, layer.width, layer.height, std::move(target), 0, 0};
}

// ---------------------------------------------------------------- uniforms

void Compositor::setTools(const Program& program, float seconds, const Target& target) const {
    program.set("time", seconds).set("aspect", static_cast<float>(target.width()) / static_cast<float>(target.height()));
    program.set("size", static_cast<float>(target.width()), static_cast<float>(target.height())).set("upsideDown", 0);
}

void Compositor::setLook(const Program& p, const timeline::Adjustments& a, const timeline::Styled& filter) const {
    p.set("exposure", a.exposure).set("contrast", a.contrast).set("saturation", a.saturation).set("temperature", a.temperature).set("tint", a.tint);
    p.set("highlights", a.highlights).set("shadows", a.shadows).set("fade", a.fade).set("vignette", a.vignette).set("sharpness", a.sharpness).set("grain", a.grain);
    const render::FilterEntry* entry = render::findFilter(filter.id);
    const render::Grade grade = entry == nullptr ? render::Grade{} : entry->grade;
    p.set("lift", grade.lift.r, grade.lift.g, grade.lift.b).set("gamma", grade.gamma.r, grade.gamma.g, grade.gamma.b);
    p.set("gain", grade.gain.r, grade.gain.g, grade.gain.b).set("gradeContrast", grade.contrast).set("gradeSaturation", grade.saturation);
    p.set("gradeAmount", entry == nullptr ? 0 : filter.amount);
}

template <typename Entry>
const Program& Compositor::programOf(const char* kind, const Entry& entry, std::string (*source)(const Entry&)) {
    std::unique_ptr<Program>& program = programs_[std::string(kind) + '/' + std::string(entry.id)];
    if (!program) program = std::make_unique<Program>(kCanvasVertex, source(entry));
    return *program;
}

}  // namespace kortavo::gl
