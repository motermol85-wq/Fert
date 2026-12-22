#include "render/gles/GLESRenderer.h"

#include <cstdio>
#include <android/native_window.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/Log.h"

#ifndef EGL_OPENGL_ES3_BIT
#define EGL_OPENGL_ES3_BIT 0x00000040
#endif

namespace render {

namespace {

// Colours are sRGB; lighting is done in linear space and converted back at the end.
const char* kVSfx = R"(#version 300 es
uniform mat4 uVP;
uniform vec3 uC;
uniform vec3 uR;
uniform vec3 uU;
uniform float uS;
out vec2 vUv;
void main() {
    vec2 c = vec2(float(gl_VertexID & 1), float((gl_VertexID >> 1) & 1)) * 2.0 - 1.0;
    vUv = c;
    vec3 p = uC + (uR * c.x + uU * c.y) * uS;
    gl_Position = uVP * vec4(p, 1.0);
}
)";

const char* kFSfx = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform vec4 uCol;
uniform float uSeed;
uniform int uKind;
out vec4 oColor;
float h(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973) + uSeed * 0.0137);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(h(i), h(i + vec2(1, 0)), f.x), mix(h(i + vec2(0, 1)), h(i + vec2(1, 1)), f.x), f.y);
}
void main() {
    float r = length(vUv);
    if (r >= 1.0) discard;
    float a;
    vec3 col = uCol.rgb;
    if (uKind == 8) {  // flying droplet: round head at +x, thinning tail, one bright glint
        vec2 q = vUv;
        float w = mix(0.25, 0.95, smoothstep(-1.0, 0.35, q.x)) * sqrt(max(0.0, 1.0 - smoothstep(0.35, 1.0, q.x) * smoothstep(0.35, 1.0, q.x)));
        float a8 = smoothstep(w, w * 0.7, abs(q.y)) * uCol.a;
        if (a8 < 0.03) discard;
        vec3 c8 = uCol.rgb * (1.05 - 0.45 * abs(q.y)) + vec3(0.45, 0.22, 0.20) * smoothstep(0.22, 0.0, length(q - vec2(0.45, 0.28)));
        oColor = vec4(c8, a8);
        return;
    }
    if (uKind == 7) {  // boot print: tread bars on the sole and a separate heel, +y is the toe
        vec2 q = vUv;
        float sole = smoothstep(1.0, 0.82, length(vec2(q.x / 0.82, (q.y - 0.30) / 0.66)));
        float heel = smoothstep(1.0, 0.80, length(vec2(q.x / 0.66, (q.y + 0.66) / 0.30)));
        float tread = 0.55 + 0.45 * step(0.35, fract(q.y * 4.5 + abs(q.x) * 0.8));
        float a7 = max(sole, heel) * tread * (0.6 + 0.4 * noise(q * 5.0 + uSeed)) * uCol.a;
        if (a7 < 0.02) discard;
        oColor = vec4(uCol.rgb, a7);
        return;
    }
    if (uKind == 2) {  // sky cloud: flattened, fractal edge, bright top and grey underside
        vec2 q = vec2(vUv.x, vUv.y * 2.2);
        float env = 1.0 - dot(q, q);
        if (env <= 0.0) discard;
        vec2 p = vUv * vec2(2.2, 1.6) + uSeed;
        float n = noise(p) * 0.55;
        n += noise(p * 2.07 + 3.1) * 0.275;
        n += noise(p * 4.28 + 7.3) * 0.1375;
        n += noise(p * 8.86 + 1.7) * 0.07;
        float d = n * 1.35 + env * 0.75 - 0.62;
        a = smoothstep(0.0, 0.42, d) * uCol.a;
        float light = clamp(0.52 + vUv.y * 0.55 + (n - 0.45) * 0.9 + d * 0.35, 0.0, 1.0);
        col = mix(uCol.rgb * vec3(0.50, 0.55, 0.66), uCol.rgb * vec3(1.0, 0.99, 0.96), light);
    } else if (uKind >= 4) {  // blood on a surface: irregular blob, satellite drops, drips running down a wall, wet pools
        vec2 q = vUv;
        vec2 qb = (uKind == 5) ? vec2(q.x, (q.y - 0.38) * 2.0) : q;  // wall quads are twice as tall: the blob sits at the top, drips run below it
        float ang = atan(qb.y, qb.x);
        float rr = length(qb);
        float rad = 0.5 + 0.22 * noise(vec2(ang * 2.2 + uSeed, uSeed * 0.7)) + 0.12 * noise(vec2(ang * 7.0, uSeed + 5.0));
        float blob = smoothstep(rad * 0.64, rad * 0.64 - 0.05, rr);
        float m = blob;
        if (uKind == 6) {
            float prad = 0.62 + 0.28 * noise(vec2(ang * 1.7 + uSeed, 2.0)) + 0.1 * noise(vec2(ang * 6.0, uSeed));
            m = smoothstep(prad, prad - 0.05, rr);
            blob = m;
        } else {
            for (int i = 0; i < 9; ++i) {
                float fi = float(i);
                float aa = h(vec2(fi, uSeed)) * 6.2832;
                float dd = 0.42 + 0.52 * h(vec2(fi * 1.7, uSeed + 3.0));
                float rd = 0.018 + 0.06 * h(vec2(fi * 3.1, uSeed + 7.0));
                m = max(m, smoothstep(rd, rd * 0.55, length(qb - vec2(cos(aa), sin(aa)) * dd)));
            }
        }
        if (uKind == 5) {
            for (int k = 0; k < 4; ++k) {
                float fk = float(k);
                float x0 = (h(vec2(fk, uSeed + 11.0)) - 0.5) * 0.55;
                float len = 0.12 + 0.72 * h(vec2(fk * 2.3, uSeed + 13.0));
                float w = 0.017 + 0.02 * h(vec2(fk, uSeed + 17.0));
                float dy = 0.38 - q.y;
                float inside = step(0.0, dy) * smoothstep(len, len - 0.05, dy);
                float line = smoothstep(w, w * 0.45, abs(q.x - x0 - 0.012 * sin(q.y * 11.0))) * inside;
                float bulb = smoothstep(w * 1.9, w * 1.1, length(vec2(q.x - x0, (q.y - (0.38 - len)) * 0.6)));
                m = max(m, max(line, bulb));
            }
        }
        a = m * uCol.a;
        float shade = 0.82 + 0.34 * noise(q * 4.0 + uSeed);
        col = uCol.rgb * shade;
        col += vec3(0.30, 0.13, 0.10) * smoothstep(0.16, 0.0, length(q - vec2(-0.10, 0.11))) * blob * (uKind == 6 ? 1.0 : 0.5);
        if (uKind == 6) {  // a deep pool: nearly black in the middle, a wet rim and streaks of reflected light
            col *= 0.55 + 0.6 * smoothstep(0.0, 0.62, rr);
            float rim = smoothstep(0.40, 0.58, rr) * smoothstep(0.74, 0.58, rr);
            col += vec3(0.20, 0.025, 0.02) * rim * noise(q * 5.0 + uSeed);
            float gl = smoothstep(0.70, 0.92, noise(vec2(q.x * 3.0 + q.y, q.y * 9.0) + uSeed));
            col += vec3(0.35, 0.22, 0.22) * gl * smoothstep(0.55, 0.1, rr);
        } else {  // splashes dry from the edge in: darker outline around a thinner centre
            col *= 1.0 - 0.35 * smoothstep(rad * 0.30, rad * 0.62, rr);
        }
    } else if (uKind == 3) {  // sun / sky glow
        a = pow(1.0 - r, 2.2) * uCol.a;
    } else if (uKind == 0) {  // smoke: ragged edge, darker towards the rim
        float n = noise(vUv * 2.6 + uSeed) * 0.6 + noise(vUv * 5.3 - uSeed) * 0.4;
        float edge = 1.0 - smoothstep(0.35 + 0.25 * n, 1.0, r + (n - 0.5) * 0.35);
        a = edge * uCol.a;
        col *= 0.82 + 0.28 * n;
    } else {  // fire: hot yellow-white core fading to the colour at the rim
        float n = noise(vUv * 3.5 + uSeed);
        float core = 1.0 - smoothstep(0.0, 0.85, r + (n - 0.5) * 0.3);
        a = core * core * uCol.a;
        col = mix(col, vec3(1.0, 0.95, 0.7), core * core);
    }
    oColor = vec4(col, a);
}
)";

