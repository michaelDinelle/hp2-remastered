// USER32.dll and GDI32.dll: only what the engine's one window needs. SDL has the real window, keyboard and mouse.
#include "rt.h"
#include "video.h"
#include "script.h"
#include <deque>
#include <map>
#include <utility>

SDL_Window *window;
bool hidden = getenv("COS_HIDDEN") && atoi(getenv("COS_HIDDEN"));

enum { WM_CREATE = 1, WM_DESTROY, WM_MOVE, WM_SIZE = 5, WM_ACTIVATE, WM_SETFOCUS, WM_KILLFOCUS, WM_PAINT = 15, WM_CLOSE,
       WM_QUIT = 18, WM_SETCURSOR = 32, WM_NCCREATE = 0x81, WM_NCDESTROY, WM_KEYDOWN = 0x100, WM_KEYUP, WM_CHAR,
       WM_SYSKEYDOWN = 0x104, WM_SYSKEYUP, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK,
       WM_RBUTTONDOWN, WM_RBUTTONUP, WM_RBUTTONDBLCLK, WM_MBUTTONDOWN, WM_MBUTTONUP, WM_MBUTTONDBLCLK, WM_MOUSEWHEEL };
struct Wnd {
    u32 proc = 0, parent = 0, style = 0, ex = 0, data = 0, id = 0;
    int x = 0, y = 0, w = 0, h = 0;
    bool visible = false, enabled = true;
    std::string title;
};
struct Msg {
    u32 hwnd, msg, w, l, time;
    s32 x, y;
};
static std::map<u32, Wnd> wnds;
static std::map<std::string, u32> classes;
static std::deque<Msg> queue;
static u32 next_wnd = 0x10010, focus, capture, main_wnd;
static double mouse_x = 320, mouse_y = 240;
static bool down[256], leaving;

static u32 send(u32 h, u32 m, u32 w, u32 l) {
    auto i = wnds.find(h);
    return i != wnds.end() && i->second.proc ? guest_call(i->second.proc, {h, m, w, l}) : 0;
}
static void post(u32 h, u32 m, u32 w, u32 l) { queue.push_back({h, m, w, l, ticks(), (s32)mouse_x, (s32)mouse_y}); }
static std::string class_name(u32 p) { return p < 0x10000 ? "#" + std::to_string(p) : utf8(p); }
static u32 pack(int a, int b) { return (u16)a | (u32)(u16)b << 16; }

void make_window(int w, int h) {
    if (window) return;
    if (hidden) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) fatal("no video: %s", SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    w = 1280, h = 720;
    if (const char *s = getenv("COS_SHAPE")) sscanf(s, "%dx%d", &w, &h);
    else if (SDL_Rect r; !hidden && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &r)) { // a wide window, most of the screen
        h = SDL_min(r.h * .85, r.w * .85 * 9 / 16), w = h * 16 / 9;
    }
    window = SDL_CreateWindow("Harry Potter and the Chamber of Secrets", w, h,
                              SDL_WINDOW_OPENGL | SDL_WINDOW_HIGH_PIXEL_DENSITY | (hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE));
    if (!window) fatal("no window: %s", SDL_GetError());
    SDL_StartTextInput(window);
}

