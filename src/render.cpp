// The engine's graphics driver. It takes the place of the functions of D3DDrv.dll, whose object and settings stay.
// What it is given: walls with their light (DrawComplexSurface), bodies (DrawTriangles) and flat pictures (DrawTile),
// all already placed on the screen, with the distance of every point.
#include "script.h"
#include "ui.h"
#include "menu.h"
#include "video.h"
#include "gl.h"
#include "touch.h"
#include "native.h"
#include <unordered_map>
#include <unordered_set>

enum { // how a surface is drawn: Unreal's PolyFlags
    PF_Invisible = 1, PF_Masked = 2, PF_Translucent = 4, PF_Modulated = 0x40, PF_TwoSided = 0x100, PF_NoSmooth = 0x800,
    PF_Shade = 0x800000, PF_Highlighted = 0x10000000, PF_Fog = 0x40000000, PF_Occlude = 0x80000000u, PF_Melts = 0x02000000 /* ours */
};
extern int shift_x;
bool in_corner; // a picture of the heads-up display
float inset_left, inset_right, nudge_y; // what a notch or round corners take, in our units
extern bool grow;
bool tiles_off();
void menu_tick();
void malfoid_tick();
static void line_models();
void wide_frame();
struct Plane {
    float x, y, z, w;
};
struct Vector {
    float x, y, z;
};
struct Vertex {
    float x, y, z, w; // on the screen from -1 to 1, times the distance w
    u32 color, fog;
    float uv[4][2]; // picture, light, macro picture, fog
};
struct State {
    u32 flags = 0, tex[4] = {};
    bool operator==(const State &) const = default;
};

static u32 device; // the engine's objects
u32 viewport;
int width = 640, height = 480;
static int scale = getenv("COS_SCALE") ? atoi(getenv("COS_SCALE")) : 2;
static SDL_GLContext context;
static GLuint vao, vbo, world, world_color, world_depth, white; // world: the picture with four samples a point, for smooth edges
GLuint canvas, canvas_color;
int canvas_w, canvas_h;
static std::vector<Vertex> batch;
static State now;
static Plane flash_scale, flash_fog;
static std::string shot;

static bool by_hand, straight;
static GLuint compile(GLenum kind, const char *src) {
    GLuint s = glCreateShader(kind);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char b[2000];
        glGetShaderInfoLog(s, sizeof b, nullptr, b);
        fatal("shader: %s", b);
    }
    return s;
}
// One small program for each kind of surface, made when it is first needed: nobody pays for what a surface does not have.
enum { LIGHT = 1, MACRO = 2, FOG = 4, MASKED = 8, MELTS = 16, COVERS = 32, KINDS = 6 };
static int bound = -1;
static float melt;
static void use_shader(int kind) {
    static struct {
        GLuint id;
        GLint melt;
    } made[1 << KINDS];
    if (kind == bound) return;
    auto &m = made[bound = kind];
    if (!m.id) {
        static GLuint v = compile(GL_VERTEX_SHADER, GLSL R"(layout(location=0) in vec4 p; layout(location=1) in vec4 c; layout(location=2) in vec4 f;
layout(location=3) in vec4 a; layout(location=4) in vec4 b;
out vec4 color, fog, ta, tb;
void main() { gl_Position = p; color = c; fog = f; ta = a; tb = b; })");
        std::string f = GLSL;
        static const char *names[] = {"LIGHT", "MACRO", "FOG", "MASKED", "MELTS", "COVERS"};
        for (int i = 0; i < KINDS; i++)
            if (kind >> i & 1) f += std::string("#define ") + names[i] + "\n";
        f += R"(uniform sampler2D t0, t1, t2, t3; uniform float melt;
in vec4 color, fog, ta, tb; out vec4 o;
void main() {
    vec4 t = texture(t0, ta.xy);
#ifdef MASKED // what is not there is black in the picture: without the division it would run into the edges
#ifdef COVERS // as many of the point's samples as the edge covers
    float edge = clamp((t.a - 0.5) / max(fwidth(t.a), 0.001) + 0.5, 0.0, 1.0);
    if (edge <= 0.0) discard;
#else
    if (t.a < 0.5) discard;
#endif
    t.rgb /= max(t.a, 0.25);
#endif
    o = t * color;
#ifdef MACRO
    o.rgb *= texture(t2, tb.xy).rgb * 2.0;
#endif
#ifdef LIGHT
    o.rgb *= texture(t1, ta.zw).rgb * 2.0;
#endif
#ifdef FOG
    vec4 g = texture(t3, tb.zw);
    o.rgb = o.rgb * (1.0 - g.a) + g.rgb;
#endif
    o.rgb += fog.rgb;
#ifdef COVERS
    o.a = edge;
#endif
#ifdef MELTS // what comes too near the eye fades instead of being cut open
    o *= smoothstep(melt * 0.25, melt, 1.0 / gl_FragCoord.w);
#endif
})";
        m.id = glCreateProgram();
        glAttachShader(m.id, v), glAttachShader(m.id, compile(GL_FRAGMENT_SHADER, f.c_str())), glLinkProgram(m.id);
        glUseProgram(m.id);
        for (int i = 0; i < 4; i++) {
            char n[] = {'t', (char)('0' + i), 0};
            glUniform1i(glGetUniformLocation(m.id, n), i);
        }
        m.melt = glGetUniformLocation(m.id, "melt");
    }
    glUseProgram(m.id);
    if (kind & MELTS) glUniform1f(m.melt, melt);
}
static void start_gl() {
    if (context) return;
    make_window(width, height);
    context = SDL_GL_CreateContext(window);
    if (!context) fatal("no OpenGL: %s", SDL_GetError());
    keep_beat(true);
    logf_("drawing with %s\n", glGetString(GL_RENDERER));
    by_hand = strstr((const char *)glGetString(GL_RENDERER), "Software"); // simulators have no graphics chip
    glGenVertexArrays(1, &vao), glBindVertexArray(vao);
    glGenBuffers(1, &vbo), glBindBuffer(GL_ARRAY_BUFFER, vbo);
    auto at = [](int i, int n, GLenum t, size_t o) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, n, t, t == GL_UNSIGNED_BYTE, sizeof(Vertex), (void *)o);
    };
    at(0, 4, GL_FLOAT, 0), at(1, 4, GL_UNSIGNED_BYTE, offsetof(Vertex, color)), at(2, 4, GL_UNSIGNED_BYTE, offsetof(Vertex, fog));
    at(3, 4, GL_FLOAT, offsetof(Vertex, uv)), at(4, 4, GL_FLOAT, offsetof(Vertex, uv) + 16);
    glGenTextures(1, &white), glBindTexture(GL_TEXTURE_2D, white);
    u32 w = ~0u;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &w);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
}
static void size_canvas() {
    static const char *asked = getenv("COS_SCALE");
    if (old_look)
        scale = 1;
    else if (asked)
        scale = atoi(asked);
    else if (by_hand)
        scale = 1;
    else if (!hidden) { // as sharp as the window
        int w, h;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        scale = SDL_clamp(PAD ? (h + height / 2) / height : (h + height - 1) / height, 2, 6);
    }
    int w = width * scale, h = height * scale;
    if (canvas && w == canvas_w && h == canvas_h) return;
    canvas_w = w, canvas_h = h;
    if (!canvas) glGenFramebuffers(1, &canvas), glGenTextures(1, &canvas_color), glGenFramebuffers(1, &world), glGenRenderbuffers(1, &world_color), glGenRenderbuffers(1, &world_depth);
    glBindTexture(GL_TEXTURE_2D, canvas_color);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    GLint window_buffer; // on an iPad the one that is bound is the one that is shown
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &window_buffer);
    int samples = old_look || by_hand ? 0 : 4;
    if (samples) glBindRenderbuffer(GL_RENDERBUFFER, world_color), glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, world_depth), glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT32F, w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, window_buffer);
    glBindFramebuffer(GL_FRAMEBUFFER, canvas);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, canvas_color, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, world);
    if (samples) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, world_color);
    else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, canvas_color, 0); // right onto the canvas
    straight = !samples;
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, world_depth);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fatal("no canvas of %dx%d", w, h);
}

