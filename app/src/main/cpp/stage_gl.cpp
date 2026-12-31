#include "stage_gl.h"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#ifdef __ANDROID__
#include <android/log.h>
#define LOG(t) __android_log_print(ANDROID_LOG_ERROR, "Waymark", "%s", t)
#else
#include <cstdio>
#define LOG(t) std::fprintf(stderr, "%s\n", t)
#endif
#include <cstdio>
#include <mutex>

namespace {
// The first thing that went wrong, for the menu: nobody can read a log on a handheld.
std::mutex troubleLock;
std::string trouble, chip;
void say(const std::string& t) { LOG(t.c_str()); std::lock_guard<std::mutex> l(troubleLock); if (trouble.empty()) trouble = t.substr(0, 300); }
}
std::string StageGl::state() { std::lock_guard<std::mutex> l(troubleLock); return trouble.empty() ? "" : trouble + " (" + chip + ")"; }

namespace {
constexpr float KY = 1.2f, KZ = 1.25f;             // one pixel of ground or height, in the scene
const char* HEAD = "#version 300 es\n", *CARTOON = "#define CARTOON\n", *HEAD2 = "precision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp usampler2D;\n";

// The map picture, split into what lies on the ground and what stands on it.
const char* V_FULL = R"(out vec2 uv;
void main() { vec2 p = vec2(float((gl_VertexID & 1) * 4 - 1), float((gl_VertexID & 2) * 2 - 1)); uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); })";
const char* F_BAKE = R"(layout(location = 0) out vec4 ground;
layout(location = 1) out vec4 object;
uniform usampler2D words, part, tiles;
uniform sampler2D colors;
vec4 tile(uint w, ivec2 p) {
    if ((w & 0x4000u) != 0u) p.x = 7 - p.x;
    if ((w & 0x8000u) != 0u) p.y = 7 - p.y;
    int n = int(w & 1023u);
    uint c = texelFetch(tiles, ivec2((n & 31) * 8, (n >> 5) * 8) + p, 0).r;
    return c == 0u ? vec4(0.0) : vec4(texelFetch(colors, ivec2(int((w >> 10) & 7u) * 16 + int(c), 0), 0).rgb, 1.0);
}
void main() {
    ivec2 q = ivec2(gl_FragCoord.xy), t = q >> 3, i = q & 7;
    uvec2 w = texelFetch(words, t, 0).rg;
    uint s = texelFetch(part, q, 0).r;
    vec4 a = tile(w.r, i), b = tile(w.g, i);
    bool over = (w.g & 0x2000u) != 0u && (w.r & 0x2000u) == 0u && b.a > 0.0;    // the second layer in front
    vec4 ga = (s & 1u) == 0u ? a : vec4(0.0), gb = (s & 2u) == 0u ? b : vec4(0.0);
    vec4 oa = (s & 1u) != 0u ? a : vec4(0.0), ob = (s & 2u) != 0u ? b : vec4(0.0);
    ground = over ? (gb.a > 0.0 ? gb : ga) : (ga.a > 0.0 ? ga : gb);
    object = over ? (ob.a > 0.0 ? ob : oa) : (oa.a > 0.0 ? oa : ob);
})";
const char* V_MAP = R"(layout(location = 0) in vec3 pos;
layout(location = 1) in vec2 at;
layout(location = 2) in vec2 how;
uniform mat4 mvp;
uniform vec3 lean;                    // for shadows: how far the top falls, and 1 when lying down
out vec2 uv; out vec2 place; flat out float kind; out float shade; out vec3 spot;
void main() {
    vec3 p = pos; spot = vec3(pos.x, pos.y * 1.2, pos.z * 1.25);
    if (lean.z > 0.5) { float up = max(p.z - lean.y, 0.0); p.x += up * 0.55; p.y -= up * 0.30; p.z = lean.y + 0.35; }
    uv = at; kind = how.y; shade = how.x; place = vec2(pos.x, pos.y - pos.z);
    gl_Position = mvp * vec4(p, 1.0);
})";
// Sunlight on the world, with the shadows of a few clouds that drift by.
const char* SKY = R"(uniform vec4 sky;                     // sun, time in seconds
float grain(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
float cloud(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(grain(i), grain(i + vec2(1.0, 0.0)), f.x), mix(grain(i + vec2(0.0, 1.0)), grain(i + vec2(1.0, 1.0)), f.x), f.y);
}
vec3 sunlit(vec3 c, vec2 where) {
    if (sky.x <= 0.0) return c;
    vec2 p = vec2(where.x * 0.8 + where.y * 0.6, where.y * 0.8 - where.x * 0.6) / 190.0 - vec2(sky.y * 0.045, sky.y * 0.02);
    float shade = smoothstep(0.50, 0.80, cloud(p) * 0.6 + cloud(p * 2.3 + 7.0) * 0.4);
    return c * mix(vec3(1.0), mix(vec3(1.07, 1.03, 0.95), vec3(0.80, 0.84, 0.92), shade), sky.x);
}
)";
// The cartoon style: light in two tones with a soft step between them, warm in the sun and violet in the shade.
const char* LIGHT = R"(
in vec3 spot;
vec3 tone(float d) { return mix(vec3(0.70, 0.66, 0.84), vec3(1.07, 1.05, 1.00), smoothstep(0.42, 0.50, d)); }
vec3 vivid(vec3 c) {                  // clear colours, as painted
    float l = dot(c, vec3(0.30, 0.55, 0.15));
    c = max(mix(vec3(l), c, 1.32), 0.0);
    return pow(c, vec3(0.86));
}
)";
// Sharp pixels whose edges are blended within one real pixel.
const char* SMOOTH = R"(uniform sampler2D ground, object;
uniform vec4 window;                  // the part of the map the game itself shows
vec4 pick(sampler2D t, vec2 uv) {
    vec2 w = max(fwidth(uv), vec2(0.0001)), f = floor(uv + 0.5);
    vec2 p = f + clamp((uv - f) / min(w, vec2(1.0)), -0.5, 0.5);
    return texture(t, p / 1024.0);
}
// Brush strokes: of four patches around a point the calmest one gives the colour. Noise goes, edges stay and get round.
#ifdef CARTOON
vec4 paint(sampler2D t, vec2 uv, float size) {
    vec4 sum = vec4(0.0); float all = 0.0;
    for (int q = 0; q < 4; q++) {
        vec2 way = vec2(q % 2 * 2 - 1, q / 2 * 2 - 1) * size;
        vec4 m = vec4(0.0); vec3 sq = vec3(0.0);
        for (int i = 0; i < 4; i++) { vec4 s = texture(t, (uv + way * (vec2(i % 2, i / 2) * 1.3 + 0.15)) / 1024.0); m += s; sq += s.rgb * s.rgb; }
        m *= 0.25; sq = max(sq * 0.25 - m.rgb * m.rgb, 0.0);
        float w = 1.0 / (0.0006 + dot(sq, vec3(1.0)) + (1.0 - m.a) * 0.05);
        w *= w; sum += m * w; all += w;
    }
    return sum / all;
}
#endif
float near(vec2 p) {
    vec2 d = max(max(window.xy - p, p - window.zw), vec2(0.0));
    return 1.0 - smoothstep(40.0, 150.0, length(d));
}
)";
const char* F_MAP = R"(in vec2 uv; in vec2 place; flat in float kind; in float shade;
uniform vec3 add; uniform float scale, bright;
uniform vec4 focus;                   // depth of the sharp part, reach, strength
#ifdef CARTOON
uniform vec3 haze;
#endif
out vec4 color;
void main() {
    float n = near(place);
    if (n <= 0.0) discard;
    vec4 onGround = pick(ground, uv), standing = pick(object, uv), c = kind > 0.5 && kind < 1.5 || kind > 2.5 ? standing : onGround;
    if (kind > 2.5 && c.a < 0.95) {               // a gap in the picture shows more of the same, but darker
        vec4 s = vec4(0.0);
        for (int i = 0; i < 9; i++) s += texture(object, (floor(uv) + 0.5 + vec2(i % 3 - 1, i / 3 - 1) * 4.0) / 1024.0);
        if (s.a < 0.5) discard;
        c = vec4(mix(s.rgb / s.a * 0.6, c.rgb / max(c.a, 0.01), c.a), 1.0);
    }
    if (c.a < 0.5) discard;
    vec3 light = vec3(shade);
    vec3 tint = c.rgb / c.a;
#ifdef CARTOON
    {
        bool stands = kind > 0.5 && kind < 1.5 || kind > 2.5;
        vec4 p = stands ? paint(object, uv, 0.80) : paint(ground, uv, 1.25);
        tint = vivid(p.a > 0.01 ? p.rgb / p.a : tint);
        vec3 face = normalize(cross(dFdy(spot), dFdx(spot)));
        float d = 0.5 + 0.5 * dot(face, normalize(vec3(-0.50, 0.42, 0.75)));
        light = tone(d - 0.19) * mix(1.0, shade, 0.55);
    }
    vec3 k = sunlit(clamp((tint + add) * scale, 0.0, 1.0), place) * bright * light;
    k = mix(haze, k, n);
#else
    vec3 k = sunlit(clamp((tint + add) * scale, 0.0, 1.0), place) * bright * light * n;
#endif
    float z = 1.0 / gl_FragCoord.w;
    color = vec4(k, clamp((abs(z - focus.x) - focus.y * 0.35) / focus.y, 0.0, 1.0) * focus.z);
})";
const char* F_SHADOW = R"(in vec2 uv; in vec2 place; flat in float kind; in float shade;
uniform float dark;
out vec4 color;
void main() { float n = near(place); vec4 c = pick(object, uv); if ((kind != 1.0 && kind != 3.0) || c.a < 0.5) discard; color = vec4(0.0, 0.0, 0.0, dark * n); })";
const char* V_SPRITE = R"(layout(location = 0) in vec3 pos;
layout(location = 1) in vec2 at;
layout(location = 2) in vec2 how;     // palette, light
uniform mat4 mvp;
uniform vec3 lean;
out vec2 uv; flat out float pal; out vec2 place; out vec3 spot;
void main() {
    vec3 p = pos; spot = vec3(pos.x, pos.y * 1.2, pos.z * 1.25); place = vec2(pos.x, pos.y - pos.z);
    if (lean.z > 0.5) { float up = max(p.z - how.y, 0.0); p = vec3(p.x + up * 0.55, p.y - up * 0.30, how.y + 0.5); }
    uv = at; pal = how.x;
    gl_Position = mvp * vec4(p, 1.0);
})";
const char* F_SPRITE = R"(in vec2 uv; flat in float pal; in vec2 place;
uniform usampler2D objects; uniform sampler2D colors;
uniform vec3 add; uniform float scale, bright, dark;
uniform vec4 focus;
out vec4 color;
void main() {
    uint c = texelFetch(objects, ivec2(floor(uv)), 0).r;
    if (c == 0u) discard;
    if (dark > 0.0) { color = vec4(0.0, 0.0, 0.0, dark); return; }
    int part = int(pal) >> 3, row = int(pal) & 7;
    if (part >= 8) discard;                       // drawn as a smooth figure
    float shade = part == 0 ? 1.0 : part == 1 ? 0.66 : 0.58;
    vec3 k = texelFetch(colors, ivec2(128 + row * 16 + int(c), 0), 0).rgb;
    k = row > 3 ? clamp((k + add) * scale, 0.0, 1.0) : k;       // the console tints only these palettes
    float z = 1.0 / gl_FragCoord.w;
    color = vec4(sunlit(k, place) * bright * shade, clamp((abs(z - focus.x) - focus.y * 0.35) / focus.y, 0.0, 1.0) * focus.z);
})";
// A figure of the cartoon style: its picture is smooth already, the light comes from its relief.
const char* F_FIGURE = R"(in vec2 uv; flat in float pal; in vec2 place;
uniform sampler2D figures;
uniform vec3 add; uniform float scale, bright;
out vec4 color;
float high(vec2 p) { return max(texture(figures, p / 1024.0).a * 2.0 - 1.0, 0.0); }
void main() {
    vec4 c = texture(figures, uv / 1024.0);
    if (c.a < 0.27) discard;
    float dx = high(uv + vec2(5.0, 0.0)) - high(uv - vec2(5.0, 0.0)), dy = high(uv + vec2(0.0, 5.0)) - high(uv - vec2(0.0, 5.0));
    vec3 n = normalize(vec3(-dx, dy, 0.55));
    vec3 k = c.rgb;
    k = pal > 3.5 ? clamp((k + add) * scale, 0.0, 1.0) : k;
    color = vec4(sunlit(vivid(k) * tone(0.5 + 0.5 * dot(n, normalize(vec3(-0.55, 0.45, 0.70))) - 0.30), place) * bright, 0.0);
})";
// A ring on the ground, with a pointer when the place is outside of the picture.
const char* V_MARK = R"(uniform mat4 mvp;
uniform vec4 mark;                    // place, size
out vec2 p;
void main() { vec2 c = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0; p = c * 16.0;
    gl_Position = mvp * vec4(mark.xy + p * mark.w, mark.z + 0.8, 1.0); gl_Position.z -= 0.0008 * gl_Position.w; })";