const char* kVS3d = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in float aMat;
uniform mat4 uWorld;
uniform mat4 uVP;
uniform mat3 uNormal;
uniform vec3 uColors[3];
out vec3 vN;
out vec3 vWorld;
out vec3 vAlbedo;
void main() {
    vec4 w = uWorld * vec4(aPos, 1.0);
    vWorld = w.xyz;
    vN = uNormal * aNrm;
    vec3 c = uColors[int(aMat + 0.5)];
    vAlbedo = c * c;  // sRGB -> linear (gamma 2.0 is close enough and much cheaper than pow)
    gl_Position = uVP * w;
}
)";

const char* kFS3d = R"(#version 300 es
precision highp float;
in vec3 vN;
in vec3 vWorld;
in vec3 vAlbedo;
uniform vec3 uEye;
uniform float uGrid;
uniform float uUnlit;
uniform float uAlpha;
uniform vec4 uShade[2];   // roofed regions: minX, minZ, maxX, maxZ
uniform vec3 uBMin[12];   // ray traced occluders
uniform vec3 uBMax[12];
uniform int uBoxN;
uniform float uExposure;
out vec4 oColor;

float hash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y);
}

vec3 skyColor(vec3 r) {
    float h = clamp(r.y, 0.0, 1.0);
    vec3 c = mix(vec3(0.66, 0.76, 0.88), vec3(0.20, 0.36, 0.66), pow(h, 0.55));
    c *= c;
    return c;
}