static u32 create(u32 ex, u32 cls, u32 title, u32 style, s32 x, s32 y, s32 w, s32 h, u32 parent, u32 menu, u32 inst, u32 param) {
    std::string name = class_name(cls);
    if (!classes.count(name)) fatal("window of unknown class %s", name.c_str());
    u32 id = next_wnd += 4;
    Wnd &n = wnds[id];
    n.proc = classes[name], n.parent = parent, n.style = style, n.ex = ex, n.id = menu;
    n.x = x < -10000 ? 0 : x, n.y = y < -10000 ? 0 : y, n.w = w < 0 ? 640 : w, n.h = h < 0 ? 480 : h;
    n.title = utf8(title);
    logf_("window %x: %s, %dx%d\n", id, name.c_str(), n.w, n.h);
    if (!parent && !main_wnd) main_wnd = id, make_window(n.w ? n.w : 640, n.h ? n.h : 480);
    u32 cs = gmalloc(48);
    u32 v[] = {param, inst, menu, parent, (u32)n.h, (u32)n.w, (u32)n.y, (u32)n.x, style, title, cls, ex};
    memcpy(&M8(cs), v, 48);
    send(id, WM_NCCREATE, 0, cs);
    send(id, WM_CREATE, 0, cs);
    gfree(cs);
    return id;
}
static void place(u32 h, int x, int y, int w, int ht, bool move, bool size) {
    Wnd &n = wnds[h];
    if (move) n.x = x, n.y = y;
    bool changed = size && (n.w != w || n.h != ht);
    if (size) n.w = w, n.h = ht;
    if (changed) {
        send(h, WM_SIZE, 0, pack(w, ht));
    }
}
static void take_focus(u32 h) {
    if (focus == h || !wnds.count(h)) return;
    if (focus) send(focus, WM_KILLFOCUS, h, 0);
    u32 was = focus;
    focus = h;
    send(h, WM_ACTIVATE, 1, was);
    send(h, WM_SETFOCUS, was, 0);
}
static u32 *field(u32 h, s32 i) {
    static u32 other;
    if (!wnds.count(h)) return &(other = 0);
    Wnd &n = wnds[h];
    switch (i) {
    case -4: return &n.proc;
    case -8: return &n.parent;
    case -12: return &n.id;
    case -16: return &n.style;
    case -20: return &n.ex;
    case -21: return &n.data;
    }
    return &(other = 0);
}
static void rect(u32 p, int a, int b, int c, int d) { M32(p) = a, M32(p + 4) = b, M32(p + 8) = c, M32(p + 12) = d; }

static int vk(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return 'A' + s - SDL_SCANCODE_A;
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return '1' + s - SDL_SCANCODE_1;
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F12) return 0x70 + s - SDL_SCANCODE_F1;
    if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_9) return 0x61 + s - SDL_SCANCODE_KP_1;
    switch (s) {
    case SDL_SCANCODE_0: return '0';
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: return 13;
    case SDL_SCANCODE_ESCAPE: return 27;
    case SDL_SCANCODE_BACKSPACE: return 8;
    case SDL_SCANCODE_TAB: return 9;
    case SDL_SCANCODE_SPACE: return 32;
    case SDL_SCANCODE_PAGEUP: return 33;
    case SDL_SCANCODE_PAGEDOWN: return 34;
    case SDL_SCANCODE_END: return 35;
    case SDL_SCANCODE_HOME: return 36;
    case SDL_SCANCODE_LEFT: return 37;
    case SDL_SCANCODE_UP: return 38;
    case SDL_SCANCODE_RIGHT: return 39;
    case SDL_SCANCODE_DOWN: return 40;
    case SDL_SCANCODE_INSERT: return 45;
    case SDL_SCANCODE_DELETE: return 46;
    case SDL_SCANCODE_KP_0: return 0x60;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x6a;
    case SDL_SCANCODE_KP_PLUS: return 0x6b;
    case SDL_SCANCODE_KP_MINUS: return 0x6d;
    case SDL_SCANCODE_KP_PERIOD: return 0x6e;
    case SDL_SCANCODE_KP_DIVIDE: return 0x6f;
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT: return 16;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL: return 17;
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT: return 18;
    case SDL_SCANCODE_SEMICOLON: return 0xba;
    case SDL_SCANCODE_EQUALS: return 0xbb;
    case SDL_SCANCODE_COMMA: return 0xbc;
    case SDL_SCANCODE_MINUS: return 0xbd;
    case SDL_SCANCODE_PERIOD: return 0xbe;
    case SDL_SCANCODE_SLASH: return 0xbf;
    case SDL_SCANCODE_GRAVE: return 0xc0;
    case SDL_SCANCODE_LEFTBRACKET: return 0xdb;
    case SDL_SCANCODE_BACKSLASH: return 0xdc;
    case SDL_SCANCODE_RIGHTBRACKET: return 0xdd;
    case SDL_SCANCODE_APOSTROPHE: return 0xde;
    default: return 0;
    }
}
static u32 buttons() { return (down[1] ? 1 : 0) | (down[2] ? 2 : 0) | (down[4] ? 16 : 0); }
static void key(int v, bool on) {
    if (!v) return;
    bool was = down[v];
    down[v] = on;
    if (on || was) post(focus, on ? WM_KEYDOWN : WM_KEYUP, v, on ? 1 | (was ? 1u << 30 : 0) : 0xc0000001);
}
static void button(int which, bool on) { // 0 left, 1 right, 2 middle
    static const int v[] = {1, 2, 4}, m[] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN};
    down[v[which]] = on;
    post(main_wnd, m[which] + !on, buttons(), pack((int)mouse_x, (int)mouse_y));
}
static void move(double x, double y) {
    mouse_x = x, mouse_y = y;
    if (!queue.empty() && queue.back().msg == WM_MOUSEMOVE) queue.pop_back();
    post(main_wnd, WM_MOUSEMOVE, buttons(), pack((int)mouse_x, (int)mouse_y));
}

