#include "stage_gl.h"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#ifdef __ANDROID__
#include <android/log.h>
#define SAY(...) __android_log_print(ANDROID_LOG_ERROR, "Waymark", __VA_ARGS__)
#else
#include <cstdio>
#define SAY(...) (std::fprintf(stderr, __VA_ARGS__), std::fputc('\n', stderr))
#endif

namespace {
constexpr float KY = 1.2f, KZ = 1.25f;             // one pixel of ground or height, in the scene
const char* HEAD = "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp usampler2D;\n";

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
    uint s = texelFetch(part, t, 0).r;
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
out vec2 uv; out vec2 place; flat out float kind; out float shade;
void main() {
    vec3 p = pos;
    if (lean.z > 0.5) { float up = max(p.z - lean.y, 0.0); p.x += up * 0.55; p.y -= up * 0.30; p.z = lean.y + 0.35; }
    uv = at; kind = how.y; shade = how.x; place = vec2(pos.x, pos.y - pos.z);
    gl_Position = mvp * vec4(p, 1.0);
})";
// Sharp pixels whose edges are blended within one real pixel.
const char* SMOOTH = R"(uniform sampler2D ground, object;
uniform vec4 window;                  // the part of the map the game itself shows
vec4 pick(sampler2D t, vec2 uv) {
    vec2 w = max(fwidth(uv), vec2(0.0001)), f = floor(uv + 0.5);
    vec2 p = f + clamp((uv - f) / min(w, vec2(1.0)), -0.5, 0.5);
    return texture(t, p / 1024.0);
}
float near(vec2 p) {
    vec2 d = max(max(window.xy - p, p - window.zw), vec2(0.0));
    return 1.0 - smoothstep(40.0, 150.0, length(d));
}
)";
const char* F_MAP = R"(in vec2 uv; in vec2 place; flat in float kind; in float shade;
uniform vec3 add; uniform float scale, bright;
uniform vec4 focus;                   // depth of the sharp part, reach, strength
out vec4 color;
void main() {
    float n = near(place);
    if (n <= 0.0) discard;
    vec4 onGround = pick(ground, uv), standing = pick(object, uv), c = kind > 0.5 && kind < 1.5 ? standing : onGround;
    if (c.a < 0.5) discard;
    vec3 k = clamp((c.rgb / c.a + add) * scale, 0.0, 1.0) * bright * shade * n;
    float z = 1.0 / gl_FragCoord.w;
    color = vec4(k, clamp((abs(z - focus.x) - focus.y * 0.35) / focus.y, 0.0, 1.0) * focus.z);
})";
const char* F_SHADOW = R"(in vec2 uv; in vec2 place; flat in float kind; in float shade;
uniform float dark;
out vec4 color;
void main() { float n = near(place); vec4 c = pick(object, uv); if (kind != 1.0 || c.a < 0.5) discard; color = vec4(0.0, 0.0, 0.0, dark * n); })";
const char* V_SPRITE = R"(layout(location = 0) in vec3 pos;
layout(location = 1) in vec2 at;
layout(location = 2) in vec2 how;     // palette, light
uniform mat4 mvp;
uniform vec3 lean;
uniform vec3 back;
out vec2 uv; flat out float pal; 
void main() {
    vec3 p = pos;
    if (lean.z > 0.5) { float up = max(p.z - how.y, 0.0); p = vec3(p.x + up * 0.55, p.y - up * 0.30, how.y + 0.5); }
    p.y -= back.x;
    uv = at; pal = how.x;
    gl_Position = mvp * vec4(p, 1.0);
})";
const char* F_SPRITE = R"(in vec2 uv; flat in float pal;
uniform usampler2D objects; uniform sampler2D colors;
uniform vec3 add; uniform float scale, bright, dark;
uniform vec3 back;
uniform vec4 focus;
out vec4 color;
void main() {
    uint c = texelFetch(objects, ivec2(floor(uv)), 0).r;
    if (c == 0u) discard;
    if (dark > 0.0) { color = vec4(0.0, 0.0, 0.0, dark); return; }
    vec3 k = texelFetch(colors, ivec2(128 + int(pal) * 16 + int(c), 0), 0).rgb;
    k = pal > 3.5 ? clamp((k + add) * scale, 0.0, 1.0) : k;       // the console tints only these palettes
    float z = 1.0 / gl_FragCoord.w;
    color = vec4(k * bright * back.y, clamp((abs(z - focus.x) - focus.y * 0.35) / focus.y, 0.0, 1.0) * focus.z);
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
const char* F_FINAL = R"(in vec2 uv; uniform sampler2D scene, soft; uniform float glow; out vec4 color;
void main() {
    vec4 a = texture(scene, uv), b = texture(soft, uv);
    vec3 c = mix(a.rgb, b.rgb, clamp(max(a.a, b.a * 0.8), 0.0, 1.0));
    c += max(b.rgb - 0.62, 0.0) * 0.55 * glow;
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

GLuint shader(GLenum type, const char* a, const char* b = "") {
    GLuint s = glCreateShader(type);
    const char* parts[3] = {HEAD, a, b};
    glShaderSource(s, 3, parts, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char t[1024] = ""; glGetShaderInfoLog(s, sizeof t, nullptr, t); SAY("3D shader: %s", t); }
    return s;
}
GLuint program(GLuint v, GLuint f) {
    GLuint p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDeleteShader(v); glDeleteShader(f);
    if (!ok) { char t[1024] = ""; glGetProgramInfoLog(p, sizeof t, nullptr, t); SAY("3D program: %s", t); return 0; }
    return p;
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
struct SpriteVertex { float x, y, z, u, v, pal, floor; };

void multiply(const float* a, const float* b, float* o) {
    for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) { float s = 0; for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k]; o[c * 4 + r] = s; }
}
}  // namespace

