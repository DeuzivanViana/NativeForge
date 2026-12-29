#include "render/catalog.h"
#include "render/find_entry.h"

namespace freecut::render {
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
    {"speed", "Speed lines", R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float ray = floor((atan(p.y, p.x) / 6.283185 + 0.5) * 140.0), tick = floor(time * 14.0);
    float reach = 0.32 + 0.3 * noise(vec2(ray, tick + 3.0));
    float line = step(0.62, noise(vec2(ray, tick))) * smoothstep(reach, reach + 0.25, length(p));
    vec4 color = at(0.5 + (uv - 0.5) * (1.0 - 0.02 * amount * sin(time * 20.0)));
    return vec4(mix(color.rgb, vec3(color.a), line * amount), color.a);
})"},
    {"sweep", "Motion blur", R"(
vec4 effect(vec2 uv) {
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 20; i++) sum += at(uv + vec2((float(i) / 19.0 - 0.5) * 0.16 * amount, 0.0));
    return sum / 20.0;
})"},
    {"tilt", "Miniature", R"(
vec4 effect(vec2 uv) {
    float reach = smoothstep(0.1, 0.45, abs(uv.y - 0.5)) * 0.022 * amount;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 24; i++) {
        float r = sqrt((float(i) + 0.5) / 24.0), angle = float(i) * 2.39996;
        sum += at(uv + vec2(cos(angle) / aspect, sin(angle)) * r * reach);
    }
    vec4 color = sum / 24.0;
    return vec4(clamp(mix(vec3(lumaOf(color.rgb)), color.rgb, 1.0 + 0.45 * amount), 0.0, color.a), color.a);
})"},
    {"frost", "Frosted glass", R"(
vec4 effect(vec2 uv) {
    vec2 cell = uv * size / 3.0;
    return at(uv + (vec2(noise(floor(cell)), noise(floor(cell) + 41.0)) - 0.5) * 0.05 * amount);
})"},
    {"swirl", "Swirl", R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float turn = (1.0 - smoothstep(0.0, 0.5, length(p))) * amount * 5.0 * sin(time * 0.8);
    p = vec2(p.x * cos(turn) - p.y * sin(turn), p.x * sin(turn) + p.y * cos(turn));
    return at(0.5 + p / vec2(aspect, 1.0));
})"},
    {"ripple", "Drop in water", R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float r = length(p), wave = sin(r * 60.0 - time * 9.0) * exp(-r * 3.0) * 0.018 * amount;
    vec4 color = at(uv + p / max(r, 0.001) * wave);
    return vec4(clamp(color.rgb + wave * 9.0 * color.a, 0.0, color.a), color.a);
})"},
    {"echo", "Echo", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    for (int i = 1; i < 5; i++) {
        float n = float(i), zoom = 1.0 - n * 0.09 * amount * (0.7 + 0.3 * sin(time * 3.0));
        color = max(color, at(0.5 + (uv - 0.5) * zoom) * (0.8 - n * 0.15) * amount);
    }
    return color;
})"},
    {"tiles", "Many screens", R"(
vec4 effect(vec2 uv) {
    float count = 1.0 + floor(amount * 3.0 + 0.5);
    return at(fract(uv * count));
})"},
    {"rain", "Rain", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float wet = 0.0;
    for (int layer = 1; layer <= 3; layer++) {
        float n = float(layer), cells = 40.0 + n * 30.0;
        vec2 p = vec2(uv.x * aspect * cells + uv.y * 6.0, uv.y * (2.2 + n * 0.5) - time * (4.5 - n * 0.8));
        float column = floor(p.x), y = fract(p.y + noise(vec2(column, n)));
        wet += step(0.72, noise(vec2(column, n * 9.0))) * smoothstep(0.35, 0.5, y) * smoothstep(0.56, 0.5, y) * smoothstep(0.5, 0.2, abs(fract(p.x) - 0.5)) / n;
    }
    vec3 grey = mix(color.rgb, vec3(lumaOf(color.rgb)) * vec3(0.8, 0.9, 1.05), 0.45 * amount);
    return vec4(clamp(grey + wet * 0.55 * amount * color.a, 0.0, color.a), color.a);
})"},
    {"sparkle", "Sparkle", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float light = 0.0;
    for (int layer = 0; layer < 2; layer++) {
        vec2 p = uv * vec2(aspect, 1.0) * (7.0 + float(layer) * 6.0), cell = floor(p);
        vec2 q = fract(p) - 0.25 - 0.5 * vec2(noise(cell + 3.0), noise(cell + 17.0));
        float shine = pow(max(0.0, sin(time * (2.0 + 3.0 * noise(cell)) + noise(cell + 9.0) * 6.283)), 6.0) * step(0.55, noise(cell + 29.0));
        light += shine * (0.004 / (abs(q.x * q.y) * 14.0 + dot(q, q) + 0.002)) * smoothstep(0.5, 0.0, length(q));
    }
    return vec4(clamp(color.rgb + vec3(1.0, 0.93, 0.78) * min(light, 1.0) * amount * color.a, 0.0, color.a), color.a);
})"},
    {"screen", "Old screen", R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * 2.0;
    p *= 1.0 + dot(p, p) * 0.06 * amount;
    vec2 q = 0.5 + p * 0.5;
    vec2 inside = step(vec2(0.0), q) * step(q, vec2(1.0));
    vec4 color = at(q) * mix(1.0, inside.x * inside.y, step(0.01, amount));
    float column = mod(floor(q.x * size.x / 2.0), 3.0);
    vec3 stripe = vec3(column == 0.0 ? 1.25 : 0.85, column == 1.0 ? 1.25 : 0.85, column == 2.0 ? 1.25 : 0.85);
    float row = 0.82 + 0.18 * sin(q.y * size.y * 1.57);
    return vec4(clamp(mix(color.rgb, color.rgb * stripe * row * 1.15, amount), 0.0, color.a), color.a);
})"},
    {"sketch", "Pencil", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 e = 1.6 / size;
    float light = lumaOf(color.rgb);
    float gx = lumaOf(at(uv + vec2(e.x, 0.0)).rgb) - lumaOf(at(uv - vec2(e.x, 0.0)).rgb);
    float gy = lumaOf(at(uv + vec2(0.0, e.y)).rgb) - lumaOf(at(uv - vec2(0.0, e.y)).rgb);
    vec2 p = uv * size;
    float hatch = 1.0;
    if (light < 0.6) hatch -= 0.22 * step(0.6, fract((p.x + p.y) / 7.0));
    if (light < 0.35) hatch -= 0.28 * step(0.6, fract((p.x - p.y) / 7.0));
    float paper = 0.95 + 0.05 * noise(p + floor(time * 8.0));
    float drawn = clamp(1.0 - length(vec2(gx, gy)) * 5.0, 0.0, 1.0) * hatch * paper;
    return vec4(mix(color.rgb, vec3(0.98, 0.96, 0.92) * drawn * color.a, amount), color.a);
})"},
    {"heat", "Heat camera", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float t = lumaOf(color.rgb) * 1.05;
    vec3 heat = vec3(smoothstep(0.15, 0.6, t), smoothstep(0.45, 0.95, t), 0.62 * sin(clamp(t * 1.9, 0.0, 1.0) * 3.14159) + smoothstep(0.85, 1.05, t));
    return vec4(mix(color.rgb, heat * color.a, amount), color.a);
})"},
    {"negative", "Negative", "vec4 effect(vec2 uv) { vec4 color = at(uv); return vec4(mix(color.rgb, color.a - color.rgb, amount), color.a); }"},
    {"duotone", "Two inks", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec3 inks = mix(vec3(0.11, 0.07, 0.32), vec3(1.0, 0.78, 0.55), smoothstep(0.05, 0.9, lumaOf(color.rgb)));
    return vec4(mix(color.rgb, inks * color.a, amount), color.a);
})"},
    {"bars", "Cinema bars", R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float bar = 0.16 * amount;
    return uv.y < bar || uv.y > 1.0 - bar ? vec4(0.0, 0.0, 0.0, color.a) : color;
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

std::span<const EffectEntry> effects() { return kEffects; }
const EffectEntry* findEffect(std::string_view id) { return findEntry(effects(), id); }
std::span<const TransitionEntry> transitions() { return kTransitions; }
const TransitionEntry* findTransition(std::string_view id) { return findEntry(transitions(), id); }

}  // namespace freecut::render
