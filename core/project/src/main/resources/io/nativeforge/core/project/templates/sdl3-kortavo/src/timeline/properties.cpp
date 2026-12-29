#include "timeline/properties.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace kortavo::timeline {
namespace {

// The ways to a number: which kinds of clips have it, and where it is.
template <Animated Transform::* member>
Animated* place(Clip& clip) { return clip.as<EffectContent>() == nullptr ? &(clip.look.transform.*member) : nullptr; }

template <Animated AdjustmentsOf<Animated>::* member>
Animated* adjust(Clip& clip) { return clip.as<TextContent>() == nullptr ? &(clip.look.adjust.*member) : nullptr; }

template <Animated MaskOf<Animated>::* member>
Animated* mask(Clip& clip) { return clip.as<TextContent>() == nullptr && clip.as<EffectContent>() == nullptr ? &(clip.look.mask.*member) : nullptr; }

template <Animated ShapeContent::* member>
Animated* shape(Clip& clip) {
    auto* content = clip.as<ShapeContent>();
    return content == nullptr ? nullptr : &(content->*member);
}

template <size_t number>
Animated* dial(Clip& clip) {
    auto* content = clip.as<ShapeContent>();
    return content == nullptr ? nullptr : &content->dials[number];
}

bool isMasked(const Clip& clip) { return clip.look.mask.shape != MaskShape::None; }
bool hasLine(const Clip& clip) { return clip.as<ShapeContent>()->stroke.isAnimated() || clip.as<ShapeContent>()->stroke.base() > 0; }
bool hasCopies(const Clip& clip) { return clip.as<ShapeContent>()->copies.isAnimated() || clip.as<ShapeContent>()->copies.base() > 1; }
bool hasGradient(const Clip& clip) { return clip.as<ShapeContent>()->fill == Fill::Linear; }

constexpr Property kProperties[] = {
    {"x", "Across", -1, 1, 0, Unit::Signed, place<&Transform::x>},
    {"y", "Down", -1, 1, 0, Unit::Signed, place<&Transform::y>},
    {"scale", "Size", 0.05f, 8, 1, Unit::Factor, place<&Transform::scale>},
    {"rotation", "Turn", -180, 180, 0, Unit::Degrees, place<&Transform::rotation>},
    {"opacity", "Opacity", 0, 1, 1, Unit::Percent, [](Clip& clip) { return &clip.look.transform.opacity; }},
    {"tilt-x", "Tilt back", -80, 80, 0, Unit::Degrees, place<&Transform::tiltX>},
    {"tilt-y", "Tilt aside", -80, 80, 0, Unit::Degrees, place<&Transform::tiltY>},
    {"blur", "Blur", 0, 1, 0, Unit::Percent, place<&Transform::blur>},
    {"volume", "Volume", 0, 2, 1, Unit::Percent, [](Clip& clip) { return clip.as<MediaContent>() == nullptr ? nullptr : &clip.sound.volume; }},

    {"filter", "Filter", 0, 1, 0, Unit::Percent, [](Clip& clip) { return &clip.look.filter.amount; }, [](const Clip& clip) { return !clip.look.filter.id.empty(); }},

    {"width", "Width", 0.01f, 2, 0.3f, Unit::Percent, shape<&ShapeContent::width>},
    {"height", "Height", 0.01f, 2, 0.3f, Unit::Percent, shape<&ShapeContent::height>},
    {"dial-1", "Form 1", 0, 1, 0, Unit::Percent, dial<0>},
    {"dial-2", "Form 2", 0, 1, 0, Unit::Percent, dial<1>},
    {"dial-3", "Form 3", 0, 1, 0, Unit::Percent, dial<2>},
    {"corner", "Round", 0, 1, 0, Unit::Percent, shape<&ShapeContent::corner>},
    {"gradient", "Direction", -180, 180, 0, Unit::Degrees, shape<&ShapeContent::gradient>, hasGradient},
    {"stroke", "Width", 0, 1, 0, Unit::Percent, shape<&ShapeContent::stroke>},
    {"trim-from", "Starts at", 0, 1, 0, Unit::Percent, shape<&ShapeContent::trimFrom>, hasLine},
    {"trim-to", "Ends at", 0, 1, 1, Unit::Percent, shape<&ShapeContent::trimTo>, hasLine},
    {"trim-shift", "Runs", -2, 2, 0, Unit::Signed, shape<&ShapeContent::trimShift>, hasLine},
    {"dash", "Dashes", 0, 0.5f, 0, Unit::Percent, shape<&ShapeContent::dash>, hasLine},
    {"glow", "Glow", 0, 1, 0, Unit::Percent, shape<&ShapeContent::glow>},
    {"copies", "Copies", 1, 24, 1, Unit::Count, shape<&ShapeContent::copies>},
    {"around", "Circle", 0, 1, 0, Unit::Percent, shape<&ShapeContent::around>, hasCopies},
    {"step-x", "Step across", -0.5f, 0.5f, 0, Unit::Signed, shape<&ShapeContent::stepX>, hasCopies},
    {"step-y", "Step down", -0.5f, 0.5f, 0, Unit::Signed, shape<&ShapeContent::stepY>, hasCopies},
    {"step-turn", "Step turn", -180, 180, 0, Unit::Degrees, shape<&ShapeContent::stepTurn>, hasCopies},
    {"step-scale", "Step size", 0.5f, 1.5f, 1, Unit::Percent, shape<&ShapeContent::stepScale>, hasCopies},
    {"step-opacity", "Step fade", 0.3f, 1, 1, Unit::Percent, shape<&ShapeContent::stepOpacity>, hasCopies},

    {"mask-size", "Mask size", 0.05f, 2, 0.6f, Unit::Percent, mask<&MaskOf<Animated>::size>, isMasked},
    {"mask-feather", "Soft edge", 0, 1, 0, Unit::Percent, mask<&MaskOf<Animated>::feather>, isMasked},
    {"mask-x", "Mask across", -1, 1, 0, Unit::Signed, mask<&MaskOf<Animated>::x>, isMasked},
    {"mask-y", "Mask down", -1, 1, 0, Unit::Signed, mask<&MaskOf<Animated>::y>, isMasked},
    {"mask-turn", "Mask turn", -180, 180, 0, Unit::Degrees, mask<&MaskOf<Animated>::rotation>, isMasked},

    {"exposure", "Exposure", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::exposure>},
    {"contrast", "Contrast", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::contrast>},
    {"saturation", "Saturation", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::saturation>},
    {"temperature", "Warmth", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::temperature>},
    {"tint", "Tint", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::tint>},
    {"highlights", "Highlights", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::highlights>},
    {"shadows", "Shadows", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::shadows>},
    {"fade", "Fade", -1, 1, 0, Unit::Signed, adjust<&AdjustmentsOf<Animated>::fade>},
    {"sharpness", "Sharpness", 0, 1, 0, Unit::Percent, adjust<&AdjustmentsOf<Animated>::sharpness>},
    {"vignette", "Vignette", 0, 1, 0, Unit::Percent, adjust<&AdjustmentsOf<Animated>::vignette>},
    {"grain", "Grain", 0, 1, 0, Unit::Percent, adjust<&AdjustmentsOf<Animated>::grain>},
};

// ---------------------------------------------------------------- the stack of effects

template <size_t place>
Animated* amountOf(Clip& clip) { return place < clip.look.effects.size() ? &clip.look.effects[place].amount : nullptr; }

template <size_t place, size_t dial>
Animated* dialOf(Clip& clip) { return place < clip.look.effects.size() ? &clip.look.effects[place].dials[dial] : nullptr; }

constexpr size_t kEach = 4;  // numbers of one effect
constexpr std::string_view kEffectIds[kMostEffects][kEach] = {
    {"effect-1", "effect-1-dial-1", "effect-1-dial-2", "effect-1-dial-3"}, {"effect-2", "effect-2-dial-1", "effect-2-dial-2", "effect-2-dial-3"},
    {"effect-3", "effect-3-dial-1", "effect-3-dial-2", "effect-3-dial-3"}, {"effect-4", "effect-4-dial-1", "effect-4-dial-2", "effect-4-dial-3"},
    {"effect-5", "effect-5-dial-1", "effect-5-dial-2", "effect-5-dial-3"}, {"effect-6", "effect-6-dial-1", "effect-6-dial-2", "effect-6-dial-3"},
    {"effect-7", "effect-7-dial-1", "effect-7-dial-2", "effect-7-dial-3"}, {"effect-8", "effect-8-dial-1", "effect-8-dial-2", "effect-8-dial-3"},
};

template <size_t place>
void addEffect(std::vector<Property>& all) {
    const auto& ids = kEffectIds[place];
    all.push_back({ids[0], "Strength", 0, 1, 0, Unit::Percent, amountOf<place>});
    // Their names and ranges are those of the entry of the effect.
    all.push_back({ids[1], "Dial 1", 0, 1, 0, Unit::Percent, dialOf<place, 0>});
    all.push_back({ids[2], "Dial 2", 0, 1, 0, Unit::Percent, dialOf<place, 1>});
    all.push_back({ids[3], "Dial 3", 0, 1, 0, Unit::Percent, dialOf<place, 2>});
}

std::vector<Property> allProperties() {
    std::vector<Property> all(std::begin(kProperties), std::end(kProperties));
    [&]<size_t... places>(std::index_sequence<places...>) { (addEffect<places>(all), ...); }(std::make_index_sequence<kMostEffects>{});
    return all;
}

}  // namespace

std::span<const Property> properties() {
    static const std::vector<Property> all = allProperties();
    return all;
}

const Property& effectAmount(size_t place) { return properties()[std::size(kProperties) + place * kEach]; }
const Property& effectDial(size_t place, size_t dial) { return properties()[std::size(kProperties) + place * kEach + 1 + dial]; }

const Property& property(std::string_view id) {
    const std::span<const Property> all = properties();
    const auto found = std::find_if(all.begin(), all.end(), [id](const Property& p) { return p.id == id; });
    return found == all.end() ? all.front() : *found;
}

}  // namespace kortavo::timeline
