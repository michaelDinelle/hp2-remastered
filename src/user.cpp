// USER32.dll and GDI32.dll: only what the engine's one window needs. SDL has the real window, keyboard and mouse.
#include "rt.h"
#include "video.h"
#include "script.h"
#include "menu.h"
#include "touch.h"
#include "aim.h"
#include "first.h"
#include <future>
#include <deque>
#include <functional>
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

static std::future<void> sound_awake;
void sound_ready() {
    if (sound_awake.valid()) sound_awake.wait();
}
void make_window(int w, int h) {
    if (window) return;
    if (hidden) SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
    if (hidden) SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"); // tests are never heard. Not by setenv: SDL has read the environment by now
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD)) fatal("no video: %s", SDL_GetError());
    if (!PAD) sound_awake = std::async(std::launch::async, [] { SDL_InitSubSystem(SDL_INIT_AUDIO); }); // the system's sound service takes its time
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, PAD ? 3 : 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, PAD ? 0 : 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, PAD ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
    if (!PAD) SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    if (getenv("COS_SLOW")) SDL_GL_SetAttribute(SDL_GL_ACCELERATED_VISUAL, 0); // the same painter as in a simulator, for tests
    if (PAD) SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight"), SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "1"); // the bar below hides, and one swipe still leaves; "2" would ask for two
    w = 1280, h = 720;
    if (const char *s = getenv("COS_SHAPE")) sscanf(s, "%dx%d", &w, &h);
    else if (SDL_Rect r; !hidden && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &r)) { // a wide window, most of the screen
        h = SDL_min(r.h * .85, r.w * .85 * 9 / 16), w = h * 16 / 9;
    }
    window = SDL_CreateWindow(GAME_TITLE, w, h,
                              SDL_WINDOW_OPENGL | (TARGET_OS_SIMULATOR ? 0 : SDL_WINDOW_HIGH_PIXEL_DENSITY) | /* simulators paint every point on the processor */ (hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE) | (PAD ? SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS : 0));
    if (!window) fatal("no window: %s", SDL_GetError());
    if (!PAD) SDL_StartTextInput(window); // there it would bring up the keyboard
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
void leave() { leaving = true; }
static bool to_menu(int v, bool on) {
    if (!menu_open()) return false;
    if (!on) return true;
    if (menu_grab(v)) return true;
    static const int keys[][2] = {{38, M_UP}, {40, M_DOWN}, {37, M_LEFT}, {39, M_RIGHT}, {'W', M_UP}, {'S', M_DOWN}, {'A', M_LEFT}, {'D', M_RIGHT},
                                  {13, M_OK}, {32, M_OK}, {27, M_BACK}, {8, M_BACK}, {9, M_NEXT}, {'E', M_NEXT}, {'Q', M_PREV}, {33, M_PREV}, {34, M_NEXT}, {46, M_DELETE}};
    for (auto &k : keys)
        if (k[0] == v) menu_press((MenuKey)k[1]);
    return true;
}
bool game_menu_open() { return flag(book(), "bIsOpen"); }
bool shopping() { return flag(console(), "bVendorBar"); }
bool flying() { return is_a(player(), "BroomHarry"); }
bool dueling() { return player() && flag(player(), "bInDuelingMode"); }
bool learning() { return obj(obj(player(), "myHUD"), "managerSpellLesson"); }
static void button(int which, bool on);
static void move(double x, double y);
static std::deque<std::pair<u64, int>> soon; // things to let go of in a moment
static void press_for_a_moment(int which) { button(which, true), soon.push_back({now_ns() + 60000000, which}); }
static void key(int v, bool on);
bool scene_on();
void tap_key(int v) { key(v, true), soon.push_back({now_ns() + 90000000, 1000 + v}); } // the game looks once a picture: a key must stay down for some

