// A picture as wide as the window: a wider lens, and everything flat in its place.
#include "native.h"
#include "script.h"
#include "touch.h"
#include "video.h"
#include "first.h"

float lens = 1; // the player's wish, from the options
static u32 find_canvas() {
    static u32 c;
    if (!c || class_of(c) == 0) c = find_object("Canvas", "Canvas0");
    return c;
}
static bool no_tiles;
static float border;                           // 0 no film borders, 1 all the way in
int shift_x; // how far flat pictures move to the right just now
std::string words[2]; // what is said in a scene, for this picture
std::string said;     // the same, until the next line
bool skipping() { return console() && flag(console(), HP == 1 ? "bFastForwardMode" : "bFastForwarding"); }
float since_skip() {
    static u64 began, ended = 0;
    static bool was;
    bool is = skipping();
    u64 now = now_ns();
    if (is != was) (is ? began : ended) = now, was = is;
    return is ? (now - began) / 1e9f : ended ? (now - ended) / -1e9f - .0001f : -1e6f;
}
bool hide_flat; // nothing flat at all: the title has its own
bool tiles_off() { return no_tiles || hide_flat; }
static bool border_drawn;
bool film_borders();
void wide_frame() { // a new picture begins
    if (!border_drawn) border = 0;
    border_drawn = false;
}

bool film_borders() { return border > .5f; }