void main() {
    if (uUnlit > 0.5) {
        oColor = vec4(sqrt(vAlbedo), uAlpha);
        return;
    }
    vec3 n = normalize(vN);
    vec3 L = normalize(vec3(-0.45, 0.85, -0.35));
    float ndl = dot(n, L);
    float diff = max(ndl, 0.0);

    // sun does not reach roofed areas
    float sunMask = 1.0;
    for (int i = 0; i < 2; ++i) {
        vec4 r = uShade[i];
        float inside = step(r.x, vWorld.x) * step(vWorld.x, r.z) * step(r.y, vWorld.z) * step(vWorld.z, r.w) * step(vWorld.y, 3.95);
        sunMask *= 1.0 - 0.85 * inside;
    }

    // ray traced sun shadow: one ray from the surface toward the sun against nearby boxes (slab test),
    // the width of the overlap gives a soft edge
    float rtShadow = 1.0;
    if (uBoxN > 0 && diff > 0.0 && sunMask > 0.2) {
        vec3 ro = vWorld + n * 0.03;
        vec3 inv = 1.0 / (L + vec3(1e-5));
        for (int i = 0; i < 12; ++i) {
            if (i >= uBoxN) break;
            vec3 t0 = (uBMin[i] - ro) * inv;
            vec3 t1 = (uBMax[i] - ro) * inv;
            vec3 tn = min(t0, t1), tf = max(t0, t1);
            float tNear = max(max(tn.x, tn.y), max(tn.z, 0.0));
            float tFar = min(min(tf.x, tf.y), tf.z);
            float cover = smoothstep(0.0, 0.30, tFar - tNear);
            rtShadow = min(rtShadow, 1.0 - 0.92 * cover);
        }
        sunMask *= rtShadow;
    }

    vec3 skyC = vec3(0.22, 0.28, 0.38);
    vec3 groundC = vec3(0.12, 0.105, 0.09);
    vec3 amb = mix(groundC, skyC, n.y * 0.5 + 0.5);
    float vert = 1.0 - smoothstep(0.55, 0.9, abs(n.y));            // 1 on walls
    float ao = mix(1.0, mix(0.50, 1.0, smoothstep(0.0, 1.8, vWorld.y)), vert);
    ao *= mix(0.65, 1.0, smoothstep(-0.9, 0.2, n.y));             // undersides
    amb *= mix(1.0, 0.55, 1.0 - sunMask) ;

    vec3 albedo = vAlbedo;
    if (uGrid > 0.5) {
        vec2 uv = abs(n.y) > 0.6 ? vWorld.xz : vec2(abs(n.x) > 0.6 ? vWorld.z : vWorld.x, vWorld.y);
        vec2 g = abs(fract(uv) - 0.5);
        float line = step(0.488, max(g.x, g.y));
        albedo *= mix(1.0, 0.62, line);
        float gr = hash(floor(uv * 5.0));
        albedo *= 0.90 + 0.20 * gr;
        albedo *= 0.96 + 0.08 * hash(floor(uv * 23.0));
        // large soft dirt patches and, on walls, streaks running down from the top
        float dirt = vnoise(uv * 0.55) * 0.6 + vnoise(uv * 1.9) * 0.4;
        albedo *= 0.78 + 0.40 * dirt;
        if (abs(n.y) < 0.6) {
            float streak = vnoise(vec2(uv.x * 2.3, uv.y * 0.18));
            albedo *= 1.0 - 0.22 * smoothstep(0.55, 0.9, streak) * smoothstep(0.0, 3.5, vWorld.y);
        }
    }
    // wet ground: puddles that darken the concrete and mirror the sky
    float puddle = 0.0;
    if (n.y > 0.9 && vWorld.y < 0.06) {
        float pn = vnoise(vWorld.xz * 0.23) * 0.65 + vnoise(vWorld.xz * 0.9) * 0.35;
        puddle = smoothstep(0.64, 0.72, pn);
        albedo *= 1.0 - 0.60 * puddle;
    }

    vec3 sunC = vec3(1.0, 0.88, 0.68) * 1.55 * sunMask;
    vec3 col = albedo * (amb * ao + sunC * diff);
    vec3 V = normalize(uEye - vWorld);
    vec3 H = normalize(L + V);
    float sp = max(dot(n, H), 0.0);
    sp *= sp; sp *= sp; sp *= sp; sp *= sp; sp *= sp;  // ^32
    col += vec3(0.16) * sp * diff * sunMask;
    if (puddle > 0.0) {
        float ndv = max(dot(n, V), 0.0);
        float fr = 0.04 + 0.96 * pow(1.0 - ndv, 5.0);
        vec3 R = reflect(-V, n);
        float glint = pow(max(dot(R, L), 0.0), 220.0);
        col += puddle * (skyColor(R) * (0.03 + fr * 0.30) * mix(0.35, 1.0, sunMask) + vec3(1.0, 0.9, 0.7) * 6.0 * glint * sunMask);
    } else {
        // faint sky reflection at grazing angles gives metal and wet walls a sheen
        float ndv = max(dot(n, V), 0.0);
        col += skyColor(reflect(-V, n)) * pow(1.0 - ndv, 4.0) * 0.10 * mix(0.4, 1.0, sunMask) * (1.0 - smoothstep(0.4, 0.9, n.y));
    }

    // distance haze, warmer toward the sun
    float d = length(uEye - vWorld);
    float fog = smoothstep(32.0, 150.0, d);
    vec3 fogC = vec3(0.66, 0.76, 0.88);
    fogC *= fogC;
    float sunDot = max(dot(-V, L), 0.0);
    fogC += vec3(0.30, 0.20, 0.08) * sunDot * sunDot * sunDot * sunDot;
    col = mix(col, fogC, fog);

    // filmic tone curve (ACES fit) and a little grading: cool shadows, warm highlights, mild saturation
    col *= uExposure;
    col = clamp((col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14), 0.0, 1.0);
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col *= mix(vec3(0.97, 1.0, 1.04), vec3(1.08, 1.01, 0.90), smoothstep(0.15, 0.75, lum));
    col = mix(vec3(lum), col, 1.12);
    oColor = vec4(sqrt(clamp(col, 0.0, 1.0)), 1.0);
}
)";