// The game's own menus know only the mouse: arrows carry its pointer to the next button that way, Enter presses.
static bool in_book(int v, bool on) {
    if (menu_open() || !game_menu_open()) return false;
    if (HP == 1 && story_open() && (v == 13 || v == 32 || v == 27 || v == 39 || v == 'D')) return on ? story_next(v == 27), true : true;
    static const int ways[][3] = {{38, 0, -1}, {40, 0, 1}, {37, -1, 0}, {39, 1, 0}, {'W', 0, -1}, {'S', 0, 1}, {'A', -1, 0}, {'D', 1, 0}};
    if (v == 13 || v == 32) return on ? press_for_a_moment(0), true : true;
    for (auto &w : ways) {
        if (w[0] != v) continue;
        if (!on) return true;
        struct Spot {
            float x, y;
        };
        std::vector<Spot> spots;
        u32 root = obj(console(), "Root"), only = 0;
        std::function<void(u32, float, float, bool)> look = [&](u32 p, float x, float y, bool in) {
            for (u32 c = obj(p, "FirstChildWindow"); c; c = obj(c, "NextSiblingWindow")) {
                if (!flag(c, "bWindowVisible")) continue;
                float cx = x + real(c, "WinLeft"), cy = y + real(c, "WinTop"), cw = real(c, "WinWidth"), ch = real(c, "WinHeight");
                bool box = is_a(c, "HPMessageBox");
                if (box && !only) only = c, spots.clear();
                if ((in || box) == (only != 0) && (is_a(c, "UWindowButton") || is_a(c, "HPMenuOptionCombo") || is_a(c, "UWindowHSliderControl") || is_a(c, "UWindowCheckbox")) && cw > 8 && cw < 400)
                    spots.push_back({cx + cw / 2, cy + ch / 2});
                look(c, cx, cy, in || box);
            }
        };
        look(root, (width - 640) / 2.f, 0, false);
        float best = 1e9, bx = 0, by = 0;
        bool among = !only; // a question has just appeared: go to it, from wherever the pointer is
        for (Spot &s : spots) among |= fabsf(s.x - (float)mouse_x) < 40 && fabsf(s.y - (float)mouse_y) < 14;
        if (!among && !spots.empty()) return move(spots.back().x, spots.back().y), true;
        for (Spot &s : spots) {
            float dx = s.x - (float)mouse_x, dy = s.y - (float)mouse_y, along = dx * w[1] + dy * w[2], across = fabsf(dx * w[2]) + fabsf(dy * w[1]);
            if (along < 6) continue;
            if (float d = along + across * 2.2f; d < best) best = d, bx = s.x, by = s.y;
        }
        if (best < 1e9) move(bx, by);
        return true;
    }
    return false;
}
static void answer(bool yes) { // to someone who sells: their two buttons, as the game lays them out
    static u32 bar;
    each_object([&](u32 o) { if (is_a(o, "VendorManager") && obj(o, "Vendor")) bar = o; });
    u32 result = bar ? run(bar, "GetVendorBarX", {{"Canvas", obj(bar, "VendorCanvas")}}) : 0;
    float x, k = 1; // everything there grows with the height: 480 lines
    memcpy(&x, &result, 4);
    move(x + (246 + 46) * k, 20 + (yes ? 32 : 66) * k);
    press_for_a_moment(0);
}
static void key(int v, bool on) {
    if (!v || ((to_menu(v, on) || in_book(v, on)) && !down[v])) return;
    static int sent[256];
    if (on) {
        sent[v] = v;
        static const int as_arrows[][2] = {{'W', 38}, {'S', 40}, {'A', 37}, {'D', 39}}; // where the game knows only those
        if (flying() || learning())
            for (auto &a : as_arrows)
                if (v == a[0]) sent[v] = a[1];
        if (shopping() && (v == 13 || v == 27)) return answer(v == 13);
    }
    if (HP == 1 && v == 13 && scene_on()) { // Enter ends a scene
        if (on) first_skip();
        return;
    }
    if (HP == 1 && v == 27 && player() && !flag(book(), "bInEndGame")) { // Esc: our pause, not the game's
        if (on) open_pause();
        return;
    }
    if (sent[v]) v = sent[v];
    bool was = down[v];
    down[v] = on;
    if (on || was) post(focus, on ? WM_KEYDOWN : WM_KEYUP, v, on ? 1 | (was ? 1u << 30 : 0) : 0xc0000001);
}
static void button(int which, bool on) { // 0 left, 1 right, 2 middle
    if (menu_open()) {
        static const int g[] = {1, 2, 4};
        if (on && menu_grab(g[which])) return;
        if (which == 0) menu_click(on);
        if (which == 1 && on) menu_press(M_BACK);
        if (on || !down[g[which]]) return;
    }
    if (HP == 1 && story_open()) {
        if (on && which == 0) story_next(false);
        return;
    }
    static const int v[] = {1, 2, 4}, m[] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN};
    down[v[which]] = on;
    post(main_wnd, m[which] + !on, buttons(), pack((int)mouse_x, (int)mouse_y));
}
static bool mouse_moved, by_pad;
static void move(double x, double y) {
    mouse_x = x, mouse_y = y, mouse_moved = true;
    if (menu_open()) return menu_pointer((float)x, (float)y);
    if (!queue.empty() && queue.back().msg == WM_MOUSEMOVE) queue.pop_back();
    post(main_wnd, WM_MOUSEMOVE, buttons(), pack((int)mouse_x, (int)mouse_y));
}

