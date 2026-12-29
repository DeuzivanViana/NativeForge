#include "render/catalog.h"
#include "render/find_entry.h"

namespace kortavo::render {
namespace {

constexpr EffectEntry kEffects[] = {
    {"blur", "Blur", EffectGroup::Blur, {}, std::nullopt, R"(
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
    {"zoom-blur", "Rush", EffectGroup::Blur, {{{"Across", -0.5f, 0.5f, 0}, {"Down", -0.5f, 0.5f, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 sum = vec4(0.0);
    vec2 middle_ = middle + vec2(dial1, dial2);
    float shift = noise(uv * size) / 16.0;
    for (int i = 0; i < 16; i++) sum += at(middle_ + (uv - middle_) * (1.0 - amount * 0.3 * (float(i) / 16.0 + shift)));
    return sum / 16.0;
})"},
    {"shake", "Shake", EffectGroup::Move, {{{"Speed", 1, 40, 18, DialKind::Number}, {"Turn", 0, 1, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float tick = floor(time * dial1);
    vec2 jump = vec2(noise(vec2(tick, 1.0)), noise(vec2(tick, 2.0))) - 0.5;
    vec2 p = turned(uv, (noise(vec2(tick, 6.0)) - 0.5) * amount * dial2);
    return at(0.5 + (p - 0.5) * (1.0 - amount * (0.06 + 0.3 * dial2)) + jump * amount * 0.06);
})"},
    {"beat", "Heartbeat", EffectGroup::Move, {{{"Speed", 0.2f, 6, 1.6f, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float t = fract(time * dial1);
    float pulse = exp(-t * 7.0) + 0.6 * exp(-abs(t - 0.28) * 14.0);
    return at(middle + (uv - middle) * (1.0 - amount * 0.18 * pulse));
})"},
    {"split", "Color split", EffectGroup::Light, {{{"Direction", -180, 180, 0, DialKind::Angle}, {"Trembles", 0, 1, 0.3f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 shift = towards(dial1) * amount * 0.0444 * (1.0 - dial2 + dial2 * sin(time * 5.0));
    vec4 middle = at(uv), left = at(uv - shift), right = at(uv + shift);
    return vec4(left.r, middle.g, right.b, max(middle.a, max(left.a, right.a)));
})"},
    {"glitch", "Glitch", EffectGroup::Warp, {{{"Speed", 1, 30, 12, DialKind::Number}, {"Stripes", 9, 120, 40, DialKind::Number}, {"Colors", 0, 4, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float tick = floor(time * dial1);
    float row = floor(uv.y * mix(8.0, dial2, noise(vec2(tick, 3.0))));
    float hit = step(1.0 - amount * 0.45, noise(vec2(row, tick)));
    float shift = (noise(vec2(tick, row + 9.0)) - 0.5) * 0.25 * hit * amount;
    float apart = amount * dial3 * 0.012 * (1.0 + 3.0 * hit);
    vec4 middle = at(uv + vec2(shift, 0.0));
    return vec4(at(uv + vec2(shift + apart, 0.0)).r, middle.g, at(uv + vec2(shift - apart, 0.0)).b, middle.a);
})"},
    {"tape", "Video tape", EffectGroup::Light, {{{"Wobble", 0, 5, 1}, {"Grain", 0, 3, 1}, {"Speed", 0, 4, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float wobble = (noise(vec2(floor(uv.y * 240.0), floor(time * 24.0))) - 0.5) * 0.006 * dial1;
    float band = smoothstep(0.03, 0.0, abs(fract(uv.y - time * 0.12 * dial3) - 0.5)) * 0.03;
    vec2 p = uv + vec2((wobble + band) * amount, 0.0);
    vec4 color = at(p);
    color.r = mix(color.r, at(p + vec2(0.006, 0.0)).r, amount);
    color.b = mix(color.b, at(p - vec2(0.006, 0.0)).b, amount);
    float lines = 1.0 - amount * 0.18 * (0.5 + 0.5 * sin(uv.y * size.y * 1.6));
    float grain = (noise(uv * size + time * 61.0) - 0.5) * 0.16 * amount * dial2;
    color.rgb = mix(color.rgb, vec3(lumaOf(color.rgb)), amount * 0.25) * lines + grain * color.a;
    return color;
})"},
    {"film", "Old film", EffectGroup::Light, {{{"Scratches", 0, 4, 1}, {"Sepia", 0, 1, 1}, {"Speed", 2, 30, 16, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float tick = floor(time * dial3);
    vec2 jump = vec2(noise(vec2(tick, 1.0)) - 0.5, noise(vec2(tick, 5.0)) - 0.5) * 0.008 * amount;
    vec4 color = at(uv + jump);
    vec3 sepia = lumaOf(color.rgb) * mix(vec3(1.0), vec3(1.08, 0.94, 0.72), dial2);
    float scratch = smoothstep(0.0016, 0.0, abs(uv.x - noise(vec2(tick, 7.0)))) * step(0.6, noise(vec2(tick, 8.0)));
    float dirt = step(0.9985, noise(floor(uv * size / 5.0) + tick));
    float flicker = 1.0 - 0.14 * noise(vec2(tick, 4.0));
    vec3 aged = sepia * flicker + (scratch * 0.35 * dial1 - dirt * 0.5 * dial1) * color.a;
    aged += (noise(uv * size + tick) - 0.5) * 0.14 * color.a;
    return vec4(max(mix(color.rgb, aged, amount), 0.0), color.a);
})"},
    {"leak", "Light leak", EffectGroup::Light, {{{"Speed", 0, 5, 1}, {"Size", 0.3f, 3, 1}}}, Color{255, 140, 38}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 place = vec2(0.5 + 0.6 * sin(time * 0.7 * dial1), 0.3 + 0.4 * cos(time * 0.5 * dial1));
    float warm = exp(-2.8 / dial2 * distance(uv * vec2(aspect, 1.0), place * vec2(aspect, 1.0)));
    float pink = exp(-3.2 / dial2 * distance(uv, vec2(1.0) - place * vec2(1.0, 0.6)));
    vec3 light = (ink * warm + vec3(1.0, 0.2, 0.45) * pink) * amount * color.a;
    return vec4(color.rgb + light - color.rgb * light, color.a);
})"},
    {"bloom", "Dream glow", EffectGroup::Light, {{{"Radius", 0.2f, 4, 1}, {"From light", 0, 0.9f, 0.35f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec3 glow = vec3(0.0);
    for (int i = 0; i < 24; i++) {
        float r = sqrt((float(i) + 0.5) / 24.0) * 0.045 * dial1, angle = float(i) * 2.39996;
        vec3 near = at(uv + vec2(cos(angle) / aspect, sin(angle)) * r).rgb;
        glow += near * smoothstep(dial2, max(0.95, dial2 + 0.05), lumaOf(near));
    }
    glow *= amount * 2.2 / 24.0;
    return vec4(color.rgb + glow - color.rgb * glow, color.a);
})"},
    {"pixels", "Pixels", EffectGroup::Warp, {{{"Width", 0.25f, 4, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 cells = vec2(aspect, 1.0) * mix(220.0, 24.0, amount) * vec2(1.0 / dial1, 1.0);
    return at((floor(uv * cells) + 0.5) / cells);
})"},
    {"dots", "Halftone", EffectGroup::Pattern, {{{"Direction", -90, 90, 30, DialKind::Angle}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float c = cos(radians(dial1)), s = sin(radians(dial1));
    vec2 grid = mat2(c, s, -s, c) * (uv * vec2(aspect, 1.0)) * mix(200.0, 70.0, amount);
    vec2 cell = floor(grid) + 0.5;
    vec4 color = at(mat2(c, -s, s, c) * cell / mix(200.0, 70.0, amount) / vec2(aspect, 1.0));
    float dot_ = smoothstep(0.08, -0.08, distance(grid, cell) - sqrt(lumaOf(color.rgb)) * 0.72);
    return mix(at(uv), vec4(color.rgb * 1.25 * dot_, color.a), min(1.0, amount * 3.0));
})"},
    {"comic", "Comic", EffectGroup::Edge, {{{"Colors", 2, 16, 5, DialKind::Count}, {"Lines", 0, 3, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 e = 1.2 / size * (size.y / 1080.0 + 0.5);
    float gx = lumaOf(at(uv + vec2(e.x, 0.0)).rgb) - lumaOf(at(uv - vec2(e.x, 0.0)).rgb);
    float gy = lumaOf(at(uv + vec2(0.0, e.y)).rgb) - lumaOf(at(uv - vec2(0.0, e.y)).rgb);
    vec4 color = at(uv);
    vec3 flat_ = floor(color.rgb * dial1 + 0.5) / dial1;
    vec3 drawn = mix(vec3(lumaOf(flat_)), flat_, 1.5) * (1.0 - smoothstep(0.08, 0.22, length(vec2(gx, gy)) * dial2));
    return vec4(clamp(mix(color.rgb, drawn, amount), 0.0, color.a), color.a);
})"},
    {"neon", "Neon edges", EffectGroup::Edge, {{{"Thickness", 0.5f, 6, 1.5f, DialKind::Number}, {"Speed", 0, 3, 0.2f, DialKind::Number}, {"Picture", 0, 1, 0.12f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 e = dial1 / size;
    vec3 gx = at(uv + vec2(e.x, 0.0)).rgb - at(uv - vec2(e.x, 0.0)).rgb;
    vec3 gy = at(uv + vec2(0.0, e.y)).rgb - at(uv - vec2(0.0, e.y)).rgb;
    vec4 color = at(uv);
    float edge = clamp(length(vec2(lumaOf(abs(gx)), lumaOf(abs(gy)))) * 6.0, 0.0, 1.0);
    vec3 hue = 0.5 + 0.5 * cos(6.283 * (uv.x + uv.y * 0.5 - time * dial2 + vec3(0.0, 0.33, 0.67)));
    return vec4(mix(color.rgb, color.rgb * dial3 + hue * edge * color.a, amount), color.a);
})"},
    {"mirror", "Mirror", EffectGroup::Repeat, {{{"Direction", -180, 180, 0, DialKind::Angle}, {"Place", -0.5f, 0.5f, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 way = towards(dial1) * vec2(aspect, 1.0), p = (uv - middle) * vec2(aspect, 1.0);
    float over_ = max(dot(p, way) - dial2, 0.0);
    vec2 folded = middle + (p - 2.0 * over_ * way) / vec2(aspect, 1.0);
    return mix(at(uv), at(folded), step(0.01, amount));
})"},
    {"kaleidoscope", "Kaleidoscope", EffectGroup::Repeat, {{{"Slices", 3, 32, 8, DialKind::Count}, {"Speed", -3, 3, 0.25f, DialKind::Number}, {"Size", 0.3f, 3, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float slice = 6.283185 / dial1, angle = mod(atan(p.y, p.x) + time * dial2, slice);
    angle = abs(angle - slice / 2.0);
    vec2 folded = vec2(cos(angle), sin(angle)) * length(p) / dial3 / vec2(aspect, 1.0);
    return mix(at(uv), at(0.5 + folded), amount);
})"},
    {"lens", "Fisheye", EffectGroup::Warp, {}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * 2.0;
    float r = length(p) / 1.4142;
    return at(0.5 + p * 0.5 * mix(1.0, 0.45 + 0.55 * r * r, amount));
})"},
    {"wave", "Under water", EffectGroup::Warp, {{{"Waves", 0.2f, 5, 1}, {"Speed", 0, 5, 1}, {"Blue", 0, 1, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 shift = vec2(sin(uv.y * 18.0 * dial1 + time * 3.0 * dial2), cos(uv.x * 14.0 * dial1 + time * 2.4 * dial2)) * 0.014 * amount;
    vec4 color = at(0.5 + (uv - 0.5) * (1.0 - 0.03 * amount) + shift);
    return vec4(color.rgb * mix(vec3(1.0), vec3(0.8, 1.02, 1.1), amount * dial3), color.a);
})"},
    {"strobe", "Strobe", EffectGroup::Light, {{{"Speed", 0.5f, 20, 7, DialKind::Number}}}, Color{255, 255, 255}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float flash = step(0.5, fract(time * dial1)) * amount;
    return vec4(mix(color.rgb, ink * color.a, flash * 0.85), color.a);
})"},
    {"snow", "Snow", EffectGroup::Pattern, {{{"Size", 0.4f, 3, 1}, {"Speed", 0, 4, 1}, {"Wind", -3, 3, 0}}}, Color{255, 255, 255}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float white = 0.0;
    for (int layer = 1; layer <= 3; layer++) {
        float depth = float(layer), cells = (6.0 + depth * 5.0) / dial1;
        vec2 p = uv * vec2(aspect, 1.0) * cells + vec2(sin(time * 0.6 + depth) * 0.7 - time * dial3, -time * dial2 * (3.6 / depth + 1.0));
        vec2 cell = floor(p);
        vec2 flake = 0.25 + 0.5 * vec2(noise(cell + depth), noise(cell + depth * 7.0));
        white += smoothstep(0.16, 0.02, distance(fract(p), flake)) * step(0.45, noise(cell * 1.7 + depth)) / (0.6 + depth * 0.4);
    }
    white = min(white, 1.0) * amount;
    return vec4(mix(color.rgb, ink * color.a, white), color.a);
})"},
    {"night", "Night vision", EffectGroup::Light, {{{"Grain", 0, 3, 1}, {"Dark edge", 0, 1, 0.7f}}}, Color{31, 255, 71}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float light = pow(lumaOf(color.rgb), 0.7) + (noise(uv * size + time * 53.0) - 0.5) * 0.22 * dial1;
    light *= 1.0 - dial2 * smoothstep(0.35, 0.75, distance(uv, vec2(0.5)));
    return vec4(max(mix(color.rgb, ink * light * color.a, amount), 0.0), color.a);
})"},
    {"speed", "Speed lines", EffectGroup::Pattern, {{{"Lines", 20, 300, 140, DialKind::Count}, {"Middle", 0, 0.8f, 0.32f}, {"Speed", 1, 30, 14, DialKind::Number}}}, Color{255, 255, 255}, R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * vec2(aspect, 1.0);
    float ray = floor((atan(p.y, p.x) / 6.283185 + 0.5) * dial1), tick = floor(time * dial3);
    float reach = dial2 + 0.3 * noise(vec2(ray, tick + 3.0));
    float line = step(0.62, noise(vec2(ray, tick))) * smoothstep(reach, reach + 0.25, length(p));
    vec4 color = at(0.5 + (uv - 0.5) * (1.0 - 0.02 * amount * sin(time * 20.0)));
    return vec4(mix(color.rgb, ink * color.a, line * amount), color.a);
})"},
    {"sweep", "Motion blur", EffectGroup::Blur, {{{"Direction", -180, 180, 0, DialKind::Angle}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 20; i++) sum += at(uv + towards(dial1) * (float(i) / 19.0 - 0.5) * 0.28 * amount);
    return sum / 20.0;
})"},
    {"tilt", "Miniature", EffectGroup::Blur, {{{"Place", 0, 1, 0.5f}, {"Sharp part", 0, 0.5f, 0.1f}, {"Colors", 0, 1, 0.45f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float reach = smoothstep(dial2, dial2 + 0.35, abs(uv.y - dial1)) * 0.022 * amount;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 24; i++) {
        float r = sqrt((float(i) + 0.5) / 24.0), angle = float(i) * 2.39996;
        sum += at(uv + vec2(cos(angle) / aspect, sin(angle)) * r * reach);
    }
    vec4 color = sum / 24.0;
    return vec4(clamp(mix(vec3(lumaOf(color.rgb)), color.rgb, 1.0 + dial3 * amount), 0.0, color.a), color.a);
})"},
    {"frost", "Frosted glass", EffectGroup::Blur, {{{"Grain", 1, 24, 3, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 cell = uv * size / dial1 / max(size.y / 720.0, 0.2);
    return at(uv + (vec2(noise(floor(cell)), noise(floor(cell) + 41.0)) - 0.5) * 0.05 * amount);
})"},
    {"swirl", "Swirl", EffectGroup::Warp, {{{"Swings", 0, 5, 0.8f, DialKind::Number}, {"Radius", 0.1f, 1.2f, 0.5f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - middle) * vec2(aspect, 1.0);
    float turn = (1.0 - smoothstep(0.0, dial2, length(p))) * amount * 5.0 * (dial1 < 0.01 ? 1.0 : sin(time * dial1));
    p = vec2(p.x * cos(turn) - p.y * sin(turn), p.x * sin(turn) + p.y * cos(turn));
    return at(middle + p / vec2(aspect, 1.0));
})"},
    {"ripple", "Drop in water", EffectGroup::Warp, {{{"Waves", 10, 150, 60, DialKind::Number}, {"Speed", 0, 30, 9, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - middle) * vec2(aspect, 1.0);
    float r = length(p), wave = sin(r * dial1 - time * dial2) * exp(-r * 3.0) * 0.018 * amount;
    vec4 color = at(uv + p / max(r, 0.001) * wave);
    return vec4(clamp(color.rgb + wave * 9.0 * color.a, 0.0, color.a), color.a);
})"},
    {"echo", "Echo", EffectGroup::Repeat, {{{"Copies", 1, 8, 4, DialKind::Count}, {"Speed", 0, 10, 3, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    for (int i = 1; i <= int(dial1); i++) {
        float n = float(i), zoom = 1.0 - n * 0.09 * amount * (0.7 + 0.3 * sin(time * dial2));
        color = max(color, at(middle + (uv - middle) * zoom) * (0.8 - n * 0.6 / dial1) * amount);
    }
    return color;
})"},
    {"tiles", "Many screens", EffectGroup::Repeat, {{{"Gap", 0, 0.4f, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float count = 1.0 + floor(amount * 3.0 + 0.5);
    vec2 cell = (fract(uv * count) - 0.5) / (1.0 - dial1) + 0.5;
    return seen(cell);
})"},
    {"rain", "Rain", EffectGroup::Pattern, {{{"Speed", 0, 3, 1}, {"Wind", -4, 4, 1}, {"Gray", 0, 1, 0.45f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float wet = 0.0;
    for (int layer = 1; layer <= 3; layer++) {
        float n = float(layer), cells = 40.0 + n * 30.0;
        vec2 p = vec2(uv.x * aspect * cells + uv.y * 6.0 * dial2, uv.y * (2.2 + n * 0.5) - time * dial1 * (4.5 - n * 0.8));
        float column = floor(p.x), y = fract(p.y + noise(vec2(column, n)));
        wet += step(0.72, noise(vec2(column, n * 9.0))) * smoothstep(0.35, 0.5, y) * smoothstep(0.56, 0.5, y) * smoothstep(0.5, 0.2, abs(fract(p.x) - 0.5)) / n;
    }
    vec3 grey = mix(color.rgb, vec3(lumaOf(color.rgb)) * vec3(0.8, 0.9, 1.05), dial3 * amount);
    return vec4(clamp(grey + wet * 0.55 * amount * color.a, 0.0, color.a), color.a);
})"},
    {"sparkle", "Sparkle", EffectGroup::Light, {{{"Size", 0.4f, 3, 1}, {"Speed", 0, 4, 1}}}, Color{255, 237, 199}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float light = 0.0;
    for (int layer = 0; layer < 2; layer++) {
        vec2 p = uv * vec2(aspect, 1.0) * (7.0 + float(layer) * 6.0) / dial1, cell = floor(p);
        vec2 q = fract(p) - 0.25 - 0.5 * vec2(noise(cell + 3.0), noise(cell + 17.0));
        float shine = pow(max(0.0, sin(time * dial2 * (2.0 + 3.0 * noise(cell)) + noise(cell + 9.0) * 6.283)), 6.0) * step(0.55, noise(cell + 29.0));
        light += shine * (0.004 / (abs(q.x * q.y) * 14.0 + dot(q, q) + 0.002)) * smoothstep(0.5, 0.0, length(q));
    }
    return vec4(clamp(color.rgb + ink * min(light, 1.0) * amount * color.a, 0.0, color.a), color.a);
})"},
    {"screen", "Old screen", EffectGroup::Pattern, {{{"Bend", 0, 5, 1}, {"Lines", 0, 1, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) * 2.0;
    p *= 1.0 + dot(p, p) * 0.06 * amount * dial1;
    vec2 q = 0.5 + p * 0.5;
    vec2 inside = step(vec2(0.0), q) * step(q, vec2(1.0));
    vec4 color = at(q) * mix(1.0, inside.x * inside.y, step(0.01, amount));
    float column = mod(floor(q.x * size.x / 2.0), 3.0);
    vec3 stripe = vec3(column == 0.0 ? 1.25 : 0.85, column == 1.0 ? 1.25 : 0.85, column == 2.0 ? 1.25 : 0.85);
    float row = 0.82 + 0.18 * sin(q.y * size.y * 1.57);
    return vec4(clamp(mix(color.rgb, color.rgb * mix(vec3(1.0), stripe * row * 1.15, dial2), amount), 0.0, color.a), color.a);
})"},
    {"sketch", "Pencil", EffectGroup::Edge, {{{"Lines", 0, 3, 1}, {"Shading", 0, 2, 1}}}, Color{0, 0, 0}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 e = 1.6 / size;
    float light = lumaOf(color.rgb);
    float gx = lumaOf(at(uv + vec2(e.x, 0.0)).rgb) - lumaOf(at(uv - vec2(e.x, 0.0)).rgb);
    float gy = lumaOf(at(uv + vec2(0.0, e.y)).rgb) - lumaOf(at(uv - vec2(0.0, e.y)).rgb);
    vec2 p = uv * size;
    float hatch = 1.0;
    if (light < 0.6) hatch -= 0.22 * dial2 * step(0.6, fract((p.x + p.y) / 7.0));
    if (light < 0.35) hatch -= 0.28 * dial2 * step(0.6, fract((p.x - p.y) / 7.0));
    float paper = 0.95 + 0.05 * noise(p + floor(time * 8.0));
    float drawn = clamp(1.0 - length(vec2(gx, gy)) * 5.0 * dial1, 0.0, 1.0) * hatch * paper;
    return vec4(mix(color.rgb, mix(ink, vec3(0.98, 0.96, 0.92), drawn) * color.a, amount), color.a);
})"},
    {"heat", "Heat camera", EffectGroup::Light, {{{"Range", 0.3f, 2, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float t = lumaOf(color.rgb) * 1.05 * dial1;
    vec3 heat = vec3(smoothstep(0.15, 0.6, t), smoothstep(0.45, 0.95, t), 0.62 * sin(clamp(t * 1.9, 0.0, 1.0) * 3.14159) + smoothstep(0.85, 1.05, t));
    return vec4(mix(color.rgb, heat * color.a, amount), color.a);
})"},
    {"negative", "Negative", EffectGroup::Light, {}, std::nullopt, "vec4 effect(vec2 uv) { vec4 color = at(uv); return vec4(mix(color.rgb, color.a - color.rgb, amount), color.a); }"},
    {"duotone", "Two inks", EffectGroup::Light, {{{"Contrast", 0, 0.45f, 0.05f}}}, Color{255, 199, 140}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec3 inks = mix(vec3(0.11, 0.07, 0.32), ink, smoothstep(dial1, 0.95 - dial1, lumaOf(color.rgb)));
    return vec4(mix(color.rgb, inks * color.a, amount), color.a);
})"},
    {"bars", "Cinema bars", EffectGroup::Pattern, {{{"Upright", 0, 1, 0}}}, Color{0, 0, 0}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float bar = 0.16 * amount;
    float place = dial1 > 0.5 ? uv.x : uv.y;
    return place < bar || place > 1.0 - bar ? vec4(ink * color.a, color.a) : color;
})"},
    {"tint", "Tint", EffectGroup::Light, {{{"Keeps light", 0, 1, 1}}}, Color{127, 176, 160}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec3 dyed = mix(ink, ink * lumaOf(color.rgb) * 1.6 / max(color.a, 0.001), dial1);
    return vec4(mix(color.rgb, clamp(dyed, 0.0, 1.0) * color.a, amount), color.a);
})"},
    {"hue", "Hue shift", EffectGroup::Light, {{{"Turn", -180, 180, 60, DialKind::Angle}, {"Speed", -2, 2, 0, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float angle = radians(dial1) + time * dial2 * 6.28319;
    vec3 axis = vec3(0.57735);
    vec3 turned_ = color.rgb * cos(angle) + cross(axis, color.rgb) * sin(angle) + axis * dot(axis, color.rgb) * (1.0 - cos(angle));
    return vec4(mix(color.rgb, clamp(turned_, 0.0, color.a), amount), color.a);
})"},
    {"posterize", "Few colors", EffectGroup::Light, {{{"Steps", 2, 16, 4, DialKind::Count}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec3 few = floor(color.rgb / max(color.a, 0.001) * dial1) / max(dial1 - 1.0, 1.0);
    return vec4(mix(color.rgb, min(few, 1.0) * color.a, amount), color.a);
})"},
    {"threshold", "Black and ink", EffectGroup::Light, {{{"From light", 0, 1, 0.45f}, {"Soft", 0, 0.5f, 0.02f}}}, Color{255, 255, 255}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float light = smoothstep(dial1 - dial2 - 0.002, dial1 + dial2 + 0.002, lumaOf(color.rgb) / max(color.a, 0.001));
    return vec4(mix(color.rgb, ink * light * color.a, amount), color.a);
})"},
    {"shine", "Shine", EffectGroup::Light, {{{"Speed", 0.05f, 2, 0.5f, DialKind::Number}, {"Width", 0.02f, 0.6f, 0.12f}, {"Direction", -90, 90, 25, DialKind::Angle}}}, Color{255, 255, 255}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 p = (uv - middle) / max(extent, vec2(0.02));
    float place = dot(p, vec2(cos(radians(dial3)), sin(radians(dial3)))), run = (fract(time * dial1) - 0.5) * (4.0 + 4.0 * dial2);
    float light = smoothstep(dial2 * 2.0, 0.0, abs(place - run)) * amount * color.a;
    return vec4(color.rgb + ink * light - color.rgb * ink * light, color.a);
})"},
    {"flicker", "Flicker", EffectGroup::Light, {{{"Speed", 1, 30, 10, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float tick = time * dial1;
    float light = mix(noise(vec2(floor(tick), 2.0)), noise(vec2(floor(tick) + 1.0, 2.0)), smoothstep(0.0, 1.0, fract(tick)));
    vec4 color = at(uv);
    return vec4(color.rgb * (1.0 - amount * light), color.a);
})"},
    {"outline", "Outline", EffectGroup::Edge, {{{"Width", 0, 1, 0.25f}, {"Soft", 0, 1, 0.05f}}}, Color{255, 255, 255}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float reach = 0.001 + dial1 * 0.05, most = 0.0;
    for (int ring = 1; ring <= 3; ring++) {
        for (int i = 0; i < 24; i++) {
            float angle = float(i) * 0.261799 + float(ring) * 0.09, r = float(ring) / 3.0;
            float there = at(uv + vec2(cos(angle) / aspect, sin(angle)) * reach * r).a;
            most = max(most, there * mix(1.0, 1.0 - r * 0.9, dial2));
        }
    }
    return color + vec4(ink, 1.0) * most * amount * (1.0 - color.a);
})"},
    {"outer-glow", "Glow around", EffectGroup::Edge, {{{"Reach", 0.05f, 2, 0.6f}}}, Color{255, 214, 120}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float sum = 0.0, total = 0.0, turn = noise(uv * size) * 6.28319;
    for (int i = 0; i < 48; i++) {
        float r = sqrt((float(i) + 0.5) / 48.0), angle = float(i) * 2.39996 + turn, weight = exp(-2.5 * r * r);
        sum += at(uv + vec2(cos(angle) / aspect, sin(angle)) * r * dial1 * 0.12).a * weight;
        total += weight;
    }
    float glow = clamp(sum / total * 1.8, 0.0, 1.0) * amount;
    return color + vec4(ink, 1.0) * glow * (1.0 - color.a);
})"},
    {"shadow", "Shadow", EffectGroup::Edge, {{{"Direction", -180, 180, 50, DialKind::Angle}, {"Distance", 0, 1, 0.15f}, {"Soft", 0, 1, 0.3f}}}, Color{0, 0, 0}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 from = uv - towards(dial1) * dial2 * 0.2;
    float sum = 0.0, turn = noise(uv * size) * 6.28319;
    for (int i = 0; i < 28; i++) {
        float r = sqrt((float(i) + 0.5) / 28.0), angle = float(i) * 2.39996 + turn;
        sum += at(from + vec2(cos(angle) / aspect, sin(angle)) * r * dial3 * 0.06).a;
    }
    return color + vec4(ink, 1.0) * sum / 28.0 * amount * (1.0 - color.a);
})"},
    {"long-shadow", "Long shadow", EffectGroup::Edge, {{{"Direction", -180, 180, 45, DialKind::Angle}, {"Length", 0, 1, 0.3f}, {"Fades", 0, 1, 0.4f}}}, Color{20, 30, 40}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 way = towards(dial1) * dial2 * 0.5;
    float most = 0.0;
    for (int i = 1; i <= 64; i++) {
        float far = float(i) / 64.0;
        most = max(most, at(uv - way * far).a * (1.0 - far * dial3));
    }
    return color + vec4(ink, 1.0) * most * amount * (1.0 - color.a);
})"},
    {"spin-blur", "Turning blur", EffectGroup::Blur, {{{"Across", -0.5f, 0.5f, 0}, {"Down", -0.5f, 0.5f, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 around = middle + vec2(dial1, dial2);
    vec4 sum = vec4(0.0);
    float shift = noise(uv * size) - 0.5;
    for (int i = 0; i < 24; i++) sum += at(turnedAround(uv, ((float(i) + shift) / 23.0 - 0.5) * amount * 0.7, around));
    return sum / 24.0;
})"},
    {"bulge", "Bulge", EffectGroup::Warp, {{{"Radius", 0.05f, 1.2f, 0.45f}, {"Across", -0.5f, 0.5f, 0}, {"Down", -0.5f, 0.5f, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 around = middle + vec2(dial2, dial3), p = (uv - around) * vec2(aspect, 1.0);
    float inside = 1.0 - smoothstep(0.0, dial1, length(p));
    return at(around + (uv - around) * (1.0 - 0.75 * amount * inside));
})"},
    {"pinch", "Pinch", EffectGroup::Warp, {{{"Radius", 0.05f, 1.2f, 0.6f}, {"Across", -0.5f, 0.5f, 0}, {"Down", -0.5f, 0.5f, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 around = middle + vec2(dial2, dial3), p = (uv - around) * vec2(aspect, 1.0);
    float r = length(p) / dial1;
    return r >= 1.0 ? at(uv) : at(around + (uv - around) * mix(1.0, pow(max(r, 0.0001), -0.7 * amount), 1.0 - r));
})"},
    {"turbulence", "Turbulence", EffectGroup::Warp, {{{"Size", 0.1f, 3, 1}, {"Speed", 0, 4, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = uv * vec2(aspect, 1.0) * 6.0 / dial1, move = vec2(time * 0.5, time * 0.37) * dial2;
    vec2 shift = vec2(cloud(p + move), cloud(p + 31.0 - move)) - 0.5;
    return at(uv + shift * 0.18 * amount / vec2(aspect, 1.0));
})"},
    {"zigzag", "Zigzag", EffectGroup::Warp, {{{"Teeth", 2, 80, 20, DialKind::Count}, {"Speed", -4, 4, 0, DialKind::Number}, {"Direction", -90, 90, 0, DialKind::Angle}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 way = vec2(cos(radians(dial3)), sin(radians(dial3))), p = uv * vec2(aspect, 1.0);
    float tooth = abs(fract(dot(p, vec2(-way.y, way.x)) * dial1 * 0.5 + time * dial2) - 0.5) * 2.0 - 0.5;
    return at(uv + towards(dial3) * tooth * amount * 0.12);
})"},
    {"fog", "Fog", EffectGroup::Pattern, {{{"Size", 0.2f, 4, 1}, {"Speed", 0, 4, 1}, {"Dense", 0, 1, 0.5f}}}, Color{235, 240, 245}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 p = uv * vec2(aspect, 1.0) * 3.0 / dial1 + vec2(time * 0.15 * dial2, 0.0);
    float fog = cloud(p + cloud(p * 1.7 - time * 0.08 * dial2));
    fog = smoothstep(0.75 - dial3 * 0.75, 1.0 - dial3 * 0.35, fog) * amount;
    return vec4(mix(color.rgb, ink * color.a, fog), color.a);
})"},
    {"grid", "Grid", EffectGroup::Pattern, {{{"Cells", 2, 60, 12, DialKind::Count}, {"Lines", 0.01f, 0.5f, 0.06f}, {"Speed", -3, 3, 0, DialKind::Number}}}, Color{127, 176, 160}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    vec2 p = uv * vec2(aspect, 1.0) * dial1 + time * dial3, beside = 0.5 - abs(fract(p) - 0.5), pixel = vec2(dial1 / size.y);
    vec2 line = 1.0 - smoothstep(vec2(dial2 * 0.5), dial2 * 0.5 + pixel, beside);
    return vec4(mix(color.rgb, ink * color.a, max(line.x, line.y) * amount), color.a);
})"},
    {"turn-3d", "Turn in space", EffectGroup::Depth, {{{"Back", -80, 80, 0, DialKind::Angle}, {"Aside", -80, 80, 45, DialKind::Angle}, {"Swings", 0, 3, 0, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float swing = dial3 < 0.01 ? 1.0 : sin(time * dial3 * 6.28319);
    return inSpace(uv, radians(dial1) * amount * swing, radians(dial2) * amount * swing);
})"},
    {"flip-3d", "Card flip", EffectGroup::Depth, {{{"Speed", -3, 3, 0.5f, DialKind::Number}, {"Upright", 0, 1, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float angle = time * dial1 * 6.28319 * amount;
    return dial2 > 0.5 ? inSpace(uv, 0.0, angle) : inSpace(uv, angle, 0.0);
})"},
    {"wiggle", "Wiggle", EffectGroup::Move, {{{"Speed", 0.2f, 12, 3, DialKind::Number}, {"Turn", 0, 1, 0.3f}, {"Size", 0, 1, 0}}}, std::nullopt, R"(
float wander(float which) {
    float t = time * dial1;
    return mix(noise(vec2(floor(t), which)), noise(vec2(floor(t) + 1.0, which)), smoothstep(0.0, 1.0, fract(t))) * 2.0 - 1.0;
}
vec4 effect(vec2 uv) {
    vec2 p = uv - vec2(wander(1.0) / aspect, wander(2.0)) * 0.1 * amount;
    p = turned(p, -wander(3.0) * amount * dial2 * 0.8);
    return seen(middle + (p - middle) / (1.0 + wander(4.0) * amount * dial3 * 0.6));
})"},
    {"swing", "Swing", EffectGroup::Move, {{{"Speed", 0.1f, 5, 1, DialKind::Number}, {"Angle", 0, 90, 20, DialKind::Angle}, {"Hangs", 0, 1, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 nail = middle - vec2(0.0, extent.y * dial3);
    return seen(turnedAround(uv, -sin(time * dial1 * 6.28319) * radians(dial2) * amount, nail));
})"},
    {"spin", "Spin", EffectGroup::Move, {{{"Speed", -3, 3, 0.25f, DialKind::Number}, {"Begins at", -180, 180, 0, DialKind::Angle}}}, std::nullopt, R"(
vec4 effect(vec2 uv) { return seen(turned(uv, -(time * dial1 * 6.28319 * amount + radians(dial2)))); })"},
    {"float", "Float", EffectGroup::Move, {{{"Speed", 0.1f, 4, 0.5f, DialKind::Number}, {"Direction", -180, 180, 90, DialKind::Angle}, {"Distance", 0, 1, 0.2f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) { return seen(uv - towards(dial2) * sin(time * dial1 * 6.28319) * dial3 * 0.3 * amount); })"},
    {"conveyor", "Conveyor", EffectGroup::Repeat, {{{"Speed", -2, 2, 0.3f, DialKind::Number}, {"Direction", -180, 180, 0, DialKind::Angle}, {"Size", 0.1f, 1, 1}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = (uv - 0.5) / dial3 - towards(dial2) * vec2(aspect, 1.0) * time * dial1 * amount + 0.5;
    return at(fract(p));
})"},
    {"radial", "Circle of copies", EffectGroup::Repeat, {{{"Copies", 2, 16, 6, DialKind::Count}, {"Radius", 0, 0.6f, 0.28f}, {"Speed", -1, 1, 0, DialKind::Number}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 sum = vec4(0.0);
    for (int i = 0; i < int(dial1); i++) {
        float angle = float(i) / dial1 * 6.28319 + time * dial3 * 6.28319;
        vec2 p = turned(uv, -angle) + vec2(0.0, dial2 * amount);
        vec4 copy_ = seen(p);
        sum += copy_ * (1.0 - sum.a);
    }
    return sum;
})"},
    {"trail", "Row of copies", EffectGroup::Repeat, {{{"Copies", 1, 16, 5, DialKind::Count}, {"Direction", -180, 180, 35, DialKind::Angle}, {"Step", 0, 1, 0.2f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 sum = vec4(0.0);
    for (int i = 0; i <= int(dial1); i++) {
        vec4 copy_ = seen(uv - towards(dial2) * dial3 * 0.25 * float(i)) * (i == 0 ? 1.0 : amount * (1.0 - float(i) / (dial1 + 1.0)));
        sum += copy_ * (1.0 - sum.a);
    }
    return sum;
})"},
    {"luma-key", "Light key", EffectGroup::Key, {{{"From light", 0, 1, 0.25f}, {"Soft", 0, 1, 0.15f}, {"The dark stays", 0, 1, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    float kept = smoothstep(dial1, dial1 + dial2 + 0.002, lumaOf(color.rgb) / max(color.a, 0.001));
    if (dial3 > 0.5) kept = 1.0 - kept;
    return color * mix(1.0, kept, amount);
})"},
    {"color-key", "Color key", EffectGroup::Key, {{{"Reach", 0, 1, 0.3f}, {"Soft", 0, 1, 0.1f}, {"Only this color", 0, 1, 0}}}, Color{0, 200, 60}, R"(
vec4 effect(vec2 uv) {
    vec4 color = at(uv);
    const mat3x2 chroma = mat3x2(-0.169, 0.5, -0.331, -0.419, 0.5, -0.081);
    float apart = distance(chroma * (color.rgb / max(color.a, 0.001)), chroma * ink);
    float kept = smoothstep(dial1, dial1 + dial2 * 0.5 + 0.005, apart);
    if (dial3 > 0.5) kept = 1.0 - kept;
    return color * mix(1.0, kept, amount);
})"},
    {"spotlight", "Spotlight", EffectGroup::Key, {{{"Radius", 0.02f, 1.2f, 0.35f}, {"Soft", 0, 1, 0.2f}, {"Wanders", 0, 1, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 place = middle + vec2(sin(time * 0.9) / aspect, cos(time * 1.3) * 0.6) * 0.5 * dial3;
    float far = length((uv - place) * vec2(aspect, 1.0));
    return at(uv) * (1.0 - amount * smoothstep(dial1, dial1 + dial2 * 0.5 + 0.003, far));
})"},
    {"fade", "Fade in and out", EffectGroup::Opacity, {{{"In", 0, 5, 0.6f, DialKind::Seconds}, {"Out", 0, 5, 0.6f, DialKind::Seconds}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float in_ = smoothstep(0.0, max(dial1, 0.001), time + 0.001), out_ = smoothstep(0.0, max(dial2, 0.001), left);
    return at(uv) * mix(1.0, in_ * out_, amount);
})"},
    {"blink", "Blink", EffectGroup::Opacity, {{{"Speed", 0.2f, 15, 2, DialKind::Number}, {"Seen", 0.05f, 0.95f, 0.5f}, {"Soft", 0, 1, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    float t = fract(time * dial1), soft = dial3 * 0.25 + 0.001;
    float seen_ = smoothstep(0.0, soft, t) * (1.0 - smoothstep(dial2, min(dial2 + soft, 1.0), t));
    return at(uv) * mix(1.0, seen_, amount);
})"},
    {"wipe", "Wipe", EffectGroup::Opacity, {{{"Direction", -180, 180, 0, DialKind::Angle}, {"Soft", 0, 1, 0.05f}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 way = vec2(cos(radians(dial1)), sin(radians(dial1))), p = (uv - middle) / max(extent, vec2(0.01));
    float place = dot(p, way) / (abs(way.x) + abs(way.y)) * 0.5 + 0.5, soft = dial2 * 0.5 + 0.002;
    return at(uv) * smoothstep(0.0, soft, place - amount * (1.0 + soft) + soft);
})"},
    {"dissolve", "Falls to pieces", EffectGroup::Opacity, {{{"Pieces", 5, 200, 40, DialKind::Count}, {"Clouds", 0, 1, 0}}}, std::nullopt, R"(
vec4 effect(vec2 uv) {
    vec2 p = uv * vec2(aspect, 1.0) * dial1;
    float place = dial2 > 0.5 ? smoothstep(0.2, 0.8, cloud(p * 0.3)) : noise(floor(p));
    return at(uv) * smoothstep(0.0, 0.04, place - amount * 1.05 + 0.04);
})"},
};

constexpr std::string_view kGroups[] = {"Light", "Edge", "Blur", "Warp", "Pattern", "3D", "Move", "Repeat", "Key", "Opacity"};  // as EffectGroup

}  // namespace

std::span<const EffectEntry> effects() { return kEffects; }
const EffectEntry* findEffect(std::string_view id) { return findEntry(effects(), id); }
std::span<const std::string_view> effectGroups() { return kGroups; }

timeline::EffectUse makeEffect(std::string_view id) {
    timeline::EffectUse use;
    use.id = id;
    setStarts(use);
    if (const EffectEntry* entry = findEffect(id); entry != nullptr && entry->ink) use.color = *entry->ink;
    return use;
}

void setStarts(timeline::EffectUse& use) {
    const EffectEntry* entry = findEffect(use.id);
    for (size_t i = 0; i < use.dials.size(); i++) {
        if (!use.dials[i].isAnimated() && use.dials[i].base() == timeline::kNotSet) use.dials[i] = entry == nullptr ? 0 : entry->dials[i].start;
    }
}

}  // namespace kortavo::render
