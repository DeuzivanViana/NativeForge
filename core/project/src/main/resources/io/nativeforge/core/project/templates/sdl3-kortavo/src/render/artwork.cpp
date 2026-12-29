#include "render/catalog.h"
#include "render/find_entry.h"

namespace kortavo::render {
namespace {

constexpr PatternEntry kPatterns[] = {
    {"plain", "Plain", "vec3 pattern(vec2 uv) { return first; }"},
    {"gradient", "Gradient", "vec3 pattern(vec2 uv) { return mix(first, second, uv.y); }"},
    {"glow", "Glow", R"(
vec3 pattern(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    return mix(second, first, smoothstep(0.0, 0.75, length(p - 0.12 * vec2(sin(time * 0.5), cos(time * 0.4)))));
})"},
    {"silk", "Silk", R"(
vec3 pattern(vec2 uv) {
    vec2 p = uv * vec2(aspect, 1.0) * 2.4;
    for (int i = 1; i < 5; i++) p += vec2(sin(p.y * 1.7 + time * 0.35 + float(i)), cos(p.x * 1.4 - time * 0.28 + float(i))) * 0.45;
    return mix(first, second, 0.5 + 0.5 * sin(p.x + p.y));
})"},
    {"rays", "Rays", R"(
vec3 pattern(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float wave = sin(atan(p.y, p.x) * 12.0 + time * 0.8);
    return mix(first, second, smoothstep(-0.06, 0.06, wave) * smoothstep(0.02, 0.1, length(p)));
})"},
    {"stripes", "Stripes", R"(
vec3 pattern(vec2 uv) {
    float wave = sin((uv.x * aspect + uv.y) * 32.0 - time * 2.0);
    return mix(first, second, smoothstep(-0.08, 0.08, wave));
})"},
    {"bubbles", "Bubbles", R"(
vec3 pattern(vec2 uv) {
    vec3 color = mix(first, second, uv.y * 0.35);
    for (int i = 0; i < 14; i++) {
        float n = float(i), r = 0.03 + 0.09 * noise(vec2(n, 1.0));
        vec2 place = vec2(noise(vec2(n, 2.0)) * aspect, 1.2 - 1.4 * fract(noise(vec2(n, 3.0)) + time * (0.03 + 0.05 * noise(vec2(n, 4.0)))));
        color = mix(color, second, 0.4 * smoothstep(r, r - 0.006, distance(uv * vec2(aspect, 1.0), place)));
    }
    return color;
})"},
    {"grid", "Retro grid", R"(
vec3 pattern(vec2 uv) {
    float y = uv.y - 0.45;
    if (y < 0.0) return mix(first, second, smoothstep(0.2, 0.0, -y) * 0.6);
    vec2 floor_ = vec2((uv.x - 0.5) * aspect / (y + 0.04), 0.35 / (y + 0.04) + time * 1.4);
    vec2 line = abs(fract(floor_ * 1.6) - 0.5);
    float near = smoothstep(0.0, 0.3, y);
    return mix(first, second, smoothstep(0.42, 0.5, max(line.x, line.y)) * near + (1.0 - near) * 0.6 * smoothstep(0.1, 0.0, y));
})"},
};

constexpr NamedEntry kFonts[] = {
    {"sans", "Sans"}, {"serif", "Serif"}, {"mono", "Mono"}, {"script", "Script"}, {"hand", "Hand"}, {"caps", "Small caps"}, {"typewriter", "Typewriter"},
};

}  // namespace

std::span<const PatternEntry> patterns() { return kPatterns; }
const PatternEntry* findPattern(std::string_view id) { return findEntry(patterns(), id); }
std::span<const NamedEntry> fonts() { return kFonts; }

}  // namespace kortavo::render
