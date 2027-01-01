#include "touch.h"
#include "aim.h"
#include "first.h"
#include "menu.h"
#include "script.h"
#include "ui.h"
#include "video.h"
#include <algorithm>
#include <deque>
#include <math.h>
#include <vector>

bool touch = PAD || (getenv("COS_TOUCH") && atoi(getenv("COS_TOUCH")));
enum { B_CAST, B_JUMP, B_POTION, B_MENU, B_MAP, BUTTONS };
enum { LOOK = -1, STICK = -2, POINT = -3, IDLE = -4, TRACE = -5 };
struct Button {
    float x, y, r;
    bool down;
    const char *picture;
    float u, v; // how much of the picture is the medallion
};
static Button b[BUTTONS] = {{0, 0, 0, false, HP == 1 ? "wand.png" : "HP2_Menu.Icons.HP2MenuWizardDuel", 1, 1}, {0, 0, 0, false, "jump.png", 1, 1},
                            {0, 0, 0, false, "HP2_Menu.Icons.HP2WiggenwellPotion", 1, 1}, {0, 0, 0, false, HP == 1 ? "book.png" : "HP2_Menu.Icons.HP2CardFolio", HP == 1 ? 1 : .41f, HP == 1 ? 1 : .5f},
                            {0, 0, 0, false, "HP2_Menu.Icons.HP2Maps", 1, 1}};
static float stick_x, stick_y, stick_r, knob_x, knob_y;
static bool held;
struct Finger {
    SDL_FingerID id;
    int role;
    float x0, y0, x, y;
    u64 since;
    bool moved, slides = false;
};
static std::vector<Finger> fingers;
static std::deque<std::pair<u64, bool>> clicks;
static u64 skip_until;
static int potions; // how many Harry has
static struct {
    float x, y, w, h;
} skip;

