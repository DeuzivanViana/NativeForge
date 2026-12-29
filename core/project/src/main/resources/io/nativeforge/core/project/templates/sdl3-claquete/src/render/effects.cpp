#include "render/catalog.h"
#include "render/find_entry.h"

namespace claquete::render {
namespace {

constexpr EffectEntry kEffects[] = {
    {"blur", "Blur", R"(
vec4 effect(vec2 uv) {
    vec4 sum = vec4(0.0);
    float total = 0.0, reach = amount * 0.03;
    for (int i = 0; i < 32; i++) {
        float r = sqrt((float(i) + 0.5) / 32.0), angle = float(i) * 2.39996;
        float weight = 1.0 - r * 0.6;
        sum += at(uv + vec2(cos(angle) / aspect, sin(angle)) * r * reach) * weight;
        total += weight;
    }
    return sum / total;
})"},
    {"zoom-blur", "Rush", R"(
vec4 effect(vec2 uv) {
    vec4 sum = vec4(0.0);
    float shift = noise(uv * size) / 16.0;
    for (int i = 0; i < 16; i++) sum += at(0.5 + (uv - 0.5) * (1.0 - amount * 0.3 * (float(i) / 16.0 + shift)));
    return sum / 16.0;
})"},
    {"shake", "Shake", R"(
vec4 effect(vec2 uv) {
    float tick = floor(time * 18.0);
    vec2 jump = vec2(noise(vec2(tick, 1.0)), noise(vec2(tick, 2.0))) - 0.5;
    return at(0.5 + (uv - 0.5) * (1.0 - amount * 0.06) + jump * amount * 0.06);
})"},
    {"beat", "Heartbeat", R"(
vec4 effect(vec2 uv) {
    float t = fract(time * 1.6);
    float pulse = exp(-t * 7.0) + 0.6 * exp(-abs(t - 0.28) * 14.0);
    return at(0.5 + (uv - 0.5) * (1.0 - amount * 0.18 * pulse));
})"},
    {"split", "Color split", R"(
vec4 effect(vec2 uv) {
    vec2 shift = vec2(amount * 0.025 * (0.7 + 0.3 * sin(time * 5.0)), 0.0);
    vec4 middle = at(uv), left = at(uv - shift), right = at(uv + shift);
    return vec4(left.r, middle.g, right.b, max(middle.a, max(left.a, right.a)));
})"},
    {"glitch", "Glitch", R"(
vec4 effect(vec2 uv) {
    float tick = floor(time * 12.0);
    float row = floor(uv.y * mix(8.0, 40.0, noise(vec2(tick, 3.0))));
    float hit = step(1.0 - amount * 0.45, noise(vec2(row, tick)));
    float shift = (noise(vec2(tick, row + 9.0)) - 0.5) * 0.25 * hit * amount;
    float apart = amount * 0.012 * (1.0 + 3.0 * hit);
    vec4 middle = at(uv + vec2(shift, 0.0));
    return vec4(at(uv + vec2(shift + apart, 0.0)).r, middle.g, at(uv + vec2(shift - apart, 0.0)).b, middle.a);
})"},
    {"tape", "Video tape", R"(
vec4 effect(vec2 uv) {
    float wobble = (noise(vec2(floor(uv.y * 240.0), floor(time * 24.0))) - 0.5) * 0.006;
    float band = smoothstep(0.03, 0.0, abs(fract(uv.y - time * 0.12) - 0.5)) * 0.03;
    vec2 p = uv + vec2((wobble + band) * amount, 0.0);
    vec4 color = at(p);
    color.r = mix(color.r, at(p + vec2(0.006, 0.0)).r, amount);
    color.b = mix(color.b, at(p - vec2(0.006, 0.0)).b, amount);
    float lines = 1.0 - amount * 0.18 * (0.5 + 0.5 * sin(uv.y * size.y * 1.6));
    float grain = (noise(uv * size + time * 61.0) - 0.5) * 0.16 * amount;
    color.rgb = mix(color.rgb, vec3(lumaOf(color.rgb)), amount * 0.25) * lines + grain * color.a;
    return color;
})"},
    {"film", "Old film", R"(
vec4 effect(vec2 uv) {
    float tick = floor(time * 16.0);
    vec2 jump = vec2(noise(vec2(tick, 1.0)) - 0.5, noise(vec2(tick, 5.0)) - 0.5) * 0.008 * amount;
    vec4 color = at(uv + jump);
    vec3 sepia = lumaOf(color.rgb) * vec3(1.08, 0.94, 0.72);
    float scratch = smoothstep(0.0016, 0.0, abs(uv.x - noise(vec2(tick, 7.0)))) * step(0.6, noise(vec2(tick, 8.0)));
    float dirt = step(0.9985, noise(floor(uv * size / 5.0) + tick));
    float flicker = 1.0 - 0.14 * noise(vec2(tick, 4.0));
    vec3 aged = sepia * flicker + (scratch * 0.35 - dirt * 0.5) * color.a;
    aged += (noise(uv * size + tick) - 0.5) * 0.14 * color.a;
    return vec4(max(mix(color.rgb, aged, amount), 0.0), color.a);
})"},
    {"leak", "Light leak", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 place = vec2(0.5 + 0.6 * sin(time * 0.7), 0.3 + 0.4 * cos(time * 0.5));
    float warm = exp(-2.8 * distance(uv * vec2(aspect, 1.0), place * vec2(aspect, 1.0)));
    float pink = exp(-3.2 * distance(uv, vec2(1.0) - place * vec2(1.0, 0.6)));
    vec3 light = (vec3(1.0, 0.55, 0.15) * warm + vec3(1.0, 0.2, 0.45) * pink) * amount * color.a;
    return vec4(color.rgb + light - color.rgb * light, color.a);
})"},
    {"bloom", "Dream glow", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec3 glow = vec3(0.0);
    for (int i = 0; i < 24; i++) {
        float r = sqrt((float(i) + 0.5) / 24.0) * 0.045, angle = float(i) * 2.39996;
        vec3 near = at(uv + vec2(cos(angle) / aspect, sin(angle)) * r).rgb;
        glow += near * smoothstep(0.35, 0.95, lumaOf(near));
    }
    glow *= amount * 2.2 / 24.0;
    return vec4(color.rgb + glow - color.rgb * glow, color.a);
})"},
    {"pixels", "Pixels", R"(
vec4 effect(vec2 uv) {
    vec2 cells = vec2(aspect, 1.0) * mix(220.0, 24.0, amount);
    return at((floor(uv * cells) + 0.5) / cells);
})"},
    {"dots", "Halftone", R"(
vec4 effect(vec2 uv) {
    vec2 grid = mat2(0.866, 0.5, -0.5, 0.866) * (uv * vec2(aspect, 1.0)) * mix(200.0, 70.0, amount);
    vec2 cell = floor(grid) + 0.5;
    vec4 color = at(mat2(0.866, -0.5, 0.5, 0.866) * cell / mix(200.0, 70.0, amount) / vec2(aspect, 1.0));
    float ink = smoothstep(0.08, -0.08, distance(grid, cell) - sqrt(lumaOf(color.rgb)) * 0.72);
    return mix(at(uv), vec4(color.rgb * 1.25 * ink, color.a), min(1.0, amount * 3.0));
})"},
    {"comic", "Comic", R"(
vec4 effect(vec2 uv) {
    vec2 e = 1.2 / size * (size.y / 1080.0 + 0.5);
    float gx = lumaOf(at(uv + vec2(e.x, 0.0)).rgb) - lumaOf(at(uv - vec2(e.x, 0.0)).rgb);
    float gy = lumaOf(at(uv + vec2(0.0, e.y)).rgb) - lumaOf(at(uv - vec2(0.0, e.y)).rgb);
    vec4 color = at(uv);
    vec3 flat_ = floor(color.rgb * 5.0 + 0.5) / 5.0;
    vec3 drawn = mix(vec3(lumaOf(flat_)), flat_, 1.5) * (1.0 - smoothstep(0.08, 0.22, length(vec2(gx, gy))));
    return vec4(clamp(mix(color.rgb, drawn, amount), 0.0, color.a), color.a);
})"},
    {"neon", "Neon edges", R"(
vec4 effect(vec2 uv) {
    vec2 e = 1.5 / size;
    vec3 gx = at(uv + vec2(e.x, 0.0)).rgb - at(uv - vec2(e.x, 0.0)).rgb;
    vec3 gy = at(uv + vec2(0.0, e.y)).rgb - at(uv - vec2(0.0, e.y)).rgb;
    vec4 color = at(uv);
    float edge = clamp(length(vec2(lumaOf(abs(gx)), lumaOf(abs(gy)))) * 6.0, 0.0, 1.0);
    vec3 hue = 0.5 + 0.5 * cos(6.283 * (uv.x + uv.y * 0.5 - time * 0.2 + vec3(0.0, 0.33, 0.67)));
    return vec4(mix(color.rgb, color.rgb * 0.12 + hue * edge * color.a, amount), color.a);
})"},
    {"mirror", "Mirror", R"(
vec4 effect(vec2 uv) {
    vec2 folded = vec2(0.5 - abs(uv.x - 0.5), uv.y);
    return mix(at(uv), at(folded), step(0.01, amount));
})"},
    {"kaleidoscope", "Kaleidoscope", R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float slice = 6.283185 / 8.0, angle = mod(atan(p.y, p.x) + time * 0.25, slice);
    angle = abs(angle - slice / 2.0);
    vec2 folded = vec2(cos(angle), sin(angle)) * length(p) / vec2(aspect, 1.0);
    return mix(at(uv), at(0.5 + folded), amount);
})"},
    {"lens", "Fisheye", R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * 2.0;
    float r = length(p) / 1.4142;
    return at(0.5 + p * 0.5 * mix(1.0, 0.45 + 0.55 * r * r, amount));
})"},
    {"wave", "Under water", R"(
vec4 effect(vec2 uv) {
    vec2 shift = vec2(sin(uv.y * 18.0 + time * 3.0), cos(uv.x * 14.0 + time * 2.4)) * 0.014 * amount;
    vec4 color = at(0.5 + (uv - 0.5) * (1.0 - 0.03 * amount) + shift);
    return vec4(color.rgb * mix(vec3(1.0), vec3(0.8, 1.02, 1.1), amount), color.a);
})"},
    {"strobe", "Strobe", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float flash = step(0.5, fract(time * 7.0)) * amount;
    return vec4(mix(color.rgb, vec3(color.a), flash * 0.85), color.a);
})"},
    {"snow", "Snow", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float white = 0.0;
    for (int layer = 1; layer <= 3; layer++) {
        float depth = float(layer), cells = 6.0 + depth * 5.0;
        vec2 p = uv * vec2(aspect, 1.0) * cells + vec2(sin(time * 0.6 + depth) * 0.7, -time * (3.6 / depth + 1.0));
        vec2 cell = floor(p);
        vec2 flake = 0.25 + 0.5 * vec2(noise(cell + depth), noise(cell + depth * 7.0));
        white += smoothstep(0.16, 0.02, distance(fract(p), flake)) * step(0.45, noise(cell * 1.7 + depth)) / (0.6 + depth * 0.4);
    }
    white = min(white, 1.0) * amount;
    return vec4(mix(color.rgb, vec3(color.a), white), color.a);
})"},
    {"night", "Night vision", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float light = pow(lumaOf(color.rgb), 0.7) + (noise(uv * size + time * 53.0) - 0.5) * 0.22;
    light *= 1.0 - 0.7 * smoothstep(0.35, 0.75, distance(uv, vec2(0.5)));
    return vec4(max(mix(color.rgb, vec3(0.12, 1.0, 0.28) * light * color.a, amount), 0.0), color.a);
})"},
};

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
};

}  // namespace

std::span<const EffectEntry> effects() { return kEffects; }
const EffectEntry* findEffect(std::string_view id) { return findEntry(effects(), id); }
std::span<const TransitionEntry> transitions() { return kTransitions; }
const TransitionEntry* findTransition(std::string_view id) { return findEntry(transitions(), id); }

}  // namespace claquete::render
