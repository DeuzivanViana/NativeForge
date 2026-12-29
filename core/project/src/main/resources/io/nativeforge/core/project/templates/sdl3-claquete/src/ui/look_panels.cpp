#include <array>
#include <cmath>

#include "edit/operations.h"
#include "render/catalog.h"
#include "ui/panels.h"

namespace claquete::ui::panels {
namespace {

using engine::SampleKind;
using timeline::Clip;
using timeline::Look;

// Gives every clip with a picture on the main track the same.
void toMainClips(studio::Session& session, const std::function<void(Look& look, const Look& like)>& copy) {
    const Look like = session.selected()->look;
    session.change([&](timeline::Project& project) {
        for (Clip& clip : project.main().clips) copy(clip.look, like);
    });
    session.say("All main clips look like this now");
}

// ---------------------------------------------------------------- filters and effects

// A choice from a catalog with a strength.
class StyledPanel : public ClipPanel {
public:
    StyledPanel(Desk& desk, SampleKind kind, std::vector<Tile> tiles, timeline::Styled Look::* member) : ClipPanel(desk), kind_(kind), tiles_(std::move(tiles)), member_(member) {}

    float height() const override { return 272; }

    void draw(Painter& p, Rect rect) override {
        const timeline::Styled& current = clip().look.*member_;
        if (!current.id.empty()) {
            tune(p, rect.cutBottom(p.u(Column::kRow)), "Strength", current.amount, {0, 1, 0}, percent(current.amount), [m = member_](Clip& c, Micros, float to) { (c.look.*m).amount = to; });
        }
        drawTiles(p, rect, host().samples(), kind_, tiles_, current.id, clip().as<timeline::EffectContent>() == nullptr, scroll_, [this](const std::string& id) {
            apply([&](Clip& c) { (c.look.*member_).id = id; });
        });
    }

    std::function<void()> forAll() override {
        if (session().project().trackOf(session().selection())->kind != timeline::TrackKind::Main) return {};
        return [this] { toMainClips(session(), [m = member_](Look& look, const Look& like) { look.*m = like.*m; }); };
    }

private:
    SampleKind kind_;
    std::vector<Tile> tiles_;
    timeline::Styled Look::* member_;
    Scroll scroll_;
};

class FilterPanel final : public StyledPanel {
public:
    explicit FilterPanel(Desk& desk) : StyledPanel(desk, SampleKind::Filter, tilesOf(render::filters()), &Look::filter) {}
    std::string_view title() const override { return "Filters"; }
};

class EffectPanel final : public StyledPanel {
public:
    explicit EffectPanel(Desk& desk) : StyledPanel(desk, SampleKind::Effect, tilesOf(render::effects()), &Look::effect) {}
    std::string_view title() const override { return "Effects"; }
};

// ---------------------------------------------------------------- adjustments

class AdjustPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Adjust"; }
    float height() const override { return 262; }

    void draw(Painter& p, Rect rect) override {
        struct Row {
            std::string_view name;
            float timeline::Adjustments::* value;
            float from;
        };
        static constexpr std::array<Row, 11> kRows{{{"Exposure", &timeline::Adjustments::exposure, -1},
                                                    {"Contrast", &timeline::Adjustments::contrast, -1},
                                                    {"Saturation", &timeline::Adjustments::saturation, -1},
                                                    {"Warmth", &timeline::Adjustments::temperature, -1},
                                                    {"Tint", &timeline::Adjustments::tint, -1},
                                                    {"Highlights", &timeline::Adjustments::highlights, -1},
                                                    {"Shadows", &timeline::Adjustments::shadows, -1},
                                                    {"Fade", &timeline::Adjustments::fade, -1},
                                                    {"Sharpness", &timeline::Adjustments::sharpness, 0},
                                                    {"Vignette", &timeline::Adjustments::vignette, 0},
                                                    {"Grain", &timeline::Adjustments::grain, 0}}};
        Column rows(p, rect, scroll_, length_);
        for (const Row& row : kRows) {
            const float value = clip().look.adjust.*row.value;
            tune(p, rows.row(), row.name, value, {row.from, 1, 0}, percent(value, true), [v = row.value](Clip& c, Micros, float to) { c.look.adjust.*v = to; });
        }
        p.button(rows.row(44).inset(0, p.u(3)), "Reset", [this] { apply([](Clip& c) { c.look.adjust = {}; }); });
    }