static u32 draws, corners; // for COS_FPS
static std::vector<std::pair<State, std::vector<Vertex>>> walls; // solid ones, by what they are made of: their order does not matter
static void draw(const State &s, size_t first, size_t n) {
    u32 f = s.flags;
    if (f & PF_Invisible)
        glEnable(GL_BLEND), glBlendFunc(GL_ZERO, GL_ONE);
    else if ((f & (PF_Shade | PF_Modulated)) == (PF_Shade | PF_Modulated))
        glEnable(GL_BLEND), glBlendFunc(GL_ONE_MINUS_SRC_ALPHA, GL_SRC_ALPHA);
    else if (f & PF_Highlighted)
        glEnable(GL_BLEND), glBlendFunc(f & PF_Translucent ? GL_SRC_ALPHA : GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    else if (f & PF_Translucent)
        glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_COLOR);
    else if (f & PF_Modulated)
        glEnable(GL_BLEND), glBlendFunc(GL_DST_COLOR, GL_SRC_COLOR);
    else
        glDisable(GL_BLEND);
    glDepthMask((f & PF_Occlude) != 0);
    bool covers = f & PF_Masked && f & PF_Occlude && !straight && !(f & PF_Melts);
    covers ? glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE) : glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    if (f & PF_Melts && f & PF_Occlude) glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA), glDepthMask(GL_FALSE);
    use_shader((s.tex[1] ? LIGHT : 0) | (s.tex[2] ? MACRO : 0) | (s.tex[3] ? FOG : 0) | (f & PF_Masked ? MASKED : 0) | (f & PF_Melts ? MELTS : 0) | (covers ? COVERS : 0));
    for (int i = 0; i < 4; i++)
        if (s.tex[i]) glActiveTexture(GL_TEXTURE0 + i), glBindTexture(GL_TEXTURE_2D, s.tex[i]);
    glDrawArrays(GL_TRIANGLES, (GLint)first, (GLsizei)n);
    draws++, corners += n;
}
// Lights that changed go to the graphics chip together, through a buffer: written straight into their sheet, each would wait until the chip
// has finished with all it was given before.
static GLuint sheet;
struct Patch { int x, y, w, h; size_t at; };
static std::vector<Patch> patches;
static std::vector<u32> patched;
static void send_lights() {
    if (patches.empty()) return;
    static GLuint buffer;
    if (!buffer) glGenBuffers(1, &buffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, buffer);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, patched.size() * 4, patched.data(), GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, sheet);
    for (auto &p : patches) glTexSubImage2D(GL_TEXTURE_2D, 0, p.x, p.y, p.w, p.h, GL_RGBA, GL_UNSIGNED_BYTE, (const void *)(p.at * 4));
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    patches.clear(), patched.clear();
}
static void flush() {
    if (!walls.empty() || !batch.empty()) send_lights();
    if (!walls.empty()) {
        static std::vector<Vertex> all;
        all.clear();
        for (auto &[s, v] : walls) all.insert(all.end(), v.begin(), v.end());
        glBufferData(GL_ARRAY_BUFFER, all.size() * sizeof(Vertex), all.data(), GL_STREAM_DRAW);
        size_t at = 0;
        for (auto &[s, v] : walls) draw(s, at, v.size()), at += v.size();
        walls.clear();
    }
    if (batch.empty()) return;
    glBufferData(GL_ARRAY_BUFFER, batch.size() * sizeof(Vertex), batch.data(), GL_STREAM_DRAW);
    draw(now, 0, batch.size());
    batch.clear();
}
static std::vector<std::pair<State, std::vector<Vertex>>> near_things; // solid, but so near that they fade: after all the rest
static std::vector<Vertex> &near_thing(State s) {
    void tidy(State &);
    tidy(s);
    for (auto &[t, v] : near_things)
        if (t == s) return v;
    return near_things.push_back({s, {}}), near_things.back().second;
}
static void draw_near() { // first only where they are, so that nothing shines through itself, then what they look like
    flush();
    if (near_things.empty()) return;
    send_lights();
    for (int pass = 0; pass < 2; pass++)
        for (auto &[s, v] : near_things) {
            State t = s;
            if (!pass) t.flags &= ~PF_Melts;
            GLboolean on = pass ? GL_TRUE : GL_FALSE;
            glColorMask(on, on, on, on);
            glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vertex), v.data(), GL_STREAM_DRAW);
            draw(t, 0, v.size());
        }
    near_things.clear(), now = {};
}
void tidy(State &s) { // the flags as the original driver tidied them
    if ((s.flags & 0x40000044) != 0x40000000) s.flags &= ~PF_Fog;
    if (!(s.flags & (PF_Highlighted | PF_Modulated | PF_Translucent)))
        s.flags |= PF_Occlude;
    else if (s.flags & PF_Translucent)
        s.flags &= ~PF_Masked;
    s.flags &= PF_Invisible | PF_Masked | PF_Translucent | PF_Modulated | PF_NoSmooth | PF_Shade | PF_Highlighted | PF_Fog | PF_Occlude | PF_Melts;
    if (!s.tex[0]) s.tex[0] = white;
}
static void use(State s) {
    tidy(s);
    if (!walls.empty()) flush();
    if (s == now) return;
    flush();
    now = s;
}
static std::vector<Vertex> &use_wall(State s) { // where its corners go
    tidy(s);
    if (!(s.flags & PF_Occlude) || s.flags & PF_Invisible) return use(s), batch;
    if (!batch.empty()) flush();
    for (auto &[t, v] : walls)
        if (t == s) return v;
    return walls.push_back({s, {}}), walls.back().second;
}

// --- pictures ---
struct Texture {
    GLuint id = 0;
    u32 seen = 0;
};
static std::unordered_map<u64, Texture> textures;
enum { T_Texture, T_CacheID = 4, T_Pan = 0x14, T_MaxColor = 0x20, T_Format = 0x24, T_UScale = 0x28, T_VScale = 0x2c, T_USize = 0x30,
       T_VSize = 0x34, T_UClamp = 0x38, T_VClamp = 0x3c, T_NumMips = 0x40, T_Palette = 0x48, T_Bits = 0x4c, T_Mips = 0x50 };