const char* F_MARK = R"(in vec2 p;
uniform vec4 tone;                    // colour, pulse
uniform vec3 way;                     // direction, 1 with a pointer
out vec4 color;
void main() {
    float r = length(p), size = way.z > 0.5 ? 5.0 : 8.0 + tone.a, d = abs(r - size);
    float ring = 1.0 - smoothstep(1.2, 1.9, d), rim = 1.0 - smoothstep(2.0, 3.2, d);
    float fill = r < size ? 0.16 + 0.12 * tone.a : 0.0;
    if (way.z > 0.5) {
        float u = dot(p, way.xy), v = abs(dot(p, vec2(-way.y, way.x)));
        float in_ = min(u - size - 1.5, (14.0 - u) * 0.8 - v);
        ring = max(ring, smoothstep(-0.4, 0.4, in_)); rim = max(rim, smoothstep(-1.4, -0.4, in_));
    }
    float a = max(max(ring, rim * 0.65), fill);
    if (a < 0.01) discard;
    color = vec4(mix(vec3(0.05), tone.rgb, max(ring, r < size - 2.5 ? 1.0 : 0.0)), a);
})";
const char* F_BLUR = R"(in vec2 uv; uniform sampler2D from; uniform vec2 step_; out vec4 color;
void main() {
    vec4 s = texture(from, uv) * 0.227;
    s += (texture(from, uv + step_ * 1.385) + texture(from, uv - step_ * 1.385)) * 0.316;
    s += (texture(from, uv + step_ * 3.231) + texture(from, uv - step_ * 3.231)) * 0.0703;
    color = s;
})";
// What is bright shines beyond its edges: only that part, in a small picture.
const char* F_SHINE = R"(in vec2 uv; uniform sampler2D from; uniform vec2 step_; uniform float only; out vec4 color;
vec3 part(vec2 p) {
    vec3 c = texture(from, p).rgb;
    float l = max(c.r, max(c.g, c.b));
    return only > 0.0 ? c * smoothstep(only, 1.0, l) : c;
}
void main() {
    vec3 s = part(uv) * 0.227;
    s += (part(uv + step_ * 1.385) + part(uv - step_ * 1.385)) * 0.316;
    s += (part(uv + step_ * 3.231) + part(uv - step_ * 3.231)) * 0.0703;
    color = vec4(s, 1.0);
})";
// Pollen in the sun, fireflies at night. Each has its own place in the world and drifts; the same few are used around
// wherever the camera is.
const char* V_DUST = R"(uniform mat4 mvp;
uniform vec4 center, sky;             // focus, size of a map pixel on the screen; sun, time, night
out vec4 tone; flat out vec2 leaf;
float r(float n) { return fract(sin(n * 91.3458) * 47453.5453); }
void main() {
    float i = float(gl_VertexID), t = sky.y, a = r(i + 1.0), b = r(i + 57.0), c = r(i + 113.0);
    bool fly = sky.z > sky.x;
    vec3 box = vec3(460.0, 400.0, fly ? 46.0 : 96.0);
    vec3 p = vec3(a, b, c) * box;
    p += fly ? vec3(sin(t * (0.3 + a * 0.4) + b * 40.0) * 16.0, cos(t * (0.25 + c * 0.4) + a * 40.0) * 14.0, sin(t * 0.6 + c * 30.0) * 7.0)
             : vec3(t * (5.0 + 6.0 * a) + sin(t * 0.7 + b * 30.0) * 5.0, t * (2.0 + 2.0 * b), -t * (1.5 + 2.0 * c) + sin(t * 0.9 + a * 30.0) * 4.0);
    vec3 from = vec3(center.xy - box.xy * 0.5, center.z + 4.0);
    p.xy = from.xy + mod(p.xy - from.xy, box.xy);
    float up = mod(p.z, box.z);
    p.z = from.z + up;
    vec2 e = min(p.xy - from.xy, from.xy + box.xy - p.xy);              // come and go gently
    float seen = smoothstep(0.0, 40.0, min(e.x, e.y)) * smoothstep(0.0, 8.0, min(up, box.z - up));
    float beat = fly ? pow(0.5 + 0.5 * sin(t * (0.9 + a) + c * 50.0), 3.0) : 0.55 + 0.45 * sin(t * (0.8 + b) + a * 50.0);
    tone = fly ? vec4(0.80, 1.0, 0.35, 0.95 * beat * seen * sky.z) : vec4(1.0, 0.95, 0.72, 0.70 * beat * seen * sky.x);
    gl_Position = mvp * vec4(p, 1.0);
    leaf = vec2(0.0);
    if (!fly && gl_VertexID % 4 == 0) {              // a leaf that tumbles down
        leaf = vec2(1.0, t * (0.8 + a) + c * 6.0);
        tone = vec4(mix(vec3(0.95, 0.55, 0.15), vec3(0.62, 0.80, 0.25), step(0.5, r(i + 9.0))), 0.85 * seen * sky.x);
    }
    gl_PointSize = max(3.0, center.w * (fly ? 9.0 : leaf.x > 0.0 ? 5.5 : 4.5 + 4.5 * c));
})";
const char* F_DUST = R"(in vec4 tone; flat in vec2 leaf; uniform float bright; out vec4 color;
void main() {
    float d = length(gl_PointCoord * 2.0 - 1.0);
    if (leaf.x > 0.0) {
        vec2 q = gl_PointCoord * 2.0 - 1.0;
        q = vec2(q.x * cos(leaf.y) + q.y * sin(leaf.y), q.y * cos(leaf.y) - q.x * sin(leaf.y));
        q.y /= 0.25 + 0.35 * abs(sin(leaf.y * 1.7));
        if (length(q) > 1.0) discard;
        color = vec4(tone.rgb * (q.y > 0.0 ? 1.0 : 0.75), tone.a * bright);
        return;
    }
    float a = tone.a * (0.55 * exp(-d * d * 4.0) + smoothstep(0.38, 0.16, d)) * step(d, 1.0) * bright;
    if (a < 0.004) discard;
    color = vec4(tone.rgb, a);
})";
const char* F_FINAL = R"(in vec2 uv; uniform sampler2D scene, soft, shine; uniform float glow, flair, wide; out vec4 color;
#ifdef CARTOON
uniform highp sampler2D depth; uniform vec4 ink;      // near, far, 1 with outlines, pixels of the screen for one of the map
float away(vec2 p) { float z = texture(depth, p).r * 2.0 - 1.0; return 2.0 * ink.x * ink.y / (ink.y + ink.x - z * (ink.y - ink.x)); }
float line(vec2 p) {                              // where something ends before what lies behind it
    vec2 s = vec2(1.0) / vec2(textureSize(depth, 0)) * max(1.0, ink.w * 0.42);
    float d = away(p), far = d + 26.0, m = 0.0;
    m = max(m, min(away(p + vec2(s.x, 0.0)), far) + min(away(p - vec2(s.x, 0.0)), far) - 2.0 * d);
    m = max(m, min(away(p + vec2(0.0, s.y)), far) + min(away(p - vec2(0.0, s.y)), far) - 2.0 * d);
    return smoothstep(4.0, 8.0, m);
}
#endif