// COS_SCRIPT=file: input for tests. Lines "milliseconds command": key V, press V, release V, click, mouse DX DY,
// at X Y, text ..., exec CONSOLE COMMAND, shot FILE, quit
static void script() {
    static FILE *f = getenv("COS_SCRIPT") ? fopen(getenv("COS_SCRIPT"), "r") : nullptr;
    static char line[512];
    static long when = -1;
    static u64 start = now_ns();
    static std::deque<std::pair<u64, int>> up;
    u64 t = now_ns() - start;
    while (!up.empty() && up.front().first < t) {
        int v = up.front().second;
        v < 0 ? button(-v - 1, false) : key(v, false);
        up.pop_front();
    }
    while (f) {
        if (when < 0) {
            if (!fgets(line, sizeof line, f)) return void(f = nullptr);
            if (*line < '0' || *line > '9') continue;
            when = atol(line);
            line[strcspn(line, "\r\n")] = 0;
        }
        if (t < when * 1000000ull) return;
        when = -1;
        char *c = strchr(line, ' ');
        if (!c) continue;
        c++;
        char *a = strchr(c, ' ');
        if (a) *a++ = 0;
        else a = c + strlen(c);
        int x = 0, y = 0;
        sscanf(a, "%d %d", &x, &y);
        logf_("script: %s %s\n", c, a);
        if (!strcmp(c, "key")) key(x, true), up.push_back({t + 80000000, x});
        else if (!strcmp(c, "press")) key(x, true);
        else if (!strcmp(c, "release")) key(x, false);
        else if (!strcmp(c, "click")) button(x, true), up.push_back({t + 80000000, -x - 1});
        else if (!strcmp(c, "mouse")) move(mouse_x + x, mouse_y + y);
        else if (!strcmp(c, "at")) move(x, y);
        else if (!strcmp(c, "text")) for (; *a; a++) post(focus, WM_CHAR, *a, 1);
        else if (!strcmp(c, "exec")) console(a);
        else if (!strcmp(c, "run")) run(player(), a);
        else if (!strcmp(c, "cam")) view.on = sscanf(a, "%f %f %f %d %d %f", &view.at[0], &view.at[1], &view.at[2], &view.turn[0], &view.turn[1], &view.angle) > 2;
        else if (!strcmp(c, "where")) {
            u32 p = var(player(), "Location"), r = var(player(), "Rotation");
            logf_("harry at %.0f %.0f %.0f turned %d %d\n", F32(p), F32(p + 4), F32(p + 8), M32(r), (s16)M32(r + 4));
        }
        else if (!strcmp(c, "list")) each_object([&](u32 o) { if (is_a(o, a)) logf_("%s %s\n", name_of(class_of(o)).c_str(), name_of(o).c_str()); });
        else if (!strcmp(c, "fonts")) each_object([&](u32 o) {
            if (!is_a(o, "Font")) return;
            logf_("%s:", name_of(o).c_str());
            for (u32 i = 0x28; i < 0x48; i += 4) logf_(" %x", M32(o + i));
            u32 pages = M32(o + 0x2c), n = M32(o + 0x30);
            for (u32 p = 0; p < n && p < 9; p++) {
                u32 t = M32(pages + 16 * p), chars = M32(pages + 16 * p + 4), k = M32(pages + 16 * p + 8);
                logf_("\n   page %d texture %s %dx%d, %d letters; A at %d,%d %dx%d", p, name_of(t).c_str(), num(t, "USize"), num(t, "VSize"), k, M32(chars + 65 * 16), M32(chars + 65 * 16 + 4), M32(chars + 65 * 16 + 8), M32(chars + 65 * 16 + 12));
            }
            logf_("\n");
        });
        else if (!strcmp(c, "shot")) screenshot(a);
        else if (!strcmp(c, "quit")) leaving = true;
    }
}

