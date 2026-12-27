#include "menu.h"
#include "ui.h"
#include "script.h"
#include "video.h"
#include "gl.h"
#include <map>

extern int canvas_w, canvas_h;
extern GLuint canvas, canvas_color;
GLuint picture_of(u32 texture, int &w, int &h); // render.cpp
GLuint living_picture_of(u32 texture);

static GLuint program, vao, vbo, u_mode, blur_fbo, blur_tex[2];
struct Corner {
    float x, y, u, v;
    u32 c;
};
static GLuint shader(GLenum kind, const char *src) {
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &src, nullptr), glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) fatal("menu shader");
    return s;
}
static void start() {
    program = glCreateProgram();
    glAttachShader(program, shader(GL_VERTEX_SHADER, GLSL R"(layout(location=0) in vec4 a; layout(location=1) in vec4 c; out vec2 uv; out vec4 color;
void main() { gl_Position = vec4(a.xy, 0, 1); uv = a.zw; color = c.abgr; })"));
    glAttachShader(program, shader(GL_FRAGMENT_SHADER, GLSL R"(uniform sampler2D t; uniform int mode; uniform vec2 dir; in vec2 uv; in vec4 color; out vec4 o;
void main() {
    if (mode == 1) { // blur along dir
        const float w[5] = float[](.227, .195, .122, .054, .016);
        o = texture(t, uv) * w[0];
        for (int i = 1; i < 5; i++) o += (texture(t, uv + dir * float(i)) + texture(t, uv - dir * float(i))) * w[i];
        return;
    }
    o = texture(t, uv) * color;
    if (mode == 2) o = vec4(pow(o.rgb, vec3(dir.x)), 1);
})"));
    glLinkProgram(program), glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "t"), 0);
    u_mode = glGetUniformLocation(program, "mode");
    glGenVertexArrays(1, &vao), glBindVertexArray(vao), glGenBuffers(1, &vbo), glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0), glVertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(Corner), nullptr);
    glEnableVertexAttribArray(1), glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, 1, sizeof(Corner), (void *)16);
}
static struct {
    GLuint fbo;
    int x, y, w, h;
} onto;
void ui_onto(unsigned fbo, int x, int y, int w, int h) { onto = {fbo, x, y, w, h}; }
float ui_fineness() { return onto.h / 480.f; }
void ui_begin() {
    if (!program) start();
    glBindFramebuffer(GL_FRAMEBUFFER, onto.fbo), glViewport(onto.x, onto.y, onto.w, onto.h);
    glUseProgram(program), glBindVertexArray(vao), glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glDisable(GL_DEPTH_TEST), glDepthMask(GL_FALSE), glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
    glActiveTexture(GL_TEXTURE0), glUniform1i(u_mode, 0);
}
void ui_add(bool on) { on ? glBlendFunc(GL_SRC_ALPHA, GL_ONE) : glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE); }
void ui_end() { glEnable(GL_DEPTH_TEST), glDepthMask(GL_TRUE); }
static void quad(GLuint tex, float x, float y, float w, float h, float u0, float v0, float u1, float v1, Color a, Color b) {
    auto X = [](float v) { return v * 2 / width - 1; };
    auto Y = [](float v) { return 1 - v * 2 / 480; };
    Corner q[4] = {{X(x), Y(y), u0, v0, a}, {X(x + w), Y(y), u1, v0, a}, {X(x), Y(y + h), u0, v1, b}, {X(x + w), Y(y + h), u1, v1, b}};
    glBindTexture(GL_TEXTURE_2D, tex);
    glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
Picture make_picture(const void *rgba, int w, int h, bool sharp) {
    Picture p = {0, w, h};
    glGenTextures(1, &p.id), glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, p.id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (!sharp) glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, sharp ? GL_LINEAR : GL_LINEAR_MIPMAP_LINEAR), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return p;
}
void drop_picture(Picture &p) {
    if (p.id) glDeleteTextures(1, &p.id);
    p = {};
}
static u32 load_texture(const char *name, bool fire = false) { // the engine wants to know which kind
    u32 cls = guest_call(fire ? export_addr("Fire", "?StaticClass@UFireTexture@@SAPAVUClass@@XZ") : export_addr("Engine", "?StaticClass@UTexture@@SAPAVUClass@@XZ"), {});
    static u32 load = export_addr("Core", "?StaticLoadObject@UObject@@SAPAV1@PAVUClass@@PAV1@PBG2KPAVUPackageMap@@@Z");
    u32 n = gwide(name), o = guest_call(load, {cls, 0, n, 0, 2, 0});
    gfree(n);
    return o;
}
void ui_fire(const char *name, float x, float y, float w, float h) {
    static std::map<std::string, u32> known;
    auto [i, fresh] = known.try_emplace(name);
    if (fresh && (i->second = load_texture(name, true))) guest_call(export_addr("Core", "?AddToRoot@UObject@@QAEXXZ"), {}, i->second); // or it is thrown away with the level
    if (fresh && !i->second) logf_("no picture %s\n", name);
    if (!i->second) return;
    GLuint id = living_picture_of(i->second);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR); // light, as the game adds it
    quad(id, x, y, w, h, 0, 0, 1, 1, 0xffffffff, 0xffffffff);
    ui_add(false);
}
const Picture &picture(const char *name) {
    static std::map<std::string, Picture> known;
    auto [i, fresh] = known.try_emplace(name);
    if (fresh) {
        u32 o = load_texture(name);
        if (o) i->second.id = picture_of(o, i->second.w, i->second.h);
        if (!i->second.id) logf_("no picture %s\n", name);
    }
    return i->second;
}
void ui_picture(const Picture &p, float x, float y, float w, float h, Color c, float u0, float v0, float u1, float v1) {
    if (p.id) quad(p.id, x, y, w, h, u0, v0, u1, v1, c, c);
}
void ui_rect(float x, float y, float w, float h, Color a, Color b) {
    static Picture white = [] { u32 one = ~0u; return make_picture(&one, 1, 1, true); }();
    quad(white.id, x, y, w, h, 0, 0, 1, 1, a, b);
}
struct Line {
    Picture p;
    float advance, ascent, by;
    u32 used;
};
static std::map<std::pair<std::string, int>, Line> lines;
static const Line &line(const std::string &s, float size, int style) {
    static u32 now;
    float by = ui_fineness();
    int px = (int)(size * by + .5f);
    auto [i, fresh] = lines.try_emplace({s, px * 8 + style});
    if (fresh) {
        if (lines.size() > 600)
            for (auto j = lines.begin(); j != lines.end();) j->second.used + 300 < now && j != i ? (drop_picture(j->second.p), j = lines.erase(j)) : ++j;
        std::vector<u32> b;
        int w, h;
        Line &l = i->second;
        draw_letters(s, style, (float)px, b, w, h, l.advance, l.ascent);
        l.p = make_picture(b.data(), w, h, true), l.by = by;
    }
    i->second.used = now++;
    return i->second;
}
float text_width(const std::string &s, float size, int style) {
    if (s.empty()) return 0;
    const Line &l = line(s, size, style);
    return l.advance / l.by;
}
float ui_text(const std::string &s, float size, float x, float y, int align, Color top, Color bottom, int style) {
    if (s.empty()) return 0;
    const Line &l = line(s, size, style);
    float w = l.advance / l.by, pad = (l.p.w - l.advance) / 2 / l.by, h = l.p.h / l.by;
    x -= align == CENTER ? w / 2 : align == RIGHT ? w : 0;
    if (!bottom) bottom = top;
    Color shade = 0x000000ff & top;
    float d = SDL_max(size * .045f, .5f);
    x = roundf(x * l.by) / l.by, y = roundf(y * l.by) / l.by;
    quad(l.p.id, x - pad + d, y - l.ascent / l.by + d, l.p.w / l.by, h, 0, 0, 1, 1, shade, shade);
    quad(l.p.id, x - pad, y - l.ascent / l.by, l.p.w / l.by, h, 0, 0, 1, 1, top, bottom);
    return w;
}
std::vector<std::string> wrap(const std::string &s, float size, float w, int style) {
    std::vector<std::string> o;
    std::string l;
    for (size_t i = 0; i <= s.size();) {
        size_t e = s.find(' ', i);
        if (e == s.npos) e = s.size();
        std::string word = s.substr(i, e - i), t = l.empty() ? word : l + " " + word;
        if (!l.empty() && text_width(t, size, style) > w) o.push_back(l), l = word;
        else l = t;
        i = e + 1;
    }
    if (!l.empty()) o.push_back(l);
    return o;
}
void ui_frame(float x, float y, float w, float h, float alpha, bool blue) {
    // HP2confirmload: a wooden frame of 244 x 124 with the night sky inside
    const Picture &p = picture("HP2_Menu.Icons.HP2confirmload");
    Color c = 0xffffff00 | (u32)(alpha * 255);
    const float X[] = {0, 16, 231, 247}, Y[] = {0, 16, 111, 127};
    float b = 13, dx[] = {x, x + b, x + w - b, x + w}, dy[] = {y, y + b, y + h - b, y + h};
    if (!blue) { // clouds of the right size
        const Picture &sky = picture("HP2_Menu.Icons.HP2TopMiddle");
        float iw = w - 2 * b, ih = h - 2 * b, k = SDL_max(iw, ih);
        ui_picture(sky, x + b, y + b, iw, ih, c, .5f - iw / k / 2, .5f - ih / k / 2, .5f + iw / k / 2, .5f + ih / k / 2);
    } else
        ui_rect(x + 4, y + 4, w - 8, h - 8, 0x2a3160ff & c, 0x1c2148ff & c);
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (i != 1 || j != 1)
                ui_picture(p, dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j], c, X[i] / p.w, Y[j] / p.h, X[i + 1] / p.w, Y[j + 1] / p.h);
}
void ui_show(unsigned to, int x, int y, int w, int h, int all_w, int all_h, float bright) {
    ui_begin();
    glBindFramebuffer(GL_FRAMEBUFFER, to), glViewport(0, 0, all_w, all_h);
    glClearColor(0, 0, 0, 1), glClear(GL_COLOR_BUFFER_BIT);
    glViewport(x, y, w, h), glDisable(GL_BLEND);
    if (fabsf(bright - .5f) > .02f) glUniform1i(u_mode, 2), glUniform2f(glGetUniformLocation(program, "dir"), powf(2, (.5f - bright) * 1.6f), 0);
    quad(canvas_color, 0, 0, width, 480, 0, 1, 1, 0, ~0u, ~0u);
    ui_end();
}
void ui_clip(float x, float y, float w, float h) {
    if (w <= 0) return glDisable(GL_SCISSOR_TEST);
    float k = onto.h / 480.f;
    glEnable(GL_SCISSOR_TEST), glScissor(onto.x + (int)(x * k), onto.y + (int)((480 - y - h) * k), (int)(w * k), (int)(h * k));
}
static GLuint small_fbo, small_world;
static void keep_world() { // before anything is drawn over it
    int w = SDL_max(1, SDL_min(canvas_w, 960)), h = SDL_max(1, w * canvas_h / canvas_w);
    static int sw, sh;
    if (!small_fbo) glGenFramebuffers(1, &small_fbo), glGenTextures(1, &small_world);
    if (sw != w || sh != h) {
        glBindTexture(GL_TEXTURE_2D, small_world), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, sw = w, sh = h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        for (GLenum e : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, e, e == GL_TEXTURE_MIN_FILTER ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, small_fbo), glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, small_world, 0);
    }
    glDisable(GL_BLEND), glViewport(0, 0, w, h), glBindFramebuffer(GL_FRAMEBUFFER, small_fbo);
    float bright = settings.bright;
    glUniform1i(u_mode, 2), glUniform2f(glGetUniformLocation(program, "dir"), powf(2, (.5f - bright) * 1.6f), 0);
    quad(canvas_color, 0, 0, width, 480, 0, 1, 1, 0, ~0u, ~0u);
    glBindTexture(GL_TEXTURE_2D, small_world), glGenerateMipmap(GL_TEXTURE_2D);
    ui_begin();
}
void ui_world(float x, float y, float w, float h, float u0, float v0, float u1, float v1) { quad(small_world, x, y, w, h, u0, 1 - v0, u1, 1 - v1, ~0u, ~0u); }
void ui_blur(float k) {
    keep_world();
    if (k <= 0) return;
    int w = canvas_w / 4, h = canvas_h / 4;
    static int bw, bh;
    if (!blur_fbo) glGenFramebuffers(1, &blur_fbo), glGenTextures(2, blur_tex);
    if (bw != w || bh != h)
        for (GLuint t : blur_tex) {
            glBindTexture(GL_TEXTURE_2D, t), glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bw = w, bh = h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            for (GLenum e : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) glTexParameteri(GL_TEXTURE_2D, e, GL_LINEAR);
            for (GLenum e : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) glTexParameteri(GL_TEXTURE_2D, e, GL_CLAMP_TO_EDGE);
        }
    GLuint d = glGetUniformLocation(program, "dir");
    glDisable(GL_BLEND), glViewport(0, 0, w, h), glBindFramebuffer(GL_FRAMEBUFFER, blur_fbo), glUniform1i(u_mode, 1);
    for (int i = 0; i < 4; i++) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, blur_tex[i & 1], 0);
        i & 1 ? glUniform2f(d, 0, 1.4f / h) : glUniform2f(d, 1.4f / w, 0);
        quad(i ? blur_tex[!(i & 1)] : canvas_color, 0, 0, width, 480, 0, 1, 1, 0, ~0u, ~0u);
    }
    ui_begin();
    Color c = 0xb0b0c000 | (u32)(k * 255);
    quad(blur_tex[1], 0, 0, width, 480, 0, 1, 1, 0, c, c);
}
