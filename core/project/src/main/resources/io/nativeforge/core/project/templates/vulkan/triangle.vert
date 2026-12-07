#version 450
layout(push_constant) uniform Push { float angle; float aspect; } push;
layout(location = 0) out vec3 color;
const vec2 positions[3] = vec2[](vec2(0.0, -0.6), vec2(0.55, 0.45), vec2(-0.55, 0.45));
const vec3 colors[3] = vec3[](vec3(0.88, 0.42, 0.46), vec3(0.6, 0.8, 0.47), vec3(0.38, 0.69, 0.94));
void main() {
    vec2 p = positions[gl_VertexIndex];
    float c = cos(push.angle), s = sin(push.angle);
    p = vec2(c * p.x - s * p.y, s * p.x + c * p.y);
    gl_Position = vec4(p.x / push.aspect, p.y, 0.0, 1.0);
    color = colors[gl_VertexIndex];
}
