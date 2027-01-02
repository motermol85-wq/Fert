#include <utility>
#include "render/gles/GLESRenderer.h"

#include <cstdio>
#include <android/native_window.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/Log.h"
#include "render/gles/Shaders.h"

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

// Reorders the triangles of a mesh that spreads over a large area by the ground cell they lie in.
template <class Chunk>
void SplitIntoCells(const MeshVertex* v, std::vector<unsigned short>& idx, std::vector<Chunk>& chunks) {
    constexpr float kCell = 16.0f;
    const size_t tris = idx.size() / 3;
    if (tris < 200 || idx.size() % 3) return;
    std::vector<std::pair<int, size_t>> order(tris);
    for (size_t t = 0; t < tris; ++t) {
        const float x = (v[idx[t * 3]].p[0] + v[idx[t * 3 + 1]].p[0] + v[idx[t * 3 + 2]].p[0]) / 3.0f;
        const float z = (v[idx[t * 3]].p[2] + v[idx[t * 3 + 1]].p[2] + v[idx[t * 3 + 2]].p[2]) / 3.0f;
        const int cx = static_cast<int>(std::floor(x / kCell)), cz = static_cast<int>(std::floor(z / kCell));
        order[t] = {cz * 1024 + cx, t};
    }
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    if (order.front().first == order.back().first) return;  // all in one place: nothing to cull
    std::vector<unsigned short> sorted(idx.size());
    float lo[3], hi[3];
    for (size_t t = 0; t < tris; ++t) {
        const bool start = t == 0 || order[t].first != order[t - 1].first;
        if (start) {
            chunks.push_back({});
            chunks.back().first = static_cast<GLsizei>(t * 3);
            for (int k = 0; k < 3; ++k) { lo[k] = 1e9f; hi[k] = -1e9f; }
        }
        for (int e = 0; e < 3; ++e) {
            const unsigned short i = idx[order[t].second * 3 + static_cast<size_t>(e)];
            sorted[t * 3 + static_cast<size_t>(e)] = i;
            for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], v[i].p[k]); hi[k] = std::max(hi[k], v[i].p[k]); }
        }
        Chunk& c = chunks.back();
        c.count += 3;
        for (int k = 0; k < 3; ++k) {
            c.mid[k] = (lo[k] + hi[k]) * 0.5f;
            c.half[k] = (hi[k] - lo[k]) * 0.5f + 0.35f;  // slack for anything the vertex shader moves
        }
    }
    idx.swap(sorted);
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

namespace {
std::string Specialise(std::string src, const std::string& from, const std::string& to) {
    const size_t at = src.find(from);
    if (at != std::string::npos) src.replace(at, from.size(), to);
    return src;
}
}  // namespace

// surf < 0 keeps every material selectable at run time; flat is the plain colour of shadows and glows.
bool GLESRenderer::BuildWorld(World& p, int surf, int lit, bool flat, bool instanced) {
    std::string vs = shaders::kVS3d, fs = shaders::kFS3d;
    if (instanced) {  // the per object uniforms arrive as per instance attributes instead
        vs = Specialise(vs, "uniform mat4 uWorld;",
                        "layout(location = 3) in vec3 aW0;\nlayout(location = 4) in vec3 aW1;\n"
                        "layout(location = 5) in vec3 aW2;\nlayout(location = 6) in vec3 aW3;");
        vs = Specialise(vs, "uniform mat3 uNormal;",
                        "layout(location = 7) in vec3 aN0;\nlayout(location = 8) in vec3 aN1;\n"
                        "layout(location = 9) in vec3 aN2;\nlayout(location = 10) in vec3 aColor;\n"
                        "layout(location = 11) in vec2 aProbe;\nflat out vec2 uProbe;");
        vs = Specialise(vs, "uniform vec3 uColors[3];", "");
        vs = Specialise(vs, "void main() {",
                        "void main() {\n    mat4 uWorld = mat4(vec4(aW0, 0.0), vec4(aW1, 0.0), vec4(aW2, 0.0), vec4(aW3, 1.0));\n"
                        "    mat3 uNormal = mat3(aN0, aN1, aN2);\n    vec3 uColors[3] = vec3[3](aColor, aColor, aColor);\n"
                        "    uProbe = aProbe;");
        fs = Specialise(fs, "uniform vec2 uProbe;", "flat in vec2 uProbe;");
    }
    if (flat) {
        fs = Specialise(fs, "uniform float uUnlit;", "const float uUnlit = 1.0;");
    } else if (surf >= 0) {
        const std::string s = "const int uSurf = " + std::to_string(surf) + ";", l = "const int uLit = " + std::to_string(lit) + ";";
        fs = Specialise(fs, "uniform float uUnlit;", "const float uUnlit = 0.0;");
        vs = Specialise(Specialise(vs, "uniform int uSurf;", s), "uniform int uLit;", l);
        fs = Specialise(Specialise(fs, "uniform int uSurf;", s), "uniform int uLit;", l);
    }
    p = World{};
    p.id = Link(vs.c_str(), fs.c_str());
    p.failed = p.id == 0;
    if (p.failed) return false;
    auto at = [&](const char* name) { return glGetUniformLocation(p.id, name); };
    p.world = at("uWorld");
    p.vp = at("uVP");
    p.normal = at("uNormal");
    p.colors = at("uColors");
    p.eye = at("uEye");
    p.unlit = at("uUnlit");
    p.alpha = at("uAlpha");
    p.lit = at("uLit");
    p.surf = at("uSurf");
    p.baked = at("uBaked");
    p.probe = at("uProbe");
    p.lmInv = at("uLmInv");
    p.flashPos = at("uFlashPos");
    p.flashCol = at("uFlashCol");
    p.flashR = at("uFlashR");
    p.flutter = at("uFlutter");
    p.exposure = at("uExposure");
    p.boxN = at("uBoxN");
    p.bMin = at("uBMin");
    p.bMax = at("uBMax");
    p.gMin = at("uGMin");
    p.gMax = at("uGMax");
    return true;
}

