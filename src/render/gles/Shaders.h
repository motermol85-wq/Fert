#pragma once
// GLSL ES 3.0 sources of the world, sky and body camera shaders.
// Colours arrive in sRGB; lighting is done in linear space and converted back at the end.

namespace render::shaders {

inline const char* kVS3d = R"(#version 300 es
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in float aMat;
uniform mat4 uWorld;
uniform mat4 uVP;
uniform mat3 uNormal;
uniform vec3 uColors[3];
uniform int uLit;       // static level: aMat is a lightmap texel (u + 2048 * v)
uniform vec2 uLmInv;    // 1 / lightmap size
uniform vec4 uFlutter;  // hanging paper: amplitude (0 = rigid), time, sheet height, half width
uniform int uSurf;
out vec3 vN;
out vec3 vWorld;
out vec3 vAlbedo;
out vec3 vLocal;        // object space in metres: patterns stick to moving things
out vec2 vLm;
uniform vec3 uEye;
flat out int vPart;
// how far a sheet pinned along its top edge stands away from the wall at p
float lift(vec2 p) {
    float s = clamp(-p.y / uFlutter.z, 0.0, 1.0);
    float side = min(abs(p.x) / uFlutter.w, 1.0);
    float t = uFlutter.y;
    float gust = 0.55 + 0.45 * sin(t * 0.7) * sin(t * 0.23 + 1.0);
    float wave = 0.6 * sin(t * 4.1 + p.x * 5.0 - s * 3.0) + 0.4 * sin(t * 9.3 + p.x * 13.0 - s * 7.0);
    return uFlutter.x * s * s * (0.6 + 0.4 * side) * (0.30 + gust * (0.65 + 0.65 * wave));
}
void main() {
    vec3 pos = aPos, nrm = aNrm;
    if (uFlutter.x > 0.0) {
        const float e = 0.02;
        float dx = (lift(pos.xy + vec2(e, 0.0)) - lift(pos.xy - vec2(e, 0.0))) / (2.0 * e);
        float dy = (lift(pos.xy + vec2(0.0, e)) - lift(pos.xy - vec2(0.0, e))) / (2.0 * e);
        pos.z += lift(pos.xy);
        nrm = normalize(vec3(-dx, -dy, 1.0));
    }
    vec4 w = uWorld * vec4(pos, 1.0);
    vWorld = w.xyz;
    vN = uNormal * nrm;
    vLocal = aPos * vec3(length(uWorld[0].xyz), length(uWorld[1].xyz), length(uWorld[2].xyz));
    vec3 c;
    if (uLit == 1) {
        float v = floor((aMat + 0.5) / 2048.0);
        float u = aMat - v * 2048.0;
        vLm = (vec2(u, v) + 0.5) * uLmInv;
        c = uColors[0];
        vPart = 0;
    } else {
        vLm = vec2(0.0);
        int k = int(aMat + 0.5);
        // weapon materials 3..7 are fixed: bore dark, lens glass, brass, shotgun shell red, copper.
        // 8 is added on bevelled edges.
        int m = k % 8;
        c = m == 3 ? vec3(0.035, 0.035, 0.038) : (m == 4 ? vec3(0.07, 0.13, 0.20) : (m == 5 ? vec3(0.80, 0.62, 0.26)
            : (m == 6 ? vec3(0.62, 0.06, 0.05) : (m == 7 ? vec3(0.72, 0.38, 0.22) : uColors[min(m, 2)]))));
        if (uSurf == 14) {  // wounds: dark, raw meat, pink, pale, bone, then the victim's skin and head cover, clot
            c = m == 0 ? vec3(0.09, 0.004, 0.008) : (m == 1 ? vec3(0.42, 0.035, 0.045) : (m == 2 ? vec3(0.60, 0.22, 0.26)
                : (m == 3 ? vec3(0.73, 0.39, 0.41) : (m == 4 ? vec3(0.83, 0.76, 0.64) : (m == 5 ? uColors[0]
                : (m == 6 ? uColors[1] : vec3(0.22, 0.008, 0.012)))))));
        }
        vPart = k;
    }
    vAlbedo = c * c;  // sRGB -> linear (gamma 2.0 is close enough and much cheaper than pow)
    gl_Position = uVP * w;
}
)";

inline const char* kFS3d = R"(#version 300 es
precision highp float;
precision highp int;  // uLit is shared with the vertex shader: precisions must match
in vec3 vN;
in vec3 vWorld;
in vec3 vAlbedo;
in vec3 vLocal;
in vec2 vLm;
flat in int vPart;
uniform sampler2D uLightmap;
uniform int uLit;
uniform int uSurf;
uniform float uBaked;       // 1: baked sun shadows are on
uniform vec2 uProbe;        // moving objects: sun visibility, ambient factor
uniform vec3 uEye;
uniform float uUnlit;
uniform float uAlpha;
uniform vec3 uBMin[12];     // per pixel ray traced shadows of characters
uniform vec3 uBMax[12];
uniform int uBoxN;
uniform vec3 uGMin[4];      // one box around each character's three: most pixels miss it
uniform vec3 uGMax[4];
uniform float uExposure;
uniform vec3 uFlashPos;     // muzzle flash / explosion light
uniform vec3 uFlashCol;
uniform float uFlashR;
out vec4 oColor;

const vec3 kSunDir = vec3(-0.4397, 0.8305, -0.3420);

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
    return c * c;
}
// 1 on a joint of width w repeating every `period`, antialiased by the pixel footprint px
float joint(float x, float period, float w, float px) {
    float d = abs(fract(x / period + 0.5) - 0.5) * period;
    return (1.0 - smoothstep(w, w + px, d)) * clamp(period / (px * 6.0), 0.0, 1.0);
}
// signed distance to the nearest joint, for bevelled edges
float jointSide(float x, float period) { return (fract(x / period + 0.5) - 0.5) * period; }