// The lens. Unreal keeps the width and cuts the height; we keep the height. In scenes the game puts black borders over
// its 4:3 picture, and what is left has the form of today's screens: those we show whole, without borders. A lens that
// changes while one looks through it is felt as a lurch, so it waits for a cut; and the borders that come for a remark
// in passing leave it alone.
static bool tilting; // the game wants another tilt
static float tilt_to, tilt_pace;
static u64 hand_tilted; // when the hand last did
static float film; // 0 the lens of play, 1 that of scenes
static void choose_lens(u32 at, u32 turn) {
    static float was[3];
    static s32 turned[2];
    float dt = SDL_min(step_seconds, .1f), way = 0;
    for (int i = 0; i < 3; i++) way += (F32(at + 4 * i) - was[i]) * (F32(at + 4 * i) - was[i]), was[i] = F32(at + 4 * i);
    bool cut = way > 64 * 64;
    for (int i = 0; i < 2; i++) cut |= abs((s16)(M32(turn + 4 * i) - turned[i])) > 2200, turned[i] = M32(turn + 4 * i);
    u32 h = player(), cam = obj(h, "Cam"), scenes = obj(obj(h, "myHUD"), "managerCutScene");
    bool scene = HP == 1 ? flag(obj(h, "myHUD"), "bCutSceneMode") : cam && scenes && M8(var(cam, "CameraMode")) == 7 && flag(scenes, "bBothBordersActive");
    if (cut) film = scene;
    else if (!scene) film = SDL_max(0.f, film - dt / 1.2f); // it flies back to Harry
}
float last_angle;
void frame_size(Ctx *c) {
    u32 f = c->r[ECX], actor = obj(M32(f), "Actor"), at = actor ? var(actor, "FovAngle") : 0;
    if (old_look) return frame_size_game(c);
    float was = at ? F32(at) : 0, k = (float)width / height / (4 / 3.f);
    if (at && was > 1 && was < 170) {
        float whole = SDL_min(k, 4 / 3.f), f = film * film * (3 - 2 * film); // the borders leave three quarters of the height
        float wide = k > 1 ? k * lens : 1;
        F32(at) = atanf(tanf(was * (float)M_PI / 360) * (wide + (k / whole - wide) * f)) * 360 / (float)M_PI;
    }
    if (at) last_angle = F32(at);
    frame_size_game(c);
    if (at) F32(at) = was;
}
bool grow; // render.cpp: this tile is a piece of a background
void flat(float x, float y, float w, float h, u32 abgr); // render.cpp: a plain rectangle, in the game's own order of drawing
void in_the_middle(Call &k) {
    u32 canvas = find_canvas(), sx = var(canvas, "SizeX"), cx = var(canvas, "ClipX"), mx = var(viewport, "WindowsMouseX");
    s32 size = M32(sx);
    float clip = F32(cx), mouse = F32(mx);
    shift_x = (width - 640) / 2;
    M32(sx) = 640, F32(cx) = 640, F32(mx) = mouse - shift_x;
    k.go();
    M32(sx) = size, F32(cx) = clip, F32(mx) = mouse;
    shift_x = 0;
}
// The camera, when we want to place it ourselves: the start menu, films.
View view;
extern float eye[3], eye_turn[3];
void frame_master(Ctx *c) {
    u32 sp = c->r[ESP];
    if (view.on) {
        for (int i = 0; i < 3; i++) F32(sp + 8 + 4 * i) = view.at[i], M32(sp + 20 + 4 * i) = view.turn[i];
        if (u32 a = var(player(), "FovAngle"); a && view.angle) F32(a) = view.angle;
    } else if constexpr (HP == 1) first_view(sp + 8, sp + 20);
    choose_lens(sp + 8, sp + 20);
    for (int i = 0; i < 3; i++) eye[i] = F32(sp + 8 + 4 * i), eye_turn[i] = (s16)M32(sp + 20 + 4 * i) * (float)M_PI / 32768;
    frame_master_game(c);
}
float eye[3], eye_turn[3]; // where the picture just painted was seen from
void eye_axes(float *f, float *r, float *u) { // ahead, to the right, up
    float a = eye_turn[1], b = eye_turn[0];
    f[0] = cosf(a) * cosf(b), f[1] = sinf(a) * cosf(b), f[2] = sinf(b);
    r[0] = -sinf(a), r[1] = cosf(a), r[2] = 0;
    u[0] = -cosf(a) * sinf(b), u[1] = -sinf(a) * sinf(b), u[2] = cosf(b);
}
bool on_picture(const float *p, float &x, float &y) {
    float f[3], r[3], u[3], d = 0, a = 0, b = 0, k = width / 2.f / tanf(last_angle * (float)M_PI / 360);
    eye_axes(f, r, u);
    for (int i = 0; i < 3; i++) d += (p[i] - eye[i]) * f[i], a += (p[i] - eye[i]) * r[i], b += (p[i] - eye[i]) * u[i];
    if (d < 1) return false;
    x = width / 2.f + a / d * k, y = 240 - b / d * k;
    return x > 0 && y > 0 && x < width && y < 480;
}
// How far behind Harry the camera fits. It has a body, a box that must fit on the way; and it looks a moment ahead, to where
// the hand and Harry are taking it, so that it is already coming closer when it gets there.
// target: what it looks at; d: from there to the camera; speed: of Harry; turning: radians a second
float room_behind(u32 harry, u32 target, const float *d, u32 speed, float turning, float full) {
    static u32 check = export_addr("Engine", "?SingleLineCheck@ULevel@@UAEHAAUFCheckResult@@PAVAActor@@ABVFVector@@2KV4@E@Z"), hit = gmalloc(64), from = gmalloc(12), to = gmalloc(12);
    const float ahead = .3f, half = 11;
    u32 body;
    memcpy(&body, &half, 4);
    auto room = [&](float t) { // T seconds from now
        float a = turning * t, x[3] = {d[0] * cosf(a) - d[1] * sinf(a), d[0] * sinf(a) + d[1] * cosf(a), d[2]};
        for (int i = 0; i < 3; i++) {
            F32(from + 4 * i) = F32(target + 4 * i) + (i < 2 ? F32(speed + 4 * i) * t : 0);
            F32(to + 4 * i) = F32(from + 4 * i) + x[i] * full;
        }
        memset(&M8(hit), 0, 64), F32(hit + 36) = 1;
        if (guest_call(check, {hit, harry, to, from, 4 /* the level itself */, body, body, body, 0}, obj(harry, "XLevel"))) return full;
        return full * SDL_clamp(F32(hit + 36), 0.f, 1.f);
    };
    float fits = room(0);
    for (float t = ahead / 5; t < ahead * .9f; t += ahead / 5)
        if (float r = room(t); r > 1) fits = SDL_min(fits, r + (full - r) * t / ahead); // a start inside a wall says nothing
    return fits;
}
float clear_way(u32 a, u32 b) { // how much of the way from one place to another is free of the level itself, 0 to 1
    static u32 check = export_addr("Engine", "?SingleLineCheck@ULevel@@UAEHAAUFCheckResult@@PAVAActor@@ABVFVector@@2KV4@E@Z"), hit = gmalloc(64);
    memset(&M8(hit), 0, 64), F32(hit + 36) = 1;
    return guest_call(check, {hit, player(), b, a, 4, 0, 0, 0, 0}, obj(player(), "XLevel")) ? 1 : SDL_clamp(F32(hit + 36), 0.f, 1.f);
}
void border_here(float how_far) { border = SDL_clamp(how_far, 0.f, 1.f), border_drawn = !old_look; }
void no_flat(bool on) { no_tiles = on; }
void init_wide() {
    if constexpr (HP == 1) return init_first();
    // The menu book is made for 640 x 480: its buttons get that much canvas, in the middle...
    hook("RenderUWindow", "HPConsole", [](Call &k) {
        if (shopping()) return k.go();
        if (!old_look && !hide_flat && game_menu_open() && flag(book(), "bShowBackground")) flat(0, 0, width, 480, 0xff180a08); // its frame has holes at the corners
        in_the_middle(k);
    }); // a shop has its buttons in the wide picture
    // ...but its background goes from edge to edge: six pieces, of which the middle ones grow.
    hook("ScaleAndDraw", "FEBook", [](Call &k) {
        grow = true;
        k.go();
        grow = false;
    });
    hook("DrawBackground", "FEMapPage", [](Call &k) { // parchment on a dark table
        flat(-shift_x, 0, width, 480, 0xff030014);
        k.go();
        for (int i = 0; i < 24; i++) // its shadow
            flat(-24 + i, 0, 1, 480, i * 5 << 24), flat(663 - i, 0, 1, 480, i * 5 << 24);
    });
    // The camera only asks for walls straight between itself and Harry, slides along them so closely that it looks into
    // them, and jumps when it meets one. Ours has a body, a box that must fit on the way; and it looks a moment ahead, to
    // where the hand and Harry are taking it, so that it is already coming closer when it gets there.
    hook("CheckCollisionWithWorld", "BaseCam", [](Call &k) {
        if (old_look) return k.go();
        static float yaw, turning;
        u32 at = var(k.self, "vDestPosition"), target = var(obj(k.self, "CamTarget"), "Location"), harry = player(), speed = var(harry, "Velocity");
        u32 now_at = var(k.self, "fCurrLookAtDistance"), dest = var(k.self, "fDestLookAtDistance");
        float dt = SDL_clamp(step_seconds, .001f, .1f), d[3], wish = F32(now_at), full = SDL_max(wish, F32(dest)), len = 0;
        k.go();
        float wall = F32(now_at); // never behind it
        for (int i = 0; i < 3; i++) d[i] = F32(at + 4 * i) - F32(target + 4 * i), len += d[i] * d[i];
        len = sqrtf(len);
        if (len < 1) return;
        for (float &x : d) x /= len;
        float y = atan2f(d[1], d[0]), step = remainderf(y - yaw, 2 * (float)M_PI);
        yaw = y;
        turning += (SDL_clamp(step / dt, -6.f, 6.f) - turning) * SDL_min(1.f, dt * 12);
        float fits = room_behind(harry, target, d, speed, turning, full);
        float best = wish > fits ? wish + (fits - wish) * (1 - expf(-dt * 14)) : wish;
        best = SDL_min(best, wall);
        for (int i = 0; i < 3; i++) F32(at + 4 * i) = F32(target + 4 * i) + d[i] * best;
        F32(now_at) = best, F32(dest) = full;
    });
    // The hand turns the view at once; the game's own wishes come gently, as they did when the view lagged behind the hand.
    // While Harry walks it wants the usual tilt with every picture: after the hand has rested, and then slowly.
    hook("SetPitch", "BaseCam", [](Call &k) {
        u32 tilt = var(k.self, "rDestRotation");
        s32 was = (s16)M32(tilt);
        k.go();
        if (old_look) return;
        s32 to = M32(tilt);
        M32(tilt) = was;
        if (to != -1500) hand_tilted = 0;
        if (hand_tilted && now_ns() - hand_tilted < 2500000000) return;
        tilt_to = to, tilting = true, tilt_pace = hand_tilted ? 1.5f : 8;
    });
    hook("InitRotation", "BaseCam", [](Call &k) {
        k.go();
        tilting = false, hand_tilted = 0;
    });
    hook("ApplyMouseYToDestPitch", "BaseCam", [](Call &k) {
        u32 tilt = var(k.self, "rDestRotation");
        float dt = SDL_clamp(step_seconds, .001f, .1f);
        if (old_look) return k.go();
        s32 was = (s16)M32(tilt);
        k.go();
        if (fabsf(real(k.self, "fMouseDeltaY")) > .01f) hand_tilted = now_ns(), tilting = false;
        if (!tilting) return;
        float left = tilt_to - was;
        M32(tilt) = was + (s32)lroundf(left * (1 - expf(-dt * tilt_pace)));
        if (fabsf(left) < 60) M32(tilt) = was + (s32)SDL_clamp(left, -400 * dt, 400 * dt); // the last bit in whole steps
        if (fabsf(left) < 1) tilting = false;
    });
    hook("DrawText", "CutSceneManager", [](Call &k) {
        if (old_look) return k.go();
        words[0] = said = text(k.self, "strText"), words[1] = text(k.self, "strCutCommentText"); // menu.cpp writes them
        if (skipping()) words[0].clear(), words[1].clear();
        no_tiles = true;
        k.go();
        no_tiles = false;
    });
    // Harry on the loading screen, not stretched
    hook("DrawLevelAction", "baseConsole", [](Call &k) {
        extern void loading_picture();
        u8 action = M8(var(obj(player(), "Level"), "LevelAction")); // 1: loading
        if (old_look || !(action == 1 || (action && flag(player(), "bShowLoadingScreen")))) return k.go();
        if (skipping() || since_skip() > -2) { // a scene was skipped and led here: one dark moment, not two different pictures
            in_the_middle(k), flat(0, 0, width, 480, 0xff000000);
            return loading_picture();
        }
        flat(0, 0, width, 480, 0xff080808);
        in_the_middle(k);
        loading_picture();
        if (const char *to = getenv("COS_LOADING")) screenshot(to);
    });
    // Icons grow with the width of the picture; they should with its height.
    auto by_height = [](Call &k) {
        k.go();
        if (k.result) F32(k.result) *= 640.f / width;
    };
    hook("GetHudScaleFactor", "Canvas", by_height);
    hook("GetScaleFactor", "HudItemManager", by_height);
    hook("GetScaleFactor", "StatusGroup", by_height);
    for (auto [f, c] : {std::pair{"RenderHudItemManager", "StatusManager"}, {"RenderHudItemManager", "MagicStrengthManager"}, {"RenderHudItemManager", "ChallengeScoreManager"}, {"RenderHudItemManager", "CountdownTimerManager"}})
        hook(f, c, [](Call &k) { // clear of notches and round corners
            bool was = in_corner;
            in_corner = !game_menu_open();
            k.go();
            in_corner = was;
        });
    // On a touch screen the potion's button counts already: the game's own potion would be a second one beside it.
    hook("RenderHudItemManager", "StatusGroupPotions", [](Call &k) {
        bool was = no_tiles;
        no_tiles |= touch && !game_menu_open() && !flying() && !dueling();
        k.go();
        no_tiles = was;
    });
    // The others keep their corners, but not under a thumb: points below the buttons, ingredients above the stick.
    hook("RenderHudItemManager", "StatusGroupHousePoints", [](Call &k) {
        float above, below;
        touch_room(above, below);
        nudge_y = above;
        k.go();
        nudge_y = 0;
    });
    hook("RenderHudItemManager", "StatusGroupPotionIngr", [](Call &k) {
        float above, below;
        touch_room(above, below);
        nudge_y = -below;
        k.go();
        nudge_y = 0;
    });
    hook("DrawBorder", "CutSceneManager", [](Call &k) {
        float most = 480 * .125f;
        border = SDL_clamp(real(k.self, "fCurrBorderHeight") / most, 0.f, 1.f);
        border_drawn = !old_look;
        no_tiles = !old_look;
        k.go();
        no_tiles = false;
    });
}

// Most moving textures say how often they change, 15 to 30 times a second. Those that say nothing changed with every
// picture, which was about as often in 2002.
void texture_tick(Ctx *c) {
    if (u32 t = c->r[ECX]; F32(t + 0x9c /* MaxFrameRate */) == 0) F32(t + 0x9c) = 30;
    texture_tick_game(c);
}