GLESRenderer::World& GLESRenderer::WorldFor(int surf, bool lit) {
    if (surf >= 0 && surf < kSurfaceCount) {
        World& p = world_[surf][lit ? 1 : 0];
        if (!p.id && !p.failed) BuildWorld(p, surf, lit ? 1 : 0, false);
        if (p.id) return p;
    }
    return generic_;
}

GLESRenderer::World& GLESRenderer::Flat() { return flat_.id ? flat_ : generic_; }

bool GLESRenderer::BuildFx(Fx& f, int kind) {
    std::string fs = kFSfx;
    if (kind >= 0) fs = Specialise(fs, "uniform int uKind;", "const int uKind = " + std::to_string(kind) + ";");
    f = Fx{};
    f.id = Link(kVSfx, fs.c_str());
    f.failed = f.id == 0;
    if (f.failed) return false;
    auto at = [&](const char* name) { return glGetUniformLocation(f.id, name); };
    f.vp = at("uVP");
    f.c = at("uC");
    f.r = at("uR");
    f.u = at("uU");
    f.s = at("uS");
    f.col = at("uCol");
    f.seed = at("uSeed");
    f.kind = at("uKind");
    return true;
}

GLESRenderer::Fx& GLESRenderer::FxFor(int kind) {
    if (kind >= 0 && kind < kFxKinds) {
        Fx& f = fx_[kind];
        if (!f.id && !f.failed) BuildFx(f, kind);
        if (f.id) return f;
    }
    return fxAll_;
}

bool GLESRenderer::BuildResources() {
    BuildWorld(generic_, -1, 0, false);
    progSky_ = Link(shaders::kVSscreen, shaders::kFSsky);
    progPost_ = Link(shaders::kVSscreen, shaders::kFSpost);
    progMonitor_ = Link(shaders::kVSmonitor, shaders::kFSmonitor);
    if (progMonitor_) {
        monVp_ = glGetUniformLocation(progMonitor_, "uVP");
        monC_ = glGetUniformLocation(progMonitor_, "uC");
        monR_ = glGetUniformLocation(progMonitor_, "uR");
        monU_ = glGetUniformLocation(progMonitor_, "uU");
        monTex_ = glGetUniformLocation(progMonitor_, "uTex");
        monTime_ = glGetUniformLocation(progMonitor_, "uTime");
    }
    prog2d_ = Link(kVS2d, kFS2d);
    BuildFx(fxAll_, -1);
    glGenVertexArrays(1, &vaoFx_);
    if (!generic_.id || !prog2d_) return false;

    // Everything the game uses is compiled now, so nothing stutters the first time it appears.
    for (int s : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11}) WorldFor(s, true);
    for (int s : {0, 6, 7, 10, 12, 13, 14}) WorldFor(s, false);
    BuildWorld(flat_, -1, 0, true);
    for (int k = 0; k < kFxKinds; ++k) FxFor(k);

    if (progSky_) {
        skyF_ = glGetUniformLocation(progSky_, "uF");
        skyR_ = glGetUniformLocation(progSky_, "uR");
        skyU_ = glGetUniformLocation(progSky_, "uU");
        skyTan_ = glGetUniformLocation(progSky_, "uTan");
        skyTime_ = glGetUniformLocation(progSky_, "uTime");
        skyExp_ = glGetUniformLocation(progSky_, "uExposure");
        skyDepth_ = glGetUniformLocation(progSky_, "uDepth");
    }
    if (progPost_) {
        static const char* names[kPostUniforms] = {"uScene", "uTexel", "uAspect", "uTime", "uK", "uChroma", "uGrain", "uVignette",
                                                   "uScan", "uBloom", "uHurt", "uSkew", "uMotion", "uDepth"};
        for (int i = 0; i < kPostUniforms; ++i) post_[i] = glGetUniformLocation(progPost_, names[i]);
    }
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
    BuildShapes();
    for (int surf : {0, 7, 10}) BoxProgram(surf);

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
    FlushBoxes();
    FlushRects();
    // The projection comes in Direct3D form (clip depth 0..1). OpenGL wants -1..1: z' = 2z - w.
    Mat4 p = proj;
    for (int r = 0; r < 4; ++r) p.m[r * 4 + 2] = 2.0f * proj.m[r * 4 + 2] - proj.m[r * 4 + 3];
    viewProj_ = Mul(view, p);
    camRight_ = {view.m[0], view.m[4], view.m[8]};
    camUp_ = {view.m[1], view.m[5], view.m[9]};
    eye_ = eye;
    mode_ = 0;
    ++rev_;  // every program picks the new camera up on its next draw
}