// COS_SCRIPT=file: input for tests. Lines "milliseconds command": key V, press V, release V, click, mouse DX DY,
// at X Y, text ..., exec CONSOLE COMMAND, shot FILE, quit
static void pad_button(int b, bool on);
static void script() {
    static FILE *f = getenv("COS_SCRIPT") ? fopen(getenv("COS_SCRIPT"), "r") : nullptr;
    static char line[512];
    static long when = -1;
    static u64 start = now_ns();
    static std::deque<std::pair<u64, int>> up;
    static u64 waits; // for a spell lesson to want something drawn: the clock stands still
    if (waits && !tracing()) return;
    if (waits) start += now_ns() - waits, waits = 0;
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
        if (!strcmp(c, "await")) return void(waits = now_ns());
        if (!strcmp(c, "key")) key(x, true), up.push_back({t + 80000000, x});
        else if (!strcmp(c, "press")) key(x, true);
        else if (!strcmp(c, "release")) key(x, false);
        else if (!strcmp(c, "click")) button(x, true), up.push_back({t + 80000000, -x - 1});
        else if (!strcmp(c, "hold") || !strcmp(c, "let")) button(x, *c == 'h');
        else if (!strcmp(c, "mouse")) play_look(x, y);
        else if (!strcmp(c, "at")) move(x, y);
        else if (!strcmp(c, "text")) for (; *a; a++) post(focus, WM_CHAR, *a, 1);
        else if (!strcmp(c, "exec")) console(a);
        else if (!strcmp(c, "run")) run(player(), a);
        else if (!strcmp(c, "names")) // by which the things of a level call each other
            each_actor([](u32 o) {
                for (auto f : {"Tag", "Event", "Group"})
                    if (!name_lives(var(o, f))) logf_("FREED %s %s\n", name_of(o).c_str(), f);
                logf_("NAMES %s %s %s %s\n", name_of(o).c_str(), name_at(var(o, "Tag")).c_str(), name_at(var(o, "Event")).c_str(), name_at(var(o, "Group")).c_str()); });
        else if (!strcmp(c, "give")) { // give StatusGroupPotions StatusItemWiggenwell 3
            char group[64] = {}, item[64] = {};
            sscanf(a, "%63s %63s %d", group, item, &x);
            run(obj(player(), "managerStatus"), "IncrementCount", {{"classGroup", find_object("Class", group)}, {"classItem", find_object("Class", item)}, {"nNum", (u32)x}});
        }
        else if (!strcmp(c, "look")) { extern void original_look(bool); original_look(atoi(a)); } // look 1: as in 2001
        else if (!strcmp(c, "pick")) { extern float pick[2]; if (sscanf(a, "%f %f", pick, pick + 1) < 2) pick[0] = -1; }
        else if (!strcmp(c, "cam")) view.on = sscanf(a, "%f %f %f %d %d %f", &view.at[0], &view.at[1], &view.at[2], &view.turn[0], &view.turn[1], &view.angle) > 2;
        else if (!strcmp(c, "where")) {
            u32 p = var(player(), "Location"), r = var(player(), "Rotation");
            u32 cam = obj(player(), "Cam"), now = cam ? var(cam, HP == 2 ? "rCurrRotation" : "Rotation") : r, to = cam && HP == 2 ? var(cam, "rDestRotation") : now;
            logf_("%u ms harry at %.1f %.1f %.1f turned %d %d; camera %d %d, wants %d %d; %s %s, body %s, scale %.2f\n", ticks(), F32(p), F32(p + 4), F32(p + 8), M32(r), (s16)M32(r + 4), M32(now), M32(now + 4), M32(to), M32(to + 4), name_of(class_of(player())).c_str(), name_of(player()).c_str(), name_of(obj(player(), "Mesh")).c_str(), real(player(), "DrawScale"));
        }
        else if (!strcmp(c, "list")) each_object([&](u32 o) { if (!is_a(o, a)) return;
            u32 p = var(o, "Location");
            logf_("%s %s%s at %.0f %.0f %.0f sells %d\n", name_of(class_of(o)).c_str(), name_of(o).c_str(), flag(o, "bHidden") ? " unseen" : "", p ? F32(p) : 0, p ? F32(p + 4) : 0, p ? F32(p + 8) : 0, var(o, "CharacterSells") ? M8(var(o, "CharacterSells")) : 0);
        });
        else if (!strcmp(c, "wear") || !strcmp(c, "place")) { // wear Draco Malfoid.MalfoidMesh; place Draco X Y Z YAW
            char who[64] = {}, mesh[64] = {};
            float p[3] = {};
            int yaw = 0;
            sscanf(a, "%63s %63s", who, mesh), sscanf(a, "%*s %f %f %f %d", p, p + 1, p + 2, &yaw);
            u32 m = *c == 'w' ? load_object("SkeletalMesh", mesh) : 0;
            std::vector<u32> all;
            each_object([&](u32 o) { if (is_a(o, who) && var(o, "Location") && obj(o, "XLevel") == obj(player(), "XLevel") && !flag(o, "bHidden")) all.push_back(o); });
            logf_("%s: %d of them, mesh %x\n", who, (int)all.size(), m);
            for (u32 o : all)
                if (m) {
                    M32(var(o, "Mesh")) = m;
                    M8(var(o, "AmbientGlow")) = 65; // as the main characters have it
                    for (u32 k = 0; k < 8; k++) M32(var(o, "MultiSkins") + 4 * k) = 0;
                }
                else {
                    guest_call(export_addr("Engine", "?FarMoveActor@ULevel@@UAEHPAVAActor@@VFVector@@HH@Z"), {o, *(u32 *)p, *(u32 *)(p + 1), *(u32 *)(p + 2), 0, 1}, M32(var(o, "XLevel")));
                    M32(var(o, "Rotation") + 4) = yaw, M32(var(o, "DesiredRotation") + 4) = yaw;
                    break; // one of them is enough
                }
        }
        else if (!strcmp(c, "moves")) { // moves HarryPotter.skdracoAnims: all there are in it
            u32 m = load_object("Animation", a), all = export_addr("Core", "?Names@FName@@0V?$TArray@PAUFNameEntry@@@@A"), find = export_addr("Engine", "?GetAnimSeq@UAnimation@@UAEPAUFMeshAnimSeq@@VFName@@@Z");
            logf_("moves of %s:", a);
            for (u32 i = 0; m && i < M32(all + 4); i++) // of every word the engine knows
                if (u32 w = M32(M32(all) + 4 * i); w && guest_call(find, {w}, m)) logf_(" %s", utf8(w + 0xc).c_str());
            logf_("\n");
        }
        else if (!strcmp(c, "can")) { // can Draco Walk: does he know this move?
            char who[64] = {}, what[64] = {};
            sscanf(a, "%63s %63s", who, what);
            bool said = false;
            each_object([&](u32 o) { if (!said && is_a(o, who) && obj(o, "XLevel") == obj(player(), "XLevel")) said = true, logf_("can %s %s %d\n", who, what, run(o, "HasAnim", {{"Sequence", fname(what)}})); });
        }
        else if (!strcmp(c, "act")) { // act Draco Walk: all of them, again and again
            char who[64] = {}, what[64] = {};
            sscanf(a, "%63s %63s", who, what);
            each_object([&](u32 o) { if (is_a(o, who) && obj(o, "XLevel") == obj(player(), "XLevel")) run(o, "GotoState", {{"NewState", fname("None")}}), run(o, "LoopAnim", {{"Sequence", fname(what)}, {"Rate", 0x3f800000}}); });
        }
        else if (!strcmp(c, "hush")) each_object([&](u32 o) { // whatever scene is running ends, and none begins by itself
            if (!is_a(o, "CutScene") || obj(o, "XLevel") != obj(player(), "XLevel")) return;
            if (flag(o, "bPlaying")) run(o, "ForceFinish");
            if (u32 n = var(o, "nPlayedCount")) M32(n) = 1, set_flag(o, "bPlayOnce", true); // the second game
        });
        else if (!strcmp(c, "scene") && HP == 1) each_object([&](u32 o) { // scene CutScene1
            if (name_of(o) == a && obj(o, "XLevel") == obj(player(), "XLevel")) run(o, "StartPlaying");
        });
        else if (!strcmp(c, "scene")) each_object([&](u32 o) { // scene 00309QuidditchSlyInter: that one begins
            if (is_a(o, "CutScene") && obj(o, "XLevel") == obj(player(), "XLevel") && !strcasecmp(text(o, "FileName").c_str(), a)) M32(var(o, "nPlayedCount")) = 0, run(o, "Play");
        });
        else if (!strcmp(c, "menu")) {
            extern void menu_tell();
            menu_tell();
        }
        else if (!strcmp(c, "state")) { // state Director GameCutScene: what every one of that class does now
            char who[64] = {}, what[64] = {};
            sscanf(a, "%63s %63s", who, what);
            each_object([&](u32 o) { if (is_a(o, who) && obj(o, "XLevel") == obj(player(), "XLevel")) run(o, "GotoState", {{"NewState", fname(what)}}); });
        }
        else if (!strcmp(c, "order")) run(player(), "ConsoleCommand", {{"Command", 0, a}}); // order SaveGame 0: what one could type into the console
        else if (!strcmp(c, "mood")) { // mood 0: Malfoid is angry; 1 shocked, 2 smug, 3 disgusted, -1 herself again
            extern void malfoid_mood(int);
            malfoid_mood(atoi(a));
        }
        else if (!strcmp(c, "take")) take(a);
        else if (!strcmp(c, "cut")) take(nullptr);
        else if (!strcmp(c, "pad")) pad_button(atoi(a), strchr(a, ' ') && atoi(strchr(a, ' '))); // a controller's button and 1 or 0
        else if (!strcmp(c, "aim")) { // what a spell could hit: from here, or "aim all" in this level
            void aim_report(), aim_all();
            *a ? aim_all() : aim_report();
        }
        else if (!strcmp(c, "show")) { // show console bNoDrawWorld: a variable, as a number, a yes or no, and a word
            char who[64] = {}, what[64] = {};
            sscanf(a, "%63s %63s", who, what);
            u32 h = player(), o = !strcmp(who, "console") ? ::console() : !strcmp(who, "book") ? book() : !strcmp(who, "hud") ? obj(h, "myHUD") : !strcmp(who, "level") ? obj(h, "Level") : !strcmp(who, "cam") ? obj(h, "Cam") : h, v = var(o, what);
            logf_("show %s.%s: %d %.3f %s %s, state %x\n", name_of(o).c_str(), what, v ? M32(v) : 0, v ? F32(v) : 0, flag(o, what) ? "yes" : "no", v && M32(v) > 0x10000 && M32(v) < 0x7fff0000 && M32(M32(v) + 0x24) ? name_of(M32(v)).c_str() : "", state_of(o));
        }
        else if (!strcmp(c, "shape")) each_actor([](u32 l) { // what a spell lesson wants drawn, in the picture
            if (!is_a(l, "SpellLearnTrigger") || !obj(l, "SpellGesture")) return;
            u32 p = var(obj(l, "SpellGesture"), "Points");
            float k = .8f * width / 2.f / tanf(last_angle * (float)M_PI / 360);
            logf_("shape:");
            for (u32 i = 0; i < M32(p + 4); i++) logf_(" %.1f,%.1f", width / 2.f + (F32(M32(p) + 12 * i) - .5f) * k, 240 - (.5f - F32(M32(p) + 12 * i + 4)) * k);
            logf_("\n");
        });
        else if (!strcmp(c, "crash")) M32(0) = 1; // to see whether the report is good
        else if (!strcmp(c, "chapter")) { // chapter GSTATE070 Grounds_hub.unr: go there as the story does
            char st[32] = {}, map[64] = {};
            sscanf(a, "%31s %63s", st, map);
            run(player(), "SetGameState", {{"strNewGameState", 0, st}});
            run(player(), "LoadLevel", {{"LevelName", 0, map}});
        } else if (!strcmp(c, "go")) { // Harry to X Y Z, looking to YAW
            float p[3] = {};
            int yaw = 0;
            sscanf(a, "%f %f %f %d", p, p + 1, p + 2, &yaw);
            u32 h = player(), to = export_addr("Engine", "?FarMoveActor@ULevel@@UAEHPAVAActor@@VFVector@@HH@Z");
            guest_call(to, {h, *(u32 *)p, *(u32 *)(p + 1), *(u32 *)(p + 2), 0, 1}, M32(var(h, "XLevel")));
            M32(var(h, "Rotation") + 4) = yaw;
            M32(var(h, "ViewRotation") + 4) = yaw;
            if (u32 cam = obj(h, "Cam"); HP == 2 && cam) M32(var(cam, "rDestRotation") + 4) = yaw;
            if constexpr (HP == 1) first_face(yaw);
        }
        else if (!strcmp(c, "remove")) { // remove Doxie1: every one of that class, out of memory too, as the engine does after a fight
            u32 here = obj(player(), "XLevel");
            each_actor([&](u32 o) { if (is_a(o, a)) guest_call(export_addr("Engine", "?DestroyActor@ULevel@@UAEHPAVAActor@@H@Z"), {o, 0}, here); });
            guest_call(export_addr("Engine", "?CleanupDestroyed@ULevel@@UAEXH@Z"), {1}, here);
        }
        else if (!strcmp(c, "wake")) each_actor([&](u32 o) { if (is_a(o, a)) run(o, "Trigger", {{"Other", player()}, {"EventInstigator", player()}}); }); // wake Doxie1
        else if (!strcmp(c, "hit")) { // hit Doxie1 HPBase.spellFlip: a spell reaches every one of that class
            char who[64] = {}, spell[64] = {};
            sscanf(a, "%63s %63s", who, spell);
            u32 here = obj(player(), "XLevel"), at = var(player(), "Location"), s = guest_call(export_addr("Engine", "?SpawnActor@ULevel@@UAEPAVAActor@@PAVUClass@@VFName@@PAV2@PAVAPawn@@VFVector@@VFRotator@@2HH@Z"), {load_object("Class", spell), 0, player(), player(), M32(at), M32(at + 4), M32(at + 8), 0, 0, 0, 0, 1, 0}, here);
            logf_("%s conjured\n", s ? name_of(s).c_str() : "nothing");
            if (s) each_actor([&](u32 o) { if (is_a(o, who)) logf_("%s is hit: %d\n", name_of(o).c_str(), run(o, "TakeSpellEffect", {{"Spell", s}})); });
        }
        else if (!strcmp(c, "pull")) each_actor([&](u32 o) { if (!strcasecmp(name_at(var(o, "Tag")).c_str(), a)) run(o, "Trigger", {{"Other", player()}, {"EventInstigator", player()}}); }); // pull GargoylePlatforms4: that event happens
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
        else if (!strcmp(c, "down") || !strcmp(c, "drag") || !strcmp(c, "up")) { // a finger: which, x, y
            SDL_Event f = {};
            float fx = 0, fy = 0;
            int id = 0;
            sscanf(a, "%d %f %f", &id, &fx, &fy);
            f.type = *c == 'u' ? SDL_EVENT_FINGER_UP : c[1] == 'o' ? SDL_EVENT_FINGER_DOWN : SDL_EVENT_FINGER_MOTION;
            f.tfinger.fingerID = id + 1, f.tfinger.x = fx / width, f.tfinger.y = fy / 480;
            touch_event(f);
        } else if (!strcmp(c, "shot")) screenshot(a);
        else if (!strcmp(c, "quit")) leaving = true;
    }
}

