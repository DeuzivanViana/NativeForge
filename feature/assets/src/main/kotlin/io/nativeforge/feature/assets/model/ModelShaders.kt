package io.nativeforge.feature.assets.model

/** GLSL ES 3.0 sources of the model viewer. */
internal object ModelShaders {
    const val SURFACE_VERTEX = """#version 300 es
        uniform mat4 uMvp;
        uniform mat4 uModel;
        layout(location = 0) in vec3 aPosition;
        layout(location = 1) in vec3 aNormal;
        layout(location = 2) in vec2 aTexCoord;
        layout(location = 3) in vec4 aColor;
        out highp vec3 vPosition;
        out vec3 vNormal;
        out highp vec2 vTexCoord;
        out vec4 vColor;
        void main() {
            vPosition = (uModel * vec4(aPosition, 1.0)).xyz;
            // The model matrix only turns and scales evenly: it keeps normals right.
            vNormal = normalize(mat3(uModel) * aNormal);
            vTexCoord = aTexCoord;
            vColor = aColor;
            gl_Position = uMvp * vec4(aPosition, 1.0);
        }
    """

    /**
     * Metallic-roughness shading under a studio described by formulas (a sky, a floor and three
     * soft lights), so reflections need no environment image. Output is premultiplied by alpha.
     */
    const val SURFACE_FRAGMENT = """#version 300 es
        precision highp float;
        uniform int uMode;
        uniform vec4 uEye;          // xyz: eye (w = 1) or direction to it (w = 0, parallel projection)
        uniform vec2 uLightTurn;    // cosine and sine
        uniform float uExposure;
        uniform vec4 uBaseColor;
        uniform vec3 uEmissive;
        uniform vec2 uSurface;      // metallic, roughness
        uniform float uNormalScale; // 0: no normal map
        uniform float uOcclusion;
        uniform float uCutoff;      // 0: no holes
        uniform float uTransmission;
        uniform bool uUnlit;
        uniform bool uBlend;
        uniform sampler2D uBaseColorMap;
        uniform sampler2D uSurfaceMap;
        uniform sampler2D uNormalMap;
        uniform sampler2D uOcclusionMap;
        uniform sampler2D uEmissiveMap;
        in highp vec3 vPosition;
        in vec3 vNormal;
        in highp vec2 vTexCoord;
        in vec4 vColor;
        out vec4 fragColor;

        vec3 toLinear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }
        vec3 toSrgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, 1e-5), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }

        // Tangents come from how position and texture coordinates change on the screen, so the
        // file does not need to have them.
        vec3 mappedNormal(vec3 n) {
            vec3 dp1 = dFdx(vPosition), dp2 = dFdy(vPosition);
            vec2 duv1 = dFdx(vTexCoord), duv2 = dFdy(vTexCoord);
            vec3 r1 = cross(dp2, n), r2 = cross(n, dp1);
            vec3 t = r1 * duv1.x + r2 * duv2.x;
            vec3 b = r1 * duv1.y + r2 * duv2.y;
            float size = max(dot(t, t), dot(b, b));
            if (size < 1e-20) return n;
            vec3 m = texture(uNormalMap, vTexCoord).xyz * 2.0 - 1.0;
            m.xy *= uNormalScale;
            // glTF's green channel points to the top of the image, where v decreases.
            return normalize((t * m.x - b * m.y) * inversesqrt(size) + n * max(m.z, 0.01));
        }

        // A round soft light: its edge spreads and it dims as the surface gets rougher.
        float softLight(vec3 d, vec3 axis, float size, float rough) {
            float edge = mix(0.02, 0.75, rough);
            return smoothstep(size - edge, size + edge * 0.6, dot(d, axis)) / (1.0 + 3.0 * rough);
        }

        const vec3 KEY = vec3(0.48, 0.64, 0.60);
        const vec3 FILL = vec3(-0.86, 0.26, 0.44);
        const vec3 RIM = vec3(-0.30, 0.50, -0.81);

        vec3 studio(vec3 d, float rough) {
            float soft = 0.12 + rough * 0.8;
            vec3 c = mix(vec3(0.10, 0.095, 0.09), vec3(0.42, 0.45, 0.50), smoothstep(-soft, soft, d.y));
            c += vec3(0.16) * smoothstep(0.2, 1.0, d.y);
            c += vec3(5.2, 5.0, 4.7) * softLight(d, KEY, 0.90, rough);
            c += vec3(1.3, 1.45, 1.7) * softLight(d, FILL, 0.84, rough);
            c += vec3(2.6, 2.7, 2.9) * softLight(d, RIM, 0.88, rough);
            return c;
        }

        vec3 diffuseLight(vec3 n) {
            vec3 c = mix(vec3(0.13, 0.12, 0.115), vec3(0.42, 0.44, 0.48), n.y * 0.5 + 0.5);
            c += vec3(1.02, 0.98, 0.92) * max(dot(n, KEY), 0.0);
            c += vec3(0.20, 0.23, 0.28) * max(dot(n, FILL), 0.0);
            c += vec3(0.30, 0.31, 0.34) * max(dot(n, RIM), 0.0);
            return c;
        }

        // Karis' fit of the reflection of an even environment.
        vec3 reflectance(vec3 f0, float rough, float nv) {
            vec4 r = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
            float a = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
            vec2 ab = vec2(-1.04, 1.04) * a + r.zw;
            return f0 * ab.x + ab.y;
        }

        // Khronos PBR Neutral: keeps base colors as they are and only compresses highlights.
        vec3 toneMap(vec3 c) {
            float x = min(c.r, min(c.g, c.b));
            c -= x < 0.08 ? x - 6.25 * x * x : 0.04;
            float peak = max(c.r, max(c.g, c.b));
            const float start = 0.76;
            if (peak < start) return c;
            float d = 1.0 - start;
            float compressed = 1.0 - d * d / (peak + d - start);
            c *= compressed / peak;
            return mix(vec3(compressed), c, 1.0 / (0.15 * (peak - compressed) + 1.0));
        }

        vec3 uvColor() {
            vec2 cell = floor(vTexCoord * 16.0);
            float odd = mod(cell.x + cell.y, 2.0);
            vec2 tile = fract(cell / 16.0);
            vec3 hue = vec3(0.25 + 0.75 * tile.x, 0.25 + 0.75 * tile.y, 1.0 - 0.6 * tile.x);
            // Outside of 0..1 the texture repeats: shown darker.
            vec2 inside = step(vec2(0.0), vTexCoord) * step(vTexCoord, vec2(1.0));
            return hue * mix(0.55, 1.0, odd) * mix(0.5, 1.0, inside.x * inside.y);
        }

        void main() {
            vec4 base = uBaseColor * texture(uBaseColorMap, vTexCoord) * vec4(toLinear(vColor.rgb), vColor.a);
            if (uCutoff > 0.0 && base.a < uCutoff) discard;

            vec3 view = normalize(uEye.w > 0.5 ? uEye.xyz - vPosition : uEye.xyz);
            vec3 smoothNormal = normalize(vNormal);
            if (!gl_FrontFacing) smoothNormal = -smoothNormal;
            vec3 n = uNormalScale != 0.0 && uMode != 2 ? mappedNormal(smoothNormal) : smoothNormal;
            vec4 surface = texture(uSurfaceMap, vTexCoord);
            float metallic = clamp(uSurface.x * surface.b, 0.0, 1.0);
            float roughness = clamp(uSurface.y * surface.g, 0.0, 1.0);
            float occlusion = mix(1.0, texture(uOcclusionMap, vTexCoord).r, uOcclusion);

            if (uMode == 1) { fragColor = vec4(toSrgb(base.rgb), 1.0); return; }
            if (uMode == 3) { fragColor = vec4(n * 0.5 + 0.5, 1.0); return; }
            if (uMode == 4) { fragColor = vec4(vec3(roughness), 1.0); return; }
            if (uMode == 5) { fragColor = vec4(vec3(metallic), 1.0); return; }
            if (uMode == 6) { fragColor = vec4(vec3(occlusion), 1.0); return; }
            float facing = 0.45 + 0.55 * abs(dot(smoothNormal, view));
            if (uMode == 7) { fragColor = vec4(uvColor() * facing, 1.0); return; }
            if (uMode == 8) { fragColor = vec4((gl_FrontFacing ? vec3(0.30, 0.55, 0.95) : vec3(0.95, 0.25, 0.20)) * facing, 1.0); return; }

            if (uMode == 2) { base = vec4(vec3(0.55), 1.0); metallic = 0.0; roughness = 0.75; }
            else if (uUnlit) {
                float a = uBlend ? base.a : 1.0;
                fragColor = vec4(toSrgb(min(base.rgb * uExposure, vec3(1.0))) * a, a);
                return;
            }

            // Fine bumps far away would sparkle: they read as roughness instead.
            vec3 nx = dFdx(n), ny = dFdy(n);
            float rough2 = roughness * roughness;
            roughness = sqrt(sqrt(clamp(rough2 * rough2 + min(0.5 * (dot(nx, nx) + dot(ny, ny)), 0.18), 0.0, 1.0)));
            roughness = max(roughness, 0.03);

            float nv = clamp(abs(dot(n, view)), 0.0, 1.0);
            mat2 turn = mat2(uLightTurn.x, uLightTurn.y, -uLightTurn.y, uLightTurn.x);
            vec3 lightNormal = n;
            lightNormal.xz = turn * lightNormal.xz;
            vec3 bounce = reflect(-view, n);
            bounce.xz = turn * bounce.xz;

            vec3 f0 = mix(vec3(0.04), base.rgb, metallic);
            vec3 mirror = studio(bounce, roughness) * reflectance(f0, roughness, nv);
            // Crevices also hide the reflections, less when looking straight at them.
            mirror *= clamp(pow(nv + occlusion, exp2(-16.0 * roughness - 1.0)) - 1.0 + occlusion, 0.0, 1.0);
            vec3 matte = base.rgb * (1.0 - metallic) * diffuseLight(lightNormal) * occlusion * 0.92;

            float alpha = uBlend ? base.a * (1.0 - uTransmission * 0.85 * (1.0 - metallic)) : 1.0;
            vec3 glow = uMode == 0 ? uEmissive * texture(uEmissiveMap, vTexCoord).rgb : vec3(0.0);
            vec3 color = matte * alpha + mirror + glow;
            // Reflections on glass cover what is behind them.
            alpha = max(alpha, clamp(max(mirror.r, max(mirror.g, mirror.b)), 0.0, 1.0) * float(uBlend));
            fragColor = vec4(toSrgb(toneMap(color * uExposure)), uBlend ? alpha : 1.0);
        }
    """

    const val LINE_VERTEX = """#version 300 es
        uniform mat4 uMvp;
        layout(location = 0) in vec3 aPosition;
        layout(location = 3) in vec4 aColor;
        out vec4 vColor;
        void main() {
            vColor = aColor;
            gl_Position = uMvp * vec4(aPosition, 1.0);
        }
    """

    const val LINE_FRAGMENT = """#version 300 es
        precision mediump float;
        uniform vec4 uTint;
        in vec4 vColor;
        out vec4 fragColor;
        void main() {
            vec4 c = vColor * uTint;
            fragColor = vec4(c.rgb * c.a, c.a);
        }
    """
}