// A page of one of the game's fonts is drawn again with real letters, four times as fine.
static std::unordered_set<GLuint> letter_pages;
static bool letters_for(u32 info) {
    u32 page = M32(info), font = M32(page + 0x18), per = M32(font + 0x28), pages = M32(font + 0x2c), n = M32(font + 0x30);
    u32 mip = M32(info + T_Mips), data = mip ? M32(mip) : 0, pal = M32(info + T_Palette);
    int w = mip ? M32(mip + 4) : 0, h = mip ? M32(mip + 8) : 0;
    if (!data || !pal || w * h > 1 << 20 || old_look) return false;
    std::string name = name_of(font);
    if (name == "SmallFont" || name == "MedFont") return false; // the developers' own, never seen in play
    for (u32 i = 0; i < n && i < 256; i++) {
        if (M32(pages + 16 * i) != page) continue;
        std::vector<Cell> cells(SDL_min(M32(pages + 16 * i + 8), 256u));
        memcpy(cells.data(), &M8(M32(pages + 16 * i + 4)), cells.size() * sizeof(Cell));
        std::vector<u32> px(w * h), fine;
        for (int k = 0; k < w * h; k++) {
            u8 v = M8(data + k);
            px[k] = v ? M32(pal + 4 * v) | 0xff000000 : 0;
        }
        if (!sharpen_page(px, w, h, i * per, cells, 4, HP == 2 && strcasestr(name.c_str(), "tahoma"), fine)) return false;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w * 4, h * 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, fine.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 3);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        return true;
    }
    return false;
}
// Small pictures made for 640 x 480, drawn again with FINER times the points along smooth curves; color times transparency.
enum { FINER = 4 };
static std::unordered_set<GLuint> soft_pages;
static void finer(std::vector<u32> &px, int w, int h) {
    std::vector<float> a(w * h * 4), b(w * FINER * h * 4);
    for (int i = 0; i < w * h; i++) {
        float t = (px[i] >> 24) / 255.f;
        for (int c = 0; c < 4; c++) a[i * 4 + c] = (px[i] >> 8 * c & 255) * (c < 3 ? t : 1);
    }
    auto along = [&](const std::vector<float> &from, std::vector<float> &to, int n, int step, int lines, int line, int out_step, int out_line) {
        for (int l = 0; l < lines; l++)
            for (int i = 0; i < n * FINER; i++) {
                int at = (i + FINER / 2) / FINER - 1, f = (i + FINER / 2) % FINER; // between the points at and at + 1
                float x = (f + .5f) / FINER, q[4];
                for (int j = 0; j < 4; j++) {
                    float d = fabsf(j - 1 - x);
                    q[j] = d < 1 ? (7 * d * d * d - 12 * d * d + 16 / 3.f) / 6 : d < 2 ? (-7 / 3.f * d * d * d + 12 * d * d - 20 * d + 32 / 3.f) / 6 : 0;
                }
                for (int c = 0; c < 4; c++) {
                    float v = 0;
                    for (int j = 0; j < 4; j++) v += q[j] * from[(l * line + SDL_clamp(at + j - 1, 0, n - 1) * step) * 4 + c];
                    to[(l * out_line + i * out_step) * 4 + c] = v;
                }
            }
    };
    along(a, b, w, 1, h, w, 1, w * FINER);
    std::vector<float> r(w * FINER * h * FINER * 4);
    along(b, r, h, w * FINER, w * FINER, 1, w * FINER, 1);
    px.resize(w * h * FINER * FINER);
    for (size_t i = 0; i < px.size(); i++) {
        px[i] = 0;
        for (int c = 0; c < 4; c++) px[i] |= (u32)SDL_clamp(r[i * 4 + c] + .5f, 0.f, 255.f) << 8 * c;
    }
}
static GLuint texture(u32 info, u32 flags) {
    if (!info) return 0;
    bool masked = flags & PF_Masked, smooth = !(flags & PF_NoSmooth);
    u32 format = M8(info + T_Format);
    u64 key = M64(info + T_CacheID) * 4 + masked * 2 + smooth;
    Texture &t = textures[key];
    bool fresh = !t.id, changed = M32(info + T_Bits) & 0x10 || (format == 1 && M32(info + T_MaxColor) && M32(M32(info + T_MaxColor)) == ~0u);
    if (!fresh && !changed) return t.id;
    if (fresh) glGenTextures(1, &t.id);
    flush();
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, t.id);
    static std::vector<u32> px;
    u32 mips = M32(info + T_NumMips), done = 0;
    if (format == 0 && M32(info) && is_a(M32(M32(info) + 0x18), "Font") && letters_for(info)) return letter_pages.insert(t.id), t.id;
    for (u32 m = 0; m < mips; m++) {
        u32 mip = M32(info + T_Mips + 4 * m);
        if (!mip || !M32(mip)) break;
        u32 data = M32(mip), w = M32(mip + 4), h = M32(mip + 8), n = w * h;
        if (!n || w > 4096 || h > 4096) break;
        px.resize(n);
        if (format == 0) {
            u32 pal[256], p = M32(info + T_Palette);
            if (!p) break;
            memcpy(pal, &M8(p), sizeof pal);
            bool alpha = pal[128] >> 24 != 0xff; // some of KnowWonder's pictures have real transparency
            for (u32 i = 0; i < 256 && !alpha; i++) pal[i] |= 0xff000000;
            if (masked) pal[0] = 0;
            const u8 *s = &M8(data);
            for (u32 i = 0; i < n; i++) px[i] = pal[s[i]];
            if (!smooth && !alpha && !old_look && w <= 256 && h <= 256) { // icons and the like
                finer(px, w, h);
                if (masked) soft_pages.insert(t.id);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w * FINER, h * FINER, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                glGenerateMipmap(GL_TEXTURE_2D);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 2);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                return t.id;
            }
        } else if (format == 1) { // light: blue, green, red with 7 bits each
            const u8 *s = &M8(data);
            for (u32 i = 0; i < n; i++, s += 4)
                px[i] = (u32)SDL_min(s[2] * 2, 255) | (u32)SDL_min(s[1] * 2, 255) << 8 | (u32)SDL_min(s[0] * 2, 255) << 16 |
                        (u32)SDL_min(s[3] * 2, 255) << 24;
        } else if (format == 3) { // blocks of 4 x 4 points between two colors; unpacked here, because an iPad cannot
            const u8 *s = &M8(data);
            for (u32 by = 0; by < h; by += 4)
                for (u32 bx = 0; bx < w; bx += 4, s += 8) {
                    u32 a = s[0] | s[1] << 8, b = s[2] | s[3] << 8, c[4];
                    auto part = [](u32 v, int k) { return k == 0 ? (v >> 11) * 255 / 31 : k == 1 ? (v >> 5 & 63) * 255 / 63 : (v & 31) * 255 / 31; };
                    for (int i = 0; i < 4; i++) {
                        c[i] = 0xff000000;
                        for (int k = 0; k < 3; k++) {
                            u32 x = part(a, k), y = part(b, k);
                            c[i] |= (i == 0 ? x : i == 1 ? y : a > b ? (i == 2 ? 2 * x + y : x + 2 * y) / 3 : (x + y) / 2) << 8 * k;
                        }
                    }
                    if (a <= b) c[3] = 0;
                    for (u32 i = 0; i < 16; i++)
                        if (by + i / 4 < h && bx + i % 4 < w) px[(by + i / 4) * w + bx + i % 4] = c[s[4 + i / 4] >> i % 4 * 2 & 3];
                }
        } else {
            static bool told[256];
            if (!told[format]) told[format] = true, logf_("unknown picture format %d\n", format); // it shows in bright pink, and tests look for this line
            for (u32 i = 0; i < n; i++) px[i] = 0xffff00ff;
        }
        if (static const char *to = getenv("COS_FONTS"); to && !m && M32(info) && is_a(M32(M32(info) + 0x18), "Font")) {
            SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, px.data(), w * 4);
            SDL_SaveBMP(s, (to + ("/" + name_of(M32(M32(info) + 0x18)) + "-" + name_of(M32(info)) + ".bmp")).c_str()), SDL_DestroySurface(s);
        }
        glTexImage2D(GL_TEXTURE_2D, m, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        done++;
    }
    if (!done) {
        u32 grey = 0xff808080;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &grey), done = 1;
    }
    if (u32 w = M32(info + T_USize), h = M32(info + T_VSize); done == 1 && format != 1 && !masked && smooth && !old_look && w >= 64 && h >= 64 && !(w & (w - 1)) && !(h & (h - 1))) { // water, painted anew all the time, has one size only: far away it shimmered
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 20), glGenerateMipmap(GL_TEXTURE_2D);
        while (w > 1 || h > 1) w /= 2, h /= 2, done++;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, done - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, done > 1 ? (by_hand ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR) : smooth ? GL_LINEAR : GL_NEAREST);
    if (format == 1) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    else if (done > 1 && !by_hand) glTexParameterf(GL_TEXTURE_2D, 0x84FE, 8);
    M32(info + T_Bits) &= ~0x10u;
    return t.id;
}
// Every wall has a small picture of the light on it. They all go onto one sheet, so that walls can be drawn together.
enum { SHEET = 2048 };
struct Slot {
    int x, y;
    u32 when; // the picture it was last painted for
};
static u32 picture_count;
static std::unordered_map<u64, Slot> slots;
static int shelf_x, shelf_y, shelf_h;
static GLuint light_on_sheet(u32 info, float &ox, float &oy, float &sx, float &sy) { // offset and size there, for what was 0 to 1
    if (!info) return 0;
    u32 mip = M32(info + T_Mips);
    if (M8(info + T_Format) != 1 || !mip || !M32(mip) || M32(mip + 4) > 256 || M32(mip + 8) > 256) return ox = oy = 0, sx = sy = 1, texture(info, 0);
    int w = M32(mip + 4), h = M32(mip + 8);
    if (!sheet) {
        glGenTextures(1, &sheet), glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, sheet);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, SHEET, SHEET, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    u64 key = M64(info + T_CacheID) ^ (u64)w << 40 ^ (u64)h << 52;
    auto [i, fresh] = slots.try_emplace(key);
    if (fresh) {
        if (shelf_x + w + 2 > SHEET) shelf_x = 0, shelf_y += shelf_h, shelf_h = 0;
        if (shelf_y + h + 2 > SHEET) { // full: begin again
            flush(), slots.clear();
            shelf_x = shelf_y = shelf_h = 0;
            i = slots.try_emplace(key).first;
        }
        i->second = {shelf_x + 1, shelf_y + 1, 0};
        shelf_x += w + 2, shelf_h = SDL_max(shelf_h, h + 2);
    }
    auto &[x, y, when] = i->second;
    if (fresh || M32(info + T_Bits) & 0x10 || (M32(info + T_MaxColor) && M32(M32(info + T_MaxColor)) == ~0u)) { // blue, green, red with 7 bits each
        // Water has two zones and is drawn for both, each with a glow of its own under the same name: paint what waits for the first one
        if (when == picture_count) flush();
        when = picture_count;
        patches.push_back({x - 1, y - 1, w + 2, h + 2, patched.size()});
        patched.resize(patched.size() + (w + 2) * (h + 2));
        u32 *px = &patched[patches.back().at];
        const u8 *s = &M8(M32(mip));
        int uw = SDL_clamp((int)M32(info + T_UClamp), 1, w), uh = SDL_clamp((int)M32(info + T_VClamp), 1, h); // beyond lies whatever was in memory: over water it flickered
        for (int b = -1; b <= h; b++)
            for (int a = -1; a <= w; a++) { // the border once more around it, for the smooth steps between points
                const u8 *p = s + 4 * (SDL_clamp(b, 0, uh - 1) * w + SDL_clamp(a, 0, uw - 1));
                px[(b + 1) * (w + 2) + a + 1] = (u32)SDL_min(p[2] * 2, 255) | (u32)SDL_min(p[1] * 2, 255) << 8 | (u32)SDL_min(p[0] * 2, 255) << 16 | (u32)SDL_min(p[3] * 2, 255) << 24;
            }
        M32(info + T_Bits) &= ~0x10u;
    }
    ox = (float)x / SHEET, oy = (float)y / SHEET, sx = (float)w / SHEET, sy = (float)h / SHEET;
    return sheet;
}
static u32 locked(u32 tex) { // as it looks now: fire and water move on
    static u32 info = gmalloc(0x100), lock = export_addr("Engine", "?Lock@UTexture@@UAEXAAUFTextureInfo@@VFTime@@HPAVURenderDevice@@@Z");
    u64 time = (u64)(now_ns() / 1e9 * 4294967296.); // the engine's seconds
    memset(&M8(info), 0, 0x100);
    guest_call(lock, {info, (u32)time, (u32)(time >> 32), 0, device}, tex);
    return info;
}
GLuint living_picture_of(u32 tex) { return texture(locked(tex), PF_Translucent | PF_NoSmooth); }
GLuint picture_of(u32 tex, int &w, int &h) { // a copy for the menus, which the game cannot throw away
    u32 info = locked(tex);
    GLuint id = texture(info, PF_Masked | PF_NoSmooth);
    w = M32(info + T_USize), h = M32(info + T_VSize);
    for (auto i = textures.begin(); i != textures.end(); ++i)
        if (i->second.id == id) {
            textures.erase(i);
            break;
        }
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return id;
}
static float over(u32 info, int size, int scl) { return 1 / (M32(info + size) * F32(info + scl)); }