const char* kVS2d = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aCol;
uniform vec2 uScreen;   // surface size in pixels
out vec4 vCol;
void main() {
    vCol = aCol;
    gl_Position = vec4(aPos.x / uScreen.x * 2.0 - 1.0, 1.0 - aPos.y / uScreen.y * 2.0, 0.0, 1.0);
}
)";

const char* kFS2d = R"(#version 300 es
precision mediump float;
in vec4 vCol;
out vec4 oColor;
void main() { oColor = vCol; }
)";

// 3x3 inverse-transpose of the upper-left of a row-major, row-vector world matrix.
// Result is written row-major (GLSL then reads it as the transpose, which is what `uNormal * n` needs).
void NormalMatrix(const Mat4& w, float out[9]) {
    const float a = w.m[0], b = w.m[1], c = w.m[2];
    const float d = w.m[4], e = w.m[5], f = w.m[6];
    const float g = w.m[8], h = w.m[9], i = w.m[10];
    const float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    const float det = a * A + b * B + c * C;
    const float inv = std::fabs(det) > 1e-12f ? 1.0f / det : 0.0f;
    // cofactor matrix / det == inverse-transpose
    out[0] = A * inv;
    out[1] = B * inv;
    out[2] = C * inv;
    out[3] = -(b * i - c * h) * inv;
    out[4] = (a * i - c * g) * inv;
    out[5] = -(a * h - b * g) * inv;
    out[6] = (b * f - c * e) * inv;
    out[7] = -(a * f - c * d) * inv;
    out[8] = (a * e - b * d) * inv;
}

Mat4 Mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k) s += a.m[i * 4 + k] * b.m[k * 4 + j];
            r.m[i * 4 + j] = s;
        }
    return r;
}

}  // namespace

GLESRenderer::~GLESRenderer() { Shutdown(); }

