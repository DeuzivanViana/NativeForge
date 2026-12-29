#include "gl/shaders.h"

#include "gl/objects.h"

namespace kortavo::gl {
namespace {

constexpr std::string_view kHeader = R"(#version 300 es
precision highp float;
in vec2 uv;
out vec4 color;
)";

// What the entries of render/catalog.h may use.
constexpr std::string_view kTools = R"(
uniform float time, aspect;
uniform vec2 size;
float noise(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float lumaOf(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
)";

std::string joined(std::initializer_list<std::string_view> parts) {
    std::string all;
    for (const std::string_view part : parts) all += part;
    return all;
}

}  // namespace

const std::string_view kQuadVertex = R"(#version 300 es
uniform vec2 center, extent;  // in canvas heights; the extent is half the size
uniform float angle, aspect;
uniform vec2 more;  // how much is drawn beyond the edges, as a part of the size
uniform vec2 tilt;  // into the depth, around the lying and the standing axis
out vec2 uv;
void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec2 p = (corner * 2.0 - 1.0) * extent * (1.0 + more);
    float depth = p.y * sin(tilt.x) + p.x * sin(tilt.y);
    p *= cos(tilt.yx);
    // Seen from one and a half canvas heights away.
    float w = max(1.0 + depth / 1.5, 0.1);
    p = center * w + vec2(p.x * cos(angle) - p.y * sin(angle), p.x * sin(angle) + p.y * cos(angle));
    uv = 0.5 + (corner - 0.5) * (1.0 + more);
    gl_Position = vec4(p.x * 2.0 / aspect, p.y * 2.0, 0.0, w);
})";

const std::string_view kCanvasVertex = R"(#version 300 es
uniform float upsideDown;
out vec2 uv;
void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    uv = corner;
    gl_Position = vec4(corner.x * 2.0 - 1.0, (corner.y * 2.0 - 1.0) * (upsideDown > 0.5 ? -1.0 : 1.0), 0.0, 1.0);
})";

std::string importShader(bool external) {
    constexpr std::string_view kBody = R"(
uniform int quarterTurns;  // clockwise
uniform vec2 used;
void main() {
    vec2 p = uv;
    for (int i = 0; i < quarterTurns; i++) p = vec2(p.y, 1.0 - p.x);
    color = texture(picture, p * used);
})";
    if (!external) return joined({kHeader, "uniform sampler2D picture;", kBody});
    std::string source = joined({kHeader, "uniform samplerExternalOES picture;", kBody});
    // Extensions come right after the version.
    source.insert(source.find('\n') + 1, "#extension GL_OES_EGL_image_external_essl3 : require\n");
    return source;
}

