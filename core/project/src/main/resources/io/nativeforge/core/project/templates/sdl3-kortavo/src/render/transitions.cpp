#include "render/catalog.h"
#include "render/find_entry.h"

namespace kortavo::render {
namespace {

constexpr TransitionEntry kTransitions[] = {
    {"dissolve", "Dissolve", "vec4 transition(vec2 uv) { return mix(from(uv), to(uv), progress); }"},
    {"black", "Through black", "vec4 transition(vec2 uv) { return vec4((progress < 0.5 ? from(uv) : to(uv)).rgb * abs(progress * 2.0 - 1.0), 1.0); }"},
    {"white", "Flash", R"(
vec4 transition(vec2 uv) {
    float flash = 1.0 - abs(progress * 2.0 - 1.0);
    return mix(progress < 0.5 ? from(uv) : to(uv), vec4(1.0), flash * flash);
})"},
    {"push-left", "Push left", R"(
vec4 transition(vec2 uv) {
    float x = uv.x + smoothstep(0.0, 1.0, progress);
    return x < 1.0 ? from(vec2(x, uv.y)) : to(vec2(x - 1.0, uv.y));
})"},
    {"push-up", "Push up", R"(
vec4 transition(vec2 uv) {
    float y = uv.y + smoothstep(0.0, 1.0, progress);
    return y < 1.0 ? from(vec2(uv.x, y)) : to(vec2(uv.x, y - 1.0));
})"},
    {"cover", "Cover", R"(
vec4 transition(vec2 uv) {
    float edge = 1.0 - smoothstep(0.0, 1.0, progress);
    if (uv.x >= edge) return to(vec2(uv.x - edge, uv.y));
    float shade = 1.0 - 0.45 * smoothstep(0.12, 0.0, edge - uv.x);
    return vec4(from(vec2(uv.x + (1.0 - edge) * 0.25, uv.y)).rgb * shade, 1.0);
})"},
    {"wipe", "Wipe", R"(
vec4 transition(vec2 uv) {
    return mix(from(uv), to(uv), smoothstep(0.0, 0.06, progress * 1.06 - uv.x));
})"},
    {"iris", "Iris", R"(
vec4 transition(vec2 uv) {
    float reach = length(vec2(aspect, 1.0)) * 0.5 * progress * 1.05;
    return mix(to(uv), from(uv), smoothstep(reach - 0.02, reach, length((uv - 0.5) * vec2(aspect, 1.0))));
})"},
    {"clock", "Clock", R"(
vec4 transition(vec2 uv) {
    float angle = atan(uv.x - 0.5, 0.5 - uv.y) / 6.283185;
    return mix(to(uv), from(uv), smoothstep(progress - 0.005, progress + 0.005, fract(angle + 1.0)));
})"},
    {"zoom", "Zoom through", R"(
vec4 transition(vec2 uv) {
    float t = progress < 0.5 ? 2.0 * progress * progress : 1.0 - 2.0 * (1.0 - progress) * (1.0 - progress);
    vec4 a = vec4(0.0), b = vec4(0.0);
    for (int i = 0; i < 8; i++) {
        float blur = float(i) / 8.0 * 0.25 * (1.0 - abs(2.0 * t - 1.0));
        a += from(0.5 + (uv - 0.5) * (1.0 - t * 0.7) * (1.0 - blur));
        b += to(0.5 + (uv - 0.5) * (1.7 - t * 0.7) * (1.0 - blur));
    }
    return mix(a, b, smoothstep(0.35, 0.65, t)) / 8.0;
})"},
    {"spin", "Spin", R"(
vec2 turned(vec2 uv, float angle, float scale) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0) * scale;
    return 0.5 + vec2(p.x * cos(angle) - p.y * sin(angle), p.x * sin(angle) + p.y * cos(angle)) / vec2(aspect, 1.0);
}
vec4 transition(vec2 uv) {
    float t = smoothstep(0.0, 1.0, progress), zoom = 1.0 - 0.35 * sin(3.14159 * t);
    return mix(from(turned(uv, t * 1.6, zoom)), to(turned(uv, (t - 1.0) * 1.6, zoom)), smoothstep(0.4, 0.6, t));
})"},
    {"whip", "Whip pan", R"(
vec4 transition(vec2 uv) {
    float t = smoothstep(0.0, 1.0, progress), speed = sin(3.14159 * t) * 0.35;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 16; i++) {
        float x = clamp(uv.x + t + (float(i) / 16.0 - 0.5) * speed, 0.0, 2.0);
        sum += x < 1.0 ? from(vec2(x, uv.y)) : to(vec2(x - 1.0, uv.y));
    }
    return sum / 16.0;
})"},
    {"blur", "Blur", R"(
vec4 transition(vec2 uv) {
    float reach = 0.06 * sin(3.14159 * progress);
    vec4 a = vec4(0.0), b = vec4(0.0);
    for (int i = 0; i < 20; i++) {
        float r = sqrt((float(i) + 0.5) / 20.0) * reach, angle = float(i) * 2.39996;
        vec2 p = uv + vec2(cos(angle) / aspect, sin(angle)) * r;
        a += from(p);
        b += to(p);
    }
    return mix(a, b, smoothstep(0.3, 0.7, progress)) / 20.0;
})"},
    {"pixels", "Pixels", R"(
vec4 transition(vec2 uv) {
    vec2 cells = vec2(aspect, 1.0) * mix(300.0, 14.0, sin(3.14159 * progress));
    vec2 p = (floor(uv * cells) + 0.5) / cells;
    return mix(from(p), to(p), smoothstep(0.35, 0.65, progress));
})"},
    {"glitch", "Glitch", R"(
vec4 transition(vec2 uv) {
    float strength = sin(3.14159 * progress), tick = floor(progress * 14.0);
    float row = floor(uv.y * 24.0), shift = (noise(vec2(row, tick)) - 0.5) * 0.4 * strength;
    bool next = noise(vec2(row + 5.0, tick)) < smoothstep(0.2, 0.8, progress);
    vec2 a = vec2(uv.x + shift, uv.y), b = vec2(uv.x + shift * 1.25 + 0.01 * strength, uv.y);
    return next ? vec4(to(b).r, to(a).gb, 1.0) : vec4(from(b).r, from(a).gb, 1.0);
})"},
    {"burn", "Burn", R"(
float smoke(vec2 p) {
    vec2 cell = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(noise(cell), noise(cell + vec2(1.0, 0.0)), f.x), mix(noise(cell + vec2(0.0, 1.0)), noise(cell + 1.0), f.x), f.y);
}
vec4 transition(vec2 uv) {
    vec2 p = uv * vec2(aspect, 1.0);
    float burnt = smoke(p * 5.0) * 0.6 + smoke(p * 13.0) * 0.3 + smoke(p * 31.0) * 0.1 - progress * 1.2 + 0.1;
    vec3 fire = vec3(1.0, 0.5, 0.12) * smoothstep(0.09, 0.0, abs(burnt)) * step(0.001, progress) * step(progress, 0.999);
    return vec4(mix(to(uv).rgb, from(uv).rgb, smoothstep(0.0, 0.03, burnt)) + fire, 1.0);
})"},
    {"push-right", "Push right", R"(
vec4 transition(vec2 uv) {
    float x = uv.x - smoothstep(0.0, 1.0, progress);
    return x >= 0.0 ? from(vec2(x, uv.y)) : to(vec2(x + 1.0, uv.y));
})"},
    {"push-down", "Push down", R"(
vec4 transition(vec2 uv) {
    float y = uv.y - smoothstep(0.0, 1.0, progress);
    return y >= 0.0 ? from(vec2(uv.x, y)) : to(vec2(uv.x, y + 1.0));
})"},
    {"doors", "Doors", R"(
vec4 transition(vec2 uv) {
    float open = smoothstep(0.0, 1.0, progress) * 0.5, side = uv.x < 0.5 ? 1.0 : -1.0;
    vec2 door = vec2(uv.x + side * open, uv.y);
    bool isDoor = side > 0.0 ? door.x < 0.5 : door.x > 0.5;
    if (isDoor) return from(door);
    vec4 behind = to(0.5 + (uv - 0.5) * (1.15 - 0.15 * progress));
    return vec4(behind.rgb * (0.5 + 0.5 * progress), 1.0);
})"},
    {"blinds", "Blinds", R"(
vec4 transition(vec2 uv) {
    float slat = fract(uv.y * 9.0), wait = floor(uv.y * 9.0) / 9.0 * 0.3;
    return mix(from(uv), to(uv), step(slat, clamp((progress - wait) / 0.7, 0.0, 1.0) * 1.001));
})"},
    {"mosaic", "Mosaic", R"(
vec4 transition(vec2 uv) {
    vec2 cell = floor(uv * vec2(aspect, 1.0) * 10.0);
    return mix(from(uv), to(uv), smoothstep(0.0, 0.2, progress * 1.2 - noise(cell)));
})"},
    {"slant", "Slanted", R"(
vec4 transition(vec2 uv) {
    float edge = progress * 1.7 - 0.35, place = (uv.x + uv.y * 0.4) / 1.4 * 1.35 - 0.1;
    float line = smoothstep(0.02, 0.0, abs(place - edge)) * sin(3.14159 * progress);
    return vec4(mix(place < edge ? to(uv).rgb : from(uv).rgb, vec3(1.0), line), 1.0);
})"},
    {"heart", "Heart", R"(
vec4 transition(vec2 uv) {
    float reach = progress * progress * 3.2 + 0.0001;
    vec2 p = (uv - vec2(0.5, 0.52)) * vec2(aspect, 1.0) * 2.0 / reach;
    p = vec2(abs(p.x), 0.55 - p.y);
    float d = p.x + p.y > 1.0 ? length(p - vec2(0.25, 0.75)) - 0.35355
        : sqrt(min(dot(p - vec2(0.0, 1.0), p - vec2(0.0, 1.0)), dot(p - 0.5 * max(p.x + p.y, 0.0), p - 0.5 * max(p.x + p.y, 0.0)))) * sign(p.x - p.y);
    return progress > 0.99 ? to(uv) : mix(to(uv), from(uv), smoothstep(-0.01, 0.01, d));
})"},
    {"ripple", "Ripple", R"(
vec4 transition(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float r = length(p), reach = progress * 1.4;
    float wave = sin((r - reach) * 45.0) * exp(-abs(r - reach) * 9.0) * 0.03 * sin(3.14159 * progress);
    vec2 q = uv + p / max(r, 0.001) * wave;
    return mix(from(q), to(q), smoothstep(0.08, -0.08, r - reach + 0.1));
})"},
    {"swirl", "Swirl", R"(
vec4 transition(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float turn = sin(3.14159 * progress) * 7.0 * max(0.0, 1.0 - length(p) * 1.2);
    p = vec2(p.x * cos(turn) - p.y * sin(turn), p.x * sin(turn) + p.y * cos(turn));
    vec2 q = 0.5 + p / vec2(aspect, 1.0);
    return mix(from(q), to(q), smoothstep(0.3, 0.7, progress));
})"},
    {"cube", "Cube", R"(
// One side of a cube that turns: uv on it, and how light it is; z under 0 where it is not.
vec3 side(vec2 uv, float angle) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float half_ = aspect * 0.5, far = 1.6;
    // The ray from the eye meets the plane of the side.
    vec3 normal = vec3(sin(angle), 0.0, -cos(angle)), along = vec3(cos(angle), 0.0, sin(angle)), ray = vec3(p, far);
    float zoom = 1.0 + 0.22 * sin(3.14159 * progress);
    vec3 middle = vec3(0.0, 0.0, far * zoom + half_) + normal * half_;
    float facing = dot(ray, normal);
    if (facing >= -0.01) return vec3(-1.0);
    vec3 hit = ray * dot(middle, normal) / facing - middle;
    vec2 q = vec2(dot(hit, along) / aspect, hit.y) + 0.5;
    vec2 inside = step(vec2(-0.0005), q) * step(q, vec2(1.0005));
    return vec3(clamp(q, 0.0, 1.0), inside.x * inside.y > 0.5 ? 0.45 + 0.55 * cos(angle) : -1.0);
}
vec4 transition(vec2 uv) {
    float t = smoothstep(0.0, 1.0, progress) * 1.570796;
    vec3 a = side(uv, -t), b = side(uv, 1.570796 - t);
    if (progress <= 0.001) return from(uv);
    if (progress >= 0.999) return to(uv);
    if (a.z > 0.0) return vec4(from(a.xy).rgb * a.z, 1.0);
    return b.z > 0.0 ? vec4(to(b.xy).rgb * b.z, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
})"},
    {"flip", "Flip", R"(
vec4 transition(vec2 uv) {
    float t = smoothstep(0.0, 1.0, progress), wide = abs(cos(t * 3.14159));
    vec2 p = uv - 0.5;
    float depth = 1.0 + p.x * 0.7 * sin(t * 3.14159) * (t < 0.5 ? 1.0 : -1.0);
    vec2 q = vec2(p.x / max(wide, 0.001), p.y * depth) + 0.5;
    if (q.x < 0.0 || q.x > 1.0 || q.y < 0.0 || q.y > 1.0) return vec4(0.0, 0.0, 0.0, 1.0);
    return vec4((t < 0.5 ? from(q) : to(q)).rgb * (0.4 + 0.6 * wide), 1.0);
})"},
    {"spectrum", "Color rush", R"(
vec4 transition(vec2 uv) {
    float strength = sin(3.14159 * progress) * 0.3;
    vec4 a = vec4(0.0), b = vec4(0.0);
    vec3 all = vec3(0.0);
    for (int i = 0; i < 12; i++) {
        float n = float(i) / 11.0;
        vec3 tint = clamp(vec3(1.5 - 3.0 * n, 1.5 - abs(n - 0.5) * 3.0, 3.0 * n - 1.5), 0.0, 1.0);
        all += tint;
        vec2 p = 0.5 + (uv - 0.5) * (1.0 - strength * n);
        a += from(p) * vec4(tint, 1.0);
        b += to(p) * vec4(tint, 1.0);
    }
    vec4 mixed = mix(a, b, smoothstep(0.35, 0.65, progress));
    return vec4(mixed.rgb / all, 1.0);
})"},
    {"film", "Film roll", R"(
vec4 transition(vec2 uv) {
    float t = progress < 0.5 ? 4.0 * progress * progress * progress : 1.0 - pow(2.0 - 2.0 * progress, 3.0) / 2.0;
    float y = uv.y + t * 3.0, page = floor(y), blur = sin(3.14159 * progress) * 0.08;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 10; i++) {
        float row = y + (float(i) / 9.0 - 0.5) * blur, which = floor(row);
        vec2 p = vec2(uv.x, row - which);
        sum += mod(which, 2.0) < 0.5 ? from(p) : to(p);
    }
    return sum / 10.0;
})"},
    {"ink", "Ink", R"(
float cloud(vec2 p) {
    float sum = 0.0, weight = 0.5;
    for (int i = 0; i < 4; i++) {
        vec2 cell = floor(p), f = fract(p);
        f = f * f * (3.0 - 2.0 * f);
        sum += weight * mix(mix(noise(cell), noise(cell + vec2(1.0, 0.0)), f.x), mix(noise(cell + vec2(0.0, 1.0)), noise(cell + 1.0), f.x), f.y);
        p = p * 2.03 + 7.0;
        weight *= 0.5;
    }
    return sum;
}
vec4 transition(vec2 uv) {
    vec2 p = uv * vec2(aspect, 1.0);
    float spread = cloud(p * 4.0) * 0.7 + distance(uv, vec2(0.5)) * 0.8;
    float wet = smoothstep(0.0, 0.05, progress * 1.4 - spread);
    float rim = wet * (1.0 - smoothstep(0.05, 0.2, progress * 1.4 - spread));
    return vec4(mix(from(uv).rgb, to(uv).rgb, wet) * (1.0 - 0.6 * rim), 1.0);
})"},
};

}  // namespace

std::span<const TransitionEntry> transitions() { return kTransitions; }
const TransitionEntry* findTransition(std::string_view id) { return findEntry(transitions(), id); }

}  // namespace kortavo::render
