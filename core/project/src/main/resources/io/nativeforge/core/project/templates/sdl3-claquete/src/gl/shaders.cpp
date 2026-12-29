#include "gl/shaders.h"

namespace claquete::gl {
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
out vec2 uv;
void main() {
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec2 p = (corner * 2.0 - 1.0) * extent;
    p = center + vec2(p.x * cos(angle) - p.y * sin(angle), p.x * sin(angle) + p.y * cos(angle));
    uv = corner;
    gl_Position = vec4(p.x * 2.0 / aspect, p.y * 2.0, 0.0, 1.0);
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
uniform float opacity, blur, shown;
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

vec2 toPicture(vec2 p) { return crop.xy + mix(p, 1.0 - p, flip) * crop.zw; }
vec4 at(vec2 p) { return texture(picture, toPicture(clamp(p, 0.0, 1.0))); }

vec4 sampled() {
    if (blur > 0.0) {
        vec4 sum = vec4(0.0);
        for (int i = 0; i < 28; i++) {
            float r = sqrt((float(i) + 0.5) / 28.0) * 0.06 * blur, a = float(i) * 2.39996;
            sum += at(uv + vec2(cos(a), sin(a)) * r / shape);
        }
        return sum / 28.0;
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
    alpha *= clamp(min(edge.x, edge.y) + 0.5, 0.0, 1.0);
    alpha *= masked() * (1.0 - step(shown, uv.x)) * opacity;
    color = vec4(clamp(rgb, 0.0, 1.0) * alpha + ground * (1.0 - alpha), alpha);
})"});
}

std::string effectShader(const render::EffectEntry& effect) {
    return joined({kHeader, kTools, "uniform sampler2D picture; uniform float amount; vec4 at(vec2 p) { return texture(picture, p); }\n", effect.code,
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

std::string shapeShader(const render::ShapeEntry& shape) {
    return joined({kHeader, kTools, "uniform vec4 fill;\n", shape.code, R"(
void main() {
    float d = shape(uv * 2.0 - 1.0);
    float inside = 1.0 - smoothstep(-1.0, 1.0, d / max(fwidth(d), 1e-6));
    color = vec4(fill.rgb, 1.0) * fill.a * inside;
})"});
}

std::string patternShader(const render::PatternEntry& pattern) {
    return joined({kHeader, kTools, "uniform vec3 first, second;\n", pattern.code, "\nvoid main() { color = vec4(clamp(pattern(uv), 0.0, 1.0), 1.0); }"});
}

}  // namespace claquete::gl