float ring(vec2 p, vec2 at, float size) {        // a soft disc with a brighter rim
    float d = length(p - at) / size;
    return smoothstep(1.06, 0.90, d) * (0.55 + 0.45 * smoothstep(0.55, 0.98, d));
}
void main() {
    vec4 a = texture(scene, uv), b = texture(soft, uv);
    vec3 c = mix(a.rgb, b.rgb, clamp(max(a.a, b.a * 0.8), 0.0, 1.0));
#ifdef CARTOON
    c = mix(c, c * vec3(0.20, 0.15, 0.24), line(uv) * 0.92);
#endif
    c += max(b.rgb - 0.62, 0.0) * 0.55 * glow;
    if (flair > 0.0) {
        vec3 more = texture(shine, uv).rgb * (0.28 + 0.26 * sky.x);
        c = 1.0 - (1.0 - clamp(c, 0.0, 1.0)) * (1.0 - clamp(more, 0.0, 1.0));
        // Shafts of light from the upper left.
        if (sky.x > 0.0) {
            vec2 p = vec2(uv.x * wide, 1.0 - uv.y);
            float along = dot(p, vec2(0.62, 0.78)), across = dot(p, vec2(0.78, -0.62));
            float beam = cloud(vec2(across * 5.0 + sky.y * 0.05, 1.5)) * 0.6 + cloud(vec2(across * 13.0 - sky.y * 0.04, 8.5)) * 0.4;
            beam = smoothstep(0.40, 0.78, beam) * smoothstep(1.75, 0.1, along);
            c += (1.0 - c) * vec3(1.0, 0.89, 0.62) * beam * sky.x * (0.16 + 0.42 * max(b.r, max(b.g, b.b)));
            // The sun stands just outside the picture; the lens answers with a glow, a ring and a few spots in line.
            vec2 sun = vec2(0.10 * wide, -0.04), mid = vec2(0.5 * wide, 0.5), way = mid - sun;
            float live = 0.85 + 0.15 * sin(sky.y * 0.7) + 0.08 * sin(sky.y * 1.9);
            float d = length(p - sun);
            vec3 lens = vec3(1.0, 0.82, 0.50) * (0.50 * exp(-d * d * 9.0) + 0.16 * exp(-d * 2.2));
            float turn = atan(p.y - sun.y, p.x - sun.x);
            lens += vec3(1.0, 0.86, 0.58) * 0.24 * exp(-d * 1.5) * pow(0.5 + 0.5 * sin(turn * 13.0 + sky.y * 0.05) * (0.7 + 0.3 * sin(turn * 5.0 - sky.y * 0.03)), 5.0);
            lens += vec3(0.95, 0.55, 0.30) * 0.170 * ring(p, sun + way * 0.62, 0.050);
            lens += vec3(0.45, 0.85, 0.55) * 0.150 * ring(p, sun + way * 0.95, 0.028);
            lens += vec3(0.40, 0.62, 1.00) * 0.160 * ring(p, sun + way * 1.32, 0.085);
            lens += vec3(1.00, 0.72, 0.42) * 0.140 * ring(p, sun + way * 1.62, 0.040);
            lens += vec3(0.75, 0.45, 0.95) * 0.110 * ring(p, sun + way * 1.80, 0.120);
            c += (1.0 - c) * lens * live * sky.x;
        }
        c += (grain(uv * 917.0) - 0.5) / 255.0;
    }
    c = mix(c, c * c * (3.0 - 2.0 * c), 0.18 * glow);
    c *= mix(vec3(1.0), vec3(1.035, 1.0, 0.955), glow);
    vec2 q = uv - 0.5;
    c *= 1.0 - 0.42 * glow * dot(q, q);
    color = vec4(c, 1.0);
})";
const char* F_FLAT = R"(in vec2 uv; uniform sampler2D flat_; uniform vec2 dst; out vec4 color;
void main() {
    vec2 src = vec2(256.0, 224.0), p = vec2(uv.x, 1.0 - uv.y) * src, s = max(dst / src, 1.0);
    vec2 f = fract(p) - 0.5, hold = 0.5 - 0.5 / s;
    color = texture(flat_, (floor(p) + 0.5 + (f - clamp(f, -hold, hold)) * s) / src);
})";

