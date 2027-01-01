// SPDX-License-Identifier: GPL-3.0-or-later
#include "renderer.h"
#include <string>
#include <glad/glad.h>
#include <cmath>
#include <cstdio>
#include <cstring>
namespace rds {
Mat4 mul(const Mat4 &a, const Mat4 &b) { Mat4 r{}; for (int c = 0; c < 4; ++c) for (int i = 0; i < 4; ++i) for (int k = 0; k < 4; ++k) r[c * 4 + i] += a[k * 4 + i] * b[c * 4 + k]; return r; }
Mat4 frustum(float l, float r, float b, float t, float n, float f) {
    return {2 * n / (r - l), 0, 0, 0, 0, 2 * n / (t - b), 0, 0, (r + l) / (r - l), (t + b) / (t - b), -(f + n) / (f - n), -1, 0, 0, -2 * f * n / (f - n), 0};
}
Mat4 viewFrom(float x, float y, float z, float yaw, float pitch) {
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const float R[3] = {cy, 0, -sy}, F[3] = {-sy * cp, sp, -cy * cp}, U[3] = {sy * sp, cp, cy * sp};
    auto d = [&](const float *a) { return a[0] * x + a[1] * y + a[2] * z; };
    return {R[0], U[0], -F[0], 0, R[1], U[1], -F[1], 0, R[2], U[2], -F[2], 0, -d(R), -d(U), d(F), 1};
}
static unsigned shader(unsigned type, const char *src) {
#ifdef __ANDROID__
    std::string all = std::string("#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D; precision highp usampler2D;\n") + src;
    // Our colours are ready for the screen. A headset that cannot leave them alone turns them brighter: turned darker before, they come out right.
    static const bool brightens = !std::strstr((const char *)glGetString(GL_EXTENSIONS), "GL_EXT_sRGB_write_control");
    if (brightens && type == GL_FRAGMENT_SHADER) { all.replace(all.rfind("void main()"), 11, "void picture()"); all += "\nvoid main() { picture(); vec3 k = clamp(c.rgb, 0.0, 1.0); c.rgb = mix(k / 12.92, pow((k + 0.055) / 1.055, vec3(2.4)), step(0.04045, k)); }"; }
#else
    const std::string all = std::string("#version 330 core\n") + src;
#endif
    const char *one = all.c_str(); unsigned s = glCreateShader(type); glShaderSource(s, 1, &one, nullptr); glCompileShader(s);
    int ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok); if (!ok) { char l[1024]; glGetShaderInfoLog(s, 1024, nullptr, l); std::fprintf(stderr, "shader: %s\n", l); }
    return s;
}
static const char *kFiner = R"(// Finer than the pixels. First the diagonals: the rules of xBR (level 2, by Hyllian) find out which corners of a pixel belong to a slanted
// line and cut them off along it. Then pixels of similar colours flow into each other; real edges stay.
vec4 lum(vec3 a, vec3 b, vec3 d, vec3 e) { const vec3 k = vec3(0.299, 0.587, 0.114) * 255.0; return vec4(dot(a, k), dot(b, k), dot(d, k), dot(e, k)); }
vec4 df(vec4 a, vec4 b) { return abs(a - b); }
vec4 eq(vec4 a, vec4 b) { return vec4(lessThan(df(a, b), vec4(15.0))); }
vec4 ne(vec4 a, vec4 b) { return vec4(notEqual(a, b)); }
vec4 far(vec4 a, vec4 b, vec4 d, vec4 e, vec4 f, vec4 g, vec4 h, vec4 i) { return df(a, b) + df(a, d) + df(e, f) + df(e, g) + 4.0 * df(h, i); }
vec3 finer(vec2 p) {
  ivec2 q = ivec2(floor(p)); vec2 fp = fract(p); float wide = clamp(max(length(dFdx(p)), length(dFdy(p))), 0.02, 1.0);
  vec3 A = at(q + ivec2(-1, -1)), B = at(q + ivec2(0, -1)), C = at(q + ivec2(1, -1)), D = at(q + ivec2(-1, 0)), E = at(q), F = at(q + ivec2(1, 0)), G = at(q + ivec2(-1, 1)), H = at(q + ivec2(0, 1)), I = at(q + ivec2(1, 1));
  vec4 b = lum(B, D, H, F), k = lum(C, A, G, I), e = lum(E, E, E, E), d = b.yzwx, f = b.wxyz, g = k.zwxy, h = b.zwxy, i = k.wxyz;
  vec4 i4 = lum(at(q + ivec2(2, 1)), at(q + ivec2(1, -2)), at(q + ivec2(-2, -1)), at(q + ivec2(-1, 2))), i5 = lum(at(q + ivec2(1, 2)), at(q + ivec2(2, -1)), at(q + ivec2(-1, -2)), at(q + ivec2(-2, 1))), h5 = lum(at(q + ivec2(0, 2)), at(q + ivec2(2, 0)), at(q + ivec2(0, -2)), at(q + ivec2(-2, 0))), f4 = h5.yzwx;
  const vec4 Ao = vec4(1.0, -1.0, -1.0, 1.0), Bo = vec4(1.0, 1.0, -1.0, -1.0), Co = vec4(1.5, 0.5, -0.5, 0.5), Bx = vec4(0.5, 2.0, -0.5, -2.0), Cx = vec4(1.0, 1.0, -0.5, 0.0), By = vec4(2.0, 0.5, -2.0, -0.5), Cy = vec4(2.0, 0.0, -1.0, 0.5);
  vec4 fx = Ao * fp.y + Bo * fp.x, fl = Ao * fp.y + Bx * fp.x, fu = Ao * fp.y + By * fp.x; vec4 w2 = vec4(0.5, 1.0, 0.5, 1.0) * wide, w3 = vec4(1.0, 0.5, 1.0, 0.5) * wide;
  vec4 r = ne(e, f) * ne(e, h) * min(vec4(1.0), (1.0 - eq(f, b)) * (1.0 - eq(f, k)) + (1.0 - eq(h, d)) * (1.0 - eq(h, g)) + eq(e, i) * ((1.0 - eq(f, f4)) * (1.0 - eq(f, i4)) + (1.0 - eq(h, h5)) * (1.0 - eq(h, i5))) + eq(e, g) + eq(e, k));
  vec4 on = r * vec4(lessThan(far(e, k, g, i, h5, f4, h, f), far(h, d, i5, f, i4, b, e, i)));
  vec4 left = on * ne(e, g) * ne(d, g) * vec4(lessThanEqual(2.0 * df(f, g), df(h, k))), up = on * ne(e, k) * ne(b, k) * vec4(greaterThanEqual(df(f, g), 2.0 * df(h, k)));
  vec4 m = max(max(on * clamp((fx + wide - Co) / (2.0 * wide), 0.0, 1.0), left * clamp((fl + w2 - Cx) / (2.0 * w2), 0.0, 1.0)), up * clamp((fu + w3 - Cy) / (2.0 * w3), 0.0, 1.0));
  bvec4 n = lessThanEqual(df(e, f), df(e, h));
  vec3 a1 = mix(mix(E, n.x ? F : H, m.x), n.z ? D : B, m.z), a2 = mix(mix(E, n.y ? B : F, m.y), n.w ? H : D, m.w), x = distance(E, a1) > distance(E, a2) ? a1 : a2;
  vec3 sum = x * 0.35, v[9] = vec3[9](A, B, C, D, E, F, G, H, I); float all = 0.35;
  for (int j = 0; j < 9; ++j) { vec2 o = fp - vec2(float(j % 3) - 0.5, float(j / 3) - 0.5); vec3 t = v[j] - x; float z = exp(-dot(o, o) * 1.7 - dot(t, t) * 26.0); sum += v[j] * z; all += z; }
  return sum / all;
}
)";
void Renderer::init() {
    prog_ = glCreateProgram();
    glAttachShader(prog_, shader(GL_VERTEX_SHADER, R"(layout(location=0) in vec3 p; layout(location=1) in vec3 t; layout(location=2) in vec4 l; uniform mat4 vp; uniform vec2 push; uniform float low; centroid out vec3 uv; centroid out vec3 light; invariant gl_Position;
void main() { uv = t; light = l.rgb; gl_Position = vp * vec4(p.x, max(p.y, low), p.z, 1.0); if (push.x != 0.0 || push.y != 0.0) { gl_Position.xy += push * gl_Position.w; gl_Position.z += 0.0004 * gl_Position.w; } })"));
    glAttachShader(prog_, shader(GL_FRAGMENT_SHADER, (std::string(R"(centroid in vec3 uv; centroid in vec3 light; uniform bool model; uniform usampler2D img; uniform sampler2D pal; uniform vec2 size; uniform usampler2D edge; uniform int bit; uniform float glow; uniform bool fine, rich; uniform vec4 fade; out vec4 c;
vec3 at(ivec2 q) { if (rich) { uint k = texelFetch(img, clamp(q, ivec2(0), ivec2(size) - 1), 0).r; return vec3(float(k >> 11u) / 31.0, float((k >> 5u) & 63u) / 63.0, float(k & 31u) / 31.0) * fade.x + fade.yzw; } return texelFetch(pal, ivec2(int(texelFetch(img, clamp(q, ivec2(0), ivec2(size) - 1), 0).r), 0), 0).rgb; }
)") + kFiner + R"(void main() {
  if (model) {      // a model of the game: holes in its picture, the colours between the dots evened out
    if (texelFetch(img, clamp(ivec2(floor(uv.xy)), ivec2(0), ivec2(size) - 1), 0).r == 0x0821u) discard;
    if (bit >= 0) { vec2 f = uv.xy - 0.5; ivec2 b = ivec2(floor(f)); f -= vec2(b); c = vec4(mix(mix(at(b), at(b + ivec2(1, 0)), f.x), mix(at(b + ivec2(0, 1)), at(b + ivec2(1, 1)), f.x), f.y) * light, 1.0); return; }
  }
  if (bit < 0) { c = vec4(0.2, 1.0, 0.3, glow); return; }      // the line around a solid body
  ivec2 q = clamp(ivec2(floor(uv.xy)), ivec2(0), ivec2(size) - 1);
  c = vec4((fine ? finer(uv.xy) : at(q)) * uv.z, 1.0);
  if (bit != 0 && (int(texelFetch(edge, q, 0).r) & bit) != 0) c.rgb = mix(c.rgb, vec3(0.2, 1.0, 0.3), glow);
})").c_str()));
    glLinkProgram(prog_);
    uVp_ = glGetUniformLocation(prog_, "vp"); uSize_ = glGetUniformLocation(prog_, "size");
    glUseProgram(prog_); glUniform1i(glGetUniformLocation(prog_, "img"), 0); glUniform1i(glGetUniformLocation(prog_, "pal"), 1); glUniform1i(glGetUniformLocation(prog_, "edge"), 2);
    glUniform4fv(glGetUniformLocation(prog_, "fade"), 1, fade_.data()); uGlow_ = glGetUniformLocation(prog_, "glow"); uBit_ = glGetUniformLocation(prog_, "bit"); uRich_ = glGetUniformLocation(prog_, "rich"); uPush_ = glGetUniformLocation(prog_, "push"); uLow_ = glGetUniformLocation(prog_, "low"); uModel_ = glGetUniformLocation(prog_, "model"); glGenTextures(1, &gtex_);
    glGenTextures(1, &pal_);
    sprog_ = glCreateProgram();
    glAttachShader(sprog_, shader(GL_VERTEX_SHADER, R"(uniform vec2 rows; out vec2 uv;
void main() { vec2 q = vec2(gl_VertexID & 1, gl_VertexID >> 1); uv = vec2(q.x, mix(rows.y, rows.x, q.y)); gl_Position = vec4(q * 2.0 - 1.0, 0.0, 1.0); })"));
    glAttachShader(sprog_, shader(GL_FRAGMENT_SHADER, (std::string(R"(in vec2 uv; uniform sampler2D img; uniform bool fine; out vec4 c; vec3 at(ivec2 q) { return texelFetch(img, clamp(q, ivec2(0), textureSize(img, 0) - 1), 0).rgb; }
)") + kFiner + "void main() { c = vec4(fine ? finer(uv * vec2(textureSize(img, 0))) : texture(img, uv).rgb, 1.0); }").c_str()));
    glLinkProgram(sprog_); uRows_ = glGetUniformLocation(sprog_, "rows");
    glGenTextures(1, &stex_); glGenVertexArrays(1, &svao_);
    qprog_ = glCreateProgram();
    glAttachShader(qprog_, shader(GL_VERTEX_SHADER, R"(layout(location=0) in vec3 p; layout(location=1) in vec2 t; uniform mat4 vp; out vec2 uv; void main() { uv = t; gl_Position = vp * vec4(p, 1.0); })"));
    glAttachShader(qprog_, shader(GL_FRAGMENT_SHADER, (std::string(R"(in vec2 uv; uniform sampler2D img; uniform vec4 color; uniform float gain; uniform bool fine; out vec4 c; vec3 at(ivec2 q) { return texelFetch(img, clamp(q, ivec2(0), textureSize(img, 0) - 1), 0).rgb; }
)") + kFiner + "void main() { c = color.a > 0.0 ? color : vec4((fine ? finer(uv * vec2(textureSize(img, 0))) : texture(img, uv).rgb) * gain, 1.0); }").c_str()));
    glLinkProgram(qprog_); glGenVertexArrays(1, &qvao_); glGenBuffers(1, &qvbo_);
    glBindVertexArray(qvao_); glBindBuffer(GL_ARRAY_BUFFER, qvbo_);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 20, nullptr); glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 20, (void *)12);
}
static void texParams() { for (int p : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, p, GL_NEAREST); for (int p : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, p, GL_CLAMP_TO_EDGE); }
unsigned Renderer::skin(const Mesh &m) {
    for (auto &k : skins_) if (k.of == m.skin) { k.idle = 0; return k.tex; }
    Skin k; k.of = m.skin; glGenTextures(1, &k.tex); glBindTexture(GL_TEXTURE_2D, k.tex); texParams();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2); glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, m.texW, m.texH, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, m.skin->data()); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    skins_.push_back(k); return k.tex;
}
void Renderer::upload(std::vector<Gpu> &g, const std::vector<Mesh> &m) {
    while (g.size() > m.size()) { auto &k = g.back(); glDeleteVertexArrays(1, &k.vao); glDeleteBuffers(1, &k.vbo); if (k.tbo) glDeleteBuffers(1, &k.tbo); glDeleteTextures(1, &k.tex); g.pop_back(); }
    while (g.size() < m.size()) {
        Gpu k; glGenVertexArrays(1, &k.vao); glGenBuffers(1, &k.vbo); glGenTextures(1, &k.tex);
        glBindVertexArray(k.vao); glBindBuffer(GL_ARRAY_BUFFER, k.vbo);
        for (int a = 0; a < 2; ++a) { glEnableVertexAttribArray(a); glVertexAttribPointer(a, 3, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)(std::size_t)(a * 12)); }
        g.push_back(k);
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (std::size_t i = 0; i < m.size(); ++i) {
        g[i].n = (int)(m[i].v.size() - m[i].extra); g[i].extra = (int)m[i].extra; g[i].w = m[i].texW; g[i].h = m[i].texH; g[i].actor = m[i].kind == Mesh::Actor ? m[i].id : 0;
        g[i].bit = m[i].kind == Mesh::Background ? Glow::Back : m[i].kind == Mesh::Sky ? Glow::Far : Glow::Near;
        glBindBuffer(GL_ARRAY_BUFFER, g[i].vbo); glBufferData(GL_ARRAY_BUFFER, m[i].v.size() * sizeof(Vtx), m[i].v.data(), GL_DYNAMIC_DRAW);
        g[i].model = !m[i].tint.empty(); g[i].body = m[i].tex.empty(); glBindVertexArray(g[i].vao);
        if (g[i].model) { if (!g[i].tbo) glGenBuffers(1, &g[i].tbo); glBindBuffer(GL_ARRAY_BUFFER, g[i].tbo); glBufferData(GL_ARRAY_BUFFER, m[i].tint.size() * 4, m[i].tint.data(), GL_DYNAMIC_DRAW); glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, 4, nullptr); } else glDisableVertexAttribArray(2);
        glActiveTexture(GL_TEXTURE0); g[i].show = g[i].tex;
        if (m[i].veil) { if (g[i].veil != m[i].veil) { glBindTexture(GL_TEXTURE_2D, g[i].tex); texParams(); for (int p : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, p, GL_LINEAR); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, m[i].texW, m[i].texH, 0, GL_RGBA, GL_UNSIGNED_BYTE, m[i].veil->data()); g[i].veil = m[i].veil; } continue; } g[i].veil = nullptr;
        if (m[i].skin) { g[i].rich = true; g[i].show = skin(m[i]); continue; }
        glBindTexture(GL_TEXTURE_2D, g[i].tex); texParams();
        g[i].rich = !m[i].rich.empty(); if (g[i].rich) { glPixelStorei(GL_UNPACK_ALIGNMENT, 2); glTexImage2D(GL_TEXTURE_2D, 0, GL_R16UI, m[i].texW, m[i].texH, 0, GL_RED_INTEGER, GL_UNSIGNED_SHORT, m[i].rich.data()); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); }
        else glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, m[i].texW, m[i].texH, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, m[i].tex.data());
    }
}
void Renderer::setFixed(const std::vector<Mesh> &m) { upload(fixed_, m); }
void Renderer::setRoom(const RoomScene &s, bool shapes) { if (s.deep && s.solid) { if (shapes) upload(fixed_, *s.solid); setFixedTextures(s.fixed); } else if (shapes) upload(fixed_, s.fixed); else setFixedTextures(s.fixed); }
void Renderer::setFixedTextures(const std::vector<Mesh> &m) {
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glActiveTexture(GL_TEXTURE0);
    for (std::size_t i = 0; i < m.size() && i < fixed_.size(); ++i) { glBindTexture(GL_TEXTURE_2D, fixed_[i].tex); if (fixed_[i].rich) { if (!m[i].rich.empty()) { glPixelStorei(GL_UNPACK_ALIGNMENT, 2); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m[i].texW, m[i].texH, GL_RED_INTEGER, GL_UNSIGNED_SHORT, m[i].rich.data()); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); } } else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m[i].texW, m[i].texH, GL_RED_INTEGER, GL_UNSIGNED_BYTE, m[i].tex.data()); }
}
void Renderer::setActors(const std::vector<Mesh> &m) {
    for (auto &k : skins_) ++k.idle; upload(actors_, m);
    for (std::size_t i = skins_.size(); i-- > 0;) if (skins_[i].idle > 60) { glDeleteTextures(1, &skins_[i].tex); skins_.erase(skins_.begin() + i); }
}
void Renderer::setGlow(const Glow &g) {
    gOn_ = !g.px.empty(); gActor_ = g.actor; if (!gOn_) return;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, gtex_); texParams();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8UI, g.w, g.h, 0, GL_RED_INTEGER, GL_UNSIGNED_BYTE, g.px.data()); glActiveTexture(GL_TEXTURE0);
}
void Renderer::setText(const std::vector<Mesh> &m) { upload(text_, m); }
void Renderer::setPalette(const std::array<std::uint8_t, 768> &p, const std::array<float, 4> &fade) {
    fade_ = fade; glUseProgram(prog_); glUniform4fv(glGetUniformLocation(prog_, "fade"), 1, fade_.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, pal_); texParams();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 256, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, p.data());
}
// Glass, fog and light: over what is solid, hidden by what is nearer, hiding nothing themselves.
void Renderer::veils(const Mat4 &vp, const std::vector<Gpu> &l) {
    bool any = false; for (auto &g : l) any |= g.veil && g.n; if (!any) return;
    if (!vprog_) {
        vprog_ = glCreateProgram();
        glAttachShader(vprog_, shader(GL_VERTEX_SHADER, R"(layout(location=0) in vec3 p; layout(location=1) in vec3 t; uniform mat4 vp; uniform vec2 size; out vec2 uv; void main() { uv = t.xy / size; gl_Position = vp * vec4(p, 1.0); })"));
        glAttachShader(vprog_, shader(GL_FRAGMENT_SHADER, R"(in vec2 uv; uniform sampler2D img; uniform vec4 fade; out vec4 c; void main() { vec4 k = texture(img, uv); if (k.a < 0.004) discard; c = vec4(k.rgb / k.a * fade.x + fade.yzw, k.a); })")); glLinkProgram(vprog_);
    }
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(0); glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(vprog_); glUniformMatrix4fv(glGetUniformLocation(vprog_, "vp"), 1, GL_FALSE, vp.data()); glUniform4fv(glGetUniformLocation(vprog_, "fade"), 1, fade_.data()); glActiveTexture(GL_TEXTURE0);
    for (auto &g : l) if (g.veil && g.n) { glUniform2f(glGetUniformLocation(vprog_, "size"), g.w, g.h); glBindTexture(GL_TEXTURE_2D, g.show); glBindVertexArray(g.vao); glDrawArrays(GL_TRIANGLES, 0, g.n); }
    glDisable(GL_BLEND); glDepthMask(1); glUseProgram(prog_);
}
void Renderer::one(const Gpu &g) { if (g.veil) return; glUniform1i(uModel_, g.model); glUniform1f(uLow_, g.bit == Glow::Far ? low : -1e9f); glUniform1i(uRich_, g.rich); glUniform2f(uSize_, g.w, g.h); glBindTexture(GL_TEXTURE_2D, g.show); glBindVertexArray(g.vao); glDrawArrays(GL_TRIANGLES, 0, g.n + (frame_ ? g.extra : 0)); }
void Renderer::draw(const Mat4 &vp, const Mat4 *lettering) {
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glUseProgram(prog_);
    glUniformMatrix4fv(uVp_, 1, GL_FALSE, vp.data());
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, pal_); glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, gtex_); glActiveTexture(GL_TEXTURE0); glUniform1f(uGlow_, glow * .9f); glUniform1i(glGetUniformLocation(prog_, "fine"), smooth);
    if (smooth) {      // the finer drawing is dear: first only the depths, then every dot of the screen is coloured once
        glUniform1i(glGetUniformLocation(prog_, "fine"), 0); glUniform1i(uBit_, 0); glColorMask(0, 0, 0, 0);
        for (auto *l : {&fixed_, &actors_}) for (auto &g : *l) { one(g); }
        glColorMask(1, 1, 1, 1); glUniform1i(glGetUniformLocation(prog_, "fine"), 1);
    }
    for (auto *l : {&fixed_, &actors_}) for (auto &g : *l) { glUniform1i(uBit_, gOn_ && glow > 0 && g.actor == gActor_ ? g.bit : 0); one(g); }
    if (gOn_ && glow > 0 && gActor_) for (auto &g : actors_) if (g.rich && g.body && g.actor == gActor_) {      // a line around a solid body: itself in green, a little to all sides and behind
        int v[4]; glGetIntegerv(GL_VIEWPORT, v); const float k = 2.2f * std::max(1.f, v[3] / 900.f); glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glUniform1i(uBit_, -1); glDepthMask(0); glDepthFunc(GL_LESS);
        for (int i = 0; i < 8; ++i) { const float a = i * .7854f; glUniform2f(uPush_, std::cos(a) * k * 2 / v[2], std::sin(a) * k * 2 / v[3]); one(g); }
        glUniform2f(uPush_, 0, 0); glDepthFunc(GL_LEQUAL); glDepthMask(1); glDisable(GL_BLEND);
    }
    veils(vp, veils_);
    if (frame_) { drawFrame(vp); glEnable(GL_DEPTH_TEST); glUseProgram(prog_); glActiveTexture(GL_TEXTURE0); }
    glClear(GL_DEPTH_BUFFER_BIT);                          // lettering is in front of everything, but has sides of its own
    glUniform1i(glGetUniformLocation(prog_, "fine"), 0); glUniform1i(uBit_, 0); if (lettering) glUniformMatrix4fv(uVp_, 1, GL_FALSE, lettering->data());
    for (auto &g : text_) { one(g); }
    glDisable(GL_DEPTH_TEST);
}
void Renderer::drawBoard(int which, const Mat4 &vp, int one, bool fresh) {
    if (fresh) glClear(GL_DEPTH_BUFFER_BIT); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glUseProgram(prog_); glUniformMatrix4fv(uVp_, 1, GL_FALSE, vp.data()); glUniform1i(uBit_, 0); glUniform1i(glGetUniformLocation(prog_, "fine"), 0);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, pal_); glActiveTexture(GL_TEXTURE0);
    for (int i = 0; i < (int)board_[which].size(); ++i) if (one < 0 || i == one) { auto &g = board_[which][i]; this->one(g); }
    veils(vp, board_[which]);
    glDisable(GL_DEPTH_TEST);
}
void Renderer::setAround(const RoomScene &s, const std::vector<std::uint8_t> &pic, const std::array<std::uint8_t, 768> &pal, int left, int width) {
    if (!aprog_) {
        aprog_ = glCreateProgram();
        glAttachShader(aprog_, shader(GL_VERTEX_SHADER, R"(layout(location=0) in vec3 p; uniform mat4 vp; uniform vec4 eye; out vec3 w; void main() { w = eye.xyz + p * eye.w; gl_Position = vp * vec4(eye.xyz + p * eye.w, 1.0); })"));
        glAttachShader(aprog_, shader(GL_FRAGMENT_SHADER, R"(in vec3 w; uniform vec4 eye; uniform vec3 cam; uniform vec3 room; uniform sampler2D img, sky; uniform vec2 size; uniform vec4 per; uniform float light; out vec4 c;   // room: height of the floor, distance of the walls (0 = none), has a sky
//   // per: eyeX, horizon, dist, bend
float over(float v, float n) { return max(max(-v, v - n), 0.0); }
float soft(float v, float n) { float o = over(v, n), k = 0.45 * n * (1.0 - exp(-o / (0.45 * n))); return v < 0.0 ? k : v > n ? n - k : v; }  // mirrored back inside
vec3 roof() { vec3 k = vec3(0.0); for (int i = 0; i < 8; ++i) k += textureLod(sky, vec2((float(i) + 0.5) / 8.0, 6.0 / size.y), 4.0).rgb; return k / 8.0; }
vec3 skyAt(vec2 q, float a, float flatness) {   // the top rows go on upwards, the sides sideways
  float up = max(-q.y, 0.0), side = over(q.x, size.x), blur = min(log2(1.0 + (up + side + 6.0) * 1.2), 4.5);
  vec3 k = textureLod(sky, vec2(soft(q.x, size.x), q.y < 0.0 ? min(up, exp2(blur) * 0.5) : min(q.y, size.y * 0.5)) / size, blur).rgb;
  float lift = smoothstep(0.85, 0.3, flatness), turn = smoothstep(0.55, 1.0, abs(a) / 3.14159) * step(0.5, side);
  return mix(k, roof(), max(max(lift, turn), smoothstep(0.0, 90.0, up))) * mix(1.0, 0.75, lift);
}
void main() {
  // What the ray from the player's real position meets: the ground (it goes on under the player), the walls, or the far sphere.
  vec3 v = normalize(w - cam), hit = w; float near_ = length(w - cam); bool ground = false;
  if (room.x < 0.0 && v.y < 0.0) { float s = (room.x - cam.y) / v.y; if (s > 0.0 && s < near_) { near_ = s; hit = cam + v * s; ground = true; } }
  if (room.y > 0.0) {
    vec2 o = cam.xz - eye.xz; float A = dot(v.xz, v.xz), B = dot(o, v.xz), C = dot(o, o) - room.y * room.y;
    if (C < 0.0 && A > 1e-6) { float s = (-B + sqrt(B * B - A * C)) / A; if (s < near_) { hit = cam + v * s; ground = false; } }
  }
  vec3 d = hit - eye.xyz;
  float a = atan(d.x, -d.z), len = max(length(d.xz), 0.03);
  vec2 q = vec2(per.x + a / per.w, per.y - d.y / len * per.z);
  float o = length(vec2(over(q.x, size.x), over(q.y, size.y)));
  float top = log2(max(size.x, size.y));
  if (ground) {   // the front edge of the floor, softer and darker towards and behind the player
    float side = over(q.x, size.x), e = max(q.y - size.y, 0.0) + side, blur = clamp(log2(6.0 + e * 0.4), 0.0, 5.5), pad = exp2(blur) * 0.6;
    vec3 g = textureLod(img, vec2(soft(q.x, size.x), size.y - pad) / size, blur).rgb, m = textureLod(img, vec2(0.5, 0.9), top - 2.0).rgb;
    float back = max(smoothstep(0.55, 1.0, abs(a) / 3.14159) * step(0.5, side), smoothstep(0.5, 0.15, len / length(d)));
    g = mix(g, m, back) * mix(1.0, 0.5, 1.0 - exp(-e / 250.0));
    if (room.z > 0.5) g = mix(g, skyAt(vec2(q.x, per.y), a, 1.0), 0.9 * smoothstep(0.08, 0.7, near_ / eye.w));   // haze: the ground meets the sky
    c = vec4(g * light, 1.0); return;
  }
  if (room.z > 0.5) {   // the sky's own colours, all the way over
c = vec4(skyAt(q, a, len / length(d)) * light, 1.0); return;
  }
  vec3 near = textureLod(img, vec2(soft(q.x, size.x), soft(q.y, size.y)) / size, min(log2(1.0 + (o + 12.0) * 1.5), top - 1.0)).rgb, mean = textureLod(img, vec2(0.5), top).rgb;
  float far = max(smoothstep(0.55, 1.0, abs(a) / 3.14159) * step(0.5, over(q.x, size.x)), smoothstep(0.35, 0.05, len / length(d)));   // behind the viewer and at the poles: one even colour
  c = vec4(mix(near, mean, far) * mix(1.0, 0.45, 1.0 - exp(-o / 200.0)) * light, 1.0);
})"));
        glLinkProgram(aprog_); glUseProgram(aprog_); glUniform1i(glGetUniformLocation(aprog_, "img"), 0); glUniform1i(glGetUniformLocation(aprog_, "sky"), 1); glGenTextures(1, &atex_); glGenTextures(1, &asky_); glGenVertexArrays(1, &avao_); glGenBuffers(1, &avbo_);
        std::vector<float> v; const int N = 48, M = 24; const float pi = 3.14159265f;
        auto put = [&](int i, int j) { const float a = 2 * pi * i / N, b = pi * j / M; v.insert(v.end(), {std::sin(b) * std::sin(a), std::cos(b), -std::sin(b) * std::cos(a)}); };
        for (int i = 0; i < N; ++i) for (int j = 0; j < M; ++j) { put(i, j); put(i + 1, j); put(i + 1, j + 1); put(i, j); put(i + 1, j + 1); put(i, j + 1); }
        an_ = (int)v.size() / 3; glBindVertexArray(avao_); glBindBuffer(GL_ARRAY_BUFFER, avbo_); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STATIC_DRAW); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, nullptr);
    }
    ap_ = s.p; if (s.deep || s.window > 0) ap_.bend = 1 / s.p.dist; if (width <= 0 || left < 0 || left + width > s.w) { left = 0; width = s.w; } aleft_ = (float)left; aw_ = (float)width; ah_ = (float)s.h; aroom_[0] = s.floor && !s.file.open ? -s.p.frontRow : 0; aroom_[1] = s.floor && (s.sky.empty() || s.file.indoors) ? s.wallT * s.p.dist * 1.02f : 0; aroom_[2] = !s.sky.empty() && !s.file.indoors;
    auto put = [&](unsigned tex, const std::vector<std::uint8_t> &pic) {
    const std::size_t rows = pic.size() / s.w; std::vector<std::uint8_t> rgb(rows * width * 3); for (std::size_t y = 0, i = 0; y < rows; ++y) for (int x = 0; x < width; ++x, ++i) for (int k = 0; k < 3; ++k) rgb[i * 3 + k] = pal[pic[y * s.w + left + x] * 3 + k];
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex); texParams();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, s.h, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data()); glGenerateMipmap(GL_TEXTURE_2D);
    };
    if (s.file.local.empty()) { put(atex_, pic); for (auto &m : s.fixed) if (m.kind == Mesh::Sky && !s.deep) put(asky_, m.tex); }
    else { put(atex_, surroundings(s, pic)); for (auto &m : s.fixed) if (m.kind == Mesh::Sky) put(asky_, surroundings(s, m.tex)); }
}
bool Renderer::setFrame(const RoomScene &s, const float cam[3], bool surroundings, float left, float right) {
    frame_ = 0; const Perspective &p = s.p; const float W = s.window, z = -W * p.dist; if (W <= 0 || cam[2] - p.dist < z + .04f * p.dist) return false;
    // A box around the player with a hole in its front wall. From the home eye.
    const float B = 28 * p.dist, x0 = W * (std::max(1.f, left) - p.eyeX), x1 = W * ((right > left ? std::min(right, s.w - 1.f) : s.w - 1.f) - p.eyeX), y0 = W * (p.horizon - 1), y1 = W * (p.horizon - s.h + 1); ring_.clear();
    auto quad = [&](std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> c, std::array<float, 3> d) { for (auto &q : {a, b, c, a, c, d}) ring_.insert(ring_.end(), q.begin(), q.end()); };
    quad({-B, B, z}, {B, B, z}, {B, y0, z}, {-B, y0, z}); quad({-B, y1, z}, {B, y1, z}, {B, -B, z}, {-B, -B, z}); quad({-B, y0, z}, {x0, y0, z}, {x0, y1, z}, {-B, y1, z}); quad({x1, y0, z}, {B, y0, z}, {B, y1, z}, {x1, y1, z});
    quad({-B, B, z}, {-B, B, B}, {-B, -B, B}, {-B, -B, z}); quad({B, B, z}, {B, B, B}, {B, -B, B}, {B, -B, z}); quad({-B, B, z}, {B, B, z}, {B, B, B}, {-B, B, B}); quad({-B, -B, z}, {B, -B, z}, {B, -B, B}, {-B, -B, B}); quad({-B, B, B}, {B, B, B}, {B, -B, B}, {-B, -B, B});
    { const float e = 6 * W; hole_ = {x0 - e, y0 + e, z, x1 + e, y0 + e, z, x1 + e, y1 - e, z, x0 - e, y0 + e, z, x1 + e, y1 - e, z, x0 - e, y1 - e, z}; }
    feye_[0] = p.eyeX; feye_[1] = -p.horizon; feye_[2] = p.dist; for (int i = 0; i < 3; ++i) fcam_[i] = cam[i]; frame_ = surroundings && aprog_ ? 1 : 2; return true;
}
void Renderer::ringBuffer(const std::vector<float> &v) {
    if (!rvao_) { glGenVertexArrays(1, &rvao_); glGenBuffers(1, &rvbo_); glBindVertexArray(rvao_); glBindBuffer(GL_ARRAY_BUFFER, rvbo_); glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, nullptr); }
    glBindVertexArray(rvao_); glBindBuffer(GL_ARRAY_BUFFER, rvbo_); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STREAM_DRAW);
}
void Renderer::drawFrame(const Mat4 &vp) {
    if (frame_ == 2) { std::vector<float> v(ring_); for (std::size_t i = 0; i < v.size(); ++i) v[i] += feye_[i % 3]; drawSolid(vp, v, 0, 0, 0, .001f); return; }
    ringBuffer(ring_); around(vp, fcam_, rvao_, (int)ring_.size() / 3, 1);
}
void Renderer::drawAround(const Mat4 &vp, const float cam[3]) {
    if (light <= 0) return;                // black already
    if (frame_ != 1) { around(vp, cam, avao_, an_, 21.f * ap_.dist); return; }      // the frame brings the rest: every dot of the screen only once
    ringBuffer(hole_); around(vp, cam, rvao_, (int)hole_.size() / 3, 1);
}
void Renderer::around(const Mat4 &vp, const float cam[3], unsigned vao, int n, float size) {
    if (!aprog_ || ap_.bend <= 0) return;
    glDisable(GL_DEPTH_TEST); glUseProgram(aprog_); auto u = [&](const char *n) { return glGetUniformLocation(aprog_, n); };
    glUniform1f(u("light"), light); glUniformMatrix4fv(u("vp"), 1, GL_FALSE, vp.data()); glUniform4f(u("eye"), ap_.eyeX, -ap_.horizon, ap_.dist, size); glUniform3f(u("cam"), cam[0], cam[1], cam[2]); glUniform3f(u("room"), aroom_[0], aroom_[1], aroom_[2]); glUniform2f(u("size"), aw_, ah_); glUniform4f(u("per"), ap_.eyeX - aleft_, ap_.horizon, ap_.dist, ap_.bend);
    if (aroom_[2] > 0) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, asky_); } glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, atex_); glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES, 0, n);
}
void Renderer::setScreen(const ScreenFrame &f) {
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, stex_); texParams();
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, f.w, f.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f.rgba.data()); gfresh_ = true;
    if (f.overlay) { glGenerateMipmap(GL_TEXTURE_2D); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); }      // menus with small letters: evened out, or they fall apart in the headset
    coarse_ = f.w <= 640 && !f.overlay;
}
void Renderer::setPlate(const ScreenFrame &f, Plate layer) {
    auto &texture = layer == Plate::Menu ? plate_ : keyboard_;
    if (!texture) glGenTextures(1, &texture); glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, f.w, f.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f.rgba.data()); glGenerateMipmap(GL_TEXTURE_2D);      // small and near, seen from any side: smoothed
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR); for (int p : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, p, GL_CLAMP_TO_EDGE);
}
void Renderer::drawPlate(const Mat4 &vp, const float c[4][3], Plate layer) {
    auto &texture = layer == Plate::Menu ? plate_ : keyboard_;
    std::swap(texture, stex_); const bool f = film; film = false; drawQuad(vp, c, 0, 1); film = f; std::swap(texture, stex_);
}
void Renderer::drawScreen(float y0, float y1) {
    glDisable(GL_DEPTH_TEST); glUseProgram(sprog_); glUniform2f(uRows_, y0, y1); glUniform1i(glGetUniformLocation(sprog_, "fine"), smooth && film && coarse_);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, stex_); glBindVertexArray(svao_); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