void main() {
    if (uUnlit > 0.5) {
        oColor = vec4(sqrt(vAlbedo), uAlpha);
        return;
    }
    vec3 n = normalize(vN);
    vec3 albedo = vAlbedo;
    float spec = 0.10, gloss = 24.0, metal = 0.0, glow = 0.0, coat = 0.0;
    vec3 emit = vec3(0.0);    // lit displays
    float cab = 1.0;          // less sun and sky inside a car
    bool pane = false;

    // world space surface coordinates: u runs along the face, v up (or along Z on floors)
    vec3 an = abs(n);
    vec3 T, B;
    vec2 uv;
    if (an.y > 0.6) {
        uv = vWorld.xz; T = vec3(1.0, 0.0, 0.0); B = vec3(0.0, 0.0, 1.0);
    } else if (an.x > 0.6) {
        uv = vec2(vWorld.z, vWorld.y); T = vec3(0.0, 0.0, 1.0); B = vec3(0.0, 1.0, 0.0);
    } else {
        uv = vec2(vWorld.x, vWorld.y); T = vec3(1.0, 0.0, 0.0); B = vec3(0.0, 1.0, 0.0);
    }
    float px = max(length(fwidth(vWorld)), 0.002);
    float dist = length(vWorld - uEye);
    float detail = 1.0 - smoothstep(9.0, 32.0, dist);
    bool wall = an.y < 0.6;

    if (uSurf == 1) {  // cast concrete panels with bevelled joints, tie holes, stains
        float row = floor(uv.y / 1.2);
        vec2 p = vec2(uv.x + mod(row, 2.0) * 1.2, uv.y);
        float seam = max(joint(p.x, 2.4, 0.007, px), joint(p.y, 1.2, 0.007, px));
        float tint = 0.90 + 0.18 * hash(vec2(floor(p.x / 2.4), row));
        float n1 = vnoise(uv * 0.7), n2 = vnoise(uv * 3.3);
        albedo *= tint * (0.72 + 0.34 * n1 + 0.20 * n2);
        float speck = hash(floor(uv * 55.0));
        albedo *= 1.0 - 0.28 * step(0.90, speck) * detail + 0.16 * step(speck, 0.06) * detail;
        vec2 hp = vec2(abs(jointSide(p.x - 0.35, 2.4)), abs(jointSide(p.y - 0.3, 0.6)));
        albedo *= 1.0 - 0.55 * (1.0 - smoothstep(0.018, 0.018 + px, length(hp))) * detail;
        albedo *= 1.0 - 0.55 * seam;
        float sx = jointSide(p.x, 2.4), sy = jointSide(p.y, 1.2);
        n = normalize(n - T * sign(sx) * 0.55 * (1.0 - smoothstep(0.008, 0.028, abs(sx))) * detail
                        - B * sign(sy) * 0.55 * (1.0 - smoothstep(0.008, 0.028, abs(sy))) * detail
                        + (T * (vnoise(uv * 14.0) - 0.5) + B * (vnoise(uv * 14.0 + 7.0) - 0.5)) * 0.18 * detail);
        spec = 0.07;
    } else if (uSurf == 2) {  // brickwork with recessed mortar
        float bw = 0.26, bh = 0.09;
        float row = floor(uv.y / bh);
        vec2 p = vec2(uv.x + mod(row, 2.0) * bw * 0.5, uv.y);
        vec2 id = vec2(floor(p.x / bw), row);
        float h1 = hash(id), h2 = hash(id + 17.3);
        vec3 brick = albedo * mix(vec3(1.20, 0.92, 0.80), vec3(0.72, 0.70, 0.74), h1) * (0.70 + 0.55 * h2);
        brick *= 0.75 + 0.50 * vnoise(p * 22.0) * detail + 0.25 * (1.0 - detail);
        float m = max(joint(p.x, bw, 0.007, px), joint(p.y, bh, 0.007, px));
        vec3 mortar = vec3(0.24, 0.22, 0.19) * (0.8 + 0.4 * vnoise(uv * 40.0));
        float far = clamp(px * 40.0 - 0.6, 0.0, 1.0);
        albedo = mix(mix(brick, mortar, m), mix(albedo * 0.92, mortar, 0.14), far);
        float sx = jointSide(p.x, bw), sy = jointSide(p.y, bh);
        n = normalize(n - T * sign(sx) * 0.7 * (1.0 - smoothstep(0.008, 0.022, abs(sx))) * detail
                        - B * sign(sy) * 0.7 * (1.0 - smoothstep(0.008, 0.022, abs(sy))) * detail);
        albedo *= 0.82 + 0.34 * vnoise(uv * 0.6);
        spec = 0.05;
    } else if (uSurf == 3) {  // corrugated steel: trapezoid ribs, faded paint, rust, chips
        float fade = clamp(0.22 / (px * 7.0), 0.0, 1.0);
        float s = fract(uv.x / 0.22);
        float up = smoothstep(0.08, 0.16, s) - smoothstep(0.26, 0.34, s);
        float dn = smoothstep(0.58, 0.66, s) - smoothstep(0.76, 0.84, s);
        n = normalize(n + T * (dn - up) * 0.85 * fade);
        albedo *= 1.0 - 0.16 * fade * (1.0 - step(0.30, s) * step(s, 0.62));
        albedo *= 0.80 + 0.40 * vnoise(uv * 0.45);
        float r = vnoise(uv * 1.6) * 0.62 + vnoise(uv * 8.0) * 0.38;
        float low = wall ? (1.0 - smoothstep(0.0, 0.55, vWorld.y)) : 0.25;
        float rust = smoothstep(0.72, 0.80, r + low * 0.20);
        vec3 rustC = mix(vec3(0.16, 0.052, 0.014), vec3(0.055, 0.022, 0.010), vnoise(uv * 27.0));
        albedo = mix(albedo, rustC, rust * 0.92);
        float chip = step(0.86, vnoise(uv * 17.0)) * step(0.55, vnoise(uv * 2.3)) * detail;
        albedo = mix(albedo, vec3(0.30, 0.30, 0.31), chip * 0.6);
        float run = vnoise(vec2(uv.x * 7.0, uv.y * 0.6));
        albedo *= 1.0 - (wall ? 0.28 * smoothstep(0.62, 0.90, run) : 0.0);
        spec = 0.30 * (1.0 - rust); gloss = 36.0; metal = 0.25 * (1.0 - rust);
    } else if (uSurf == 4) {  // sawn planks with grain and nails
        float along = wall ? uv.x : uv.y, across = wall ? uv.y : uv.x;
        float idx = floor(across / 0.15);
        float h1 = hash(vec2(idx, 3.0));
        float grain = vnoise(vec2(along * 2.2 + h1 * 40.0, across * 55.0));
        float ring = sin(across * 140.0 + vnoise(vec2(along * 1.7, idx)) * 11.0);
        albedo *= (0.72 + 0.50 * h1) * (0.70 + 0.62 * grain) * (1.0 + 0.11 * ring * detail);
        float gap = joint(across, 0.15, 0.004, px);
        albedo *= 1.0 - 0.72 * gap;
        float sy = jointSide(across, 0.15);
        n = normalize(n - (wall ? B : T) * sign(sy) * 0.5 * (1.0 - smoothstep(0.004, 0.016, abs(sy))) * detail);
        vec2 nail = vec2(abs(jointSide(along, 0.9)) - 0.035, fract(across / 0.15) * 0.15 - 0.075);
        albedo *= 1.0 - 0.6 * (1.0 - smoothstep(0.008, 0.008 + px, length(nail))) * detail;
        albedo *= 0.85 + 0.30 * vnoise(uv * 1.1);
        spec = 0.08; gloss = 16.0;
    } else if (uSurf == 5) {  // yard: asphalt by the spawn, concrete slabs in the middle, gravel, cracks
        float slabZone = step(-15.0, vWorld.z) * step(vWorld.z, 15.2);
        float g = hash(floor(uv * 38.0));
        albedo *= mix(1.0, 0.72 + 0.56 * g, detail * mix(1.0, 0.5, slabZone));
        float peb = hash(floor(uv * 13.0));
        albedo *= 1.0 + detail * (0.55 * step(0.975, peb) - 0.35 * step(peb, 0.02));
        float big = vnoise(uv * 0.16), mid = vnoise(uv * 1.3);
        albedo *= (0.70 + 0.55 * big) * (0.86 + 0.28 * mid);
        float seam = slabZone * max(joint(uv.x, 3.0, 0.012, px), joint(uv.y, 3.0, 0.012, px));
        albedo *= 1.0 - 0.55 * seam;
        if (detail > 0.01) {  // far away the cracks and grain are smaller than a pixel: skip the work
            float cracked = smoothstep(0.60, 0.74, vnoise(uv * 0.23));
            if (cracked > 0.0) {  // the crack lines are only worked out where there are any
                float c = abs(vnoise(uv * 0.75 + vnoise(uv * 2.3) * 0.9) - 0.5);
                float crack = (1.0 - smoothstep(0.002, 0.004 + px * 0.4, c)) * cracked * detail;
                albedo *= 1.0 - 0.45 * crack;
            }
            n = normalize(n + vec3(vnoise(uv * 9.0) - 0.5, 0.0, vnoise(uv * 9.0 + 5.0) - 0.5) * 0.30 * detail);
        }
        float dust = smoothstep(0.55, 0.85, vnoise(uv * 0.45 + 31.0));
        albedo = mix(albedo, vec3(0.19, 0.155, 0.105), dust * 0.35);
        spec = 0.06;
        // oil stains: irregular soft blotches, only here and there
        float oil = smoothstep(0.58, 0.74, vnoise(uv * 0.13 + 9.0));
        if (oil > 0.0) oil *= smoothstep(0.66, 0.78, vnoise(uv * 0.85 + 71.0) * 0.72 + vnoise(uv * 3.1) * 0.28);
        albedo *= 1.0 - 0.55 * oil;
        spec = mix(spec, 0.35, oil);
        // round cast iron manhole covers
        const vec2 kMan[5] = vec2[5](vec2(-26.0, -4.0), vec2(-8.0, 13.0), vec2(12.0, 2.0), vec2(28.0, -12.0), vec2(1.0, -20.0));
        for (int i = 0; i < 5; ++i) {
            vec2 d = vWorld.xz - kMan[i];
            float r = length(d);
            if (r > 0.46 || vWorld.y > 0.06) continue;
            float inside = 1.0 - smoothstep(0.44, 0.44 + px, r);
            float ring = joint(r - 0.36, 10.0, 0.012, px) + joint(r - 0.14, 10.0, 0.008, px);
            vec2 g = abs(fract(d * 13.0) - 0.5);
            float stud = step(max(g.x, g.y), 0.28) * step(r, 0.34) * step(0.16, r) * detail;
            vec3 iron = vec3(0.060, 0.052, 0.046) * (0.75 + 0.5 * vnoise(d * 22.0)) * (1.0 + 0.55 * stud);
            iron *= 1.0 - 0.7 * clamp(ring, 0.0, 1.0);
            albedo = mix(albedo, iron, inside);
            spec = mix(spec, 0.30, inside);
        }
    } else if (uSurf == 6) {  // painted steel: scratches and rust freckles
        albedo *= 0.86 + 0.28 * vnoise(uv * 1.7);
        float scratch = step(0.90, vnoise(vec2(uv.x * 3.0 + uv.y * 24.0, uv.y * 1.3 - uv.x * 3.0))) * detail;
        albedo = mix(albedo, albedo * 2.2 + 0.02, scratch * 0.5);
        float rs = smoothstep(0.80, 0.87, vnoise(uv * 6.0) * 0.6 + vnoise(uv * 19.0) * 0.4);
        albedo = mix(albedo, vec3(0.13, 0.045, 0.014), rs * 0.8);
        spec = 0.42 * (1.0 - rs); gloss = 40.0; metal = 0.35;
    } else if (uSurf == 7) {  // cloth, leather and skin of people; sandbags
        vec3 l = vLocal;
        if (uLit == 1) l = vWorld;
        float weave = vnoise(l.xy * 90.0 + l.z * 53.0);
        float fold = vnoise(vec2(l.x * 11.0 + l.z * 7.0, l.y * 17.0));
        albedo *= mix(1.0, 0.72 + 0.56 * weave, detail) * (0.80 + 0.40 * fold);
        spec = 0.03; gloss = 8.0;
    } else if (uSurf == 8) {  // window glass in a steel grid
        float frame = max(joint(uv.x, 0.9, 0.028, px), joint(uv.y, 0.7, 0.028, px));
        vec3 pane = albedo * (0.45 + 0.35 * vnoise(uv * 1.3));
        albedo = mix(pane, vec3(0.045, 0.045, 0.05), frame);
        spec = 0.9 * (1.0 - frame); gloss = 80.0; metal = 0.85 * (1.0 - frame);
    } else if (uSurf == 9) {
        glow = 1.0;
    } else if (uSurf == 12) {  // printed paper: fibres, creases, weather stains
        vec2 l = vLocal.xy;
        albedo *= 0.93 + 0.14 * vnoise(l * 190.0) * detail + 0.07 * (1.0 - detail);
        float crease = 1.0 - smoothstep(0.0, 0.006, abs(l.y + 0.46 + 0.02 * vnoise(l * 7.0)));
        albedo *= 1.0 - 0.14 * crease * detail;
        float stain = smoothstep(0.56, 0.86, vnoise(l * 4.3 + uv.x * 0.31));
        albedo = mix(albedo, albedo * vec3(0.72, 0.60, 0.40), stain * 0.55);
        spec = 0.04;
    } else if (uSurf == 14) {  // open wounds: wet, with a mottled grain
        if (vPart < 4 || vPart == 7) {
            albedo *= 0.72 + 0.56 * vnoise(vLocal.xy * 130.0 + vLocal.z * 90.0) * detail + 0.28 * (1.0 - detail);
            spec = 0.75; gloss = 55.0;
        } else {
            spec = 0.12; gloss = 20.0;
        }
    } else if (uSurf == 13) {  // vehicles
        if (vPart == 16) {  // the gap between two panels: the same paint, in shade
            albedo *= 0.42; spec = 0.10; gloss = 20.0;
        } else if (vPart >= 8) {  // the cab: lining, chrome, needle, plastic, dial, screen, stitching, cloth
            int m = vPart - 8;
            albedo = m == 0 ? vec3(0.22, 0.20, 0.17) : (m == 1 ? vec3(0.42, 0.43, 0.45) : (m == 2 ? vec3(0.55, 0.03, 0.012)
                : (m == 3 ? vec3(0.030, 0.030, 0.033) : (m == 4 ? vec3(0.006, 0.008, 0.011) : (m == 5 ? vec3(0.010, 0.030, 0.045)
                : (m == 6 ? vec3(0.55, 0.40, 0.22) : vec3(0.235, 0.105, 0.042)))))));
            if (m == 7) {  // tan leather: a fine grain and a soft shine
                albedo *= 0.84 + 0.32 * vnoise(vec2(vLocal.x + vLocal.z, vLocal.y + vLocal.z) * 210.0) * detail + 0.16 * (1.0 - detail);
                spec = 0.16; gloss = 18.0;
            } else if (m == 1) {
                spec = 0.8; gloss = 70.0; metal = 0.5;
            } else if (m == 4 || m == 5) {
                spec = 0.8; gloss = 120.0; coat = 0.5;
                if (m == 5) {  // a little map on the screen: streets, a route and a marker
                    vec2 q = vLocal.xy * 46.0;
                    float street = max(step(0.88, fract(q.x)), step(0.86, fract(q.y)));
                    float route = step(abs(vLocal.x - 0.05 * sin(vLocal.y * 40.0)), 0.006);
                    emit = vec3(0.015, 0.09, 0.14) + street * vec3(0.05, 0.16, 0.20) + route * vec3(0.55, 0.30, 0.02);
                }
            } else {
                spec = m == 3 ? 0.16 : 0.05; gloss = 22.0;
            }
            cab = 0.52 + 0.48 * smoothstep(0.50, 1.20, vLocal.y);  // darker down by the floor
        } else if (vPart == 3) {
            spec = 0.07; gloss = 10.0;
        } else if (vPart == 4) {  // glass: near black, mirrors the sky
            albedo = vec3(0.012, 0.020, 0.028); spec = 1.0; gloss = 160.0; metal = 0.30; coat = 1.3;
        } else if (vPart == 7) {  // car windows: a tinted pane, the cab behind it and the sky mirrored on it
            albedo = vec3(0.008, 0.016, 0.022); spec = 1.0; gloss = 160.0; coat = 0.85;
            pane = true;
        } else if (vPart == 5) {  // headlamp: a faceted reflector behind a clear lens
            albedo = vec3(0.55, 0.58, 0.60) * (0.75 + 0.45 * step(0.5, fract((vLocal.x + vLocal.y) * 38.0)));
            spec = 1.0; gloss = 90.0; metal = 0.45; coat = 1.0;
        } else if (vPart == 6) {
            albedo = vec3(0.70, 0.27, 0.01); spec = 0.6; gloss = 60.0; coat = 0.8;
        } else if (vPart == 2) {
            spec = 0.6; gloss = 70.0; coat = 0.8;
        } else if (vPart == 1) {
            spec = 0.45; gloss = 50.0; metal = 0.40; coat = 0.4;
        } else {  // lacquered paint with metal flakes and road dust low down
            albedo *= 0.94 + 0.12 * vnoise(vLocal.xz * 160.0 + vLocal.y * 90.0) * detail + 0.06 * (1.0 - detail);
            float dust = (1.0 - smoothstep(0.34, 0.82, vWorld.y)) * (0.45 + 0.75 * vnoise(vLocal.zy * 7.0));
            dust = clamp(dust * 0.6, 0.0, 1.0);
            albedo = mix(albedo, vec3(0.19, 0.15, 0.10), dust);
            spec = 0.75 * (1.0 - dust); gloss = 90.0; metal = 0.22 * (1.0 - dust); coat = 1.0 - dust;
        }
    } else if (uSurf == 10) {  // weapons: wood grain, brushed and worn steel, stippled polymer, brass
        vec3 l = vLocal;
        int m = vPart % 8;
        bool edge = vPart >= 8;
        bool wood = m == 1 && vAlbedo.r > vAlbedo.g * 2.0;
        if (m == 3) {
            spec = 0.02; gloss = 8.0;
        } else if (m == 4) {  // coated lens: mirrors the sky with a warm reflex
            spec = 1.0; gloss = 120.0; metal = 0.9;
        } else if (m == 5 || m == 7) {  // cartridge brass and copper
            albedo *= 0.85 + 0.3 * vnoise(l.zy * 420.0);
            spec = 0.9; gloss = 70.0; metal = 0.55;
        } else if (m == 6) {
            spec = 0.35; gloss = 40.0;
        } else if (wood) {
            float warp = vnoise(vec2(l.z * 9.0, l.y * 40.0)) * 7.0;
            float grain = vnoise(vec2(l.z * 16.0, (l.y * 260.0 + l.x * 210.0) + warp));
            float ring = sin(l.y * 520.0 + l.x * 300.0 + warp * 2.4);
            albedo *= (0.52 + 0.60 * grain) * (1.0 + 0.09 * ring);
            albedo *= 0.80 + 0.40 * vnoise(vec2(l.z * 7.0, l.y * 11.0));
            // glued layers of a laminated stock, then knocks and dents from use
            float ply = fract(l.y * 165.0 + l.x * 70.0 + vnoise(vec2(l.z * 6.0, 0.5)) * 0.4);
            albedo *= 1.0 - 0.24 * smoothstep(0.78, 0.86, ply) + 0.14 * smoothstep(0.90, 0.95, ply);
            float dent = smoothstep(0.80, 0.90, vnoise(vec2(l.z * 85.0, (l.y + l.x) * 130.0)));
            albedo *= 1.0 - 0.38 * dent;
            spec = 0.30; gloss = 44.0;
        } else if (m == 1) {
            float st = hash(floor(vec2(l.z + l.x, l.y) * 620.0));
            albedo *= 0.82 + 0.36 * st;
            albedo *= 0.88 + 0.24 * vnoise(l.zy * 26.0);
            float scuff = smoothstep(0.78, 0.92, vnoise(vec2(l.z * 40.0 + l.y * 14.0, (l.y + l.x * 0.8) * 540.0)))
                * smoothstep(0.35, 0.70, vnoise(l.zy * 19.0));
            albedo = albedo * (1.0 + 0.55 * scuff) + 0.008 * scuff;  // pale scrapes in the plastic
            spec = 0.18 + 0.10 * scuff; gloss = 20.0;
        } else {
            float brush = vnoise(vec2(l.z * 34.0, (l.x + l.y) * 1100.0));
            albedo *= 0.82 + 0.36 * brush;
            float wear = smoothstep(0.70, 0.86, vnoise(l.zy * 48.0) * 0.7 + vnoise(l.zx * 130.0) * 0.3);
            albedo = mix(albedo * 0.62, vec3(0.16, 0.155, 0.15), wear * (m == 0 ? 0.55 : 0.25));  // gunmetal, bare where rubbed
            // fine scratches along the gun
            float scratch = smoothstep(0.83, 0.93, vnoise(vec2(l.z * 90.0, (l.y + l.x * 0.7) * 1600.0)));
            albedo += vec3(0.045, 0.043, 0.040) * scratch;
            spec = m == 0 ? 0.36 : 0.24; gloss = 52.0; metal = m == 0 ? 0.28 : 0.18;
        }
        if (edge && m != 3 && m != 4) {  // edges are where the finish wears off and the light catches
            float rub = 0.30 + 0.70 * smoothstep(0.30, 0.75, vnoise(l.zy * 75.0 + l.x * 40.0));
            if (wood) { albedo *= 1.0 + 0.9 * rub; spec = 0.42; }
            else if (m == 1) { albedo = albedo * (1.0 + 0.5 * rub) + 0.010 * rub; spec = 0.32; gloss = 30.0; }
            else if (m <= 2) { albedo = mix(albedo, vec3(0.17, 0.16, 0.145), 0.55 * rub); spec = 0.55; gloss = 46.0; metal = 0.34; }
        }
    } else if (uSurf == 11) {  // buildings far outside the yard: rows of windows
        vec2 cell = vec2(floor(uv.x / 1.7), floor(uv.y / 1.5));
        float wx = step(0.22, fract(uv.x / 1.7)) * step(fract(uv.x / 1.7), 0.78);
        float wy = step(0.28, fract(uv.y / 1.5)) * step(fract(uv.y / 1.5), 0.80);
        float win = wx * wy * (wall ? 1.0 : 0.0);
        albedo *= 0.85 + 0.25 * vnoise(uv * 0.35);
        albedo = mix(albedo, vec3(0.012, 0.020, 0.035) + vec3(0.05, 0.07, 0.10) * hash(cell), win);
        spec = 0.6 * win; gloss = 60.0;
    }

    // wet ground: puddles that darken the concrete and mirror the sky
    float puddle = 0.0;
    if (uSurf == 5 && n.y > 0.8 && vWorld.y < 0.06) {
        float pn = vnoise(vWorld.xz * 0.23) * 0.65;
        if (pn + 0.35 > 0.66) pn += vnoise(vWorld.xz * 0.9) * 0.35;  // else no puddle whatever the second octave says
        puddle = smoothstep(0.66, 0.72, pn);
        albedo *= 1.0 - 0.60 * puddle;
        n = normalize(mix(n, vec3(0.0, 1.0, 0.0), puddle));
    }

    vec3 L = kSunDir;
    float diff = max(dot(n, L), 0.0);

    float sun, ao, lamp = 0.0;
    if (uLit == 1) {
        vec3 lm = texture(uLightmap, vLm).rgb;
        sun = mix(1.0, lm.r, uBaked);
        ao = lm.g;
        lamp = lm.b;
    } else {
        sun = uProbe.x;
        float vert = 1.0 - smoothstep(0.55, 0.9, an.y);
        ao = uProbe.y * mix(1.0, mix(0.55, 1.0, smoothstep(0.0, 1.6, vWorld.y)), vert);
        ao *= mix(0.65, 1.0, smoothstep(-0.9, 0.2, n.y));
        if (uSurf == 13 && vPart >= 8 && vPart < 16) {  // under a roof, lit through the windows
            sun *= 0.55 * cab;
            ao = (0.55 + 0.85 * cab) * uProbe.y;
        }
    }

    // per pixel ray traced shadows of nearby characters (slab test toward the sun)
    if (uBoxN > 0 && diff > 0.0 && sun > 0.05) {
        vec3 ro = vWorld + normalize(vN) * 0.03;
        vec3 inv = 1.0 / (L + vec3(1e-5));
        for (int g = 0; g < 4; ++g) {
            if (g * 3 >= uBoxN) break;
            vec3 g0 = (uGMin[g] - ro) * inv;
            vec3 g1 = (uGMax[g] - ro) * inv;
            vec3 gn = min(g0, g1), gf = max(g0, g1);
            if (min(min(gf.x, gf.y), gf.z) <= max(max(gn.x, gn.y), max(gn.z, 0.0))) continue;
            for (int k = 0; k < 3; ++k) {
                int i = g * 3 + k;
                if (i >= uBoxN) break;
                vec3 t0 = (uBMin[i] - ro) * inv;
                vec3 t1 = (uBMax[i] - ro) * inv;
                vec3 tn = min(t0, t1), tf = max(t0, t1);
                float tNear = max(max(tn.x, tn.y), max(tn.z, 0.0));
                float tFar = min(min(tf.x, tf.y), tf.z);
                sun *= 1.0 - 0.75 * smoothstep(0.0, 0.22, tFar - tNear);
            }
        }
    }

    vec3 sunC = vec3(1.0, 0.84, 0.62) * 2.05;
    vec3 skyC = vec3(0.30, 0.39, 0.55);
    vec3 groundC = vec3(0.22, 0.175, 0.12);
    vec3 amb = mix(groundC, skyC, n.y * 0.5 + 0.5);
    amb *= mix(0.72, 1.0, sun);
    vec3 lampC = vec3(1.0, 0.72, 0.45) * 1.7;
    vec3 light = amb * ao + sunC * diff * sun + lampC * lamp;

    if (uFlashR > 0.0) {  // muzzle flash / explosion lighting up the surroundings
        vec3 d = uFlashPos - vWorld;
        float r = length(d);
        float a = max(1.0 - r / uFlashR, 0.0);
        light += uFlashCol * a * a * (0.25 + 0.75 * max(dot(n, d / max(r, 0.001)), 0.0));
    }

    vec3 V = normalize(uEye - vWorld);
    vec3 col = albedo * light * (1.0 - metal * 0.35);
    vec3 H = normalize(L + V);
    col += sunC * spec * pow(max(dot(n, H), 0.0), gloss) * diff * sun;
    float ndv = max(dot(n, V), 0.0);
    float fr = pow(1.0 - ndv, 5.0);
    if (metal > 0.0) {  // metals mirror the sky above and the ground below
        vec3 R = reflect(-V, n);
        vec3 env = mix(groundC * 1.3, skyColor(R) * 1.1, smoothstep(-0.25, 0.25, R.y)) * mix(0.45, 1.0, sun) * ao;
        col += env * (albedo * 1.6 + 0.04 + fr * 0.5) * metal;
        col += lampC * lamp * spec * 0.25;
    }
    if (puddle > 0.0) {
        float fw = 0.04 + 0.96 * fr;
        vec3 R = reflect(-V, n);
        float glint = pow(max(dot(R, L), 0.0), 220.0);
        col += puddle * (skyColor(R) * (0.03 + fw * 0.35) * mix(0.35, 1.0, sun) + vec3(1.0, 0.9, 0.7) * 6.0 * glint * sun);
    } else if (uSurf != 9) {
        col += skyColor(reflect(-V, n)) * fr * 0.10 * ao * (1.0 - smoothstep(0.4, 0.9, n.y));
    }
    if (coat > 0.0) {  // clear lacquer and glass: a mirror that grows stronger at a slant
        vec3 R = reflect(-V, n);
        vec3 env = mix(groundC * 0.9, skyColor(R), smoothstep(-0.12, 0.18, R.y));
        if (R.y > -0.02 && R.y < 0.30) {  // the buildings around the yard, seen in the reflection
            float az = atan(R.x, R.z) * 7.0;
            float tall = 0.05 + 0.22 * hash(vec2(floor(az), 3.0));
            float wall = (1.0 - smoothstep(tall - 0.006, tall + 0.006, R.y)) * smoothstep(-0.02, 0.02, R.y);
            float win = step(0.45, fract(az * 4.0)) * step(0.5, fract(R.y * 28.0));
            env = mix(env, vec3(0.10, 0.075, 0.062) * (0.7 + 0.9 * win), wall * 0.85);
        }
        col += env * (0.045 + 0.55 * fr) * coat * ao * mix(0.55, 1.0, sun);
    }
    if (uSurf == 10) {  // a key light that follows the eye: shape and shine even on the shaded side
        vec3 K = normalize(V * 0.7 + vec3(-0.25, 0.85, -0.20));
        float kd = max(dot(n, K), 0.0);
        col += albedo * vec3(0.55, 0.60, 0.70) * kd * 0.16 * ao;
        col += vec3(0.85, 0.90, 1.0) * spec * pow(max(dot(n, normalize(K + V)), 0.0), gloss * 0.7) * 0.24 * ao;
        col += skyColor(reflect(-V, n)) * pow(1.0 - ndv, 3.0) * spec * 0.16 * ao;  // rim
    }
    col += emit;
    if (glow > 0.0) col = vAlbedo * 3.2;

    // distance haze, warmer toward the sun
    float fog = smoothstep(30.0, 165.0, dist);
    vec3 fogC = vec3(0.66, 0.76, 0.88);
    fogC *= fogC;
    float sunDot = max(dot(-V, L), 0.0);
    fogC += vec3(0.30, 0.20, 0.08) * sunDot * sunDot * sunDot * sunDot;
    col = mix(col, fogC, fog);

    // filmic tone curve (ACES fit) and a little grading: cool shadows, warm highlights
    col *= uExposure;
    col = clamp((col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14), 0.0, 1.0);
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    col *= mix(vec3(0.96, 1.0, 1.05), vec3(1.07, 1.01, 0.91), smoothstep(0.12, 0.75, lum));
    col = mix(vec3(lum), col, 1.08);
    // a pane lets most of the light through head on and hides more at a slant (blended as premultiplied)
    oColor = vec4(sqrt(clamp(col, 0.0, 1.0)), pane ? clamp(0.17 + 0.72 * fr, 0.0, 0.90) : 1.0);
}
)";