GLuint GLESRenderer::Compile(GLenum type, const char* src) {
    const GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(s, sizeof(log) - 1, nullptr, log);
        core::Log("GLES shader compile failed: %s", log);
        std::fprintf(stderr, "GLES shader compile failed: %s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

GLuint GLESRenderer::Link(const char* vs, const char* fs) {
    const GLuint v = Compile(GL_VERTEX_SHADER, vs);
    const GLuint f = Compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    const GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetProgramInfoLog(p, sizeof(log) - 1, nullptr, log);
        core::Log("GLES program link failed: %s", log);
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

bool GLESRenderer::BuildResources() {
    prog3d_ = Link(kVS3d, kFS3d);
    prog2d_ = Link(kVS2d, kFS2d);
    progFx_ = Link(kVSfx, kFSfx);
    glGenVertexArrays(1, &vaoFx_);
    if (!prog3d_ || !prog2d_) return false;

    uWorld_ = glGetUniformLocation(prog3d_, "uWorld");
    uVP_ = glGetUniformLocation(prog3d_, "uVP");
    uNormal_ = glGetUniformLocation(prog3d_, "uNormal");
    uColor_ = glGetUniformLocation(prog3d_, "uColors");
    uGrid_ = glGetUniformLocation(prog3d_, "uGrid");
    uEye_ = glGetUniformLocation(prog3d_, "uEye");
    uUnlit_ = glGetUniformLocation(prog3d_, "uUnlit");
    uAlpha_ = glGetUniformLocation(prog3d_, "uAlpha");
    uShade_ = glGetUniformLocation(prog3d_, "uShade");
    fxVP_ = glGetUniformLocation(progFx_, "uVP");
    fxC_ = glGetUniformLocation(progFx_, "uC");
    fxR_ = glGetUniformLocation(progFx_, "uR");
    fxU_ = glGetUniformLocation(progFx_, "uU");
    fxS_ = glGetUniformLocation(progFx_, "uS");
    fxCol_ = glGetUniformLocation(progFx_, "uCol");
    fxSeed_ = glGetUniformLocation(progFx_, "uSeed");
    fxKind_ = glGetUniformLocation(progFx_, "uKind");
    uBMin_ = glGetUniformLocation(prog3d_, "uBMin");
    uBMax_ = glGetUniformLocation(prog3d_, "uBMax");
    uBoxN_ = glGetUniformLocation(prog3d_, "uBoxN");
    uExposure_ = glGetUniformLocation(prog3d_, "uExposure");
    uScreen_ = glGetUniformLocation(prog2d_, "uScreen");

    // Unit cube: 24 vertices (position + normal), 36 indices.
    struct V {
        float p[3], n[3];
    };
    static const float nrm[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    V verts[24];
    unsigned short idx[36];
    for (int f = 0; f < 6; ++f) {
        const float* n = nrm[f];
        // two tangent axes
        float u[3] = {0, 0, 0}, v[3] = {0, 0, 0};
        const int axis = f / 2;
        const int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
        u[a1] = 1.0f;
        v[a2] = 1.0f;
        const float sx[4] = {-0.5f, 0.5f, 0.5f, -0.5f};
        const float sy[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
        for (int k = 0; k < 4; ++k) {
            V& o = verts[f * 4 + k];
            for (int c = 0; c < 3; ++c) {
                o.p[c] = n[c] * 0.5f + u[c] * sx[k] + v[c] * sy[k];
                o.n[c] = n[c];
            }
        }
        const unsigned short b = static_cast<unsigned short>(f * 4);
        const unsigned short q[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; ++k) idx[f * 6 + k] = static_cast<unsigned short>(b + q[k]);
    }

    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glGenBuffers(1, &ibo_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(V), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(V), reinterpret_cast<void*>(sizeof(float) * 3));
    glVertexAttrib1f(2, 0.0f);  // the cube uses colour 0
    glBindVertexArray(0);

    // dynamic buffer for batched 2D rectangles
    glGenVertexArrays(1, &vao2d_);
    glBindVertexArray(vao2d_);
    glGenBuffers(1, &vbo2d_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo2d_);
    glBufferData(GL_ARRAY_BUFFER, 1024, nullptr, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 6, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 6, reinterpret_cast<void*>(sizeof(float) * 2));
    glBindVertexArray(0);
    batch_.reserve(6 * 6 * 512);
    return glGetError() == GL_NO_ERROR;
}

bool GLESRenderer::Init(const NativeWindow& window, int width, int height, bool vsync) {
    Shutdown();
    window_ = window.handle;
    vsync_ = vsync;
    auto* win = static_cast<ANativeWindow*>(window_);
    if (!win) {
        core::Log("GLES: no native window");
        return false;
    }

    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display_ == EGL_NO_DISPLAY || !eglInitialize(display_, nullptr, nullptr)) {
        core::Log("GLES: eglInitialize failed (0x%x)", eglGetError());
        return false;
    }

    // Prefer a stencil buffer (one-pass shadows); fall back to plain depth if the device has no such config.
    const EGLint attribsStencil[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                                     EGL_RED_SIZE,        8,                  EGL_GREEN_SIZE,   8,
                                     EGL_BLUE_SIZE,       8,                  EGL_DEPTH_SIZE,   24,
                                     EGL_STENCIL_SIZE,    8,                  EGL_NONE};
    const EGLint attribsPlain[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                                   EGL_RED_SIZE,        8,                  EGL_GREEN_SIZE,   8,
                                   EGL_BLUE_SIZE,       8,                  EGL_DEPTH_SIZE,   16,
                                   EGL_NONE};
    EGLConfig config = nullptr;
    EGLint numConfigs = 0;
    hasStencil_ = true;
    if (!eglChooseConfig(display_, attribsStencil, &config, 1, &numConfigs) || numConfigs < 1) {
        hasStencil_ = false;
        if (!eglChooseConfig(display_, attribsPlain, &config, 1, &numConfigs) || numConfigs < 1) {
            core::Log("GLES: no suitable EGL config (0x%x)", eglGetError());
            return false;
        }
    }
    core::Log("GLES: stencil %s", hasStencil_ ? "yes" : "no");

    EGLint format = 0;
    eglGetConfigAttrib(display_, config, EGL_NATIVE_VISUAL_ID, &format);
    if (width > 0 && height > 0) ANativeWindow_setBuffersGeometry(win, width, height, format);

    surface_ = eglCreateWindowSurface(display_, config, win, nullptr);
    if (surface_ == EGL_NO_SURFACE) {
        core::Log("GLES: eglCreateWindowSurface failed (0x%x)", eglGetError());
        return false;
    }
    const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, ctxAttribs);
    if (context_ == EGL_NO_CONTEXT) {
        core::Log("GLES: eglCreateContext failed (0x%x)", eglGetError());
        return false;
    }
    if (!eglMakeCurrent(display_, surface_, surface_, context_)) {
        core::Log("GLES: eglMakeCurrent failed (0x%x)", eglGetError());
        return false;
    }
    eglSwapInterval(display_, vsync_ ? 1 : 0);
    eglQuerySurface(display_, surface_, EGL_WIDTH, &width_);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &height_);

    core::Log("GLES: %s | %s | %s", reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
              reinterpret_cast<const char*>(glGetString(GL_VERSION)), reinterpret_cast<const char*>(glGetString(GL_VENDOR)));
    core::Log("GLES: back buffer %dx%d", width_, height_);

    if (!BuildResources()) {
        core::Log("GLES: resource creation failed");
        Shutdown();
        return false;
    }
    ready_ = true;
    return true;
}

void GLESRenderer::Resize(int width, int height) {
    if (!ready_ || width <= 0 || height <= 0) return;
    ANativeWindow_setBuffersGeometry(static_cast<ANativeWindow*>(window_), width, height, 0);
    eglQuerySurface(display_, surface_, EGL_WIDTH, &width_);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &height_);
}

void GLESRenderer::SetVSync(bool enabled) {
    vsync_ = enabled;
    if (ready_) eglSwapInterval(display_, enabled ? 1 : 0);
}

void GLESRenderer::SetCamera(const Mat4& view, const Mat4& proj, const Float3& eye) {
    if (!ready_) return;
    FlushRects();
    // The projection comes in Direct3D form (clip depth 0..1). OpenGL wants -1..1: z' = 2z - w.
    Mat4 p = proj;
    for (int r = 0; r < 4; ++r) p.m[r * 4 + 2] = 2.0f * proj.m[r * 4 + 2] - proj.m[r * 4 + 3];
    viewProj_ = Mul(view, p);
    camRight_ = {view.m[0], view.m[4], view.m[8]};
    camUp_ = {view.m[1], view.m[5], view.m[9]};
    eye_ = eye;
    mode_ = 0;  // uniforms are re-uploaded on the next 3D draw
}

void GLESRenderer::ClearDepth() {
    if (!ready_ || !inFrame_) return;
    FlushRects();
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void GLESRenderer::BeginFrame(const Mat4& view, const Mat4& proj, const Float3& eye) {
    if (!ready_) return;
    // Query the real surface size each frame so rotations are picked up.
    eglQuerySurface(display_, surface_, EGL_WIDTH, &width_);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &height_);

    glViewport(0, 0, width_, height_);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glClearColor(0.45f, 0.58f, 0.75f, 1.0f);
    glClearDepthf(1.0f);
    glClearStencil(0);
    glDisable(GL_STENCIL_TEST);
    glStencilMask(0xFF);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | (hasStencil_ ? GL_STENCIL_BUFFER_BIT : 0));
    inFrame_ = true;
    batch_.clear();
    SetCamera(view, proj, eye);
}