void play_key(int v, bool on) { key(v, on); }
void play_button(int which, bool on) { button(which, on); }
// A stick points anywhere, the keys only eight ways: they start and stop Harry, and then the stick says where exactly.
static float stick_x, stick_y;
static bool by_thumb;
void play_stick(float x, float y) {
    static bool down_now[4];
    static const int keys[] = {'W', 'S', 'D', 'A'};
    float l = hypotf(x, y);
    bool go = l > .22f, want[4] = {go && y > .38f * l, go && -y > .38f * l, go && x > .38f * l, go && -x > .38f * l};
    for (int i = 0; i < 4; i++)
        if (want[i] != down_now[i]) key(keys[i], down_now[i] = want[i]);
    stick_x = go ? x / l : 0, stick_y = go ? y / l : 0, by_thumb = touch;
}
bool play_way(float &x, float &y) { return x = stick_x, y = stick_y, x || y; }
void init_steps() {
    init_aim();
    if constexpr (HP == 2) hook("PlayerInput", "harry", [](Call &k) {
        k.go();
        if ((!stick_x && !stick_y) || flying() || dueling()) return;
        u32 ahead = var(k.self, "aForward"), side = var(k.self, "aStrafe");
        float much = SDL_max(fabsf(F32(ahead)), fabsf(F32(side)));
        F32(ahead) = much * stick_y, F32(side) = much * stick_x;
        // With one thumb the view comes round by itself, or Harry would go sideways for ever.
        if (u32 cam = obj(k.self, "Cam"); by_thumb && much > 0 && settings.center && !looking() && !aiming() && cam && M8(var(cam, "CameraMode")) == 3)
            M32(var(cam, "rDestRotation") + 4) += (s32)(stick_x * (stick_y < -.5f ? .35f : 1) * 62 * step_seconds * 65536 / 360);
    });
}
void play_look(float dx, float dy) { // the hand turns the view
    if (HP == 1 && tracing()) return trace_by(dx * (.25f + .75f * settings.speed), dy * (.25f + .75f * settings.speed));
    if (aiming()) aim_moved();
    if (HP == 1 && !menu_open() && first_free()) first_look(dx, dy);
    else move(mouse_x + dx, mouse_y + dy);
}
void play_point(float x, float y) { move(x, y); }
bool scene_on() { // a scene has the camera, and the player has none of Harry
    u32 h = player();
    if (!h || menu_open()) return false;
    return skipping() || flag(h, "bIsCaptured") || film_borders();
}
// A controller plays the keys and the mouse.
static SDL_Gamepad *pad;
static void pad_button(int b, bool on) {
    by_pad = true;
    bool menu = menu_open() || game_menu_open() || shopping();
    switch (b) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return key(38, on);
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return key(40, on);
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return key(37, on);
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return key(39, on);
    case SDL_GAMEPAD_BUTTON_SOUTH: return menu ? key(13, on) : button(1, on); // jump
    case SDL_GAMEPAD_BUTTON_EAST: return key(menu ? 27 : 13, on);              // back, or skip a scene
    case SDL_GAMEPAD_BUTTON_WEST: return button(0, on);                        // cast
    case SDL_GAMEPAD_BUTTON_NORTH: return key(menu_open() ? 46 : HP == 2 ? 'Q' : 32, on); // potion; delete
    case SDL_GAMEPAD_BUTTON_START: return key(27, on);
    case SDL_GAMEPAD_BUTTON_BACK: return key(9, on); // map
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return menu_open() ? key('Q', on) : key(32, on);
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return menu_open() ? key('E', on) : button(0, on);
    }
}
static void pad_sticks() {
    if (!pad) return;
    static u64 last = now_ns();
    static bool trigger, pushed;
    float dt = SDL_min((now_ns() - last) / 1e9f, .05f);
    last = now_ns();
    auto axis = [](SDL_GamepadAxis a) { float v = SDL_GetGamepadAxis(pad, a) / 32767.f; return fabsf(v) < .18f ? 0 : (v - copysignf(.18f, v)) / .82f; };
    float x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = -axis(SDL_GAMEPAD_AXIS_LEFTY), u = axis(SDL_GAMEPAD_AXIS_RIGHTX), v = axis(SDL_GAMEPAD_AXIS_RIGHTY);
    if (bool p = x || y; p || pushed) play_stick(x, y), pushed = p;
    if (bool t = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 9000; t != trigger) button(0, trigger = t);
    if ((u || v) && !menu_open()) play_look(u * fabsf(u) * 1100 * dt, v * fabsf(v) * 750 * dt);
}
static bool away;
static bool over_window(float &x, float &y) { // asks the screen: SDL knows of no mouse in the window until it moves
    float gx, gy;
    int left = 0, top = 0, w = 0, h = 0;
    SDL_GetGlobalMouseState(&gx, &gy), SDL_GetWindowPosition(window, &left, &top), SDL_GetWindowSize(window, &w, &h);
    x = gx - left, y = gy - top;
    bool in = x >= 0 && y >= 0 && x < w && y < h;
    to_picture(x, y);
    return in;
}
bool pad_used() { return by_pad; }
bool pointer(float &x, float &y) {
    bool here = hidden ? mouse_moved : over_window(x, y); // in tests nothing points until a script does
    x = (float)mouse_x, y = (float)mouse_y;
    return here && !touch && !by_pad && !away;
}
static void mouse_mode() { // the pointer belongs to Harry's eyes while he walks, and to the player in every menu
    static int was = -1;
    if (hidden || !window) return;
    int want = away ? 0 : menu_open() || shopping() || game_menu_open() ? 1 : capture ? 2 : 0;
    if (float x, y; want == 1 && was == 1 && !mouse_moved && over_window(x, y)) mouse_x = x, mouse_y = y; // it lies where it lies
    if (want == was) return;
    was = want, mouse_moved = false;
    SDL_SetWindowRelativeMouseMode(window, want == 2);
    want ? SDL_HideCursor() : SDL_ShowCursor(); // every menu has the game's wand for a pointer
}
bool asleep() { return away; } // another window is in front: the game stands still