GLuint shader(GLenum type, const char* a, const char* b = "", bool cartoon = false) {
    GLuint s = glCreateShader(type);
    const char* parts[5] = {HEAD, cartoon ? CARTOON : "", HEAD2, a, b};
    glShaderSource(s, 5, parts, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char t[1024] = ""; glGetShaderInfoLog(s, sizeof t, nullptr, t); say(std::string("shader: ") + t); }
    return s;
}
GLuint program(GLuint v, GLuint f) {
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDeleteShader(v); glDeleteShader(f);
    if (!ok) { char t[1024] = ""; glGetProgramInfoLog(p, sizeof t, nullptr, t); say(std::string("program: ") + t); return 0; }
    return p;
}
void layout(GLuint& va, GLuint& vb) {
    glGenVertexArrays(1, &va); glGenBuffers(1, &vb);
    glBindVertexArray(va); glBindBuffer(GL_ARRAY_BUFFER, vb);
    for (GLuint i = 0; i < 3; i++) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, nullptr);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 28, reinterpret_cast<void*>(12));
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 28, reinterpret_cast<void*>(20));
}
GLint U(GLuint p, const char* n) { return glGetUniformLocation(p, n); }
void bind(int unit, GLuint t) { glActiveTexture(GLenum(GL_TEXTURE0 + unit)); glBindTexture(GL_TEXTURE_2D, t); }
GLuint texture(GLenum format, int w, int h, GLenum filter) {
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GLint(filter)); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GLint(filter));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