void GLESRenderer::Use3dProgram() {
    if (mode_ == 1 || mode_ == 3) return;  // program and camera uniforms are current
    FlushRects();
    glUseProgram(prog3d_);
    glUniformMatrix4fv(uVP_, 1, GL_FALSE, viewProj_.m);
    glUniform3f(uEye_, eye_.x, eye_.y, eye_.z);
    glUniform4fv(uShade_, 2, shade_);
    glUniform3fv(uBMin_, 12, occMin_);
    glUniform3fv(uBMax_, 12, occMax_);
    glUniform1i(uBoxN_, occN_);
    glUniform1f(uExposure_, exposure_);
}

void GLESRenderer::Enter3d() {
    if (mode_ == 1) return;
    Use3dProgram();
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);  // winding of the blockout cube is not relied upon yet
    glUniform1f(uUnlit_, 0.0f);
    glUniform1f(uAlpha_, 1.0f);
    mode_ = 1;
}

void GLESRenderer::EnterBlend(Blend mode) {
    if (mode_ == 3 && blend_ == mode) return;
    Use3dProgram();
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, mode == Blend::Add ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
    if (mode == Blend::Shadow && hasStencil_) {
        glEnable(GL_STENCIL_TEST);
        glStencilFunc(GL_EQUAL, 0, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    } else {
        glDisable(GL_STENCIL_TEST);
    }
    glUniform1f(uUnlit_, 1.0f);
    glUniform1f(uGrid_, 0.0f);
    mode_ = 3;
    blend_ = mode;
}

void GLESRenderer::SetOccluders(const float (*boxes)[6], int count) {
    occN_ = boxes ? std::clamp(count, 0, 12) : 0;
    for (int i = 0; i < occN_; ++i)
        for (int k = 0; k < 3; ++k) {
            occMin_[i * 3 + k] = boxes[i][k];
            occMax_[i * 3 + k] = boxes[i][3 + k];
        }
    mode_ = (mode_ == 2) ? 2 : 0;
}

void GLESRenderer::SetBrightness(float b) {
    exposure_ = b;
    mode_ = (mode_ == 2) ? 2 : 0;
}

void GLESRenderer::SetInteriors(const float (*regions)[4], int count) {
    for (int i = 0; i < 2; ++i) {
        if (regions && i < count) {
            for (int k = 0; k < 4; ++k) shade_[i * 4 + k] = regions[i][k];
        } else {
            shade_[i * 4 + 0] = shade_[i * 4 + 1] = 1.0f;
            shade_[i * 4 + 2] = shade_[i * 4 + 3] = -1.0f;
        }
    }
    mode_ = (mode_ == 2) ? 2 : 0;  // re-upload on the next 3D draw
}

void GLESRenderer::DrawSprite(const Float3& center, float size, const float* rgba, float seed, int kind, Blend mode) {
    if (!ready_ || !inFrame_ || !progFx_) return;
    FlushRects();
    if (mode_ != 4 || fxSurf_) {
        fxSurf_ = false;
        glUseProgram(progFx_);
        glUniformMatrix4fv(fxVP_, 1, GL_FALSE, viewProj_.m);
        glUniform3f(fxR_, camRight_.x, camRight_.y, camRight_.z);
        glUniform3f(fxU_, camUp_.x, camUp_.y, camUp_.z);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_BLEND);
        glBindVertexArray(vaoFx_);
        mode_ = 4;
        fxBlend_ = -1;
    }
    if (fxBlend_ != static_cast<int>(mode)) {
        glBlendFunc(GL_SRC_ALPHA, mode == Blend::Add ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        fxBlend_ = static_cast<int>(mode);
    }
    glUniform3f(fxC_, center.x, center.y, center.z);
    glUniform1f(fxS_, size);
    glUniform4f(fxCol_, rgba[0], rgba[1], rgba[2], rgba[3]);
    glUniform1f(fxSeed_, seed);
    glUniform1i(fxKind_, kind);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

bool GLESRenderer::DrawSurfaceSprite(const Float3& center, const Float3& u, const Float3& v, const float* rgba, float seed, int kind) {
    if (!ready_ || !inFrame_ || !progFx_) return false;
    FlushRects();
    if (mode_ != 4) {
        glUseProgram(progFx_);
        glUniformMatrix4fv(fxVP_, 1, GL_FALSE, viewProj_.m);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_BLEND);
        glBindVertexArray(vaoFx_);
        mode_ = 4;
        fxBlend_ = -1;
    }
    fxSurf_ = true;  // the next camera-facing sprite has to restore the camera axes
    if (fxBlend_ != static_cast<int>(Blend::Alpha)) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        fxBlend_ = static_cast<int>(Blend::Alpha);
    }
    glUniform3f(fxR_, u.x, u.y, u.z);
    glUniform3f(fxU_, v.x, v.y, v.z);
    glUniform3f(fxC_, center.x, center.y, center.z);
    glUniform1f(fxS_, 1.0f);
    glUniform4f(fxCol_, rgba[0], rgba[1], rgba[2], rgba[3]);
    glUniform1f(fxSeed_, seed);
    glUniform1i(fxKind_, kind);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    return true;
}