StageGl& StageGl::get() { static StageGl g; return g; }

bool StageGl::setup() {
    if (tried_) return ready_;
    tried_ = true;
    const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (!version || !std::strstr(version, "ES 3")) { SAY("3D needs OpenGL ES 3, this is %s", version ? version : "?"); return false; }
    pBake_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_BAKE));
    pMap_ = program(shader(GL_VERTEX_SHADER, V_MAP), shader(GL_FRAGMENT_SHADER, SMOOTH, F_MAP));
    pShadow_ = program(shader(GL_VERTEX_SHADER, V_MAP), shader(GL_FRAGMENT_SHADER, SMOOTH, F_SHADOW));
    pSprite_ = program(shader(GL_VERTEX_SHADER, V_SPRITE), shader(GL_FRAGMENT_SHADER, F_SPRITE));
    pMark_ = program(shader(GL_VERTEX_SHADER, V_MARK), shader(GL_FRAGMENT_SHADER, F_MARK));
    pBlur_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_BLUR));
    pFinal_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_FINAL));
    pFlat_ = program(shader(GL_VERTEX_SHADER, V_FULL), shader(GL_FRAGMENT_SHADER, F_FLAT));
    if (!pBake_ || !pMap_ || !pShadow_ || !pSprite_ || !pMark_ || !pBlur_ || !pFinal_ || !pFlat_) return false;
    glActiveTexture(GL_TEXTURE0);
    tWords_ = texture(GL_RG16UI, 128, 128, GL_NEAREST);
    tPart_ = texture(GL_R8UI, 128, 128, GL_NEAREST);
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
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { SAY("3D: no map picture"); return false; }
    auto layout = [](GLuint& va, GLuint& vb) {
        glGenVertexArrays(1, &va); glGenBuffers(1, &vb);
        glBindVertexArray(va); glBindBuffer(GL_ARRAY_BUFFER, vb);
        for (GLuint i = 0; i < 3; i++) glEnableVertexAttribArray(i);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 28, nullptr);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 28, reinterpret_cast<void*>(12));
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 28, reinterpret_cast<void*>(20));
    };
    layout(vaMap_, vbMap_);
    layout(vaSprite_, vbSprite_);
    glGenVertexArrays(1, &vaNone_);
    tilesStamp_ = objectsStamp_ = 0;
    shown_.reset(); focusMap_.reset();
    w_ = h_ = 0; everBaked_ = false;
    tScene_ = 0;
    return ready_ = true;
}