void GLESRenderer::ClearDepth() {
    if (!ready_ || !inFrame_) return;
    FlushBoxes();
    FlushRects();
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
}

void GLESRenderer::BeginFrame(const Mat4& view, const Mat4& proj, const Float3& eye) {
    if (!ready_) return;
    // Query the real surface size each frame so rotations are picked up.
    eglQuerySurface(display_, surface_, EGL_WIDTH, &width_);
    eglQuerySurface(display_, surface_, EGL_HEIGHT, &height_);

    sceneActive_ = false;
    if (postFx_.enabled && progPost_) {
        const int w = std::max(64, static_cast<int>(static_cast<float>(width_) * postFx_.sceneScale));
        const int h = std::max(64, static_cast<int>(static_cast<float>(height_) * postFx_.sceneScale));
        if (EnsureScene(w, h)) {
            sceneActive_ = true;
            glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
        }
    }
    glViewport(0, 0, Width(), Height());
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
    for (auto& surface : boxBatch_)
        for (auto& shape : surface) shape.clear();
    boxPending_ = 0;
    SetCamera(view, proj, eye);
}

// Binds a world program and brings the uniforms it shares with the others up to date.
void GLESRenderer::Use(World& p) {
    if (cur_ != &p) {
        glUseProgram(p.id);
        cur_ = &p;
    }
    if (p.rev != rev_) {
        glUniformMatrix4fv(p.vp, 1, GL_FALSE, viewProj_.m);
        glUniform3f(p.eye, eye_.x, eye_.y, eye_.z);
        glUniform3fv(p.bMin, 12, occMin_);
        glUniform3fv(p.bMax, 12, occMax_);
        glUniform3fv(p.gMin, 4, grpMin_);
        glUniform3fv(p.gMax, 4, grpMax_);
        glUniform1i(p.boxN, occN_);
        glUniform1f(p.exposure, exposure_);
        glUniform1f(p.baked, baked_ ? 1.0f : 0.0f);
        glUniform2f(p.lmInv, lmW_ > 0 ? 1.0f / static_cast<float>(lmW_) : 1.0f, lmH_ > 0 ? 1.0f / static_cast<float>(lmH_) : 1.0f);
        glUniform3f(p.flashPos, flashPos_.x, flashPos_.y, flashPos_.z);
        glUniform3f(p.flashCol, flashCol_.x, flashCol_.y, flashCol_.z);
        glUniform1f(p.flashR, flashR_);
        if (lmTex_) {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, lmTex_);
        }
        p.rev = rev_;
    }
    if (p.probeSent[0] != probe_[0] || p.probeSent[1] != probe_[1]) {
        glUniform2f(p.probe, probe_[0], probe_[1]);
        p.probeSent[0] = probe_[0];
        p.probeSent[1] = probe_[1];
    }
    if (std::memcmp(p.flutterSent, flutter_, sizeof(flutter_)) != 0) {
        glUniform4fv(p.flutter, 1, flutter_);
        std::memcpy(p.flutterSent, flutter_, sizeof(flutter_));
    }
}

// Only the programs that still choose at run time have these uniforms; the others ignore them.
void GLESRenderer::Material(World& p, int surf, bool lit, bool unlit) {
    if (p.surf >= 0 && p.surfSent != surf) {
        glUniform1i(p.surf, surf);
        p.surfSent = surf;
    }
    if (p.lit >= 0 && p.litSent != static_cast<int>(lit)) {
        glUniform1i(p.lit, lit ? 1 : 0);
        p.litSent = static_cast<int>(lit);
    }
    if (p.unlit >= 0 && p.unlitSent != static_cast<int>(unlit)) {
        glUniform1f(p.unlit, unlit ? 1.0f : 0.0f);
        p.unlitSent = static_cast<int>(unlit);
    }
}

void GLESRenderer::Enter3d() {
    if (mode_ == 1) return;
    FlushRects();
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);  // winding of the blockout cube is not relied upon yet
    mode_ = 1;
}

void GLESRenderer::EnterBlend(Blend mode) {
    if (mode_ == 3 && blend_ == mode) return;
    if (mode_ != 1 && mode_ != 3) {
        FlushRects();
        drawnSurf_ = surf_;
        drawnLit_ = lit_ && lmTex_;
    }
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
    mode_ = 3;
    blend_ = mode;
}

void GLESRenderer::SetOccluders(const float (*boxes)[6], int count) {
    FlushBoxes();
    occN_ = boxes ? std::clamp(count, 0, 12) : 0;
    for (int i = 0; i < occN_; ++i)
        for (int k = 0; k < 3; ++k) {
            occMin_[i * 3 + k] = boxes[i][k];
            occMax_[i * 3 + k] = boxes[i][3 + k];
            float& lo = grpMin_[i / 3 * 3 + k];
            float& hi = grpMax_[i / 3 * 3 + k];
            lo = i % 3 == 0 ? boxes[i][k] : std::min(lo, boxes[i][k]);
            hi = i % 3 == 0 ? boxes[i][3 + k] : std::max(hi, boxes[i][3 + k]);
        }
    mode_ = (mode_ == 2) ? 2 : 0;
    ++rev_;
}