void multiply(const float* a, const float* b, float* o) {
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float s = 0; for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k]; o[c * 4 + r] = s; }
}
}  // namespace

StageGl& StageGl::get() { static StageGl g; return g; }

bool StageGl::setup() {
    if (tried_) return ready_;
    tried_ = true;
    { const char* n = reinterpret_cast<const char*>(glGetString(GL_RENDERER)); std::lock_guard<std::mutex> l(troubleLock); chip = n ? n : "?"; trouble.clear(); }
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (!version || !std::strstr(version, "ES 3")) { say(std::string("needs OpenGL ES 3, this is ") + (version ? version : "?")); return false; }
    pBake_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_BAKE));
    pMap_ = program(shader(GL_VERTEX_SHADER, V_MAP), shader(GL_FRAGMENT_SHADER, (std::string(SKY) + SMOOTH).c_str(), F_MAP));
    pShadow_ = program(shader(GL_VERTEX_SHADER, V_MAP), shader(GL_FRAGMENT_SHADER, SMOOTH, F_SHADOW));
    pSprite_ = program(shader(GL_VERTEX_SHADER, V_SPRITE), shader(GL_FRAGMENT_SHADER, SKY, F_SPRITE));
    pMark_ = program(shader(GL_VERTEX_SHADER, V_MARK), shader(GL_FRAGMENT_SHADER, F_MARK));
    pBlur_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_BLUR));
    pFinal_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, SKY, F_FINAL));
    pShine_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_SHINE));
    pDust_ = program(shader(GL_VERTEX_SHADER, V_DUST), shader(GL_FRAGMENT_SHADER, F_DUST));
    pFlat_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_FLAT));
    if (!pBake_ || !pMap_ || !pShadow_ || !pSprite_ || !pMark_ || !pBlur_ || !pFinal_ || !pFlat_ || !pShine_ || !pDust_) return false;
    polyTried_ = polyReady_ = false;
    glActiveTexture(GL_TEXTURE0);
    tWords_ = texture(GL_RG16UI, 128, 128, GL_NEAREST);
    tPart_ = texture(GL_R8UI, 1024, 1024, GL_NEAREST);
    tTiles_ = texture(GL_R8UI, 256, 256, GL_NEAREST);
    tObjects_ = texture(GL_R8UI, 128, 256, GL_NEAREST);
    tColors_ = texture(GL_RGBA8, 256, 1, GL_NEAREST);
    tFlat_ = texture(GL_RGBA8, 256, 224, GL_LINEAR);
    glGenFramebuffers(1, &fBaked_);
    glBindFramebuffer(GL_FRAMEBUFFER, fBaked_);
    for (int i = 0; i < 2; i++) {
        tBaked_[i] = texture(GL_RGBA8, 1024, 1024, GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GLenum(GL_COLOR_ATTACHMENT0 + i), GL_TEXTURE_2D, tBaked_[i], 0);
    }
    const GLenum both[2] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, both);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { say("no map picture"); return false; }
    layout(vaMap_, vbMap_);
    layout(vaSprite_, vbSprite_);
    glGenVertexArrays(1, &vaNone_);
    tilesStamp_ = objectsStamp_ = 0;
    shown_.reset(); focusMap_.reset();
    w_ = h_ = 0; everBaked_ = false;
    tScene_ = tDepth_ = rDepth_ = 0; erred_ = false;
    return ready_ = true;
}

// The cartoon style has programs of its own. Whatever a device thinks of them, the other style does not notice.
bool StageGl::cartoon() {
    if (polyTried_) return polyReady_;
    polyTried_ = true;
    const std::string paint = std::string(SKY) + SMOOTH + LIGHT, light = std::string(SKY) + LIGHT;
    pMapP_ = program(shader(GL_VERTEX_SHADER, V_MAP), shader(GL_FRAGMENT_SHADER, paint.c_str(), F_MAP, true));
    pFigure_ = program(shader(GL_VERTEX_SHADER, V_SPRITE), shader(GL_FRAGMENT_SHADER, light.c_str(), F_FIGURE, true));
    pFinalP_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, SKY, F_FINAL, true));
    if (!pMapP_ || !pFigure_ || !pFinalP_) return false;
    glActiveTexture(GL_TEXTURE0);
    tFigures_ = texture(GL_RGBA8, StageFrame::ATLAS, StageFrame::ATLAS, GL_LINEAR);
    layout(vaFigure_, vbFigure_);
    glBindVertexArray(0);
    return polyReady_ = true;
}

