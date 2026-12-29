#include "render/catalog.h"
#include "render/find_entry.h"

namespace claquete::render {
namespace {

constexpr ShapeEntry kShapes[] = {
    {"heart", "Heart", R"(
float shape(vec2 p) {
    p = vec2(abs(p.x), 0.55 - p.y) / 1.05;
    if (p.x + p.y > 1.0) return length(p - vec2(0.25, 0.75)) - 0.35355;
    return sqrt(min(dot(p - vec2(0.0, 1.0), p - vec2(0.0, 1.0)), dot(p - 0.5 * max(p.x + p.y, 0.0), p - 0.5 * max(p.x + p.y, 0.0)))) * sign(p.x - p.y);
})"},
    {"star", "Star", R"(
float shape(vec2 p) {
    p.y = -p.y;
    const vec2 k1 = vec2(0.809017, -0.587785), k2 = vec2(-0.809017, -0.587785);
    p.x = abs(p.x);
    p -= 2.0 * max(dot(k1, p), 0.0) * k1;
    p -= 2.0 * max(dot(k2, p), 0.0) * k2;
    p.x = abs(p.x);
    p.y -= 0.9;
    vec2 ba = 0.45 * vec2(-k1.y, k1.x) - vec2(0.0, 1.0);
    float h = clamp(dot(p, ba) / dot(ba, ba), 0.0, 0.9);
    return length(p - ba * h) * sign(p.y * ba.x - p.x * ba.y);
})"},
    {"circle", "Circle", "float shape(vec2 p) { return length(p) - 0.9; }"},
    {"ring", "Ring", "float shape(vec2 p) { return abs(length(p) - 0.78) - 0.1; }"},
    {"square", "Square", "float shape(vec2 p) { vec2 d = abs(p) - 0.72; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - 0.14; }"},
    {"frame", "Frame", "float shape(vec2 p) { vec2 d = abs(p) - 0.72; return abs(length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - 0.08) - 0.06; }"},
    {"arrow", "Arrow", R"(
float shape(vec2 p) {
    p.y = abs(p.y);
    vec2 shaft = abs(p - vec2(-0.3, 0.0)) - vec2(0.55, 0.16);
    float head = max(dot(p - vec2(0.88, 0.0), vec2(0.7071, 0.7071)), 0.12 - p.x);
    return min(max(shaft.x, shaft.y), head);
})"},
    {"line", "Line", "float shape(vec2 p) { return length(p - vec2(clamp(p.x, -0.85, 0.85), 0.0)) - 0.06; }"},
    {"bubble", "Bubble", R"(
float shape(vec2 p) {
    vec2 d = abs(p + vec2(0.0, 0.18)) - vec2(0.6, 0.36);
    float body = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - 0.24;
    vec2 t = p - vec2(-0.3, 0.4);
    float tail = max(max(-t.y - 0.1, t.x * 0.8 + t.y * 0.6 - 0.2), -t.x - 0.12);
    return min(body, tail);
})"},
    {"burst", "Burst", "float shape(vec2 p) { return length(p) - 0.72 - 0.17 * cos(atan(p.y, p.x) * 14.0); }"},
    {"bolt", "Bolt", R"(
float side(vec2 p, vec2 a, vec2 b) { vec2 d = normalize(b - a); return dot(p - a, vec2(-d.y, d.x)); }
float shape(vec2 p) {
    float top = max(max(side(p, vec2(0.25, -0.9), vec2(-0.5, 0.12)), side(p, vec2(-0.5, 0.12), vec2(0.12, 0.12))), side(p, vec2(0.12, 0.12), vec2(0.25, -0.9)));
    vec2 q = -p;
    float low = max(max(side(q, vec2(0.25, -0.9), vec2(-0.5, 0.12)), side(q, vec2(-0.5, 0.12), vec2(0.12, 0.12))), side(q, vec2(0.12, 0.12), vec2(0.25, -0.9)));
    return min(top, low);
})"},
    {"check", "Check", R"(
float segment(vec2 p, vec2 a, vec2 b) { vec2 d = b - a; return length(p - a - d * clamp(dot(p - a, d) / dot(d, d), 0.0, 1.0)); }
float shape(vec2 p) { return min(segment(p, vec2(-0.65, 0.05), vec2(-0.2, 0.5)), segment(p, vec2(-0.2, 0.5), vec2(0.68, -0.5))) - 0.14; })"},
};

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

std::span<const ShapeEntry> shapes() { return kShapes; }
const ShapeEntry* findShape(std::string_view id) { return findEntry(shapes(), id); }
std::span<const PatternEntry> patterns() { return kPatterns; }
const PatternEntry* findPattern(std::string_view id) { return findEntry(patterns(), id); }
std::span<const NamedEntry> fonts() { return kFonts; }

}  // namespace claquete::render