void GLESRenderer::SetBrightness(float b) {
    FlushBoxes();
    exposure_ = b;
    mode_ = (mode_ == 2) ? 2 : 0;
    ++rev_;
}

void GLESRenderer::EnterSprites() {
    if (mode_ == 4) return;
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glEnable(GL_BLEND);
    glBindVertexArray(vaoFx_);
    mode_ = 4;
    fxBlend_ = -1;
    curFx_ = nullptr;
}

void GLESRenderer::UseFx(Fx& f) {
    if (curFx_ != &f) {
        glUseProgram(f.id);
        curFx_ = &f;
        cur_ = nullptr;
    }
    if (f.rev != rev_) {
        glUniformMatrix4fv(f.vp, 1, GL_FALSE, viewProj_.m);
        f.rev = rev_;
    }
}

void GLESRenderer::DrawSprite(const Float3& center, float size, const float* rgba, float seed, int kind, Blend mode) {
    if (!ready_ || !inFrame_ || !fxAll_.id) return;
    FlushBoxes();
    FlushRects();
    EnterSprites();
    Fx& f = FxFor(kind);
    UseFx(f);
    if (fxBlend_ != static_cast<int>(mode)) {
        glBlendFunc(GL_SRC_ALPHA, mode == Blend::Add ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
        fxBlend_ = static_cast<int>(mode);
    }
    glUniform3f(f.r, camRight_.x, camRight_.y, camRight_.z);
    glUniform3f(f.u, camUp_.x, camUp_.y, camUp_.z);
    glUniform3f(f.c, center.x, center.y, center.z);
    glUniform1f(f.s, size);
    glUniform4f(f.col, rgba[0], rgba[1], rgba[2], rgba[3]);
    glUniform1f(f.seed, seed);
    glUniform1i(f.kind, kind);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

bool GLESRenderer::DrawSurfaceSprite(const Float3& center, const Float3& u, const Float3& v, const float* rgba, float seed, int kind) {
    if (!ready_ || !inFrame_ || !fxAll_.id) return false;
    FlushBoxes();
    FlushRects();
    EnterSprites();
    Fx& f = FxFor(kind);
    UseFx(f);
    if (fxBlend_ != static_cast<int>(Blend::Alpha)) {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        fxBlend_ = static_cast<int>(Blend::Alpha);
    }
    glUniform3f(f.r, u.x, u.y, u.z);
    glUniform3f(f.u, v.x, v.y, v.z);
    glUniform3f(f.c, center.x, center.y, center.z);
    glUniform1f(f.s, 1.0f);
    glUniform4f(f.col, rgba[0], rgba[1], rgba[2], rgba[3]);
    glUniform1f(f.seed, seed);
    glUniform1i(f.kind, kind);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    return true;
}

void GLESRenderer::DrawBoxBlend(const Mat4& world, const Float3& color, float alpha, Blend mode) {
    if (!ready_ || !inFrame_) return;
    FlushBoxes();
    EnterBlend(mode);
    World& p = Flat();
    Use(p);
    Material(p, drawnSurf_, drawnLit_, true);
    glBindVertexArray(vao_);
    const Float3 colors[3] = {color, color, color};
    DrawIndexed(p, world, colors);
    glUniform1f(p.alpha, alpha);
    glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr);
}

void GLESRenderer::DrawIndexed(const World& p, const Mat4& world, const Float3 colors[3]) {
    float nm[9];
    NormalMatrix(world, nm);
    glUniformMatrix4fv(p.world, 1, GL_FALSE, world.m);
    glUniformMatrix3fv(p.normal, 1, GL_FALSE, nm);
    const float c[9] = {colors[0].x, colors[0].y, colors[0].z, colors[1].x, colors[1].y,
                        colors[1].z, colors[2].x, colors[2].y, colors[2].z};
    glUniform3fv(p.colors, 3, c);
}

void GLESRenderer::DrawBox(const Mat4& world, const Float3& color, bool grid) {
    (void)grid;
    DrawShape(BoxShape::Cube, world, color);
}

GLESRenderer::World* GLESRenderer::BoxProgram(int surf) {
    if (surf < 0 || surf >= kSurfaceCount) return nullptr;
    World& p = boxes_[surf];
    if (!p.id && !p.failed) BuildWorld(p, surf, 0, false, true);
    return p.id ? &p : nullptr;
}

void GLESRenderer::DrawShape(BoxShape shape, const Mat4& world, const Float3& color) {
    if (!ready_ || !inFrame_) return;
    const int k = static_cast<int>(shape);
    drawnSurf_ = surf_;
    drawnLit_ = false;
    if (!BoxProgram(surf_) || !shapes_[k].vao) {  // no instanced variant: one call per box
        Enter3d();
        World& p = WorldFor(surf_, false);  // the shared shapes have no lightmap coordinates
        Use(p);
        Material(p, surf_, false, false);
        glBindVertexArray(vao_);
        const Float3 colors[3] = {color, color, color};
        DrawIndexed(p, world, colors);
        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, nullptr);
        return;
    }
    float nm[9];
    NormalMatrix(world, nm);
    const float* m = world.m;
    const float inst[kInstanceFloats] = {m[0], m[1], m[2],  m[4],  m[5],    m[6],    m[8],    m[9],    m[10],
                                         m[12], m[13], m[14], nm[0], nm[1], nm[2], nm[3], nm[4], nm[5],
                                         nm[6], nm[7], nm[8], color.x, color.y, color.z, probe_[0], probe_[1]};
    std::vector<float>& batch = boxBatch_[surf_][k];
    batch.insert(batch.end(), inst, inst + kInstanceFloats);
    ++boxPending_;
}