static void pump() {
    script();
    check_shape();
    SDL_Event e;
    while (window && SDL_PollEvent(&e)) switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: leaving = true; break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (e.key.mod & SDL_KMOD_GUI) {
                if (e.key.down && e.key.scancode == SDL_SCANCODE_F) SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
                break;
            }
            key(vk(e.key.scancode), e.key.down);
            break;
        case SDL_EVENT_TEXT_INPUT:
            for (char16_t c : utf16(e.text.text)) post(focus, WM_CHAR, c, 1);
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            int w = width, h = height, ww = 1, wh = 1;
            SDL_GetWindowSize(window, &ww, &wh);
            if (SDL_GetWindowRelativeMouseMode(window)) move(mouse_x + e.motion.xrel, mouse_y + e.motion.yrel);
            else move(e.motion.x * w / ww, e.motion.y * h / wh);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button <= 3) button(e.button.button == 1 ? 0 : e.button.button == 3 ? 1 : 2, e.button.down);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            post(main_wnd, WM_MOUSEWHEEL, (u32)((int)(e.wheel.y * 120) << 16), pack((int)mouse_x, (int)mouse_y));
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            for (int v = 1; v < 256; v++)
                if (down[v]) v < 5 ? button(v == 1 ? 0 : v == 2 ? 1 : 2, false) : key(v, false);
            break;
        }
}
static bool take(u32 p, u32 hwnd, u32 lo, u32 hi, bool remove) {
    pump();
    for (auto i = queue.begin(); i != queue.end(); ++i) {
        if ((hwnd && i->hwnd != hwnd) || ((lo || hi) && (i->msg < lo || i->msg > hi))) continue;
        memcpy(&M8(p), &*i, 28);
        if (remove) queue.erase(i);
        return true;
    }
    return false;
}
static u32 dispatch(u32 p) { return send(M32(p), M32(p + 4), M32(p + 8), M32(p + 12)); }
static void translate(u32 p) { // letters come from SDL; these few keys send one as well
    u32 v = M32(p + 8);
    if (M32(p + 4) == WM_KEYDOWN && (v == 8 || v == 9 || v == 13 || v == 27)) queue.push_front({M32(p), WM_CHAR, v, 1, ticks(), 0, 0});
}
bool pump_messages() {
    static u32 m = gmalloc(32);
    while (take(m, 0, 0, 0, true)) {
        if (M32(m + 4) == WM_QUIT) return false;
        translate(m);
        dispatch(m);
    }
    return !leaving;
}
static u32 def_proc(u32 h, u32 m, u32 w, u32 l) {
    if (m == WM_NCCREATE) return 1;
    if (m == WM_CLOSE) leaving = true;
    return 0;
}

