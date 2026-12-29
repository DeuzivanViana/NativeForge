#include "studio/outlining.h"

#include <cmath>
#include <numbers>

#include "edit/curves.h"
#include "edit/operations.h"
#include "edit/tracing.h"
#include "render/catalog.h"
#include "render/shape_source.h"

namespace kortavo::studio {
namespace {

using timeline::Clip;
using timeline::Path;
using timeline::Point;
using timeline::ShapeContent;
using timeline::TextContent;

constexpr int kSide = 2048, kFirstSide = 256;  // pixels of the picture that is traced
constexpr float kFilled = 0.9f;                // of it
constexpr float kTolerance = 0.0012f;          // canvas heights, for ready shapes
constexpr float kSharp = 32;                   // degrees that make a corner of a curve

// Calls `change` with everything of the path that is a place, for x and for y.
template <typename Change>
void forEachPlace(Path& path, Change change) {
    for (timeline::Contour& contour : path) {
        for (timeline::Node& node : contour.nodes) {
            change(node.x, node.y, true);
            change(node.inX, node.inY, false);
            change(node.outX, node.outY, false);
        }
    }
}

class NoFrames final : public media::FrameProvider {
public:
    media::FramePtr frame(timeline::ClipId, timeline::AssetId, Micros) override { return nullptr; }
};

// ---------------------------------------------------------------- ready shapes

void formed(ShapeContent& shape, Micros local) {
    const render::OutlineEntry* entry = render::findOutline(shape.outline);
    const std::vector<render::OutlinePoint> outline = render::outlineAt(shape, local);
    if (entry == nullptr || outline.size() < 2) return;
    // Measured as it is seen: an angle of a flat shape is another one.
    const Point half{std::max(shape.width.at(local), 0.002f) / 2, std::max(shape.height.at(local), 0.002f) / 2};
    edit::Run run;
    run.closed = entry->isClosed;
    for (const render::OutlinePoint& point : outline) run.points.push_back({point.x * half.x, point.y * half.y});
    edit::findCorners(run, 1e-6f, kSharp);
    for (size_t i = 0; i < outline.size(); i++) run.corners[i] |= outline[i].isCorner ? 1 : 0;
    Path path{edit::fitted(run, kTolerance)};
    forEachPlace(path, [&](timeline::Animated& x, timeline::Animated& y, bool) {
        x = x.base() / half.x;
        y = y.base() / half.y;
    });
    // Each corner gets the roundness they had together.
    for (timeline::Node& node : path.front().nodes) {
        if (!node.smooth) node.round = shape.corner;
    }
    shape.corner = 0;
    shape.path = std::move(path);
    shape.outline = "path";
}

// ---------------------------------------------------------------- texts

struct TracedText {
    Path path;
    Point size, middle;  // in canvas heights, from the middle of the text
};

// Painted white on black and as large as fits, for the edges of its letters.
TracedText trace(render::FramePainter& painter, const TextContent& text, float canvasAspect) {
    render::TextSource source;
    source.text = text.text;
    source.style = text.style;
    source.style.color = {255, 255, 255};
    source.style.outline = source.style.shadow = 0;
    source.style.box = {0, 0, 0, 0};
    source.maxWidth = canvasAspect * render::kTextRoom;
    const auto paint = [&](float scale, int side) {
        render::Layer layer;
        layer.clip = timeline::ClipId{1};
        render::TextSource larger = source;
        larger.style.size *= scale;
        larger.maxWidth *= scale;
        layer.source = larger;
        render::FramePlan plan;
        plan.background = {0, 0, 0};
        plan.steps.push_back(render::DrawLayer{layer});
        NoFrames frames;
        painter.paint(plan, frames, side, side);
    };
    paint(1, kFirstSide);
    if (painter.outlines().empty()) return {};
    const render::Outline first = painter.outlines().front();
    const float scale = kFilled / std::max({first.width, first.height, 0.001f});
    paint(scale, kSide);
    TracedText traced;
    traced.path = edit::traced(painter.copy(kSide, kSide));
    if (traced.path.empty()) return traced;

    // From pixels to canvas heights, and then to a box of its own size.
    const float unit = 1 / (static_cast<float>(kSide) * scale);
    Point least{1e6f, 1e6f}, most{-1e6f, -1e6f};
    for (const timeline::Contour& contour : traced.path) {
        for (const timeline::Node& node : contour.nodes) {
            least = {std::min(least.x, node.x.base()), std::min(least.y, node.y.base())};
            most = {std::max(most.x, node.x.base()), std::max(most.y, node.y.base())};
        }
    }
    const Point middle{(least.x + most.x) / 2, (least.y + most.y) / 2}, half{std::max(most.x - least.x, 1.0f) / 2, std::max(most.y - least.y, 1.0f) / 2};
    forEachPlace(traced.path, [&](timeline::Animated& x, timeline::Animated& y, bool isPlace) {
        x = (x.base() - (isPlace ? middle.x : 0)) / half.x;
        y = (y.base() - (isPlace ? middle.y : 0)) / half.y;
    });
    traced.size = {2 * half.x * unit, 2 * half.y * unit};
    traced.middle = {(middle.x - kSide / 2.0f) * unit, (middle.y - kSide / 2.0f) * unit};
    return traced;
}

// The clip with a shape instead of its text, where the text was.
void become(Clip& clip, const TextContent& text, TracedText traced, Micros local) {
    ShapeContent shape;
    shape.outline = "path";
    shape.path = std::move(traced.path);
    shape.width = traced.size.x;
    shape.height = traced.size.y;
    shape.color = text.style.color;
    if (text.style.outline > 0) {
        // Its line lay behind the letters, so only the outer half was seen.
        shape.stroke = text.style.outline * text.style.size / std::min(traced.size.x, traced.size.y);
        shape.strokeColor = text.style.outlineColor;
    }
    if (text.style.shadow > 0 && clip.look.effects.size() < timeline::kMostEffects) {
        timeline::EffectUse shadow = render::makeEffect("shadow");
        shadow.dials[0] = 45;
        shadow.dials[1] = std::min(text.style.shadow * text.style.size * std::numbers::sqrt2_v<float> / 0.2f, 1.0f);
        shadow.dials[2] = 0.05f;
        clip.look.effects.insert(clip.look.effects.begin(), std::move(shadow));
    }
    clip.content = std::move(shape);

    timeline::Transform& t = clip.look.transform;
    const float scale = t.scale.at(local), angle = t.rotation.at(local) * std::numbers::pi_v<float> / 180;
    const Point by{traced.middle.x * scale * (t.flipX ? -1.0f : 1.0f), traced.middle.y * scale * (t.flipY ? -1.0f : 1.0f)};
    const auto shift = [](timeline::Animated& value, float by) {
        if (!value.isAnimated()) value = value.base() + by;
        else for (const timeline::Keyframe& key : std::vector<timeline::Keyframe>(value.keys())) value.addKey({key.at, key.value + by, {}});
    };
    shift(t.x, by.x * std::cos(angle) - by.y * std::sin(angle));
    shift(t.y, by.x * std::sin(angle) + by.y * std::cos(angle));

    // Movements of single words and letters have nothing to move any more.
    timeline::Motion& motion = clip.look.motion;
    for (std::string* id : {&motion.in, &motion.out}) {
        const render::EntranceEntry* entry = render::findEntrance(*id);
        if (entry == nullptr || entry->textOnly || entry->unit != render::Unit::Whole) id->clear();
    }
    if (const render::LoopEntry* loop = render::findLoop(motion.loop); loop == nullptr || loop->unit != render::Unit::Whole) motion.loop.clear();
}

}  // namespace

Status toPath(Session& session) {
    const Clip* clip = session.selected();
    if (clip == nullptr) return Status::failure("Select a text or a shape first");
    session.pause();
    const Micros local = session.localTime(*clip);
    const timeline::ClipId id = clip->id;
    if (const auto* shape = clip->as<ShapeContent>()) {
        if (shape->outline == "path") return Status::success();
        session.change([&](timeline::Project& project) { formed(*project.clip(id)->as<ShapeContent>(), local); });
        return Status::success();
    }
    if (clip->as<TextContent>() == nullptr) return Status::failure("Only texts and shapes have points");
    const TextContent text = *clip->as<TextContent>();
    const std::unique_ptr<render::FramePainter> painter = session.tools().graphics.makePainter();
    if (!painter) return Status::failure("The letters cannot be painted");
    TracedText traced = trace(*painter, text, session.project().canvas.aspect());
    if (traced.path.empty()) return Status::failure("There are no letters to form, or far too many");
    session.change([&](timeline::Project& project) { edit::reform(project, id, [&](Clip& changed) { become(changed, text, std::move(traced), local); }); });
    return Status::success();
}

}  // namespace kortavo::studio