static void pump() {
    script();
    check_shape();
    mouse_mode();
    pad_sticks();
    touch_frame();
    while (!soon.empty() && soon.front().first < now_ns()) {
        int b = soon.front().second;
        soon.pop_front(), b >= 1000 ? key(b - 1000, false) : button(b, false);
    }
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
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED:
        case SDL_EVENT_FINGER_MOTION: touch_event(e); break;
        case SDL_EVENT_MOUSE_MOTION: {
            if (e.motion.which == SDL_TOUCH_MOUSEID) break;
            by_pad = false;
            float x = e.motion.x, y = e.motion.y;
            to_picture(x, y);
            if (SDL_GetWindowRelativeMouseMode(window)) play_look(e.motion.xrel, e.motion.yrel);
            else move(x, y);
            break;
        }
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.which == SDL_TOUCH_MOUSEID) break;
            if (!mouse_moved) move(mouse_x, mouse_y);
            if (e.button.button <= 3) button(e.button.button == 1 ? 0 : e.button.button == 3 ? 1 : 2, e.button.down);
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (menu_open()) {
                menu_wheel(e.wheel.y);
                break;
            }
            post(main_wnd, WM_MOUSEWHEEL, (u32)((int)(e.wheel.y * 120) << 16), pack((int)mouse_x, (int)mouse_y));
            break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!pad) pad = SDL_OpenGamepad(e.gdevice.which), logf_("controller: %s\n", SDL_GetGamepadName(pad));
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (pad && SDL_GetGamepadID(pad) == e.gdevice.which) SDL_CloseGamepad(pad), pad = nullptr;
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: pad_button(e.gbutton.button, e.gbutton.down); break;
        case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: window_is(e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN); break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: away = false; break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            away = !hidden;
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
        return std::exchange(capture, h);
    });
    STD("ReleaseCapture", () -> u32 {
        return capture = 0, 1;
    });
    STD("GetCapture", () { return capture; });
    STD("ClipCursor", (u32) -> u32 { return 1; });
    STD("ShowCursor", (u32 on) -> u32 {
        static int n = 0;
        n += on ? 1 : -1;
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
    STD("RegisterHotKey", (u32, u32, u32, u32) -> u32 { return 1; });
    STD("UnregisterHotKey", (u32, u32) -> u32 { return 1; });
    BOTH("PostThreadMessage", (u32, u32, u32, u32) -> u32 { return 1; });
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