#define BOTH(name, ...) STD(name "A", __VA_ARGS__), STD(name "W", __VA_ARGS__)
void init_user() {
    static u32 def = thunk_addr(&native<def_proc, STD_>);
    BOTH("DefWindowProc", (u32 h, u32 m, u32 w, u32 l) { return def_proc(h, m, w, l); });
    BOTH("DefMDIChildProc", (u32 h, u32 m, u32 w, u32 l) { return def_proc(h, m, w, l); });
    BOTH("CallWindowProc", (u32 f, u32 h, u32 m, u32 w, u32 l) { return f ? guest_call(f, {h, m, w, l}) : 0; });
    BOTH("RegisterClassEx", (u32 p) -> u32 { return classes[class_name(M32(p + 40))] = M32(p + 8), 0xc000 + (u32)classes.size(); });
    BOTH("GetClassInfoEx", (u32, u32 n, u32 p) -> u32 {
        memset(&M8(p + 4), 0, 44);
        std::string c = class_name(n);
        M32(p + 8) = classes.count(c) ? classes[c] : def;
        return 1;
    });
    BOTH("CreateWindowEx", (u32 ex, u32 cls, u32 t, u32 st, s32 x, s32 y, s32 w, s32 h, u32 parent, u32 menu, u32 inst, u32 param) {
        return create(ex, cls, t, st, x, y, w, h, parent, menu, inst, param);
    });
    STD("DestroyWindow", (u32 h) -> u32 {
        send(h, WM_DESTROY, 0, 0);
        send(h, WM_NCDESTROY, 0, 0);
        wnds.erase(h);
        if (focus == h) focus = 0;
        return 1;
    });
    BOTH("SendMessage", (u32 h, u32 m, u32 w, u32 l) { return send(h, m, w, l); });
    BOTH("PostMessage", (u32 h, u32 m, u32 w, u32 l) -> u32 { return post(h, m, w, l), 1; });
    STD("PostQuitMessage", (u32) { leaving = true; });
    BOTH("PeekMessage", (u32 p, u32 h, u32 lo, u32 hi, u32 how) -> u32 { return take(p, h, lo, hi, how & 1); });
    STD("TranslateMessage", (u32 p) -> u32 { return translate(p), 1; });
    BOTH("DispatchMessage", (u32 p) { return dispatch(p); });
    BOTH("RegisterWindowMessage", (u32) -> u32 {
        static u32 n = 0xc000;
        return n++;
    });
    STD("GetMessageTime", () { return ticks(); });
    BOTH("GetWindowLong", (u32 h, s32 i) { return *field(h, i); });
    BOTH("SetWindowLong", (u32 h, s32 i, u32 v) { return std::exchange(*field(h, i), v); });
    BOTH("GetClassLong", (u32, s32) -> u32 { return 0; });
    BOTH("SetClassLong", (u32, s32, u32) -> u32 { return 0; });
    STD("ShowWindow", (u32 h, u32 how) -> u32 {
        bool was = wnds[h].visible;
        wnds[h].visible = how != 0;
        if (h == main_wnd && how) {
            if (!hidden) SDL_ShowWindow(window), SDL_RaiseWindow(window);
            if (!was) take_focus(h);
        }
        return was;
    });
    STD("UpdateWindow", (u32) -> u32 { return 1; });
    STD("IsWindow", (u32 h) -> u32 { return wnds.count(h); });
    STD("IsWindowVisible", (u32 h) -> u32 { return wnds.count(h) && wnds[h].visible; });
    STD("IsWindowEnabled", (u32 h) -> u32 { return wnds.count(h) && wnds[h].enabled; });
    STD("EnableWindow", (u32 h, u32 on) -> u32 { return wnds[h].enabled = on, 0; });
    STD("IsIconic", (u32) -> u32 { return 0; });
    STD("IsZoomed", (u32) -> u32 { return 0; });
    STD("GetClientRect", (u32 h, u32 p) -> u32 { return rect(p, 0, 0, wnds[h].w, wnds[h].h), 1; });
    STD("GetWindowRect", (u32 h, u32 p) -> u32 {
        if (!wnds.count(h)) return rect(p, 0, 0, 4096, 4096), 1;
        Wnd &n = wnds[h];
        return rect(p, n.x, n.y, n.x + n.w, n.y + n.h), 1;
    });
    STD("AdjustWindowRect", (u32, u32, u32) -> u32 { return 1; });
    STD("MoveWindow", (u32 h, s32 x, s32 y, s32 w, s32 ht, u32) -> u32 { return place(h, x, y, w, ht, true, true), 1; });
    STD("SetWindowPos", (u32 h, u32, s32 x, s32 y, s32 w, s32 ht, u32 f) -> u32 { return place(h, x, y, w, ht, !(f & 2), !(f & 1)), 1; });
    STD("ClientToScreen", (u32 h, u32 p) -> u32 { return M32(p) += wnds[h].x, M32(p + 4) += wnds[h].y, 1; });
    STD("ScreenToClient", (u32 h, u32 p) -> u32 { return M32(p) -= wnds[h].x, M32(p + 4) -= wnds[h].y, 1; });
    STD("MapWindowPoints", (u32 a, u32 b, u32 p, u32 n) -> u32 {
        for (u32 i = 0; i < n; i++, p += 8)
            M32(p) += (a ? wnds[a].x : 0) - (b ? wnds[b].x : 0), M32(p + 4) += (a ? wnds[a].y : 0) - (b ? wnds[b].y : 0);
        return 0;
    });
    STD("GetParent", (u32 h) { return wnds.count(h) ? wnds[h].parent : 0; });
    STD("SetParent", (u32 h, u32 p) { return std::exchange(wnds[h].parent, p); });
    STD("GetDesktopWindow", () -> u32 { return 0x10000; });
    STD("GetWindow", (u32, u32) -> u32 { return 0; });
    STD("FindWindowW", (u32, u32) -> u32 { return 0; });
    STD("SetFocus", (u32 h) { u32 was = focus; take_focus(h); return was; });
    STD("GetFocus", () { return focus; });
    STD("SetActiveWindow", (u32 h) { u32 was = focus; take_focus(h); return was; });
    STD("GetActiveWindow", () { return focus; });
    STD("SetForegroundWindow", (u32 h) -> u32 { return take_focus(h), 1; });
    STD("GetForegroundWindow", () { return focus; });
    STD("SetCapture", (u32 h) {
        if (!hidden && window) SDL_SetWindowRelativeMouseMode(window, true);
        return std::exchange(capture, h);
    });
    STD("ReleaseCapture", () -> u32 {
        if (!hidden && window) SDL_SetWindowRelativeMouseMode(window, false);
        return capture = 0, 1;
    });
    STD("GetCapture", () { return capture; });
    STD("ClipCursor", (u32) -> u32 { return 1; });
    STD("ShowCursor", (u32 on) -> u32 {
        static int n = 0;
        n += on ? 1 : -1;
        if (window && !hidden) n >= 0 ? SDL_ShowCursor() : SDL_HideCursor();
        return n;
    });
    STD("SetCursor", (u32) -> u32 { return 0; });
    STD("GetCursorPos", (u32 p) -> u32 { return M32(p) = wnds[main_wnd].x + (int)mouse_x, M32(p + 4) = wnds[main_wnd].y + (int)mouse_y, 1; });
    STD("SetCursorPos", (s32 x, s32 y) -> u32 { return mouse_x = x - wnds[main_wnd].x, mouse_y = y - wnds[main_wnd].y, 1; });
    STD("GetKeyState", (u32 v) -> u32 { return v < 256 && down[v] ? 0xffff8000 : 0; });
    BOTH("LoadCursor", (u32, u32) -> u32 { return 1; });
    BOTH("LoadIcon", (u32, u32) -> u32 { return 1; });
    BOTH("LoadImage", (u32, u32, u32, u32, u32, u32) -> u32 { return 0; });
    BOTH("LoadMenu", (u32, u32) -> u32 { return 0; });
    STD("GetIconInfo", (u32, u32 p) -> u32 { return memset(&M8(p), 0, 20), 1; });
    STD("DrawIcon", (u32, u32, u32, u32) -> u32 { return 1; });
    STD("GetMenu", (u32) -> u32 { return 0; });
    STD("SetMenu", (u32, u32) -> u32 { return 1; });
    STD("GetMenuState", (u32, u32, u32) -> u32 { return -1; });
    STD("SetWindowTextW", (u32 h, u32 t) -> u32 { return wnds[h].title = utf8(t), 1; });
    STD("GetWindowTextLengthW", (u32 h) { return (u32)utf16(wnds[h].title).size(); });
    STD("GetWindowTextW", (u32 h, u32 p, u32 n) { return put_wide(p, n, wnds[h].title), wlen(p); });
    BOTH("SystemParametersInfo", (u32, u32, u32 p, u32) -> u32 { return 1; });
    STD("GetSysColor", (u32) -> u32 { return 0; });
    STD("GetDC", (u32) -> u32 { return 0x500; });
    STD("ReleaseDC", (u32, u32) -> u32 { return 1; });
    STD("BeginPaint", (u32, u32 p) -> u32 { return memset(&M8(p), 0, 64), 0x500; });
    STD("EndPaint", (u32, u32) -> u32 { return 1; });
    STD("ValidateRect", (u32, u32) -> u32 { return 1; });
    STD("InvalidateRect", (u32, u32, u32) -> u32 { return 1; });
    STD("FillRect", (u32, u32, u32) -> u32 { return 1; });
    STD("SetTimer", (u32, u32 id, u32, u32) { return id; });
    STD("KillTimer", (u32, u32) -> u32 { return 1; });
    STD("MessageBoxW", (u32, u32 t, u32 c, u32 kind) -> u32 { return logf_("message: %s: %s\n", utf8(c).c_str(), utf8(t).c_str()), 1; });
    STD("ImmAssociateContext", (u32, u32) -> u32 { return 0; });
    STD("17", () {}); // InitCommonControls
    STD("OpenClipboard", (u32) -> u32 { return 0; });
    STD("joyGetNumDevs", () -> u32 { return 0; });
    STD("joyGetDevCapsA", (u32, u32, u32) -> u32 { return 165; });
    STD("joyGetPosEx", (u32, u32) -> u32 { return 167; });
    STD("PlaySoundW", (u32, u32, u32) -> u32 { return 1; });
    // drawing by Windows itself: only asked for, never seen
    STD("GetDeviceCaps", (u32, u32 what) -> u32 { return what == 12 ? 32 : what == 8 ? 1920 : what == 10 ? 1080 : what == 14 ? 1 : 0; });
    STD("CreateCompatibleDC", (u32) -> u32 { return 0x501; });
    STD("DeleteDC", (u32) -> u32 { return 1; });
    STD("SelectObject", (u32, u32) -> u32 { return 0x502; });
    STD("DeleteObject", (u32) -> u32 { return 1; });
    STD("GetStockObject", (u32) -> u32 { return 0x503; });
    STD("CreateSolidBrush", (u32) -> u32 { return 0x504; });
    STD("CreatePatternBrush", (u32) -> u32 { return 0x504; });
    STD("CreatePen", (u32, u32, u32) -> u32 { return 0x505; });
    STD("CreateBitmap", (u32, u32, u32, u32, u32) -> u32 { return 0x506; });
    STD("CreateDIBitmap", (u32, u32, u32, u32, u32, u32) -> u32 { return 0x506; });
    BOTH("CreateFont", (u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32, u32) -> u32 { return 0x507; });
    STD("SetTextColor", (u32, u32) -> u32 { return 0; });
    STD("SetBkMode", (u32, u32) -> u32 { return 0; });
    STD("SetBkColor", (u32, u32) -> u32 { return 0; });
    STD("BitBlt", (u32, u32, u32, u32, u32, u32, u32, u32, u32) -> u32 { return 1; });
}