// Full screen triangle for the sky (at the far plane) and the post processing.
inline const char* kVSscreen = R"(#version 300 es
uniform float uDepth;
out vec2 vP;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)) * 2.0 - 1.0;
    vP = p;
    gl_Position = vec4(p, uDepth, 1.0);
}
)";

// A monitor on a desk: a security camera picture with scan lines, noise and a slow rolling bar.
inline const char* kVSmonitor = R"(#version 300 es
uniform mat4 uVP;
uniform vec3 uC;
uniform vec3 uR;
uniform vec3 uU;
out vec2 vT;
void main() {
    vec2 q = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vT = q;
    gl_Position = uVP * vec4(uC + uR * (q.x * 2.0 - 1.0) + uU * (q.y * 2.0 - 1.0), 1.0);
}
)";

inline const char* kFSmonitor = R"(#version 300 es
precision highp float;
in vec2 vT;
uniform sampler2D uTex;
uniform float uTime;
out vec4 oColor;
void main() {
    vec2 uv = vT;
    vec3 c = texture(uTex, uv + vec2(0.0012 * sin(uv.y * 80.0 + uTime * 9.0), 0.0)).rgb;
    float g = dot(c, vec3(0.3, 0.59, 0.11));
    c = mix(c, vec3(g), 0.40) * vec3(0.93, 1.05, 1.0);
    c *= 0.88 + 0.12 * sin(uv.y * 216.0 * 3.14159);
    float n = fract(sin(dot(floor(uv * vec2(384.0, 216.0)) + floor(uTime * 24.0) * 7.31, vec2(12.9898, 78.233))) * 43758.5453);
    c += (n - 0.5) * 0.075;
    c *= 1.0 + 0.16 * smoothstep(0.88, 1.0, fract(uv.y * 0.9 + uTime * 0.17));
    vec2 d = uv - 0.5;
    c *= 1.0 - dot(d, d) * 0.75;
    oColor = vec4(c * 1.10 + 0.012, 1.0);
}
)";