bool StageGl::sizes(int w, int h) {
    if (w == w_ && h == h_) return true;
    if (tScene_) {
        glDeleteTextures(1, &tScene_); glDeleteTextures(2, tBlur_); glDeleteRenderbuffers(1, &rDepth_);
        glDeleteFramebuffers(1, &fScene_); glDeleteFramebuffers(2, fBlur_);
    }
    w_ = w; h_ = h;
    glActiveTexture(GL_TEXTURE0);
    tScene_ = texture(GL_RGBA8, w, h, GL_LINEAR);
    glGenRenderbuffers(1, &rDepth_);
    glBindRenderbuffer(GL_RENDERBUFFER, rDepth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glGenFramebuffers(1, &fScene_);
    glBindFramebuffer(GL_FRAMEBUFFER, fScene_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tScene_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, rDepth_);
    bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenFramebuffers(2, fBlur_);
    for (int i = 0; i < 2; i++) {
        tBlur_[i] = texture(GL_RGBA8, std::max(1, w / 4), std::max(1, h / 4), GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, fBlur_[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tBlur_[i], 0);
        ok &= glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    if (!ok) SAY("3D: no drawing surface of %d x %d", w, h);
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
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 128, GL_RED_INTEGER, GL_UNSIGNED_BYTE, m.part.data());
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
    const int x0 = std::max(0, int(f_.camX) - 168), y0 = std::max(0, int(f_.camY) - 230);
    const int x1 = std::min(1024, int(f_.camX) + 424), y1 = std::min(1024, int(f_.camY) + 400);
    glScissor(x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0));
    glUseProgram(pBake_);
    glUniform1i(U(pBake_, "words"), 0); glUniform1i(U(pBake_, "part"), 1); glUniform1i(U(pBake_, "tiles"), 2); glUniform1i(U(pBake_, "colors"), 3);
    bind(0, tWords_); bind(1, tPart_); bind(2, tTiles_); bind(3, tColors_);
    glBindVertexArray(vaNone_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDisable(GL_SCISSOR_TEST);

    std::vector<SpriteVertex> v;
    v.reserve(f_.pieces.size() * 6);
    for (auto& p : f_.pieces) {
        const float u = float((p.tile & 15) * 8), t = float((p.tile >> 4) * 8), e = 0.001f;
        const float u0 = p.flip & 1 ? u + 8 - e : u + e, u1 = p.flip & 1 ? u + e : u + 8 - e, t0 = p.flip & 2 ? t + 8 - e : t + e, t1 = p.flip & 2 ? t + e : t + 8 - e;
        const float pal = p.palette;
        SpriteVertex a{p.x, p.y, p.z, u0, t0, pal, p.floor}, b{p.x + p.w, p.y, p.z, u1, t0, pal, p.floor},
            c{p.x + p.w, p.y, p.z - p.h, u1, t1, pal, p.floor}, d{p.x, p.y, p.z - p.h, u0, t1, pal, p.floor};
        v.insert(v.end(), {a, b, c, a, c, d});
    }
    glBindVertexArray(vaSprite_);
    glBindBuffer(GL_ARRAY_BUFFER, vbSprite_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v.size() * sizeof(SpriteVertex)), v.data(), GL_STREAM_DRAW);
    glBindTexture(GL_TEXTURE_2D, tFlat_);              // unit 3 is active
    if (f_.anyFlat) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 224, GL_RGBA, GL_UNSIGNED_BYTE, f_.flat.data());
}