    std::function<void()> forAll() override {
        if (session().project().trackOf(session().selection())->kind != timeline::TrackKind::Main) return {};
        return [this] { toMainClips(session(), [](Look& look, const Look& like) { look.adjust = like.adjust; }); };
    }

private:
    Scroll scroll_;
    float length_ = 0;
};

// ---------------------------------------------------------------- crop

class CropPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Crop"; }
    float height() const override { return 262; }

    void draw(Painter& p, Rect rect) override {
        static constexpr std::array<std::string_view, 7> kNames{"Whole", "9:16", "16:9", "1:1", "4:5", "4:3", "2:1"};
        static constexpr std::array<float, 7> kAspects{0, 9.0f / 16, 16.0f / 9, 1, 0.8f, 4.0f / 3, 2};
        p.chips(rect.cutTop(p.u(34)), kNames, -1, chips_, [this](int i) { shape(kAspects[static_cast<size_t>(i)]); });
        rect.cutTop(p.u(6));
        struct Row {
            std::string_view name;
            float timeline::Crop::*side, timeline::Crop::*other;
        };
        static constexpr std::array<Row, 4> kRows{{{"Left", &timeline::Crop::left, &timeline::Crop::right},
                                                   {"Right", &timeline::Crop::right, &timeline::Crop::left},
                                                   {"Top", &timeline::Crop::top, &timeline::Crop::bottom},
                                                   {"Bottom", &timeline::Crop::bottom, &timeline::Crop::top}}};
        const timeline::Crop& crop = clip().look.crop;
        for (const Row& row : kRows) {
            const float value = crop.*row.side;
            tune(p, rect.cutTop(p.u(Column::kRow)), row.name, value, {0, 0.9f, 0}, percent(value),
                 [side = row.side, other = row.other](Clip& c, Micros, float to) { c.look.crop.*side = std::min(to, 0.95f - c.look.crop.*other); });
        }
    }

private:
    // The middle of the picture in these proportions; 0: all of it.
    void shape(float aspect) const {
        const auto* media = clip().as<timeline::MediaContent>();
        const timeline::Asset* asset = media == nullptr ? nullptr : session().project().asset(media->asset);
        if (asset == nullptr || asset->height == 0) return;
        const float own = static_cast<float>(asset->width) / static_cast<float>(asset->height);
        timeline::Crop crop;
        if (aspect > 0 && aspect < own) crop.left = crop.right = (1 - aspect / own) / 2;
        if (aspect > own) crop.top = crop.bottom = (1 - own / aspect) / 2;
        apply([&](Clip& c) { c.look.crop = crop; });
    }

    Scroll chips_;
};

// ---------------------------------------------------------------- mask

class MaskPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Mask"; }
    float height() const override { return 262; }

    void draw(Painter& p, Rect rect) override {
        static constexpr std::array<std::string_view, 7> kNames{"None", "Split", "Band", "Circle", "Box", "Heart", "Star"};  // as timeline::MaskShape
        const timeline::Mask& mask = clip().look.mask;
        p.chips(rect.cutTop(p.u(34)), kNames, static_cast<int>(mask.shape), chips_, [this](int i) { apply([i](Clip& c) { c.look.mask.shape = static_cast<timeline::MaskShape>(i); }); });
        rect.cutTop(p.u(6));
        if (mask.shape == timeline::MaskShape::None) return;
        Column rows(p, rect, scroll_, length_);
        tune(p, rows.row(), "Size", mask.size, {0.05f, 2, 0.6f}, percent(mask.size), [](Clip& c, Micros, float to) { c.look.mask.size = to; });
        tune(p, rows.row(), "Soft edge", mask.feather, {0, 1, 0}, percent(mask.feather), [](Clip& c, Micros, float to) { c.look.mask.feather = to; });
        tune(p, rows.row(), "Across", mask.x, {-1, 1, 0}, percent(mask.x, true), [](Clip& c, Micros, float to) { c.look.mask.x = to; });
        tune(p, rows.row(), "Down", mask.y, {-1, 1, 0}, percent(mask.y, true), [](Clip& c, Micros, float to) { c.look.mask.y = to; });
        tune(p, rows.row(), "Turn", mask.rotation, {-180, 180, 0}, std::to_string(std::lround(mask.rotation)) + "°", [](Clip& c, Micros, float to) { c.look.mask.rotation = to; });
        toggle(p, rows.row(), "The other way round", mask.inverted, [](Clip& c) { c.look.mask.inverted = !c.look.mask.inverted; });
    }

private:
    Scroll chips_, scroll_;
    float length_ = 0;
};

// ---------------------------------------------------------------- green screen

class ChromaPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Green screen"; }
    float height() const override { return 262; }

    void draw(Painter& p, Rect rect) override {
        const timeline::ChromaKey& key = clip().look.chroma;
        toggle(p, rect.cutTop(p.u(Column::kRow)), "Remove a color", key.on, [](Clip& c) { c.look.chroma.on = !c.look.chroma.on; });
        if (!key.on) {
            p.paragraph(rect, "Film in front of an evenly lit green or blue wall, and it becomes see-through.", Font::Small, color::muted);
            return;
        }
        static constexpr std::array<std::string_view, 3> kNames{"Green", "Blue", "Other"};
        const float hue = hueOf(key.color);
        const int known = std::abs(hue - kGreen) < 1 ? 0 : std::abs(hue - kBlue) < 1 ? 1 : 2;
        p.chips(rect.cutTop(p.u(34)), kNames, known, chips_, [this](int i) {
            const float to = i == 0 ? kGreen : i == 1 ? kBlue : 320;
            apply([to](Clip& c) { c.look.chroma.color = fromHue(to); });
        });
        rect.cutTop(p.u(6));
        tune(p, rect.cutTop(p.u(Column::kRow)), "Color", hue, {0, 360, kGreen}, std::to_string(std::lround(hue)) + "°", [](Clip& c, Micros, float to) { c.look.chroma.color = fromHue(to); });
        tune(p, rect.cutTop(p.u(Column::kRow)), "Reach", key.reach, {0, 1, 0.35f}, percent(key.reach), [](Clip& c, Micros, float to) { c.look.chroma.reach = to; });
        tune(p, rect.cutTop(p.u(Column::kRow)), "Soft edge", key.softness, {0, 0.5f, 0.1f}, percent(key.softness), [](Clip& c, Micros, float to) { c.look.chroma.softness = to; });
    }

private:
    static constexpr float kGreen = 138, kBlue = 218;

    static Color fromHue(float hue) {
        const auto channel = [hue](float shift) {
            const float k = std::fmod(shift + hue / 60, 6.0f);
            return static_cast<uint8_t>(std::lround(210 - 210 * std::clamp(std::min(k, 4 - k), 0.0f, 1.0f)));
        };
        return {channel(5), channel(3), channel(1)};
    }
    static float hueOf(Color c) {
        const float r = c.r, g = c.g, b = c.b, most = std::max({r, g, b}), range = most - std::min({r, g, b});
        if (range == 0) return 0;
        const float hue = most == r ? (g - b) / range : most == g ? 2 + (b - r) / range : 4 + (r - g) / range;
        return hue < 0 ? hue * 60 + 360 : hue * 60;
    }

    Scroll chips_;
};