static void push(const Finger &f) {
    float x = f.x - stick_x, y = f.y - stick_y, l = hypotf(x, y), k = l > stick_r ? stick_r / l : 1; // beyond the ring means all the way
    knob_x = x * k, knob_y = y * k;
    play_stick(knob_x / stick_r, -knob_y / stick_r);
}
static void press(int i, bool on, bool tapped = false) {
    b[i].down = on;
    if (HP == 1 && flying() && i <= B_JUMP) return play_button(i == B_CAST ? 1 : 0, on); // faster; slower
    if (i == B_CAST) on ? play_button(0, true) : aim_let(tapped);
    if (i == B_JUMP) play_button(1, on);
    if (i == B_POTION) play_key('Q', on);
    if (i == B_MAP) play_key(9, on);
    if (i == B_MENU && !on) tap_key(27);
}
static void let_go(const Finger &f) {
    if (f.role == STICK) held = false, knob_x = knob_y = 0, play_stick(0, 0);
    if (f.role == TRACE) play_button(0, false);
    if (f.role >= 0 && b[f.role].down) press(f.role, false, SDL_GetTicks() - f.since < 260 && !f.moved);
}
bool looking() { return std::any_of(fingers.begin(), fingers.end(), [](const Finger &f) { return f.role == LOOK && f.moved; }); }
static bool in_menu() { return menu_open() || game_menu_open() || shopping(); }
static bool on_skip(float x, float y) { return scene_on() && SDL_GetTicks() < skip_until && x > skip.x - 14 && y < skip.y + skip.h + 16; }
void touch_event(const SDL_Event &e) {
    int ww = 1, wh = 1;
    SDL_GetWindowSize(window, &ww, &wh);
    float x = e.tfinger.x * ww, y = e.tfinger.y * wh;
    to_picture(x, y);
    u64 now = SDL_GetTicks();
    touch = true;
    auto i = std::find_if(fingers.begin(), fingers.end(), [&](const Finger &f) { return f.id == e.tfinger.fingerID; });
    if (e.type == SDL_EVENT_FINGER_DOWN) {
        if (i != fingers.end()) return;
        int role = LOOK;
        auto taken = [&](int r) { return std::any_of(fingers.begin(), fingers.end(), [&](const Finger &f) { return f.role == r; }); };
        if (HP == 1 && story_open()) role = IDLE, x > skip.x - 14 && y < skip.y + skip.h + 16 ? tap_key(27) : tap_key(13);
        else if (HP == 1 && tracing()) role = TRACE, trace_at(x, y), play_button(0, true);
        else if (in_menu()) {
            role = POINT, play_point(x, y);
        } else if (scene_on()) {
            role = IDLE;
            if (on_skip(x, y)) tap_key(13);
            else skip_until = now + 3500;
        } else {
            float best = 1.25f;
            if (dueling() && x < inset_left + 74 && y > 170 && y < 376) { // the three spells on the left
                int v = '1' + (int)((y - 170) / 68.7f);
                tap_key(v), role = IDLE;
            }
            for (int k = 0; k < BUTTONS && role != IDLE; k++)
                if (float d = b[k].r > 0 ? hypotf(x - b[k].x, y - b[k].y) / b[k].r : 9; d < best && !taken(k)) best = d, role = k;
            if (role == LOOK && x < stick_x + 1.7f * stick_r && y > stick_y - 1.7f * stick_r && !taken(STICK)) role = STICK, held = true;
        }
        fingers.push_back({e.tfinger.fingerID, role, x, y, x, y, now, false});
        if (role == POINT && menu_open() && menu_slides()) fingers.back().slides = true, menu_click(true);
        if (role >= 0) press(role, true);
        if (role == STICK) push(fingers.back());
        return;
    }
    if (i == fingers.end()) return;
    Finger &f = *i;
    float dx = x - f.x, dy = y - f.y;
    if (e.type == SDL_EVENT_FINGER_MOTION) {
        bool list = f.role == POINT && menu_open() && !f.slides; // it moves the list, and chooses only when it did not
        if (list && f.moved) menu_scroll(-dy);
        if (f.role == POINT && !list) play_point(x, y);
        f.x = x, f.y = y, f.moved |= hypotf(x - f.x0, y - f.y0) > 8;
        if ((f.role == LOOK && f.moved) || f.role == B_CAST) play_look(dx * 3.4f, dy * 2.6f); // aim with the same thumb
        if (f.role == STICK) push(f);
        if (f.role == TRACE) trace_by(dx, dy);
        return;
    }
    if (f.role == POINT) {
        bool ours = menu_open() || f.slides; // asked before: a tap that closes our menu is not also one for the book under it
        if (menu_open() && !f.slides && !f.moved) menu_click(true);
        if (ours) menu_click(false);
        else if (!f.moved) clicks.push_back({now + 50, true}), clicks.push_back({now + 120, false}); // the book believes a click only where its pointer has been
    }
    if (f.role == LOOK && !f.moved && now - f.since < 320) aim_tap(x, y); // on a thing itself
    let_go(f);
    fingers.erase(i);
}
static void place();
void touch_frame() {
    u64 now = SDL_GetTicks();
    while (!clicks.empty() && clicks[0].first <= now) {
        bool d = clicks[0].second;
        clicks.pop_front(), play_button(0, d);
    }
    place();
    if (!touch) return;
    static bool was_menu, was_scene;
    if (in_menu() != was_menu || scene_on() != was_scene) { // another place: nothing stays pressed
        for (Finger &f : fingers) let_go(f), f.role = IDLE;
        if (scene_on() && !was_scene) skip_until = now + 5000;
        if (!in_menu() && !scene_on())
            for (Finger &f : fingers) // a thumb that waited on the stick has it at once
                if (!held && hypotf(f.x - stick_x, f.y - stick_y) < 1.3f * stick_r) f.role = STICK, held = true, push(f);
        was_menu = in_menu(), was_scene = scene_on();
    }
}
static void place() { // clear of notches, round corners and the home bar
    int ww = 1, wh = 1;
    SDL_GetWindowSize(window, &ww, &wh);
    SDL_Rect s = {0, 0, ww, wh};
    int l = 0, t = 0, r = 0, d = 0;
    static const char *pretend = getenv("COS_SAFE"); // left,top,right,bottom: as if there were a notch
    if (pretend && sscanf(pretend, "%d,%d,%d,%d", &l, &t, &r, &d) == 4) s = {l, t, ww - l - r, wh - t - d};
    else SDL_GetWindowSafeArea(window, &s);
    float k = 480.f / wh, inch = SDL_clamp(834.f / SDL_min(ww, wh), .8f, 2.2f); // smaller screens get larger controls
    float u = SDL_min(inch * .58f, .78f), L = SDL_max(s.x * k, 8.f), R = SDL_min((s.x + s.w) * k, width - 8.f), T = SDL_max(s.y * k, 8.f), B = SDL_min((s.y + s.h) * k, 472.f);
    inset_left = SDL_max(s.x * k, 0.f), inset_right = SDL_max(width - (s.x + s.w) * k, 0.f);
    auto put = [&](int i, float x, float y, float rad) { b[i].x = x, b[i].y = y, b[i].r = rad * u; };
    bool broom = flying(), duel = dueling();
    if (broom || (HP == 1 && obj(player(), "BossTarget"))) B -= 84; // the bars of the match, or of the duel, are below
    else if (SDL_min(ww, wh) > 600) B -= 46; // on a tablet thumbs rest higher than the corner
    if (duel) L += 118;
    put(B_CAST, R - 62 * u, B - 62 * u, 54);
    put(B_JUMP, R - 172 * u, B - 46 * u, 42);
    put(B_POTION, R - 46 * u, B - 172 * u, 33);
    put(B_MENU, R - 34 * u, T + 34 * u, 29);
    put(B_MAP, R - 106 * u, T + 34 * u, 29);
    if (static int n; HP == 2 && touch && player() && n++ % 15 == 0) potions = (int)run(obj(player(), "managerStatus"), "GetPotionCount");
    static float shown; // the potion's button is there when a potion is
    shown = SDL_clamp(shown + (potions > 0 ? 5 : -5) * step_seconds, 0.f, 1.f);
    b[B_POTION].r *= shown;
    for (int i : {B_JUMP, B_POTION, B_MAP}) b[i].r *= !(broom && !(HP == 1 && i == B_JUMP)) && !(duel && i != B_MAP);
    if constexpr (HP == 1) b[B_MAP].r = 0; // it has no maps
    stick_r = 72 * u, stick_x = L + 112 * u, stick_y = B - 98 * u;
    skip = {R - 100, T + 4, 96, 30}; // above: words are below
}
void touch_room(float &above, float &below) {
    bool here = touch && player() && !in_menu() && !scene_on();
    above = here ? b[B_MENU].y + b[B_MENU].r : 0;
    below = here ? 480 - (stick_y - stick_r * 1.1f) : 0;
}
void fingers_draw() {
    struct Mark {
        float x, y, shown;
    };
    static std::vector<std::pair<SDL_FingerID, Mark>> marks;
    for (auto &m : marks) m.second.shown -= step_seconds * 5;
    for (const Finger &f : fingers) {
        auto i = std::find_if(marks.begin(), marks.end(), [&](auto &m) { return m.first == f.id; });
        if (i == marks.end()) i = marks.insert(i, {f.id, {f.x, f.y, 0}});
        i->second = {f.x, f.y, SDL_min(1.f, SDL_max(i->second.shown, 0.f) + step_seconds * 15)};
    }
    extern const Picture &our_picture(const char *);
    for (auto &[id, m] : marks)
        if (float r = 23 + 9 * (1 - m.shown); m.shown > 0)
            for (float k : {1.f, .9f}) ui_picture(our_picture("dot.png"), m.x - r * k, m.y - r * k, 2 * r * k, 2 * r * k, (k < 1 ? 0xffffff00 : 0x20180c00) | (u32)(m.shown * (k < 1 ? 150 : 90)));
}
void touch_draw() {
    if (!touch) return;
    if (bool reads = HP == 1 && story_open(); reads || scene_on()) {
        if (reads || (SDL_GetTicks() < skip_until && !in_menu() && !skipping())) {
            ui_rect(skip.x, skip.y, skip.w, skip.h, 0xe3b25cff, 0x8d5c1eff), ui_rect(skip.x + 1.2f, skip.y + 1.2f, skip.w - 2.4f, skip.h - 2.4f, 0x2a2117f0, 0x17110af0), ui_text("Skip \u203a", 16, skip.x + skip.w / 2, skip.y + 20.5f, CENTER, 0xfbe7b0ff, 0xc8953eff, TITLE);
        }
        return;
    }
    if (in_menu() || in_class()) return;
    extern const Picture &our_picture(const char *);
    float r = stick_r * 1.09f, n = stick_r * .42f;
    ui_picture(our_picture("stick-ring.png"), stick_x - r, stick_y - r, 2 * r, 2 * r, held ? 0xffffffe0 : 0xffffff90);
    ui_picture(our_picture("stick-knob.png"), stick_x + knob_x - n, stick_y + knob_y - n, 2 * n, 2 * n, held ? 0xffffffff : 0xffffffb0);
    for (const Button &k : b) {
        if (k.r <= 0) continue;
        const char *n = k.picture;
        if (flying() && &k == &b[B_CAST]) n = HP == 1 ? "dash.png" : "HP2_Menu.Icons.HP2MenuQuidditch";
        if (flying() && &k == &b[B_JUMP]) n = "halt.png";
        bool own = strstr(n, ".png"); // a golden sign of ours
        const Picture &p = own ? our_picture(n) : picture(n);
        float s = k.r * (k.down ? .93f : 1);
        Color c = k.down ? 0xffffffff : 0xffffffc8;
        ui_picture(our_picture("medallion.png"), k.x - s, k.y - s, 2 * s, 2 * s, c);
        float q = own ? s * 1.16f : k.v < 1 ? s * 1.15f / k.v : s * 1.9f;
        ui_picture(p, k.x - q / 2 * k.u, k.y - q / 2 * k.v, q * k.u, q * k.v, c, 0, 0, k.u, k.v);
        if (&k == &b[B_POTION] && potions > 0) ui_text(std::to_string(potions), k.r * .72f, k.x + k.r * .72f, k.y + k.r * .98f, CENTER, 0xffffffff, 0xe8e0c8ff, BOLD);
    }
}