void GLESRenderer::DrawBoxBlend(const Mat4& world, const Float3& color, float alpha, Blend mode) {
    if (!ready_ || !inFrame_) return;
    EnterBlend(mode);
    glBindVertexArray(vao_);
    const Float3 colors[3] = {color, color, color};
    DrawIndexed(world, colors);
    glUniform1f(uAlpha_, alpha);
    glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr);
}

void GLESRenderer::DrawIndexed(const Mat4& world, const Float3 colors[3]) {
    float nm[9];
    NormalMatrix(world, nm);
    glUniformMatrix4fv(uWorld_, 1, GL_FALSE, world.m);
    glUniformMatrix3fv(uNormal_, 1, GL_FALSE, nm);
    const float c[9] = {colors[0].x, colors[0].y, colors[0].z, colors[1].x, colors[1].y,
                        colors[1].z, colors[2].x, colors[2].y, colors[2].z};
    glUniform3fv(uColor_, 3, c);
}

void GLESRenderer::DrawBox(const Mat4& world, const Float3& color, bool grid) {
    if (!ready_ || !inFrame_) return;
    Enter3d();
    glBindVertexArray(vao_);
    const Float3 colors[3] = {color, color, color};
    DrawIndexed(world, colors);
    glUniform1f(uGrid_, grid ? 1.0f : 0.0f);
    glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr);
}