bool StageGl::sizes(int w, int h, bool poly) {
    if (w == w_ && h == h_ && poly == depthPoly_) return true;
    if (tScene_) {
        glDeleteTextures(1, &tScene_); glDeleteTextures(2, tBlur_); if (tDepth_) glDeleteTextures(1, &tDepth_);
        if (rDepth_) glDeleteRenderbuffers(1, &rDepth_);
        glDeleteFramebuffers(1, &fScene_); glDeleteFramebuffers(2, fBlur_);
        glDeleteTextures(2, tGlow_); glDeleteFramebuffers(2, fGlow_);
    }
    w_ = w; h_ = h; depthPoly_ = poly; tDepth_ = rDepth_ = 0;
    glActiveTexture(GL_TEXTURE0);
    tScene_ = texture(GL_RGBA8, w, h, GL_LINEAR);
    if (poly) tDepth_ = texture(GL_DEPTH24_STENCIL8, w, h, GL_NEAREST);       // the ink lines are found in it
    else {
        glGenRenderbuffers(1, &rDepth_);
        glBindRenderbuffer(GL_RENDERBUFFER, rDepth_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    }
    glGenFramebuffers(1, &fScene_);
    glBindFramebuffer(GL_FRAMEBUFFER, fScene_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tScene_, 0);
    if (poly) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, tDepth_, 0);
    else glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rDepth_);
    bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenFramebuffers(2, fBlur_);
    for (int i = 0; i < 2; i++) {
        tBlur_[i] = texture(GL_RGBA8, std::max(1, w / 4), std::max(1, h / 4), GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, fBlur_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tBlur_[i], 0);
        ok &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    glGenFramebuffers(2, fGlow_);
    for (int i = 0; i < 2; i++) {
        tGlow_[i] = texture(GL_RGBA8, std::max(1, w / 8), std::max(1, h / 8), GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, fGlow_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tGlow_[i], 0);
        ok &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    if (!ok) say("no drawing surface of " + std::to_string(w) + " x " + std::to_string(h));
    return ok;
}

// Brings the console's tiles, colours and map up to date.
void StageGl::bake() {
    glActiveTexture(GL_TEXTURE0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (tilesStamp_ != f_.tilesStamp && f_.tiles.size() == 65536) {
        glBindTexture(GL_TEXTURE_2D, tTiles_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 256, GL_RED_INTEGER, GL_UNSIGNED_BYTE, f_.tiles.data());
        tilesStamp_ = f_.tilesStamp;
    }
    if (objectsStamp_ != f_.objectsStamp && f_.objects.size() == 32768) {
        glBindTexture(GL_TEXTURE_2D, tObjects_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 256, GL_RED_INTEGER, GL_UNSIGNED_BYTE, f_.objects.data());
        objectsStamp_ = f_.objectsStamp;
    }
    uint8_t rgba[1024];
    for (int i = 0; i < 256; i++) {
        const int c = f_.colors[i];
        for (int k = 0; k < 3; k++) rgba[i * 4 + k] = uint8_t((c >> (k * 5) & 31) * 255 / 31);
        rgba[i * 4 + 3] = 255;
    }
    glBindTexture(GL_TEXTURE_2D, tColors_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (shown_ != f_.map) {
        shown_ = f_.map;
        const StageMap& m = *shown_;
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glBindTexture(GL_TEXTURE_2D, tWords_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 128, GL_RG_INTEGER, GL_UNSIGNED_SHORT, m.words.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glBindTexture(GL_TEXTURE_2D, tPart_);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1024, 1024, GL_RED_INTEGER, GL_UNSIGNED_BYTE, m.mask.data());
        glBindVertexArray(vaMap_);
        glBindBuffer(GL_ARRAY_BUFFER, vbMap_);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(m.verts.size() * sizeof(StageVertex)), m.verts.data(), GL_STATIC_DRAW);
        mapCount_ = int(m.verts.size()); mapStanding_ = int(m.standing);
    }
    // Only the part around the picture, but that every time: water and lights move.
    glBindFramebuffer(GL_FRAMEBUFFER, fBaked_);
    glViewport(0, 0, 1024, 1024);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_STENCIL_TEST);
    glEnable(GL_SCISSOR_TEST);
    const int x0 = std::max(0, int(f_.camX) - 312), y0 = std::max(0, int(f_.camY) - 374);
    const int x1 = std::min(1024, int(f_.camX) + 568), y1 = std::min(1024, int(f_.camY) + 544);
    glScissor(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
    glUseProgram(pBake_);
    glUniform1i(U(pBake_, "words"), 0); glUniform1i(U(pBake_, "part"), 1); glUniform1i(U(pBake_, "tiles"), 2); glUniform1i(U(pBake_, "colors"), 3);
    bind(0, tWords_); bind(1, tPart_); bind(2, tTiles_); bind(3, tColors_);
    glBindVertexArray(vaNone_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);

    glBindVertexArray(vaSprite_);
    glBindBuffer(GL_ARRAY_BUFFER, vbSprite_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(f_.sprites.size() * sizeof(StageSpriteVertex)), f_.sprites.data(), GL_STREAM_DRAW);
    if (polyReady_ && !f_.figs.empty()) {
        glBindVertexArray(vaFigure_);
        glBindBuffer(GL_ARRAY_BUFFER, vbFigure_);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(f_.figs.size() * sizeof(StageSpriteVertex)), f_.figs.data(), GL_STREAM_DRAW);
        glBindTexture(GL_TEXTURE_2D, tFigures_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, StageFrame::ATLAS, f_.figureRows, GL_RGBA, GL_UNSIGNED_BYTE, f_.figures.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    }
    glBindTexture(GL_TEXTURE_2D, tFlat_);              // unit 3 is active
    if (f_.anyFlat) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 224, GL_RGBA, GL_UNSIGNED_BYTE, f_.flat.data());
}

void StageGl::world(const float* mvp, const StageLook& look) {
    const float far = mvp[16], reach = mvp[17];
    auto common = [&](GLuint p) {
        glUseProgram(p);
        glUniformMatrix4fv(U(p, "mvp"), 1, GL_FALSE, mvp);
        glUniform4f(U(p, "focus"), far, reach, look.blur && !look.poly ? 1.f : 0.f, 0);
        if (look.poly) glUniform3fv(U(p, "haze"), 1, haze_);
        glUniform1f(U(p, "bright"), f_.bright);
        glUniform4f(U(p, "sky"), sun_, time_, night_, 0);
    };
    auto mapInputs = [&](GLuint p) {
        glUniform1i(U(p, "ground"), 0); glUniform1i(U(p, "object"), 1);
        glUniform4f(U(p, "window"), f_.camX, f_.camY, f_.camX + 256, f_.camY + 224);
        bind(0, tBaked_[0]); bind(1, tBaked_[1]);
    };
    const GLuint map = look.poly ? pMapP_ : pMap_;
    const GLsizei sprites = GLsizei(f_.tops), fronts = GLsizei(f_.edges);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE);
    // Ground, then what stands on it.
    common(map); mapInputs(map);
    glUniform3fv(U(map, "add"), 1, f_.addBg); glUniform1f(U(map, "scale"), f_.halfBg);
    glUniform3f(U(map, "lean"), 0, 0, 0);
    glBindVertexArray(vaMap_);
    glDrawArrays(GL_TRIANGLES, 0, mapStanding_);

    // Shadows: everything that stands, laid down once per pixel.
    glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glEnable(GL_STENCIL_TEST); glStencilFunc(GL_EQUAL, 0, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    glDepthMask(GL_FALSE);
    common(pShadow_); mapInputs(pShadow_);
    glUniform1f(U(pShadow_, "dark"), 0.30f + 0.08f * sun_);
    glUniform3f(U(pShadow_, "lean"), 0, focusZ_, 1);
    glDrawArrays(GL_TRIANGLES, mapStanding_, mapCount_ - mapStanding_);
    common(pSprite_);
    glUniform1i(U(pSprite_, "objects"), 0); glUniform1i(U(pSprite_, "colors"), 1);
    glUniform3fv(U(pSprite_, "add"), 1, f_.addObj); glUniform1f(U(pSprite_, "scale"), f_.halfObj);
    bind(0, tObjects_); bind(1, tColors_);
    glBindVertexArray(vaSprite_);
    glUniform1f(U(pSprite_, "dark"), 0.34f + 0.08f * sun_);
    glUniform3f(U(pSprite_, "lean"), 0, 0, 1);
    if (fronts) glDrawArrays(GL_TRIANGLES, 0, fronts);
    glDisable(GL_STENCIL_TEST);

    // Markers lie on the ground, so people walk over them.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
    common(pMark_);
    glBindVertexArray(vaNone_);
    for (auto& k : f_.marks) {
        glUniform4f(U(pMark_, "mark"), k.x, k.y, k.z, k.scale);
        glUniform4f(U(pMark_, "tone"), float(k.rgb >> 16 & 255) / 255, float(k.rgb >> 8 & 255) / 255, float(k.rgb & 255) / 255, 0.5f + 0.5f * std::sin(float(f_.number) * 0.1f));
        glUniform3f(U(pMark_, "way"), std::cos(k.angle), std::sin(k.angle), k.away ? 1.f : 0.f);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);

    common(map); mapInputs(map);
    glBindVertexArray(vaMap_);
    glDrawArrays(GL_TRIANGLES, mapStanding_, mapCount_ - mapStanding_);

    common(pSprite_);
    bind(0, tObjects_); bind(1, tColors_);
    glBindVertexArray(vaSprite_);
    glUniform1f(U(pSprite_, "dark"), 0);
    glUniform3f(U(pSprite_, "lean"), 0, 0, 0);
    if (sprites) glDrawArrays(GL_TRIANGLES, 0, sprites);
    if (look.poly && !f_.figs.empty()) {
        common(pFigure_);
        glUniform3f(U(pFigure_, "lean"), 0, 0, 0);
        glUniform1i(U(pFigure_, "figures"), 0);
        glUniform3fv(U(pFigure_, "add"), 1, f_.addObj); glUniform1f(U(pFigure_, "scale"), f_.halfObj);
        bind(0, tFigures_);
        glBindVertexArray(vaFigure_);
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(f_.figs.size()));
    }

    if (sun_ > 0.02f || night_ > 0.02f) {
        common(pDust_);
        glUniform4f(U(pDust_, "center"), f_.focusX, f_.focusY, focusZ_, float(h_) / 224.f * std::max(0.5f, std::min(3.f, look.zoom)));
        glBindVertexArray(vaNone_);
        glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ZERO, GL_ONE);
        glDepthMask(GL_FALSE);
        glDrawArrays(GL_POINTS, 0, night_ > sun_ ? 40 : 72);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    }
}