// Draws everything gathered so far. Called before anything that depends on it (blending, the sky, the HUD)
// and before the camera or the lights change.
void GLESRenderer::FlushBoxes() {
    if (boxPending_ == 0 || !ready_) return;
    boxPending_ = 0;
    Enter3d();
    float flutter[4];
    std::memcpy(flutter, flutter_, sizeof(flutter));
    flutter_[0] = 0.0f;
    for (int s = 0; s < kSurfaceCount; ++s)
        for (int k = 0; k < kShapes; ++k) {
            std::vector<float>& batch = boxBatch_[s][k];
            if (batch.empty()) continue;
            World& p = boxes_[s];
            Use(p);
            Material(p, s, false, false);
            glBindVertexArray(shapes_[k].vao);
            glBindBuffer(GL_ARRAY_BUFFER, vboInst_);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch.size() * sizeof(float)), batch.data(), GL_STREAM_DRAW);
            glDrawElementsInstanced(GL_TRIANGLES, shapes_[k].count, GL_UNSIGNED_SHORT, nullptr,
                                    static_cast<GLsizei>(batch.size() / kInstanceFloats));
            batch.clear();
        }
    std::memcpy(flutter_, flutter, sizeof(flutter));
}

// The box shapes: a unit box whose edges are taken off by `cut`, optionally narrowed along one axis.
void GLESRenderer::BuildShapes() {
    glGenBuffers(1, &vboInst_);
    for (int k = 0; k < kShapes; ++k) {
        const BoxShape shape = static_cast<BoxShape>(k);
        const float cut = shape == BoxShape::Cube ? 0.0f : (shape == BoxShape::Round ? 0.40f : 0.17f);
        std::vector<float> lines = {-0.5f, 0.5f};
        if (shape == BoxShape::Round) lines = {-0.5f, -0.5f + cut * 0.3f, -0.5f + cut, 0.0f, 0.5f - cut, 0.5f - cut * 0.3f, 0.5f};
        else if (cut > 0.0f) lines = {-0.5f, -0.5f + cut, 0.5f - cut, 0.5f};
        std::vector<float> v;
        std::vector<unsigned short> idx;
        for (int axis = 0; axis < 3; ++axis)
            for (int side = 0; side < 2; ++side) {
                const int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3, n = static_cast<int>(lines.size());
                const unsigned short base = static_cast<unsigned short>(v.size() / 6);
                for (int j = 0; j < n; ++j)
                    for (int i = 0; i < n; ++i) {
                        float p[3], nrm[3] = {0, 0, 0};
                        p[axis] = side ? 0.5f : -0.5f;
                        p[a1] = lines[static_cast<size_t>(i)];
                        p[a2] = lines[static_cast<size_t>(j)];
                        if (cut > 0.0f) {
                            float q[3], len = 0.0f;
                            for (int c = 0; c < 3; ++c) {
                                q[c] = std::clamp(p[c], -0.5f + cut, 0.5f - cut);
                                nrm[c] = p[c] - q[c];
                                len += nrm[c] * nrm[c];
                            }
                            len = std::sqrt(len);
                            for (int c = 0; c < 3; ++c) {
                                nrm[c] /= len;
                                p[c] = q[c] + nrm[c] * cut;
                            }
                        } else {
                            nrm[axis] = side ? 1.0f : -1.0f;
                        }
                        // narrowed limbs (along z) and chests (along y); the normals follow the slant
                        const int along = shape == BoxShape::Taper ? 2 : (shape == BoxShape::Chest ? 1 : -1);
                        if (along >= 0) {
                            const float a = shape == BoxShape::Taper ? 0.93f : 0.92f, b = shape == BoxShape::Taper ? -0.22f : 0.16f;
                            const float sc = a + b * p[along];
                            const int c1 = (along + 1) % 3, c2 = (along + 2) % 3;
                            const float slant = (p[c1] * nrm[c1] + p[c2] * nrm[c2]) * b / sc;
                            nrm[c1] /= sc;
                            nrm[c2] /= sc;
                            nrm[along] -= slant;
                            p[c1] *= sc;
                            p[c2] *= sc;
                            const float len = std::sqrt(nrm[0] * nrm[0] + nrm[1] * nrm[1] + nrm[2] * nrm[2]);
                            for (int c = 0; c < 3; ++c) nrm[c] /= len;
                        }
                        v.insert(v.end(), {p[0], p[1], p[2], nrm[0], nrm[1], nrm[2]});
                    }
                for (int j = 0; j + 1 < n; ++j)
                    for (int i = 0; i + 1 < n; ++i) {
                        const unsigned short a = static_cast<unsigned short>(base + j * n + i), b = static_cast<unsigned short>(a + 1),
                                             c = static_cast<unsigned short>(a + n), d = static_cast<unsigned short>(c + 1);
                        idx.insert(idx.end(), {a, b, d, a, d, c});
                    }
            }
        Shape& s = shapes_[k];
        s.count = static_cast<GLsizei>(idx.size());
        glGenVertexArrays(1, &s.vao);
        glBindVertexArray(s.vao);
        glGenBuffers(1, &s.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, s.vbo);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STATIC_DRAW);
        glGenBuffers(1, &s.ibo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s.ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * sizeof(unsigned short)), idx.data(), GL_STATIC_DRAW);
        for (GLuint a = 0; a < 2; ++a) {
            glEnableVertexAttribArray(a);
            glVertexAttribPointer(a, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(sizeof(float) * 3 * a));
        }
        glBindBuffer(GL_ARRAY_BUFFER, vboInst_);
        size_t offset = 0;
        for (GLuint a = 3; a <= 11; ++a) {
            const GLint n = a == 11 ? 2 : 3;
            glEnableVertexAttribArray(a);
            glVertexAttribPointer(a, n, GL_FLOAT, GL_FALSE, kInstanceFloats * sizeof(float), reinterpret_cast<void*>(offset));
            glVertexAttribDivisor(a, 1);
            offset += sizeof(float) * static_cast<size_t>(n);
        }
        glBindVertexArray(0);
    }
}

