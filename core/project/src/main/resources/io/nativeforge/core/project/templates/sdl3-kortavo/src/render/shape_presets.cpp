#include "render/catalog.h"
#include "render/find_entry.h"

namespace kortavo::render {
namespace {

using timeline::Animated;
using timeline::Fill;
using timeline::ShapeContent;

void base(ShapeContent& shape, std::string_view outline) {
    shape.outline = outline;
    const OutlineEntry& entry = *findOutline(outline);
    for (size_t i = 0; i < shape.dials.size(); i++) shape.dials[i] = entry.dials[i].start;
}

// Drawn along the edge only.
void line(ShapeContent& shape, std::string_view outline, float width = 0.1f) {
    base(shape, outline);
    shape.fill = Fill::None;
    shape.stroke = width;
}

void size(ShapeContent& shape, float width, float height) {
    shape.width = width;
    shape.height = height;
}

// From one value to another while the clip begins.
Animated moving(float from, float to, double seconds, std::string_view easing = "smooth", double wait = 0) {
    Animated value(from);
    value.addKey({fromSeconds(wait), from, timeline::easingNamed(easing)});
    value.addKey({fromSeconds(wait + seconds), to, {}});
    return value;
}

template <int copies>
void row(ShapeContent& shape) {
    shape.copies = static_cast<float>(copies);
}

constexpr ShapeEntry kShapes[] = {
    {"square", "Square", [](ShapeContent& s) { base(s, "rectangle"); s.corner = 0.2f; }},
    {"circle", "Circle", [](ShapeContent& s) { base(s, "ellipse"); }},
    {"ring", "Ring", [](ShapeContent& s) { line(s, "ellipse", 0.12f); }},
    {"frame", "Frame", [](ShapeContent& s) { line(s, "rectangle", 0.07f); s.corner = 0.15f; }},
    {"triangle", "Triangle", [](ShapeContent& s) { base(s, "polygon"); s.dials[0] = 3; s.corner = 0.1f; }},
    {"hexagon", "Hexagon", [](ShapeContent& s) { base(s, "polygon"); s.corner = 0.1f; }},
    {"star", "Star", [](ShapeContent& s) { base(s, "star"); s.corner = 0.08f; }},
    {"heart", "Heart", [](ShapeContent& s) { base(s, "heart"); }},
    {"burst", "Burst", [](ShapeContent& s) { base(s, "star"); s.dials[0] = 16; s.dials[1] = 0.22f; }},
    {"flower", "Flower", [](ShapeContent& s) { base(s, "flower"); }},
    {"gear", "Gear", [](ShapeContent& s) { base(s, "gear"); s.corner = 0.04f; }},
    {"drop", "Drop", [](ShapeContent& s) { base(s, "drop"); }},
    {"moon", "Moon", [](ShapeContent& s) { base(s, "moon"); }},
    {"arrow", "Arrow", [](ShapeContent& s) { base(s, "arrow"); size(s, 0.3f, 0.18f); s.corner = 0.06f; }},
    {"cross", "Cross", [](ShapeContent& s) { base(s, "cross"); s.corner = 0.08f; }},
    {"bubble", "Bubble", [](ShapeContent& s) { base(s, "bubble"); size(s, 0.34f, 0.26f); s.corner = 0.35f; }},
    {"bolt", "Bolt", [](ShapeContent& s) { base(s, "bolt"); s.corner = 0.03f; }},
    {"line", "Line", [](ShapeContent& s) { line(s, "line"); size(s, 0.4f, 0.1f); s.stroke = 0.16f; }},
    {"check", "Check", [](ShapeContent& s) { line(s, "check", 0.16f); size(s, 0.26f, 0.24f); }},
    {"arc", "Arc", [](ShapeContent& s) { line(s, "arc", 0.12f); }},
    {"wave", "Wave", [](ShapeContent& s) { line(s, "wave", 0.12f); size(s, 0.45f, 0.14f); }},
    {"spiral", "Spiral", [](ShapeContent& s) { line(s, "spiral", 0.05f); }},
    {"dashes", "Dashed", [](ShapeContent& s) { line(s, "ellipse", 0.05f); s.dash = 0.22f; }},
    {"sunset", "Sunset", [](ShapeContent& s) { base(s, "ellipse"); s.fill = Fill::Linear; }},
    {"neon", "Neon", [](ShapeContent& s) { line(s, "rectangle", 0.03f); s.corner = 0.3f; s.glow = 0.6f; }},
    // These move already.
    {"drawn-ring", "Draws itself", [](ShapeContent& s) { line(s, "ellipse", 0.08f); s.trimTo = moving(0, 1, 1); }},
    {"drawn-check", "Tick", [](ShapeContent& s) { line(s, "check", 0.16f); size(s, 0.26f, 0.24f); s.trimTo = moving(0, 1, 0.5, "out"); }},
    {"underline", "Underline", [](ShapeContent& s) { line(s, "wave", 0.35f); size(s, 0.42f, 0.04f); s.dials[0] = 1.5f; s.trimTo = moving(0, 1, 0.7, "out"); }},
    {"runner", "Runner", [](ShapeContent& s) { line(s, "rectangle", 0.04f); s.corner = 0.3f; s.trimTo = 0.3f; s.trimShift = moving(0, 2, 4, "linear"); s.glow = 0.4f; }},
    {"rays", "Rays", [](ShapeContent& s) {
         base(s, "rectangle");
         size(s, 0.012f, 0.09f);
         s.corner = 1;
         row<14>(s);
         s.around = moving(0.1f, 0.5f, 0.8, "out");
         s.height = moving(0.12f, 0.01f, 0.8, "out");
     }},
    {"orbit", "Orbit", [](ShapeContent& s) { base(s, "ellipse"); size(s, 0.03f, 0.03f); s.copies = moving(1, 12, 1.2); s.around = 0.32f; }},
    {"blossom", "Blossom", [](ShapeContent& s) {
         line(s, "ellipse", 0.04f);
         size(s, 0.14f, 0.14f);
         row<10>(s);
         s.around = moving(0, 0.22f, 1.2, "over");
     }},
    {"stairs", "Stairs", [](ShapeContent& s) {
         base(s, "rectangle");
         size(s, 0.06f, 0.06f);
         s.corner = 0.25f;
         row<6>(s);
         s.stepX = moving(0, 0.065f, 0.8, "over");
         s.stepY = moving(0, -0.045f, 0.8, "over");
         s.stepOpacity = 0.8f;
     }},
    {"tunnel", "Tunnel", [](ShapeContent& s) {
         line(s, "polygon", 0.025f);
         row<9>(s);
         s.stepTurn = moving(0, 14, 2);
         s.stepScale = 0.82f;
     }},
};

}  // namespace

std::span<const ShapeEntry> shapes() { return kShapes; }

ShapeContent makeShape(std::string_view id, Color color) {
    ShapeContent shape;
    shape.color = shape.strokeColor = color;
    const ShapeEntry* entry = findEntry(shapes(), id);
    if (entry != nullptr) entry->make(shape);
    else base(shape, "rectangle");
    return shape;
}

}  // namespace kortavo::render