void Renderer::drawQuad(const Mat4 &vp, const float c[4][3], float y0, float y1, float x0, float x1, float gain) {
    const float v[20] = {c[0][0], c[0][1], c[0][2], x0, y0, c[1][0], c[1][1], c[1][2], x1, y0, c[2][0], c[2][1], c[2][2], x0, y1, c[3][0], c[3][1], c[3][2], x1, y1};
    glDisable(GL_DEPTH_TEST); glUseProgram(qprog_); glUniformMatrix4fv(glGetUniformLocation(qprog_, "vp"), 1, GL_FALSE, vp.data()); glUniform4f(glGetUniformLocation(qprog_, "color"), 0, 0, 0, 0); glUniform1f(glGetUniformLocation(qprog_, "gain"), gain); glUniform1i(glGetUniformLocation(qprog_, "fine"), smooth && film && coarse_);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, stex_); glBindVertexArray(qvao_); glBindBuffer(GL_ARRAY_BUFFER, qvbo_); glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
void Renderer::drawGlow(const Mat4 &vp, const float c[4][3]) {
    if (light <= 0) return;
    if (!gprog_) {
        gprog_ = glCreateProgram();
        glAttachShader(gprog_, shader(GL_VERTEX_SHADER, R"(layout(location=0) in vec3 p; layout(location=1) in vec2 t; uniform mat4 vp; out vec2 uv; void main() { uv = t; gl_Position = vp * vec4(p, 1.0); })"));
        glAttachShader(gprog_, shader(GL_FRAGMENT_SHADER, R"(in vec2 uv; uniform sampler2D img; uniform float light; out vec4 c;
void main() {
  vec2 o = max(abs(uv - 0.5) - 0.5, 0.0) * vec2(1.33, 1.0); float d = length(o), r = 0.05 + 0.22 * d; vec2 q = clamp(uv, 0.04, 0.96); vec3 k = vec3(0.0);
  for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) k += textureLod(img, clamp(q + vec2(x, y) * r * 0.5, 0.02, 0.98), 4.5).rgb;
  c = vec4(k / 25.0 * light * 0.75 * exp(-d * 2.6) * smoothstep(0.9, 0.5, d), 1.0);
})"));
        glLinkProgram(gprog_); glGenSamplers(1, &gsam_); glSamplerParameteri(gsam_, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glSamplerParameteri(gsam_, GL_TEXTURE_MAG_FILTER, GL_LINEAR); for (int w : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glSamplerParameteri(gsam_, w, GL_CLAMP_TO_EDGE);
    }
    float v[20]; for (int i = 0; i < 4; ++i) { const float a = i & 1 ? 1.95f : -.95f, b = i & 2 ? 1.95f : -.95f; for (int k = 0; k < 3; ++k) v[i * 5 + k] = c[0][k] + (c[1][k] - c[0][k]) * a + (c[2][k] - c[0][k]) * b; v[i * 5 + 3] = a; v[i * 5 + 4] = b; }
    glDisable(GL_DEPTH_TEST); glUseProgram(gprog_); glUniform1f(glGetUniformLocation(gprog_, "light"), light); glUniformMatrix4fv(glGetUniformLocation(gprog_, "vp"), 1, GL_FALSE, vp.data());
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, stex_); if (gfresh_) { glGenerateMipmap(GL_TEXTURE_2D); gfresh_ = false; } glBindSampler(0, gsam_);
    glBindVertexArray(qvao_); glBindBuffer(GL_ARRAY_BUFFER, qvbo_); glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); glBindSampler(0, 0);
}
void Renderer::drawSolid(const Mat4 &vp, const std::vector<float> &xyz, float r, float g, float b, float a, bool solid) {
    std::vector<float> v; for (std::size_t i = 0; i + 2 < xyz.size(); i += 3) v.insert(v.end(), {xyz[i], xyz[i + 1], xyz[i + 2], 0, 0});
    if (solid) { glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); } else glDisable(GL_DEPTH_TEST);
    glUseProgram(qprog_); glUniformMatrix4fv(glGetUniformLocation(qprog_, "vp"), 1, GL_FALSE, vp.data()); glUniform4f(glGetUniformLocation(qprog_, "color"), r, g, b, a);
    glBindVertexArray(qvao_); glBindBuffer(GL_ARRAY_BUFFER, qvbo_); glBufferData(GL_ARRAY_BUFFER, v.size() * 4, v.data(), GL_STREAM_DRAW); glDrawArrays(GL_TRIANGLES, 0, (int)v.size() / 5);
}
}