inline const char* kFSsky = R"(#version 300 es
precision highp float;
in vec2 vP;
uniform vec3 uF;
uniform vec3 uR;
uniform vec3 uU;
uniform vec2 uTan;
uniform float uTime;
uniform float uExposure;
out vec4 oColor;

const vec3 kSunDir = vec3(-0.4397, 0.8305, -0.3420);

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
float fbm(vec2 p, int oct) {
    float a = 0.5, s = 0.0;
    for (int i = 0; i < 5; ++i) {
        if (i >= oct) break;
        s += a * vnoise(p);
        p = mat2(1.6, 1.2, -1.2, 1.6) * p;
        a *= 0.5;
    }
    return s;
}

void main() {
    vec3 d = normalize(uF + uR * vP.x * uTan.x + uU * vP.y * uTan.y);
    float h = clamp(d.y, 0.0, 1.0);
    vec3 col = mix(vec3(0.47, 0.60, 0.76), vec3(0.055, 0.14, 0.42), pow(h, 0.55));
    float s = max(dot(d, kSunDir), 0.0);
    col += vec3(1.0, 0.82, 0.55) * pow(s, 10.0) * 0.20 + vec3(1.0, 0.9, 0.7) * pow(s, 350.0) * 1.2;
    col += vec3(1.0, 0.95, 0.82) * smoothstep(0.99935, 0.9997, s) * 9.0;
    if (d.y > 0.005) {
        vec2 p = d.xz / (d.y + 0.14) * 1.35 + vec2(uTime * 0.006, uTime * 0.0025);
        float n = fbm(p, 5);
        float cover = smoothstep(0.47, 0.72, n);
        if (cover > 0.001) {
            float toSun = fbm(p + kSunDir.xz * 0.16, 3);
            float lit = clamp(0.62 + (n - toSun) * 2.6 - (n - 0.6) * 0.8, 0.0, 1.0);
            vec3 cloud = mix(vec3(0.23, 0.27, 0.36), vec3(1.05, 1.01, 0.95), lit) + vec3(1.0, 0.8, 0.5) * pow(s, 6.0) * (1.0 - cover) * 0.9;
            col = mix(col, cloud, cover * smoothstep(0.005, 0.16, d.y));
        }
        float wisp = fbm(p * vec2(0.35, 1.4) + 11.0, 4);
        col = mix(col, vec3(0.80, 0.85, 0.92), smoothstep(0.55, 0.85, wisp) * 0.28 * smoothstep(0.05, 0.4, d.y));
    }
    vec3 haze = vec3(0.4356, 0.5776, 0.7744) + vec3(0.30, 0.20, 0.08) * s * s * s * s;
    col = mix(haze, col, smoothstep(0.0, 0.16, d.y));
    col *= uExposure;
    col = clamp((col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14), 0.0, 1.0);
    oColor = vec4(sqrt(col), 1.0);
}
)";