bool StageGl::draw(int width, int height, const StageLook& wish) {
    StageLook look = wish;
    if (look.poly && polyTried_ && !polyReady_) look.poly = false;
    Stage::get().solid = look.poly;
    Stage::get().take(f_, seen_);
    GLint screen = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen);
    if (!f_.on || !f_.map || width < 16 || height < 16) return false;
    if (!setup()) { glBindFramebuffer(GL_FRAMEBUFFER, GLuint(screen)); return false; }
    if (look.poly && !cartoon()) { look.poly = false; Stage::get().solid = false; f_.figs.clear(); }
    int w = width, h = height;
    if (h > 720) { w = std::max(1, w * 720 / h); h = 720; }             // fine enough for pixels this large
    if (!sizes(w, h, look.poly)) { glBindFramebuffer(GL_FRAMEBUFFER, GLuint(screen)); return false; }
    if (focusMap_ != f_.map && (!focusMap_ || focusMap_->words != f_.map->words)) focusZ_ = f_.focusZ;
    focusMap_ = f_.map;
    focusZ_ += (f_.focusZ - focusZ_) * 0.08f;
    sun_ += ((look.flair ? f_.sun : 0) - sun_) * 0.05f; night_ += ((look.flair ? f_.night : 0) - night_) * 0.05f;
    if (!look.flair) sun_ = night_ = 0;
    time_ = float(f_.number % 216000u) / 60.f;
    bake();

    // The camera looks at the middle of what the game shows.
    const float yaw = look.yaw * 0.0174533f, pitch = look.pitch * 0.0174533f, zoom = std::max(0.5f, std::min(3.f, look.zoom));
    const float aspect = float(width) / float(height), tanHalf = std::tan(15.f * 0.0174533f);
    const float tall = 224.f * KY * std::sin(50 * 0.0174533f) / zoom, dist = tall / 2 / tanHalf;
    const float s = 1;
    const float tx = f_.focusX, ty = focusZ_ * KZ, tz = (f_.focusY + focusZ_) * KY;
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const float R[3] = {cy, 0, -sy}, B[3] = {sy * cp, sp, cy * cp}, UP[3] = {-sy * sp, cp, -cy * sp};
    const float eye[3] = {tx + B[0] * dist, ty + B[1] * dist, tz + B[2] * dist};
    auto dot = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const float view[16] = {R[0], UP[0], B[0], 0, R[1], UP[1], B[1], 0, R[2], UP[2], B[2], 0, -dot(R, eye), -dot(UP, eye), -dot(B, eye), 1};
    const float n = dist * 0.25f, far = dist * 3.2f;
    const float proj[16] = {1 / (tanHalf * aspect), 0, 0, 0, 0, 1 / tanHalf, 0, 0, 0, 0, -(far + n) / (far - n), -1, 0, 0, -2 * far * n / (far - n), 0};
    const float world_[16] = {s, 0, 0, 0, 0, 0, KY, 0, 0, KZ, 0, 0, 0, 0, 0, 1};     // map x, y south, z up
    float a[16], mvp[18];
    multiply(view, world_, a);
    multiply(proj, a, mvp);
    mvp[16] = dist; mvp[17] = tall * 0.62f;

    glBindFramebuffer(GL_FRAMEBUFFER, fScene_);
    glViewport(0, 0, w, h);
    glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glDepthMask(GL_TRUE); glStencilMask(255);
    // Beyond the edge of an open place there is sky, not a black hole.
    const float day = look.poly && f_.map->outside ? f_.bright * std::max(0.f, std::min(1.f, f_.sun * 2.5f - 1.f)) : 0.f;
    haze_[0] = 0.62f * day; haze_[1] = 0.80f * day; haze_[2] = 0.93f * day;
    glClearColor(haze_[0], haze_[1], haze_[2], 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    world(mvp, look);
    glDisable(GL_DEPTH_TEST);
    const GLenum gone[1] = {GL_DEPTH_STENCIL_ATTACHMENT};
    if (!look.poly) glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, gone);

    // Soft copy for the blurred distance and the glow.
    glBindVertexArray(vaNone_);
    const int bw = std::max(1, w / 4), bh = std::max(1, h / 4);
    glUseProgram(pBlur_);
    glUniform1i(U(pBlur_, "from"), 0);
    glViewport(0, 0, bw, bh);
    glBindFramebuffer(GL_FRAMEBUFFER, fBlur_[0]);
    bind(0, tScene_); glUniform2f(U(pBlur_, "step_"), 1.f / float(bw), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindFramebuffer(GL_FRAMEBUFFER, fBlur_[1]);
    bind(0, tBlur_[0]); glUniform2f(U(pBlur_, "step_"), 0, 1.f / float(bh));
    glDrawArrays(GL_TRIANGLES, 0, 3);

    if (look.flair) {
        const int gw = std::max(1, w / 8), gh = std::max(1, h / 8);
        glUseProgram(pShine_);
        glUniform1i(U(pShine_, "from"), 0);
        glViewport(0, 0, gw, gh);
        for (int pass = 0; pass < 4; pass++) {
            const float wide = pass < 2 ? 1.f : 2.2f;
            glBindFramebuffer(GL_FRAMEBUFFER, fGlow_[pass & 1]);
            bind(0, pass ? tGlow_[1 - (pass & 1)] : tBlur_[1]);
            glUniform1f(U(pShine_, "only"), pass ? 0.f : 0.60f);
            glUniform2f(U(pShine_, "step_"), pass & 1 ? 0 : wide / float(gw), pass & 1 ? wide / float(gh) : 0);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }

    glBindFramebuffer(GL_FRAMEBUFFER, GLuint(screen));
    glViewport(0, 0, width, height);
    const GLuint end = look.poly ? pFinalP_ : pFinal_;
    glUseProgram(end);
    glUniform1i(U(end, "shine"), 2); glUniform1f(U(end, "flair"), look.flair ? 1.f : 0.f); glUniform1f(U(end, "wide"), aspect);
    glUniform4f(U(end, "sky"), sun_ * f_.bright, time_, night_, 0);
    bind(2, tGlow_[1]);
    if (look.poly) { glUniform1i(U(end, "depth"), 3); glUniform4f(U(end, "ink"), n, far, 1.f, float(h) / tall);
    bind(3, tDepth_); }
    glUniform1i(U(end, "scene"), 0); glUniform1i(U(end, "soft"), 1);
    glUniform1f(U(end, "glow"), look.blur ? 1.f : 0.f);
    bind(0, tScene_); bind(1, tBlur_[1]);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    // Hand, frame and numbers of a fight: where their figure is, but never behind anything, and always sharp.
    if (f_.sprites.size() > f_.tops) {
        glUseProgram(pSprite_);
        glUniformMatrix4fv(U(pSprite_, "mvp"), 1, GL_FALSE, mvp);
        glUniform4f(U(pSprite_, "focus"), mvp[16], mvp[17], 0, 0); glUniform4f(U(pSprite_, "sky"), 0, time_, 0, 0);
        glUniform1f(U(pSprite_, "bright"), f_.bright); glUniform1f(U(pSprite_, "dark"), 0); glUniform3f(U(pSprite_, "lean"), 0, 0, 0);
        glUniform1i(U(pSprite_, "objects"), 0); glUniform1i(U(pSprite_, "colors"), 1);
        bind(0, tObjects_); bind(1, tColors_);
        glBindVertexArray(vaSprite_);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        glDrawArrays(GL_TRIANGLES, GLint(f_.tops), GLsizei(f_.sprites.size() - f_.tops));
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glBindVertexArray(vaNone_);
    }

    if (f_.anyFlat) {
        const float shape = 256.f * 8 / 7 / 224;
        int pw = width, ph = int(std::lround(float(width) / shape));
        if (ph > height) { ph = height; pw = int(std::lround(float(height) * shape)); }
        glViewport((width - pw) / 2, (height - ph) / 2, pw, ph);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(pFlat_);
        glUniform1i(U(pFlat_, "flat_"), 0); glUniform2f(U(pFlat_, "dst"), float(pw), float(ph));
        bind(0, tFlat_);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
    glUseProgram(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glActiveTexture(GL_TEXTURE0);
    for (GLenum e; (e = glGetError()) != GL_NO_ERROR;) { char t[60]; std::snprintf(t, sizeof t, "drawing error %x in %s", e, look.poly ? "cartoon" : "HD-2D"); if (!erred_) say(t); erred_ = true; }
    return true;
}