std::string copyShader() { return joined({kHeader, R"(
uniform sampler2D picture;
uniform float opacity, ground;
void main() {
    color = texture(picture, uv) * opacity;
    color.rgb += ground * (1.0 - color.a);
})"}); }

std::string blurShader() {
    return joined({kHeader, R"(
uniform sampler2D picture;
uniform vec2 reach;  // one step
void main() {
    vec4 sum = texture(picture, uv) * 0.1964;
    sum += (texture(picture, uv + reach * 1.411) + texture(picture, uv - reach * 1.411)) * 0.2969;
    sum += (texture(picture, uv + reach * 3.294) + texture(picture, uv - reach * 3.294)) * 0.0945;
    sum += (texture(picture, uv + reach * 5.176) + texture(picture, uv - reach * 5.176)) * 0.0104;
    color = sum;
})"});
}

std::string layerShader() {
    return joined({kHeader, kTools, R"(
uniform sampler2D picture;
uniform vec4 crop;       // left, top, width, height
uniform vec2 flip;       // 1 where it is mirrored
uniform float opacity, blur, shown;  // blur: how far it reaches, in canvas heights
uniform float melts;     // 1: a blur goes over the edges of the picture and is empty beyond them
uniform float ground;     // 1: white where there is nothing, for the darker of two
uniform vec2 shape;      // width and height of what is seen, in canvas heights

uniform float exposure, contrast, saturation, temperature, tint, highlights, shadows, fade, vignette, sharpness, grain;
uniform vec3 lift, gamma, gain;
uniform float gradeContrast, gradeSaturation, gradeAmount;

uniform int maskShape;   // 0: none
uniform vec4 maskPlace;  // x, y, size, angle
uniform float maskFeather, maskInverted;

uniform vec3 key;
uniform vec2 keyReach;   // 0: no green screen

uniform vec4 hold;       // x, y, angle and zoom: moves the picture under its edges, to stand still
uniform float whole;     // width by height of all of the picture

vec2 toPicture(vec2 p) {
    vec2 at = crop.xy + mix(p, 1.0 - p, flip) * crop.zw;
    if (hold.w <= 1.0) return at;
    vec2 middle = (at - 0.5) * vec2(whole, 1.0) / hold.w;
    float c = cos(hold.z), s = sin(hold.z);
    return (vec2(middle.x * c - middle.y * s, middle.x * s + middle.y * c) + hold.xy) / vec2(whole, 1.0) + 0.5;
}
vec4 at(vec2 p) { return texture(picture, toPicture(clamp(p, 0.0, 1.0))); }

vec4 sampled() {
    if (blur > 0.0) {
        // Each pixel turns the samples another way: without it, their pattern would be seen.
        vec4 sum = vec4(0.0);
        float weight = 0.0, turn = noise(gl_FragCoord.xy) * 6.28319;
        for (int i = 0; i < 40; i++) {
            float r = sqrt((float(i) + 0.5) / 40.0), a = float(i) * 2.39996 + turn, w = exp(-2.5 * r * r);
            vec2 p = uv + vec2(cos(a), sin(a)) * r * blur / shape;
            vec2 inside = step(vec2(0.0), p) * step(p, vec2(1.0));
            sum += at(p) * w * mix(1.0, inside.x * inside.y, melts);
            weight += w;
        }
        return sum / weight;
    }
    vec4 c = at(uv);
    if (sharpness > 0.0) {
        vec2 e = 1.2 / size;
        vec4 around = (at(uv + vec2(e.x, 0.0)) + at(uv - vec2(e.x, 0.0)) + at(uv + vec2(0.0, e.y)) + at(uv - vec2(0.0, e.y))) / 4.0;
        c.rgb = clamp(c.rgb + (c.rgb - around.rgb) * sharpness * 2.5, 0.0, c.a);
    }
    return c;
}

vec3 adjusted(vec3 c) {
    c *= exp2(exposure * 1.6);
    c *= vec3(1.0 + temperature * 0.22, 1.0 - tint * 0.14, 1.0 - temperature * 0.22);
    float light = lumaOf(c);
    c += c * highlights * 0.7 * smoothstep(0.35, 1.0, light);
    c += shadows * 0.32 * (1.0 - smoothstep(0.0, 0.55, light)) * (0.25 + c);
    c = (c - 0.5) * (contrast < 0.0 ? 1.0 + contrast * 0.7 : 1.0 + contrast * 1.1) + 0.5;
    c = mix(vec3(lumaOf(c)), c, saturation < 0.0 ? 1.0 + saturation : 1.0 + saturation * 1.4);
    return mix(c, c * 0.72 + 0.16, fade);
}

vec3 graded(vec3 c) {
    vec3 g = pow(max(c * gain + lift, 0.0), 1.0 / gamma);
    g = (g - 0.5) * gradeContrast + 0.5;
    g = mix(vec3(lumaOf(g)), g, gradeSaturation);
    return mix(c, g, gradeAmount);
}

float box(vec2 p, vec2 b) { vec2 d = abs(p) - b; return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0); }
float heart(vec2 p) {
    p = vec2(abs(p.x), 0.55 - p.y) / 1.05;
    if (p.x + p.y > 1.0) return length(p - vec2(0.25, 0.75)) - 0.35355;
    vec2 a = p - vec2(0.0, 1.0), b = p - 0.5 * max(p.x + p.y, 0.0);
    return sqrt(min(dot(a, a), dot(b, b))) * sign(p.x - p.y);
}
float star(vec2 p) {
    float a = mod(atan(p.x, -p.y) + 0.628318, 1.256637) - 0.628318;
    vec2 q = length(p) * vec2(cos(a), abs(sin(a)));
    vec2 tip = vec2(0.95, 0.0), dent = 0.42 * vec2(0.809017, 0.587785), edge = dent - tip;
    vec2 d = q - tip;
    return (d.x * edge.y - d.y * edge.x) / length(edge) * -1.0;
}

float masked() {
    if (maskShape == 0) return 1.0;
    vec2 p = (uv * 2.0 - 1.0 - maskPlace.xy) * vec2(shape.x / shape.y, 1.0);
    float s = sin(maskPlace.w), k = cos(maskPlace.w), much = max(maskPlace.z, 0.01);
    p = vec2(p.x * k + p.y * s, -p.x * s + p.y * k);
    float d;
    if (maskShape == 1) d = p.y;
    else if (maskShape == 2) d = abs(p.y) - much * 0.6;
    else if (maskShape == 3) d = length(p) - much;
    else if (maskShape == 4) d = box(p, vec2(much * 1.2, much * 0.8)) ;
    else if (maskShape == 5) d = heart(p / much) * much;
    else d = star(p / much) * much;
    float soft = maskFeather * 0.5 + fwidth(p.y);
    float inside = 1.0 - smoothstep(-soft, soft, d);
    return mix(inside, 1.0 - inside, maskInverted);
}

void main() {
    vec4 c = sampled();
    vec3 rgb = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);
    float alpha = c.a;
    if (keyReach.x > 0.0) {
        // Compares colors without their brightness: shadows on the green stay green.
        const mat3x2 chroma = mat3x2(-0.169, 0.5, -0.331, -0.419, 0.5, -0.081);
        float apart = distance(chroma * rgb, chroma * key);
        alpha *= smoothstep(keyReach.x, keyReach.x + max(keyReach.y, 0.005), apart);
        // Takes the reflection of the green off what stays.
        float spill = 1.0 - smoothstep(keyReach.x, keyReach.x + keyReach.y + 0.25, apart);
        rgb = mix(rgb, vec3(lumaOf(rgb)), spill * 0.8);
    }
    rgb = graded(clamp(adjusted(rgb), 0.0, 1.0));
    if (vignette > 0.0) rgb *= 1.0 - vignette * smoothstep(0.35, 0.95, length((uv - 0.5) * vec2(1.25)));
    if (grain > 0.0) rgb += (noise(floor(uv * size) + fract(time) * 97.0) - 0.5) * grain * 0.35;
    // Smooth edges for pictures that are turned.
    vec2 edge = min(uv, 1.0 - uv) / max(fwidth(uv), vec2(1e-6));
    if (blur == 0.0 || melts == 0.0) alpha *= clamp(min(edge.x, edge.y) + 0.5, 0.0, 1.0);
    alpha *= masked() * (shown > 1.0 ? 1.0 : 1.0 - step(shown, uv.x)) * opacity;
    color = vec4(clamp(rgb, 0.0, 1.0) * alpha + ground * (1.0 - alpha), alpha);
})"});
}

std::string effectShader(const render::EffectEntry& effect) {
    return joined({kHeader, kTools, R"(
uniform sampler2D picture;
uniform float amount, dial1, dial2, dial3, left;
uniform vec3 ink;
uniform vec2 middle, extent;
vec4 at(vec2 p) { return texture(picture, p); }
vec4 seen(vec2 p) {
    vec2 inside = step(vec2(0.0), p) * step(p, vec2(1.0));
    return at(p) * inside.x * inside.y;
}
vec2 towards(float degrees_) { return vec2(cos(radians(degrees_)) / aspect, sin(radians(degrees_))); }
vec2 turnedAround(vec2 p, float angle, vec2 around) {
    vec2 q = (p - around) * vec2(aspect, 1.0);
    return around + vec2(q.x * cos(angle) - q.y * sin(angle), q.x * sin(angle) + q.y * cos(angle)) / vec2(aspect, 1.0);
}
vec2 turned(vec2 p, float angle) { return turnedAround(p, angle, middle); }
float cloud(vec2 p) {
    float sum = 0.0, weight = 0.53;
    for (int i = 0; i < 4; i++) {
        vec2 cell = floor(p), f = fract(p);
        f = f * f * (3.0 - 2.0 * f);
        sum += weight * mix(mix(noise(cell), noise(cell + vec2(1.0, 0.0)), f.x), mix(noise(cell + vec2(0.0, 1.0)), noise(cell + 1.0), f.x), f.y);
        p = p * 2.03 + 7.0;
        weight *= 0.5;
    }
    return sum;
}
// The ray through `p`, from one and a half canvas heights away, meets the leaning picture.
vec4 inSpace(vec2 p, float back, float aside) {
    vec3 ray = vec3((p - middle) * vec2(aspect, 1.0), 1.5);
    vec3 across = vec3(cos(aside), 0.0, sin(aside)), down = vec3(-sin(back) * sin(aside), cos(back), sin(back) * cos(aside));
    vec3 normal = cross(across, down);
    float facing = dot(ray, normal);
    if (abs(facing) < 0.001) return vec4(0.0);
    vec3 hit = ray * (1.5 * normal.z / facing) - vec3(0.0, 0.0, 1.5);
    return hit.z < -1.4 ? vec4(0.0) : seen(middle + vec2(dot(hit, across), dot(hit, down)) / vec2(aspect, 1.0));
}
)", effect.code,
                   "\nvoid main() { color = effect(uv); }"});
}

std::string transitionShader(const render::TransitionEntry& transition) {
    return joined({kHeader, kTools, R"(
uniform sampler2D before, after;
uniform float progress;
vec4 from(vec2 p) { return texture(before, p); }
vec4 to(vec2 p) { return texture(after, p); }
)", transition.code, "\nvoid main() { color = transition(uv); }"});
}

// A word or a letter of a text, cut out of its picture.
std::string pieceShader() {
    return joined({kHeader, R"(
uniform sampler2D picture;
uniform vec4 part;  // left, top, width, height
uniform float opacity, shown;
uniform vec2 blur;
void main() {
    vec4 sum = vec4(0.0);
    int count = blur.x > 0.0 ? 16 : 1;
    for (int i = 0; i < count; i++) {
        float r = count == 1 ? 0.0 : sqrt((float(i) + 0.5) / 16.0), a = float(i) * 2.39996;
        vec2 p = part.xy + (uv + vec2(cos(a), sin(a)) * r * blur) * part.zw;
        vec2 inside = step(part.xy, p) * step(p, part.xy + part.zw);
        sum += textureLod(picture, p, count == 1 ? 0.0 : 1.0) * inside.x * inside.y;
    }
    color = sum / float(count) * opacity;
})"});
}

// One copy of a shape: fill, glow and line, from the distance to its outline.
std::string shapeShader() {
    return joined({kHeader, "const int kWide = ", std::to_string(Texture::kNumbersWide), R"(;
uniform vec2 extent;            // half the size of the picture, in canvas heights
// Lines from one point to another: those around what is filled, one texel each, and those that are drawn, with a second
// texel for how far along the outline their ends are. Only those that matter for this band of the picture.
uniform highp sampler2D edges;
uniform int areaFrom, areaCount, lineFrom, lineCount, fill;  // fill: as timeline::Fill
uniform bool hasArea, hasLine;
uniform vec4 first, second, strokeColor;
uniform vec2 direction;         // of the gradient
uniform float stroke, dash, glow, glowReach;

// To the edge of the area, negative inside.
vec4 number(int i) { return texelFetch(edges, ivec2(i % kWide, i / kWide), 0); }

float toArea(vec2 p) {
    float nearest = 1e6, side = 1.0;
    for (int i = areaFrom; i < areaFrom + areaCount; i++) {
        vec4 ends = number(i);
        vec2 last = ends.xy, here = ends.zw, edge = last - here, w = p - here;
        vec2 away = w - edge * clamp(dot(w, edge) / max(dot(edge, edge), 1e-12), 0.0, 1.0);
        nearest = min(nearest, dot(away, away));
        bvec3 crossed = bvec3(p.y >= here.y, p.y < last.y, edge.x * w.y > edge.y * w.x);
        if (all(crossed) || !any(crossed)) side = -side;
    }
    return side * sqrt(nearest);
}

// To the middle of the line, and how far along it that is.
vec2 toLine(vec2 p) {
    vec2 best = vec2(1e6, 0.0);
    for (int i = 0; i < lineCount; i++) {
        vec4 ends = number(lineFrom + 2 * i);
        vec2 edge = ends.zw - ends.xy, w = p - ends.xy;
        float t = clamp(dot(w, edge) / max(dot(edge, edge), 1e-12), 0.0, 1.0);
        vec2 away = w - edge * t;
        float d = dot(away, away);
        if (d < best.x) {
            vec4 along = number(lineFrom + 2 * i + 1);
            best = vec2(d, mix(along.x, along.y, t));
        }
    }
    return vec2(sqrt(best.x), best.y);
}

vec4 over(vec4 top, vec4 under) { return top + under * (1.0 - top.a); }
vec4 ink(vec4 c, float amount) { return vec4(c.rgb, 1.0) * c.a * amount; }

void main() {
    vec2 p = (uv * 2.0 - 1.0) * extent;
    float pixel = max(fwidth(p.y), 1e-6), nearest = 1e6;
    color = vec4(0.0);
    if (hasArea) {
        float d = toArea(p);
        nearest = d;
        vec4 c = first;
        vec2 inside = extent - glowReach * glow - stroke * 0.5;
        if (fill == 2) c = mix(first, second, clamp(0.5 + 0.5 * dot(p, direction) / dot(abs(direction), inside), 0.0, 1.0));
        else if (fill == 3) c = mix(first, second, clamp(length(p / inside), 0.0, 1.0));
        color = ink(c, clamp(0.5 - d / pixel, 0.0, 1.0));
    }
    if (hasLine) {
        vec2 found = toLine(p);
        float radius = stroke * 0.5, d = found.x - radius;
        if (dash > 0.0) {
            float beside = abs(mod(found.y, dash * 2.0) - dash) - max(dash * 0.5 - radius, 0.0);
            d = length(vec2(max(beside, 0.0), found.x)) - min(radius, dash * 0.5);
        }
        nearest = min(nearest, d);
        color = over(ink(strokeColor, clamp(0.5 - d / pixel, 0.0, 1.0)), color);
    }
    if (glow > 0.0) {
        float far = clamp(max(nearest, 0.0) / (glowReach * glow), 0.0, 1.0);
        color = over(color, ink(hasLine ? strokeColor : first, 0.75 * (1.0 - far) * (1.0 - far)));
    }
})"});
}

std::string patternShader(const render::PatternEntry& pattern) {
    return joined({kHeader, kTools, "uniform vec3 first, second;\n", pattern.code, "\nvoid main() { color = vec4(clamp(pattern(uv), 0.0, 1.0), 1.0); }"});
}

}  // namespace kortavo::gl