int GLESRenderer::CreateMesh(const MeshVertex* vertices, size_t vertexCount, const uint32_t* indices, size_t indexCount) {
    if (!ready_ || vertexCount == 0 || vertexCount > 65535 || indexCount == 0) return -1;
    std::vector<unsigned short> idx(indexCount);
    for (size_t i = 0; i < indexCount; ++i) idx[i] = static_cast<unsigned short>(indices[i]);

    GpuMesh m;
    m.count = static_cast<GLsizei>(indexCount);
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertexCount * sizeof(MeshVertex)), vertices, GL_STATIC_DRAW);
    glGenBuffers(1, &m.ibo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indexCount * sizeof(unsigned short)), idx.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void*>(sizeof(float) * 3));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void*>(sizeof(float) * 6));
    glBindVertexArray(0);
    if (glGetError() != GL_NO_ERROR) return -1;
    meshes_.push_back(m);
    return static_cast<int>(meshes_.size()) - 1;
}

void GLESRenderer::DrawMesh(int mesh, const Mat4& world, const Float3 colors[3], bool grid) {
    if (!ready_ || !inFrame_ || mesh < 0 || static_cast<size_t>(mesh) >= meshes_.size()) return;
    Enter3d();
    const GpuMesh& m = meshes_[static_cast<size_t>(mesh)];
    glBindVertexArray(m.vao);
    DrawIndexed(world, colors);
    glUniform1f(uGrid_, grid ? 1.0f : 0.0f);
    glDrawElements(GL_TRIANGLES, m.count, GL_UNSIGNED_SHORT, nullptr);
}

void GLESRenderer::DrawRect2D(float x, float y, float w, float h, float r, float g, float b, float a) {
    if (!ready_ || !inFrame_) return;
    if (mode_ != 2) {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        mode_ = 2;
    }
    const float x1 = x + w, y1 = y + h;
    const float v[36] = {x, y, r, g, b, a, x1, y, r, g, b, a, x, y1, r, g, b, a,
                         x1, y, r, g, b, a, x1, y1, r, g, b, a, x, y1, r, g, b, a};
    batch_.insert(batch_.end(), v, v + 36);
    if (batch_.size() >= 36u * 2000u) FlushRects();
}

void GLESRenderer::DrawGradient2D(float x, float y, float w, float h, const float (*c)[4]) {
    if (!ready_ || !inFrame_) return;
    if (mode_ != 2) {
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_STENCIL_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        mode_ = 2;
    }
    const float x1 = x + w, y1 = y + h;
    const float px[4] = {x, x1, x1, x}, py[4] = {y, y, y1, y1};
    const int order[6] = {0, 1, 3, 1, 2, 3};
    for (int k = 0; k < 6; ++k) {
        const int i = order[k];
        const float v[6] = {px[i], py[i], c[i][0], c[i][1], c[i][2], c[i][3]};
        batch_.insert(batch_.end(), v, v + 6);
    }
    if (batch_.size() >= 36u * 2000u) FlushRects();
}

void GLESRenderer::FlushRects() {
    if (batch_.empty()) return;
    glUseProgram(prog2d_);
    glUniform2f(uScreen_, static_cast<float>(width_), static_cast<float>(height_));
    glBindVertexArray(vao2d_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo2d_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch_.size() * sizeof(float)), batch_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch_.size() / 6));
    batch_.clear();
}

void GLESRenderer::EndFrame() {
    if (!ready_ || !inFrame_) return;
    FlushRects();
    inFrame_ = false;
    glBindVertexArray(0);
    if (!eglSwapBuffers(display_, surface_)) {
        const EGLint err = eglGetError();
        core::Log("GLES: eglSwapBuffers failed (0x%x)", err);
        if (err == EGL_BAD_SURFACE || err == EGL_BAD_NATIVE_WINDOW || err == EGL_CONTEXT_LOST) ready_ = false;
    }
}

void GLESRenderer::Shutdown() {
    if (display_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
        if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
        eglTerminate(display_);
    }
    display_ = EGL_NO_DISPLAY;
    context_ = EGL_NO_CONTEXT;
    surface_ = EGL_NO_SURFACE;
    prog3d_ = prog2d_ = vao_ = vbo_ = ibo_ = vao2d_ = vbo2d_ = 0;  // GL objects die with the context
    meshes_.clear();
    batch_.clear();
    ready_ = false;
    inFrame_ = false;
    mode_ = 0;
}

}  // namespace render