void StageGl::world(const float* mvp, const StageLook& look) {
    const float far = mvp[16], reach = mvp[17];
    auto common = [&](GLuint p) {
        glUseProgram(p);
        glUniformMatrix4fv(U(p, "mvp"), 1, GL_FALSE, mvp);
        glUniform4f(U(p, "focus"), far, reach, look.blur ? 1.f : 0.f, 0);
        glUniform1f(U(p, "bright"), f_.bright);
    };
    auto mapInputs = [&](GLuint p) {
        glUniform1i(U(p, "ground"), 0); glUniform1i(U(p, "object"), 1);
        glUniform4f(U(p, "window"), f_.camX, f_.camY, f_.camX + 256, f_.camY + 224);
        bind(0, tBaked_[0]); bind(1, tBaked_[1]);
    };
    const GLsizei sprites = GLsizei(f_.pieces.size() * 6);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE);
    // Ground, then what stands on it.
    common(pMap_); mapInputs(pMap_);
    glUniform3fv(U(pMap_, "add"), 1, f_.addBg); glUniform1f(U(pMap_, "scale"), f_.halfBg);
    glUniform3f(U(pMap_, "lean"), 0, 0, 0);
    glBindVertexArray(vaMap_);
    glDrawArrays(GL_TRIANGLES, 0, mapStanding_);

    // Shadows: everything that stands, laid down once per pixel.
    glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glEnable(GL_STENCIL_TEST); glStencilFunc(GL_EQUAL, 0, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    glDepthMask(GL_FALSE);
    common(pShadow_); mapInputs(pShadow_);
    glUniform1f(U(pShadow_, "dark"), 0.30f);
    glUniform3f(U(pShadow_, "lean"), 0, focusZ_, 1);
    glDrawArrays(GL_TRIANGLES, mapStanding_, mapCount_ - mapStanding_);
    common(pSprite_);
    glUniform1i(U(pSprite_, "objects"), 0); glUniform1i(U(pSprite_, "colors"), 1);
    glUniform3fv(U(pSprite_, "add"), 1, f_.addObj); glUniform1f(U(pSprite_, "scale"), f_.halfObj);
    bind(0, tObjects_); bind(1, tColors_);
    glBindVertexArray(vaSprite_);
    glUniform1f(U(pSprite_, "dark"), 0.34f);
    glUniform3f(U(pSprite_, "lean"), 0, 0, 1);
    glUniform3f(U(pSprite_, "back"), 0, 1, 0);
    if (sprites) glDrawArrays(GL_TRIANGLES, 0, sprites);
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

    common(pMap_); mapInputs(pMap_);
    glBindVertexArray(vaMap_);
    glDrawArrays(GL_TRIANGLES, mapStanding_, mapCount_ - mapStanding_);

    // Sprites are a few slices deep. The front one comes last and wins.
    common(pSprite_);
    bind(0, tObjects_); bind(1, tColors_);
    glBindVertexArray(vaSprite_);
    glUniform1f(U(pSprite_, "dark"), 0);
    glUniform3f(U(pSprite_, "lean"), 0, 0, 0);
    if (sprites) for (int i = 2; i >= 0; i--) {
        glUniform3f(U(pSprite_, "back"), float(i) * 1.1f, i ? 0.62f - 0.06f * float(i) : 1.f, 0);
        glDrawArrays(GL_TRIANGLES, 0, sprites);
    }
}

bool StageGl::draw(int width, int height, const StageLook& look) {
    Stage::get().take(f_, seen_);
    GLint screen = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &screen);
    if (!f_.on || !f_.map || width < 16 || height < 16) return false;
    if (!setup()) { glBindFramebuffer(GL_FRAMEBUFFER, GLuint(screen)); return false; }
    int w = width, h = height;
    if (h > 720) { w = std::max(1, w * 720 / h); h = 720; }             // fine enough for pixels this large
    if (!sizes(w, h)) { glBindFramebuffer(GL_FRAMEBUFFER, GLuint(screen)); return false; }
    if (focusMap_ != f_.map && (!focusMap_ || focusMap_->words != f_.map->words)) focusZ_ = f_.focusZ;
    focusMap_ = f_.map;
    focusZ_ += (f_.focusZ - focusZ_) * 0.08f;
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
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    world(mvp, look);
    glDisable(GL_DEPTH_TEST);
    const GLenum gone[1] = {GL_DEPTH_STENCIL_ATTACHMENT};
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, gone);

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

    glBindFramebuffer(GL_FRAMEBUFFER, GLuint(screen));
    glViewport(0, 0, width, height);
    glUseProgram(pFinal_);
    glUniform1i(U(pFinal_, "scene"), 0); glUniform1i(U(pFinal_, "soft"), 1);
    glUniform1f(U(pFinal_, "glow"), look.blur ? 1.f : 0.f);
    bind(0, tScene_); bind(1, tBlur_[1]);
    glDrawArrays(GL_TRIANGLES, 0, 3);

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
    while (glGetError() != GL_NO_ERROR) { }
    return true;
}