// ---------------------------------------------------------------- transitions

class TransitionPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Transition"; }
    float height() const override { return 272; }
    bool stillFits() const override { return ClipPanel::stillFits() && edit::longestTransition(session().project(), session().selection()) > 0; }

    void draw(Painter& p, Rect rect) override {
        const Clip& c = clip();
        const Micros longest = edit::longestTransition(session().project(), c.id);
        if (!c.transition.id.empty()) {
            tune(p, rect.cutBottom(p.u(Column::kRow)), "Length", static_cast<float>(toSeconds(c.transitionTime)), {0.1f, std::max(static_cast<float>(toSeconds(longest)), 0.2f), 0.1f},
                 preciseClockText(c.transitionTime), [](Clip& clip, Micros, float to) { clip.transitionTime = fromSeconds(to); });
        }
        drawTiles(p, rect, host().samples(), SampleKind::Transition, tilesOf(render::transitions()), c.transition.id, true, scroll_, [this](const std::string& id) { pick(id); });
    }

    std::function<void()> forAll() override {
        return [this] {
            const std::string id = clip().transition.id;
            const Micros time = clip().transitionTime;
            session().change([&](timeline::Project& project) { edit::setAllTransitions(project, id, time); });
            session().say("Every cut has it now");
        };
    }

private:
    void pick(const std::string& id) {
        session().change([&](timeline::Project& project) { edit::setTransition(project, clip().id, id, clip().transitionTime); });
        if (id.empty()) return;
        session().seek(clip().end() - clip().transitionTime / 2 - kSecond / 3);
        session().play();
    }

    Scroll scroll_;
};

// ---------------------------------------------------------------- the color of a sticker, the two of a backdrop

class ColorPanel final : public ClipPanel {
public:
    using ClipPanel::ClipPanel;

    std::string_view title() const override { return "Color"; }
    float height() const override { return clip().as<timeline::BackdropContent>() != nullptr ? 160 : 108; }
    bool stillFits() const override { return ClipPanel::stillFits() && (clip().as<timeline::BackdropContent>() != nullptr || clip().as<timeline::ShapeContent>() != nullptr); }

    void draw(Painter& p, Rect rect) override {
        if (const auto* shape = clip().as<timeline::ShapeContent>()) {
            drawColors(p, rect.cutTop(p.u(46)), shape->color, first_, [this](Color to) { apply([to](Clip& c) { c.as<timeline::ShapeContent>()->color = to; }); });
            return;
        }
        const auto& backdrop = *clip().as<timeline::BackdropContent>();
        drawColors(p, rect.cutTop(p.u(46)), backdrop.first, first_, [this](Color to) { apply([to](Clip& c) { c.as<timeline::BackdropContent>()->first = to; }); });
        drawColors(p, rect.cutTop(p.u(46)), backdrop.second, second_, [this](Color to) { apply([to](Clip& c) { c.as<timeline::BackdropContent>()->second = to; }); });
    }

private:
    Scroll first_, second_;
};

}  // namespace

PanelPtr filter(Desk& desk) { return std::make_unique<FilterPanel>(desk); }
PanelPtr effect(Desk& desk) { return std::make_unique<EffectPanel>(desk); }
PanelPtr adjust(Desk& desk) { return std::make_unique<AdjustPanel>(desk); }
PanelPtr crop(Desk& desk) { return std::make_unique<CropPanel>(desk); }
PanelPtr mask(Desk& desk) { return std::make_unique<MaskPanel>(desk); }
PanelPtr chromaKey(Desk& desk) { return std::make_unique<ChromaPanel>(desk); }
PanelPtr transition(Desk& desk) { return std::make_unique<TransitionPanel>(desk); }
PanelPtr shapeColor(Desk& desk) { return std::make_unique<ColorPanel>(desk); }

}  // namespace claquete::ui::panels