void GLESRenderer::DrawChunks(const GpuMesh& m, const Mat4& world) {
    // the four side planes of the current view (points with a * p + d >= 0 are inside)
    const float* v = viewProj_.m;
    float pl[4][4];
    for (int k = 0; k < 4; ++k) {
        const int row = k / 2;
        const float sign = k % 2 ? -1.0f : 1.0f;
        for (int c = 0; c < 4; ++c) pl[k][c] = v[c * 4 + 3] + sign * v[c * 4 + row];
    }
    GLsizei first = 0, count = 0;
    auto flush = [&]() {
        if (count) glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_SHORT,
                                  reinterpret_cast<const void*>(static_cast<size_t>(first) * sizeof(unsigned short)));
    };
    for (const Chunk& c : m.chunks) {
        float mid[3], half[3];
        for (int a = 0; a < 3; ++a) {
            mid[a] = c.mid[0] * world.m[a] + c.mid[1] * world.m[4 + a] + c.mid[2] * world.m[8 + a] + world.m[12 + a];
            half[a] = c.half[0] * std::fabs(world.m[a]) + c.half[1] * std::fabs(world.m[4 + a]) + c.half[2] * std::fabs(world.m[8 + a]);
        }
        bool inside = true;
        for (const auto& q : pl)
            inside = inside && q[0] * mid[0] + q[1] * mid[1] + q[2] * mid[2] + q[3] +
                                       std::fabs(q[0]) * half[0] + std::fabs(q[1]) * half[1] + std::fabs(q[2]) * half[2] >= 0.0f;
        if (!inside) continue;
        // neighbours in the buffer go in one call, over a short hidden stretch too
        if (count && c.first - (first + count) <= 600) {
            count = c.first + c.count - first;
        } else {
            flush();
            first = c.first;
            count = c.count;
        }
    }
    flush();
}

int GLESRenderer::CreateMesh(const MeshVertex* vertices, size_t vertexCount, const uint32_t* indices, size_t indexCount) {
    if (!ready_ || vertexCount == 0 || vertexCount > 65535 || indexCount == 0) return -1;
    std::vector<unsigned short> idx(indexCount);
    for (size_t i = 0; i < indexCount; ++i) idx[i] = static_cast<unsigned short>(indices[i]);

    GpuMesh m;
    m.count = static_cast<GLsizei>(indexCount);
    SplitIntoCells(vertices, idx, m.chunks);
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
    const bool lit = lit_ && lmTex_;
    World& p = WorldFor(surf_, lit);
    Use(p);
    Material(p, surf_, lit, false);
    drawnSurf_ = surf_;
    drawnLit_ = lit;
    glBindVertexArray(m.vao);
    (void)grid;
    DrawIndexed(p, world, colors);
    if (m.chunks.empty())
        glDrawElements(GL_TRIANGLES, m.count, GL_UNSIGNED_SHORT, nullptr);
    else
        DrawChunks(m, world);
}

void GLESRenderer::DrawMeshGlass(int mesh, const Mat4& world, const Float3 colors[3]) {
    if (!ready_ || !inFrame_ || mesh < 0 || static_cast<size_t>(mesh) >= meshes_.size()) return;
    FlushBoxes();
    Enter3d();
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);  // the shader gives the reflection and how much it hides
    glDepthMask(GL_FALSE);
    DrawMesh(mesh, world, colors, false);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void GLESRenderer::DrawRect2D(float x, float y, float w, float h, float r, float g, float b, float a) {
    if (!ready_ || !inFrame_) return;
    FlushBoxes();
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
    FlushBoxes();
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
    cur_ = nullptr;
    glUniform2f(uScreen_, static_cast<float>(width_), static_cast<float>(height_));
    glBindVertexArray(vao2d_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo2d_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch_.size() * sizeof(float)), batch_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch_.size() / 6));
    batch_.clear();
}

bool GLESRenderer::SetPostFx(const PostFx& fx) {
    postFx_ = fx;
    return ready_ && progPost_ != 0 && !postBroken_;
}

void GLESRenderer::DropScene() {
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (sceneTex_) glDeleteTextures(1, &sceneTex_);
    if (sceneDepth_) glDeleteRenderbuffers(1, &sceneDepth_);
    fbo_ = sceneTex_ = sceneDepth_ = 0;
    sceneW_ = sceneH_ = 0;
}