// Body camera: wide lens distortion, colour fringing, motion blur, oversharpening, bloom,
// vignette, sensor noise, compression blocks and signal tearing.
inline const char* kFSpost = R"(#version 300 es
precision highp float;
in vec2 vP;
uniform sampler2D uScene;
uniform vec2 uTexel;
uniform float uAspect;
uniform float uTime;
uniform float uK;
uniform float uChroma;
uniform float uGrain;
uniform float uVignette;
uniform float uScan;
uniform float uBloom;
uniform float uHurt;
uniform float uSkew;
uniform vec2 uMotion;
out vec4 oColor;

float hash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

void main() {
    vec2 base = vP * 0.5 + 0.5;
    vec2 uv = base;
    uv.x += uSkew * (uv.y - 0.5);
    if (uHurt > 0.01) {  // tearing bands
        float row = floor(uv.y * 26.0), t = floor(uTime * 20.0);
        uv.x += (hash(vec2(row, t + 7.0)) - 0.5) * 0.09 * uHurt * step(0.82, hash(vec2(row, t)));
    }
    vec2 c = uv - 0.5;
    vec2 a = c * vec2(uAspect, 1.0);
    float r2 = dot(a, a) / (0.25 * uAspect * uAspect);  // 1 at the left and right edge
    vec2 d = c * (1.0 + uK * r2) / (1.0 + uK);
    vec2 q = 0.5 + d;
    float ch = uChroma * (r2 + 0.15);
    vec3 col = texture(uScene, q).rgb;
    if (uChroma > 0.0) {
        col.r = texture(uScene, 0.5 + d * (1.0 + ch)).r;
        col.b = texture(uScene, 0.5 + d * (1.0 - ch)).b;
    }
    if (dot(uMotion, uMotion) > 0.000004) {
        vec3 acc = col;
        for (int i = 1; i <= 3; ++i) acc += texture(uScene, q + uMotion * (float(i) / 3.0 - 0.5)).rgb;
        col = acc * 0.25;
    } else {  // the oversharpened picture of a small sensor, going soft at the edges
        vec3 nb = (texture(uScene, q + vec2(uTexel.x, 0.0)).rgb + texture(uScene, q - vec2(uTexel.x, 0.0)).rgb +
                   texture(uScene, q + vec2(0.0, uTexel.y)).rgb + texture(uScene, q - vec2(0.0, uTexel.y)).rgb) * 0.25;
        col += (col - nb) * mix(0.55, -0.9, smoothstep(0.35, 1.2, r2));
    }
    if (uBloom > 0.0) {
        vec3 b = (textureLod(uScene, q, 3.0).rgb + textureLod(uScene, q, 5.0).rgb) * 0.5;
        col += max(b - 0.56, 0.0) * uBloom * vec3(1.0, 0.93, 0.82);
    }
    col *= 1.0 - uVignette * smoothstep(0.28, 1.25, r2);
    col *= 1.0 - smoothstep(1.02, 1.17, r2) * step(0.001, uK) * 0.92;  // dark rounded corners of the lens
    float l = dot(col, vec3(0.299, 0.587, 0.114));
    col = mix(vec3(l), col, 0.88);
    col = col * 0.955 + vec3(0.014, 0.019, 0.022) * (1.0 - l);  // lifted, slightly teal blacks
    vec2 pix = gl_FragCoord.xy;
    float g = hash(pix + fract(uTime * 7.13) * 311.0) - 0.5;
    col += g * uGrain * (1.0 - 0.7 * l);
    float blk = hash(floor(pix / 9.0) + floor(uTime * 12.0)) - 0.5;
    col += blk * uGrain * 0.5 * (1.0 - smoothstep(0.08, 0.45, l));
    col *= 1.0 - uScan * (0.5 + 0.5 * sin(pix.y * 1.8));
    col = mix(col, col * vec3(1.22, 0.72, 0.70), uHurt * 0.55);
    oColor = vec4(col, 1.0);
}
)";

}  // namespace render::shaders