static u32 rgba(float r, float g, float b, float a) {
    auto k = [](float v) { return (u32)(v <= 0 ? 0 : v >= 1 ? 255 : v * 255 + .5f); };
    return k(r) | k(g) << 8 | k(b) << 16 | k(a) << 24;
}
enum { F_XB = 0xb0, F_YB = 0xb4, F_RProjZ = 0xe8 };
// A point on the screen, rz = 1 / distance.
static Vertex point(u32 frame, float x, float y, float rz) {
    const float nearest = 1, farthest = 65536;
    float w = 1 / rz;
    Vertex v = {};
    x = (x - .5f) * width / (width - .5f), y = (y - .5f) * height / (height - .5f); // the engine begins half a point inside
    v.x = ((x + M32(frame + F_XB)) * 2 / width - 1) * w;
    v.y = (1 - (y + M32(frame + F_YB)) * 2 / height) * w;
    float depth = farthest / (farthest - nearest) * (1 - nearest * rz); // 0 near, 1 far
    v.z = (depth * 2 - 1) * w;
    v.w = w;
    return v;
}

bool old_look;
static void shape();
void original_look(bool on) {
    if (on == old_look) return;
    old_look = on;
    guest_call(M32(M32(device) + 4 * 27), {1}, device); // Flush: letters and pictures again
    check_shape();
}
static void shape() {
    int w = 16, h = 9;
    if (window) SDL_GetWindowSize(window, &w, &h);
    else if (const char *s = getenv("COS_SHAPE")) sscanf(s, "%dx%d", &w, &h);
    height = 480;
    if (old_look) return void(width = 640);
    width = SDL_clamp((int)(480.0 * w / h + .5), 640, 1600) & ~1;
}
void check_shape() { // the window has another form now
    int was = width;
    if (!device || !context) return;
    shape();
    if (width == was) return;
    logf_("the window is %d wide for 480 lines\n", width);
    guest_call(M32(M32(viewport) + 4 * 26), {0x10u, (u32)width, (u32)height, 4}, viewport);
}
REPLACE(ren_Init, (u32 o, u32 view, s32 x, s32 y, s32 bytes, u32 full) -> u32 {
    device = o, viewport = view;
    M32(o + 0x34) = view;
    const int flags[] = {0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0}; // what we can: fog maps, distance fog, volumes, shine, coronas, detail
    for (int i = 0; i < 13; i++) M32(o + 0x48 + 4 * i) = flags[i];
    return guest_call(M32(M32(o) + 4 * 25), {(u32)x, (u32)y, (u32)bytes, full}, o);
})
REPLACE(ren_SetRes, (u32 o, s32 x, s32 y, s32 bytes, u32 full) -> u32 {
    logf_("resolution %dx%d\n", x, y);
    shape(); // whatever was asked for: the game thinks in 480 lines, as wide as the window
    start_gl();
    guest_call(M32(M32(viewport) + 4 * 26), {0x10u, (u32)width, (u32)height, 4}, viewport); // ResizeViewport
    size_canvas();
    return 1;
})
REPLACE(ren_Exit, (u32) {})
REPLACE(ren_ShutdownAfterError, (u32) {})
REPLACE(ren_Flush, (u32, u32) {
    if (!context) return;
    flush();
    for (auto &[k, t] : textures) glDeleteTextures(1, &t.id);
    textures.clear(), slots.clear(), shelf_x = shelf_y = shelf_h = 0;
    letter_pages.clear(), soft_pages.clear();
    now = {};
})
REPLACE(ren_Exec, (u32 o, u32 cmd, u32 ar) -> u32 { return 0; })
static bool mute; // nothing flat any more in this picture
static bool blind; // nothing is painted while a scene is skipped: the last picture stays
REPLACE(ren_Lock, (u32 o, Plane fscale, Plane fog, Plane clear, u32 flags, u32 hit, u32 hit_size) {
    blind = skipping(), mute = false, picture_count++;
    flash_scale = fscale, flash_fog = fog;
    wide_frame();
    size_canvas();
    glBindFramebuffer(GL_FRAMEBUFFER, world);
    glViewport(0, 0, canvas_w, canvas_h);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST), glDepthFunc(GL_LEQUAL), glDepthMask(GL_TRUE);
    glClearColor(clear.x, clear.y, clear.z, 1);
    glClear(GL_DEPTH_BUFFER_BIT | (flags & 1 && !blind ? GL_COLOR_BUFFER_BIT : 0));
    glBindVertexArray(vao), glBindBuffer(GL_ARRAY_BUFFER, vbo);
    bound = -1, melt = old_look || view.on || scene_on() ? 0 : 52; // scenes have their close-ups
    now = {};
})
static void finish() { // the samples become points of the canvas
    draw_near(), glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    if (straight || blind) return glBindFramebuffer(GL_FRAMEBUFFER, canvas);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, world), glBindFramebuffer(GL_DRAW_FRAMEBUFFER, canvas);
    glBlitFramebuffer(0, 0, canvas_w, canvas_h, 0, 0, canvas_w, canvas_h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, canvas);
}
bool grab_small(std::vector<u32> &to, int w, int h) {
    static GLuint f, t;
    if (!f) {
        glGenFramebuffers(1, &f), glGenTextures(1, &t), glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindFramebuffer(GL_FRAMEBUFFER, f), glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, canvas), glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f);
    int cw = SDL_min(canvas_w, canvas_h * w / h), x = (canvas_w - cw) / 2;
    glBlitFramebuffer(x, 0, x + cw, canvas_h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, f);
    to.resize(w * h), glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, to.data());
    for (u32 &p : to) p |= 0xff000000;
    glBindFramebuffer(GL_FRAMEBUFFER, canvas);
    return true;
}
static GLuint screen() { // what the window shows; not 0 on an iPad
    return PAD ? (GLuint)SDL_GetNumberProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_OPENGL_FRAMEBUFFER_NUMBER, 0) : 0;
}
void to_picture(float &x, float &y) { // from the window's points to the 480 lines
    int w = 1, h = 1;
    SDL_GetWindowSize(window, &w, &h);
    float k = SDL_max((float)width / w, (float)height / h);
    x = (x - w / 2.f) * k + width / 2.f, y = (y - h / 2.f) * k + height / 2.f;
}
static void show();
REPLACE(ren_Unlock, (u32 o, u32 last) {
    if (!last) return flush();
    finish();
    menu_tick();
    malfoid_tick();
    line_models();
    if (hidden) {
        ui_onto(canvas, 0, 0, canvas_w, canvas_h);
        menu_draw();
        film_picture(canvas_w, canvas_h);
    }
    show();
    now = {};
})
void keep_beat(bool now) { // a screen of 240 beats a second gets 120 pictures: every second beat, but never one late
    static SDL_DisplayID on;
    if (hidden) return void(SDL_GL_SetSwapInterval(0));
    SDL_DisplayID d = SDL_GetDisplayForWindow(window);
    if (d == on && !now) return;
    on = d;
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(d);
    int every = m && m->refresh_rate > 180 ? (int)(m->refresh_rate / 120 + .5f) : 1;
    SDL_GL_SetSwapInterval(settings.sync ? every : 0);
}
static void show() {
    static u64 last;
    if (blind && !filming() && now_ns() - last < 16000000) return; // on with the scene
    last = now_ns();
    keep_beat();
    static bool count = getenv("COS_FPS");
    static u64 from = now_ns();
    static int pictures;
    if (count && (pictures++, now_ns() - from > 2000000000)) logf_("%.0f pictures a second, %u draws and %u triangles each\n", pictures * 1e9 / (now_ns() - from), draws / pictures, corners / 3 / pictures), draws = corners = pictures = 0, from = now_ns();
    if (!hidden) {
        int w, h;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        int vw = SDL_min(w, h * width / height), vh = SDL_min(h, w * height / width); // whole, whatever form the window has
        ui_show(screen(), (w - vw) / 2, (h - vh) / 2, vw, vh, w, h, settings.bright);
        ui_onto(screen(), (w - vw) / 2, (h - vh) / 2, vw, vh);
        menu_draw();
    }
    if (!shot.empty()) { // what is seen, menus and all
        int canvas_w = ::canvas_w, canvas_h = ::canvas_h;
        if (!hidden) SDL_GetWindowSizeInPixels(window, &canvas_w, &canvas_h);
        std::vector<u32> p(canvas_w * canvas_h);
        glReadPixels(0, 0, canvas_w, canvas_h, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
        SDL_Surface *s = SDL_CreateSurface(canvas_w, canvas_h, SDL_PIXELFORMAT_XRGB8888);
        for (int y = 0; y < canvas_h; y++)
            for (int x = 0; x < canvas_w; x++) {
                u32 c = p[(canvas_h - 1 - y) * canvas_w + x];
                ((u32 *)((char *)s->pixels + y * s->pitch))[x] = (c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255);
            }
        SDL_SaveBMP(s, shot.c_str()), SDL_DestroySurface(s);
        shot.clear();
    }
    Unlocked u;
    SDL_GL_SwapWindow(window);
}
REPLACE(ren_ClearZ, (u32, u32 frame) {
    draw_near();
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
})
float pick[2] = {-1, -1}; // for tests: which picture is on the wall at this point of a picture 853 x 480
static void tell_wall(u32 frame, u32 tex, u32 facet, u32 flags) {
    for (u32 poly = M32(facet + 0x64); poly; poly = M32(poly)) {
        u32 n = M32(poly + 0xc);
        bool in = false;
        float px = pick[0] / 853 * width, py = pick[1] / 480 * height;
        for (u32 i = 0, j = n - 1; i < n; j = i++) {
            u32 a = M32(poly + 0x10 + 4 * i), b = M32(poly + 0x10 + 4 * j);
            float ax = F32(a + 0x10), ay = F32(a + 0x14), bx = F32(b + 0x10), by = F32(b + 0x14);
            if ((ay > py) != (by > py) && px < (bx - ax) * (py - ay) / (by - ay) + ax) in = !in;
        }
        if (!in) continue;
        u32 o = M32(tex), mip = M32(tex + T_Mips);
        const f32a *m = &F32(facet);
        logf_("wall: %s %s flags %x format %d mips %d first %dx%d size %dx%d scale %g %g pan %g %g; u %g %g %g v %g %g %g\n", o ? name_of(M32(o + 0x18)).c_str() : "", o ? name_of(o).c_str() : "?", flags,
              M8(tex + T_Format), M32(tex + T_NumMips), mip ? M32(mip + 4) : 0, mip ? M32(mip + 8) : 0, M32(tex + T_USize), M32(tex + T_VSize), F32(tex + T_UScale), F32(tex + T_VScale), F32(tex + T_Pan), F32(tex + T_Pan + 4), m[3], m[4], m[5], m[6], m[7], m[8]);
    }
}
static void complex_surface(u32 frame, u32 surface, u32 facet, u32 flags, u32 alpha) {
    u32 tex = M32(surface + 0xc), light = M32(surface + 0x10), macro = M32(surface + 0x14), fog = M32(surface + 0x1c);
    if (!tex || blind) return;
    if (pick[0] >= 0) tell_wall(frame, tex, facet, flags);
    State s;
    if (!old_look) flags &= ~PF_NoSmooth; // on a wall it only means that its points may show: it is no icon, and it repeats
    s.flags = flags & ~PF_Melts;
    bool fades = melt && flags & PF_Masked && !(flags & (PF_Translucent | PF_Highlighted | PF_Modulated)); // ivy, nets and leaves; never a wall
    float lx, ly, lw, lh, fx, fy, fw, fh;
    s.tex[0] = texture(tex, flags), s.tex[1] = light_on_sheet(light, lx, ly, lw, lh), s.tex[2] = texture(macro, 0), s.tex[3] = light_on_sheet(fog, fx, fy, fw, fh);
    std::vector<Vertex> &to = use_wall(s);
    u32 c = 0xffffff | (alpha & 255) << 24;
    if (!(flags & (PF_Translucent | PF_Highlighted | PF_Modulated))) c = ~0u;
    const f32a *m = &F32(facet); // where the picture lies: a corner and its two directions
    float us = over(tex, T_USize, T_UScale), vs = over(tex, T_VSize, T_VScale), lu = 0, lv = 0, mu = 0, mv = 0, fu = 0, fv = 0;
    if (light) lu = over(light, T_USize, T_UScale), lv = over(light, T_VSize, T_VScale);
    if (macro) mu = over(macro, T_USize, T_UScale), mv = over(macro, T_VSize, T_VScale);
    if (fog) fu = over(fog, T_USize, T_UScale), fv = over(fog, T_VSize, T_VScale);
    for (u32 poly = M32(facet + 0x64); poly; poly = M32(poly)) {
        u32 n = M32(poly + 0xc);
        bool near = false;
        for (u32 i = 0; fades && i < n; i++) near |= F32(M32(poly + 0x10 + 4 * i) + 0x1c) * F32(frame + F_RProjZ) * melt > 1;
        State t = s;
        t.flags |= PF_Melts;
        std::vector<Vertex> &into = near ? near_thing(t) : to;
        Vertex first, last;
        for (u32 i = 0; i < n; i++) {
            u32 p = M32(poly + 0x10 + 4 * i);
            Vertex v = point(frame, F32(p + 0x10), F32(p + 0x14), F32(p + 0x1c) * F32(frame + F_RProjZ));
            float x = F32(p) - m[0], y = F32(p + 4) - m[1], z = F32(p + 8) - m[2];
            float a = x * m[3] + y * m[4] + z * m[5], b = x * m[6] + y * m[7] + z * m[8];
            v.color = c;
            v.uv[0][0] = (a - F32(tex + T_Pan)) * us, v.uv[0][1] = (b - F32(tex + T_Pan + 4)) * vs;
            if (light) // light is stored between the points of its picture
                v.uv[1][0] = (a - F32(light + T_Pan) + .5f * F32(light + T_UScale)) * lu * lw + lx,
                v.uv[1][1] = (b - F32(light + T_Pan + 4) + .5f * F32(light + T_VScale)) * lv * lh + ly;
            if (macro) v.uv[2][0] = (a - F32(macro + T_Pan)) * mu, v.uv[2][1] = (b - F32(macro + T_Pan + 4)) * mv;
            if (fog)
                v.uv[3][0] = (a - F32(fog + T_Pan) + .5f * F32(fog + T_UScale)) * fu * fw + fx,
                v.uv[3][1] = (b - F32(fog + T_Pan + 4) + .5f * F32(fog + T_VScale)) * fv * fh + fy;
            if (i == 0) first = v;
            else if (i > 1) into.insert(into.end(), {first, last, v});
            last = v;
        }
    }
}
REPLACE(ren_DrawComplexSurface, (u32, u32 frame, u32 surface, u32 facet, u32 flags, u32 alpha) { complex_surface(frame, surface, facet, flags, alpha); })
REPLACE(ren_DrawComplexSurface_2001, (u32, u32 frame, u32 surface, u32 facet) { complex_surface(frame, surface, facet, M32(surface), 255); }) // the older engine keeps the flags in the surface
REPLACE(ren_DrawTriangles, (u32 o, u32 frame, u32 info, u32 pts, s32 n, u32 idx, s32 count, u32 flags, u32 span) {
    if (blind) return;
    if (!old_look) flags &= ~PF_NoSmooth;
    State s;
    float us = over(info, T_USize, T_UScale), vs = over(info, T_VSize, T_VScale), rp = F32(frame + F_RProjZ);
    bool near = false;
    for (int i = 0; melt && i < n; i++) near |= F32(M32(pts + 4 * i) + 0x1c) * rp * melt > 1;
    s.flags = (flags & ~PF_Melts) | (near ? PF_Melts : 0);
    s.tex[0] = texture(info, flags);
    bool solid = !(flags & (PF_Translucent | PF_Highlighted | PF_Modulated | PF_Invisible)), fogged = (flags & 0x40000044) == 0x40000000;
    if (!(near && solid)) use(s);
    std::vector<Vertex> &batch = near && solid ? near_thing(s) : ::batch;
    static std::vector<Vertex> v;
    v.resize(n);
    for (int i = 0; i < n; i++) {
        u32 p = M32(pts + 4 * i);
        // Of cloth with two sides the engine pulls each point nearer, once for every triangle that looks away: linings came through throats.
        v[i] = point(frame, F32(p + 0x10), F32(p + 0x14), old_look ? F32(p + 0x1c) * rp : 1 / F32(p + 8));
        v[i].color = flags & PF_Modulated ? ~0u : rgba(F32(p + 0x30), F32(p + 0x34), F32(p + 0x38), F32(p + 0x3c));
        if (fogged) v[i].fog = rgba(F32(p + 0x40), F32(p + 0x44), F32(p + 0x48), 0);
        v[i].uv[0][0] = F32(p + 0x50) * us, v[i].uv[0][1] = F32(p + 0x54) * vs;
    }
    if (idx)
        for (int i = 0; i + 2 < count; i += 3) batch.insert(batch.end(), {v[M16(idx + 2 * i)], v[M16(idx + 2 * i + 2)], v[M16(idx + 2 * i + 4)]});
    else if (count != n)
        for (int i = 0; i + 2 < n; i += 3) batch.insert(batch.end(), {v[i], v[i + 1], v[i + 2]});
    else
        for (int i = 2; i < n; i++) batch.insert(batch.end(), {v[0], v[i - 1], v[i]});
})
// Many models are open somewhere, at the collar of a suit of armour for one, and there one looked through them at the wall.
// Now they have an inside, too.
static bool lined(u32 o) { // already made with an inside, like a chest: much of it lies back to back. Another one would flicker through it
    u32 faces = M32(o + 0x144), n = M32(o + 0x148), wedges = M32(o + 0x15c), points = M32(o + 0x1bc), known = M32(o + 0x1c0);
    if (!faces || !wedges || !points || n > 4000) return false;
    struct Side { float n[3], mid[3], size; };
    std::vector<Side> sides;
    for (u32 i = 0; i < n; i++) {
        float p[3][3];
        for (int k = 0; k < 3; k++) {
            u32 v = M16(wedges + 4 * M16(faces + 8 * i + 2 * k));
            if (v >= known) return false;
            for (int c = 0; c < 3; c++) p[k][c] = F32(points + 12 * v + 4 * c);
        }
        Side s;
        float a[3], b[3], l = 0;
        for (int c = 0; c < 3; c++) a[c] = p[1][c] - p[0][c], b[c] = p[2][c] - p[0][c], s.mid[c] = (p[0][c] + p[1][c] + p[2][c]) / 3;
        for (int c = 0; c < 3; c++) s.n[c] = a[(c + 1) % 3] * b[(c + 2) % 3] - a[(c + 2) % 3] * b[(c + 1) % 3], l += s.n[c] * s.n[c];
        if (l < 1e-9f) continue;
        for (float &c : s.n) c /= sqrtf(l);
        s.size = sqrtf(sqrtf(l)), sides.push_back(s);
    }
    size_t backed = 0;
    for (Side &s : sides)
        for (Side &t : sides) {
            float along = 0, off = 0, far = 0;
            for (int c = 0; c < 3; c++) along += s.n[c] * t.n[c], off += s.n[c] * (t.mid[c] - s.mid[c]), far += (t.mid[c] - s.mid[c]) * (t.mid[c] - s.mid[c]);
            if (along < -.98f && fabsf(off) < s.size * .03f && far < s.size * s.size) { backed++; break; }
        }
    return backed * 3 > sides.size();
}
static void line_models() {
    static u32 level;
    u32 here = player() ? obj(player(), "XLevel") : 0;
    if (!here || here == level) return;
    level = here;
    static bool off = getenv("COS_HOLLOW");
    if (off) return;
    each_object([](u32 o) {
        static Cache<std::unordered_map<u32, bool>> models;
        auto [c, fresh] = models.now().try_emplace(class_of(o), false);
        if (fresh) c->second = is_a(o, "LodMesh");
        if (!c->second) return;
        static bool coarse = getenv("COS_COARSE");
        if (!coarse) F32(o + 0x18c) = 0, M32(o + 0x190) = M32(o + 0x180); // how much of it goes with the distance, and the fewest corners: all of them stay
        if (is_a(o, "SkeletalMesh") && lined(o)) return void(logf_("has an inside: %s\n", name_of(o).c_str()));
        for (u32 at = M32(o + 0x168), end = at + 8 * M32(o + 0x16c); at < end; at += 8) // its materials: flags and picture
            if (!(M32(at) & (PF_Translucent | PF_Modulated | PF_Highlighted | PF_Invisible))) M32(at) |= PF_TwoSided;
    });
}
static void quad(u32 frame, float x, float y, float w, float h, float z, u32 c, float u = 0, float v = 0, float ul = 0, float vl = 0) {
    Vertex q[4];
    for (int i = 0; i < 4; i++) {
        int r = i == 1 || i == 2, b = i > 1;
        q[i] = point(frame, x + r * w, y + b * h, 1 / z);
        q[i].color = c, q[i].uv[0][0] = u + r * ul, q[i].uv[0][1] = v + b * vl;
    }
    batch.insert(batch.end(), {q[0], q[1], q[2], q[0], q[2], q[3]});
}
void flat(float x, float y, float w, float h, u32 color);
// The first game's pages come in six pieces for 640 x 480. tools/skin.py has painted them as wide as the screen: with the
// first piece comes the whole page, with the others nothing.
static bool wide_page(u32 frame, u32 info, float z) {
    static const char *pages[][2] = {{"HPStoryTextureBackground", "page-story.png"}, {"HPLevelInfoBackground", ""},
                                     {"FEFolioBackTexture", "page-folio.png"}, {"FEFolioHarryTexture", "page-harry.png"}, {"FEQuidBackTexture", "page-quidditch.png"}, {"FEBookTexture", nullptr}};
    static Cache<std::unordered_map<u32, int>> known; // by name. 0: none of them; else page and piece
    if (width <= 640 || old_look) return false;
    auto [i, fresh] = known.now().try_emplace(M32(M32(info) + 0x20), 0);
    if (fresh)
        for (int p = 0; p < (int)SDL_arraysize(pages); p++)
            if (std::string n = name_of(M32(info)); !strncasecmp(n.c_str(), pages[p][0], strlen(pages[p][0]))) i->second = p * 10 + atoi(n.c_str() + strlen(pages[p][0]));
    if (!i->second) return false;
    const char *file = pages[i->second / 10][1];
    if (i->second % 10 != 1) return true;
    extern const Picture &our_picture(const char *);
    if (file && !*file) return mute = true, flat(0, 0, width, 480, 0xff000000), true; // a level is loading: menu.cpp says where
    if (!file) return flat(0, 0, width, 480, 0xff060304), true; // the open book, under the story's sheet
    State s;
    s.tex[0] = our_picture(file).id, s.flags = 0;
    if (!s.tex[0]) return false;
    use(s);
    const float side = 60, from[] = {0, 110 + side, 750 - side, 860}, to[] = {0, (width - 640) / 2 + side, (width + 640) / 2 - side, (float)width}; // what the page shows is not stretched
    for (int k = 0; k < 3; k++) quad(frame, to[k], 0, to[k + 1] - to[k], 480, z, ~0u, from[k] / 860, 0, (from[k + 1] - from[k]) / 860, 1);
    return true;
}
// The first game shows Draco's face before the bar of what is left in him: hers, if she plays him. tools/doll.py draws it.
static bool her_face(u32 info) {
    static int his; // the number of its name
    if (HP != 1 || !settings.malfoid) return false;
    if (!his && !strcasecmp(name_of(M32(info)).c_str(), "MalfoyHead")) his = M32(M32(info) + 0x20);
    return his && (int)M32(M32(info) + 0x20) == his;
}
REPLACE(ren_DrawTile, (u32 o, u32 frame, u32 info, float x, float y, float xl, float yl, float u, float v, float ul, float vl, u32 span,
                       float z, Plane color, Plane fog, u32 flags) {
    if (tiles_off() || blind) return;
    if (z <= 1.01f && !near_things.empty()) draw_near(); // now comes what is flat on the screen
    if (HP == 1 && (mute || wide_page(frame, info, z))) return;
    y += nudge_y;
    if (in_corner) x += x + xl / 2 < width * .4f ? inset_left : x + xl / 2 > width * .6f ? -inset_right : 0;
    float real_x = x + shift_x, real_xl = xl;
    if (grow && shift_x > 0) {
        if (x < 1) real_x = 0;
        else if (x > 500) real_x = width - 128;
        else real_x = 256, real_xl = width - 256 - 128;
    }
    if (shift_x > 0 && x < 1 && xl > 639) real_x = 0, real_xl = width; // made to cover the whole width
    x = real_x, xl = real_xl;
    const float face_x = x + 32, face_y = y + 78;
    const bool face = her_face(info);
    if (face) x += 97, xl -= 97, u += 97, ul -= 97; // only the bar
    u32 pal = M32(info + T_Palette);
    if (pal && M8(pal + 0x203) != 0xff && !(flags & PF_Translucent)) flags |= PF_Highlighted;
    State s;
    s.tex[0] = texture(info, flags);
    if ((letter_pages.count(s.tex[0]) || soft_pages.count(s.tex[0])) && !(flags & (PF_Translucent | PF_Modulated))) flags = (flags & ~PF_Masked) | PF_Highlighted;
    s.flags = (flags & ~PF_Melts) | (z > 1.01f && z < melt && flags & PF_Translucent ? PF_Melts : 0); // sparks and rain
    use(s);
    float us = over(info, T_USize, T_UScale), vs = over(info, T_VSize, T_VScale);
    if (letter_pages.count(s.tex[0]) && !shift_x && !(flags & PF_Modulated)) // over the world letters need a shadow
        quad(frame, x + 1, y + 1, xl, yl, z, 0xc0000000, u * us, v * vs, ul * us, vl * vs);
    quad(frame, x, y, xl, yl, z, flags & PF_Modulated ? ~0u : rgba(color.x, color.y, color.z, 1), u * us, v * vs, ul * us, vl * vs);
    if (!face) return;
    extern const Picture &our_picture(const char *);
    State t;
    t.tex[0] = our_picture("malfoid-head.png").id, t.flags = PF_Highlighted;
    use(t), quad(frame, face_x, face_y, 82, 82, z, ~0u, 0, 0, 1, 1);
})
void flat(float x, float y, float w, float h, u32 color) {
    static u32 frame = gmalloc(0x200); // one that begins at the corner
    State s;
    s.flags = color >> 24 == 255 ? 0 : PF_Highlighted;
    use(s);
    u32 a = color >> 24;
    auto dim = [&](int k) { return ((color >> k & 255) * a / 255) << k; };
    quad(frame, x + shift_x, y, w, h, 1, a << 24 | dim(0) | dim(8) | dim(16));
}
REPLACE(ren_Draw2DLine, (u32 o, u32 frame, Plane color, u32 flags, Vector a, Vector b) {
    State s;
    use(s);
    float dx = b.x - a.x, dy = b.y - a.y, l = sqrtf(dx * dx + dy * dy);
    if (l < .001f) return;
    dx *= .5f / l, dy *= .5f / l;
    Vertex q[] = {point(frame, a.x - dy, a.y + dx, 1), point(frame, a.x + dy, a.y - dx, 1), point(frame, b.x + dy, b.y - dx, 1), point(frame, b.x - dy, b.y + dx, 1)};
    for (Vertex &v : q) v.color = rgba(color.x, color.y, color.z, 1);
    batch.insert(batch.end(), {q[0], q[1], q[2], q[0], q[2], q[3]});
})
REPLACE(ren_Draw2DPoint, (u32 o, u32 frame, Plane color, u32 flags, float x1, float y1, float x2, float y2, float z) {
    State s;
    use(s);
    quad(frame, x1, y1, x2 - x1, y2 - y1, z < 1 ? 1 : z, rgba(color.x, color.y, color.z, 1));
})
REPLACE(ren_EndFlash, (u32) { // the whole picture darker or in a color, for fades and hits
    if (blind) return;
    float k = SDL_min(1.f, flash_scale.x * 2);
    if (k >= 1 && !flash_fog.x && !flash_fog.y && !flash_fog.z) return;
    draw_near(), glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisable(GL_DEPTH_TEST), glDepthMask(GL_FALSE);
    glEnable(GL_BLEND), glBlendFunc(GL_ONE, GL_SRC_ALPHA);
    use_shader(0);
    glActiveTexture(GL_TEXTURE0), glBindTexture(GL_TEXTURE_2D, white);
    Vertex q[6] = {};
    const float xy[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
    for (int i = 0; i < 6; i++) q[i].x = xy[i][0], q[i].y = xy[i][1], q[i].w = 1, q[i].color = rgba(flash_fog.x, flash_fog.y, flash_fog.z, k);
    glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEnable(GL_DEPTH_TEST);
    now = {};
})
REPLACE(ren_PushHit, (u32, u32, u32) {})
REPLACE(ren_PopHit, (u32, u32, u32) {})
REPLACE(ren_GetStats, (u32, u32 to) { M16(to) = 0; })
REPLACE(ren_ReadPixels, (u32, u32 to) {
    finish();
    std::vector<u32> p(canvas_w * canvas_h);
    glReadPixels(0, 0, canvas_w, canvas_h, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            u32 c = p[(canvas_h - 1 - y * scale) * canvas_w + x * scale];
            M32(to + 4 * (y * width + x)) = (c & 0xff00ff00) | (c & 255) << 16 | (c >> 16 & 255);
        }

    glBindFramebuffer(GL_FRAMEBUFFER, world);
})
REPLACE(ren_GetOsSurface, (u32, u32, u32) -> u32 { return 0; })
REPLACE(ren_PrecacheTexture, (u32, u32 info, u32 flags) { texture(info, flags); })
void screenshot(const char *path) { shot = path; }