bool GLESRenderer::EnsureScene(int w, int h) {
    if (postBroken_) return false;
    if (fbo_ && w == sceneW_ && h == sceneH_) return true;
    DropScene();
    glGenTextures(1, &sceneTex_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 5);  // the bloom reads levels 3 and 5, nothing deeper
    glGenerateMipmap(GL_TEXTURE_2D);
    glGenRenderbuffers(1, &sceneDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, sceneDepth_);
    glGenFramebuffers(1, &fbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    // 4x anti-aliasing resolved on the tile: nearly free on phone GPUs, used when the driver offers it
    using Msaa2D = void (*)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
    using MsaaRb = void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
    const char* ext = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    Msaa2D tex2d = nullptr;
    MsaaRb storage = nullptr;
    if (ext && std::strstr(ext, "GL_EXT_multisampled_render_to_texture")) {
        tex2d = reinterpret_cast<Msaa2D>(eglGetProcAddress("glFramebufferTexture2DMultisampleEXT"));
        storage = reinterpret_cast<MsaaRb>(eglGetProcAddress("glRenderbufferStorageMultisampleEXT"));
    }
    bool ok = false;
    for (int attempt = 0; attempt < 2 && !ok; ++attempt) {
        if (attempt == 0 && (!tex2d || !storage)) continue;
        if (attempt == 0) {
            storage(GL_RENDERBUFFER, 4, GL_DEPTH24_STENCIL8, w, h);
            tex2d(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex_, 0, 4);
        } else {
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex_, 0);
        }
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, sceneDepth_);
        ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE && glGetError() == GL_NO_ERROR;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ok) {
        core::Log("GLES: offscreen scene not available, post processing off");
        DropScene();
        postBroken_ = true;
        return false;
    }
    sceneW_ = w;
    sceneH_ = h;
    return true;
}

bool GLESRenderer::EnsureMonitor(int w, int h) {
    if (monitorBroken_) return false;
    if (monitorFbo_ && w == monitorW_ && h == monitorH_) return true;
    if (monitorFbo_) glDeleteFramebuffers(1, &monitorFbo_);
    if (monitorTex_) glDeleteTextures(1, &monitorTex_);
    if (monitorDepth_) glDeleteRenderbuffers(1, &monitorDepth_);
    monitorDrawn_ = false;
    glGenTextures(1, &monitorTex_);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, monitorTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glActiveTexture(GL_TEXTURE0);
    glGenRenderbuffers(1, &monitorDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, monitorDepth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glGenFramebuffers(1, &monitorFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, monitorFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, monitorTex_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, monitorDepth_);
    const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ok) {
        core::Log("GLES: monitor picture not available");
        monitorBroken_ = true;
        return false;
    }
    monitorW_ = w;
    monitorH_ = h;
    return true;
}

bool GLESRenderer::BeginScreen(int width, int height, const Mat4& view, const Mat4& proj, const Float3& eye) {
    if (!ready_ || inFrame_ || !progMonitor_ || !EnsureMonitor(width, height)) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, monitorFbo_);
    monitorActive_ = true;
    glViewport(0, 0, monitorW_, monitorH_);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glClearColor(0.45f, 0.58f, 0.75f, 1.0f);
    glClearDepthf(1.0f);
    glClearStencil(0);
    glDisable(GL_STENCIL_TEST);
    glStencilMask(0xFF);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    inFrame_ = true;
    batch_.clear();
    for (auto& surface : boxBatch_)
        for (auto& shape : surface) shape.clear();
    boxPending_ = 0;
    SetCamera(view, proj, eye);
    return true;
}

void GLESRenderer::EndScreen() {
    if (!monitorActive_) return;
    FlushBoxes();
    FlushRects();
    const GLenum drop[1] = {GL_DEPTH_STENCIL_ATTACHMENT};
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, drop);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    monitorActive_ = false;
    monitorDrawn_ = true;
    inFrame_ = false;
    mode_ = 0;
    cur_ = nullptr;
    curFx_ = nullptr;
    ++rev_;
}

bool GLESRenderer::DrawScreen(const Float3& center, const Float3& right, const Float3& up, float time) {
    if (!ready_ || !inFrame_ || monitorActive_ || !monitorDrawn_ || !progMonitor_) return false;
    FlushBoxes();
    FlushRects();
    glUseProgram(progMonitor_);
    cur_ = nullptr;
    curFx_ = nullptr;
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, monitorTex_);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(monTex_, 1);
    glUniformMatrix4fv(monVp_, 1, GL_FALSE, viewProj_.m);
    glUniform3f(monC_, center.x, center.y, center.z);
    glUniform3f(monR_, right.x, right.y, right.z);
    glUniform3f(monU_, up.x, up.y, up.z);
    glUniform1f(monTime_, time);
    glBindVertexArray(vaoFx_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    mode_ = 0;
    return true;
}

void GLESRenderer::EndScene() {
    FlushBoxes();
    if (!ready_ || !inFrame_ || !sceneActive_) return;
    FlushRects();
    const GLenum drop[1] = {GL_DEPTH_STENCIL_ATTACHMENT};
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, drop);  // depth never leaves the tile
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    sceneActive_ = false;
    // the post pass covers every pixel: tell the tiled GPU not to fetch the old screen back first
    const GLenum old[3] = {GL_COLOR, GL_DEPTH, GL_STENCIL};
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 3, old);
    glViewport(0, 0, width_, height_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, sceneTex_);
    if (postFx_.bloom > 0.0f) glGenerateMipmap(GL_TEXTURE_2D);
    glUseProgram(progPost_);
    glUniform1i(post_[0], 0);
    glUniform2f(post_[1], 1.0f / static_cast<float>(sceneW_), 1.0f / static_cast<float>(sceneH_));
    glUniform1f(post_[2], Aspect());
    glUniform1f(post_[3], postFx_.time);
    glUniform1f(post_[4], postFx_.distortion);
    glUniform1f(post_[5], postFx_.chroma);
    glUniform1f(post_[6], postFx_.grain);
    glUniform1f(post_[7], postFx_.vignette);
    glUniform1f(post_[8], postFx_.scan);
    glUniform1f(post_[9], postFx_.bloom);
    glUniform1f(post_[10], postFx_.hurt);
    glUniform1f(post_[11], postFx_.skew);
    glUniform2f(post_[12], postFx_.motionX, postFx_.motionY);
    glUniform1f(post_[13], 0.0f);
    glBindVertexArray(vaoFx_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    mode_ = 0;
    cur_ = nullptr;
    ++rev_;  // texture unit 0 holds the scene now: the lightmap has to be bound again
}

bool GLESRenderer::DrawSkyDome(const Float3& f, const Float3& r, const Float3& u, float tanX, float tanY, float time) {
    FlushBoxes();
    if (!ready_ || !inFrame_ || !progSky_) return false;
    FlushRects();
    glUseProgram(progSky_);
    cur_ = nullptr;
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glUniform3f(skyF_, f.x, f.y, f.z);
    glUniform3f(skyR_, r.x, r.y, r.z);
    glUniform3f(skyU_, u.x, u.y, u.z);
    glUniform2f(skyTan_, tanX, tanY);
    glUniform1f(skyTime_, time);
    glUniform1f(skyExp_, exposure_);
    glUniform1f(skyDepth_, 1.0f);
    glBindVertexArray(vaoFx_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    mode_ = 0;
    return true;
}

bool GLESRenderer::SetLightmap(const uint8_t* rgba, int width, int height) {
    if (!ready_ || !rgba || width <= 0 || height <= 0) return false;
    if (!lmTex_) glGenTextures(1, &lmTex_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, lmTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &lmTex_);
        lmTex_ = 0;
        return false;
    }
    lmW_ = width;
    lmH_ = height;
    mode_ = 0;
    ++rev_;
    return true;
}

void GLESRenderer::SetBakedShadows(bool enabled) {
    if (baked_ == enabled) return;
    baked_ = enabled;
    mode_ = (mode_ == 2) ? 2 : 0;
    ++rev_;
}

void GLESRenderer::SetSurface(int surface, bool lit) {
    surf_ = surface;
    lit_ = lit;
}

void GLESRenderer::SetFlutter(float amplitude, float time, float height, float halfWidth) {
    flutter_[0] = amplitude;
    flutter_[1] = time;
    flutter_[2] = height;
    flutter_[3] = halfWidth;
}

void GLESRenderer::SetProbe(float sun, float ambient) {
    probe_[0] = sun;
    probe_[1] = ambient;
}

void GLESRenderer::SetFlashLight(const Float3& pos, const Float3& color, float radius) {
    FlushBoxes();
    flashPos_ = pos;
    flashCol_ = color;
    flashR_ = radius;
    mode_ = (mode_ == 2) ? 2 : 0;
    ++rev_;
}

void GLESRenderer::EndFrame() {
    FlushBoxes();
    if (!ready_ || !inFrame_) return;
    EndScene();
    FlushRects();
    inFrame_ = false;
    glBindVertexArray(0);
    const GLenum done[2] = {GL_DEPTH, GL_STENCIL};  // only the picture has to reach memory
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 2, done);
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
    prog2d_ = vao_ = vbo_ = ibo_ = vao2d_ = vbo2d_ = 0;  // GL objects die with the context
    for (auto& pair : world_)
        for (World& p : pair) p = World{};
    flat_ = generic_ = World{};
    for (World& p : boxes_) p = World{};
    for (Shape& shape : shapes_) shape = Shape{};
    vboInst_ = 0;
    for (auto& surface : boxBatch_)
        for (auto& shape : surface) shape.clear();
    boxPending_ = 0;
    for (Fx& f : fx_) f = Fx{};
    fxAll_ = Fx{};
    cur_ = nullptr;
    curFx_ = nullptr;
    progSky_ = progPost_ = lmTex_ = fbo_ = sceneTex_ = sceneDepth_ = 0;
    progMonitor_ = monitorFbo_ = monitorTex_ = monitorDepth_ = 0;
    monitorW_ = monitorH_ = 0;
    monitorActive_ = monitorDrawn_ = monitorBroken_ = false;
    sceneW_ = sceneH_ = lmW_ = lmH_ = 0;
    sceneActive_ = postBroken_ = false;
    meshes_.clear();
    batch_.clear();
    ready_ = false;
    inFrame_ = false;
    mode_ = 0;
}

}  // namespace render
