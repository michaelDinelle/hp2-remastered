// The first game's own ways. Its camera trails behind Harry on a rubber band and its Harry steers like a tank; here the view
// is the player's, and Harry goes where the stick or the keys point in it. Scenes, bosses, brooms and chess keep the
// game's own cameras: they were staged for them.
#include "first.h"
#include "aim.h"
#include "menu.h"
#include "native.h"
#include "touch.h"
#include "video.h"
#include <algorithm>
#include <map>

static const float U = 65536 / 360.f; // the engine's units in a degree
static float yaw, pitch = -9;         // of our view, in degrees
static float back = 168;              // how far behind Harry it is now
static float aimed;                   // 0 walking, 1 over the shoulder
static bool going;                    // Harry is told to walk
static u64 hand;                      // when the player last turned the view
static u32 hud() { return obj(player(), "myHUD"); }
static u32 cam() { return obj(player(), "Cam"); }
static bool in_state(u32 o, const char *s) { return o && state_of(o) == fname(s); }
bool first_free() {
    static u64 asked;
    static bool is;
    if (u64 now = now_ns(); now - asked > 4000000) { // it is asked for every movement of the hand
        u32 h = player();
        asked = now;
        is = HP == 1 && !old_look && !view.on && cam() && is_a(h, "Harry") && !flag(hud(), "bCutSceneMode") && !flag(h, "bLockedOnTarget")
             && !flag(h, "bFixedFaceDirection") && !flag(h, "bConstrainYaw") && in_state(cam(), "Standardstate") && !in_state(h, "ChessMode");
    }
    return is;
}
void first_look(float dx, float dy) {
    float k = .045f + .15f * settings.speed;
    if (aiming()) k *= .7f;
    yaw += dx * k, pitch = SDL_clamp(pitch - dy * k * (settings.invert ? -1 : 1), -62.f, 48.f);
    hand = now_ns();
}
void first_face(int y) { yaw = y / U, pitch = -9; }
void first_turn(float around, float up) { yaw += around, pitch = SDL_clamp(pitch + up, -62.f, 48.f); }
static void axes(float y, float p, float *f, float *r, float *u) {
    float a = y * (float)M_PI / 180, b = p * (float)M_PI / 180;
    f[0] = cosf(a) * cosf(b), f[1] = sinf(a) * cosf(b), f[2] = sinf(b);
    r[0] = -sinf(a), r[1] = cosf(a), r[2] = 0;
    u[0] = -cosf(a) * sinf(b), u[1] = -sinf(a) * sinf(b), u[2] = cosf(b);
}
// Where this picture is seen from. When the view changes hands, what lies between the two views melts away instead of jumping.
void first_view(u32 at, u32 turn) {
    static float shown[5], apart[5], height, turned, spin;
    static bool was;
    static int level;
    bool free = first_free();
    float dt = SDL_clamp(step_seconds, .001f, .1f);
    u32 h = player(), place = var(h, "Location");
    if (!cam() || !place || (view.on)) return;
    if (free) {
        static u32 look = gmalloc(12);
        bool aims = aiming(), fresh = !was || level != levels;
        if (fresh && now_ns() - hand > 300000000) yaw = (s16)M32(turn + 4) / U, pitch = SDL_clamp((s16)M32(turn) / U, -20.f, 5.f);
        aimed += (aims - aimed) * (1 - expf(-dt * 9));
        float z = F32(place + 8);
        height = fresh || fabsf(height - z) > 90 ? z : height + (z - height) * (1 - expf(-dt * 13)); // stairs are not steps to the eye
        float f[3], r[3], u[3], d[3];
        axes(yaw, pitch, f, r, u);
        float side = 26 * aimed, up = 46 + 8 * aimed, full = 168 - 62 * aimed;
        for (int i = 0; i < 3; i++) F32(look + 4 * i) = (i == 2 ? height + up : F32(place + 4 * i)) + r[i] * side, d[i] = -f[i];
        float step = remainderf(yaw - turned, 360);
        turned = yaw, spin += (SDL_clamp(step / dt, -340.f, 340.f) * (float)M_PI / 180 - spin) * SDL_min(1.f, dt * 12);
        float fits = room_behind(h, look, d, var(h, "Velocity"), fresh ? 0 : spin, full);
        back = fresh ? fits : back + (fits - back) * (1 - expf(-dt * (fits < back ? 16 : 3.5f)));
        for (int i = 0; i < 3; i++) F32(at + 4 * i) = F32(look + 4 * i) + d[i] * back;
        M32(turn) = (s32)lroundf(pitch * U), M32(turn + 4) = (s32)lroundf(yaw * U), M32(turn + 8) = 0;
    }
    float now[5] = {F32(at), F32(at + 4), F32(at + 8), (s16)M32(turn) / U, (s16)M32(turn + 4) / U};
    if (free != was || level != levels) {
        float way = hypotf(hypotf(now[0] - shown[0], now[1] - shown[1]), now[2] - shown[2]);
        bool cut = level != levels || way > 420 || (!free && flag(hud(), "bCutSceneMode"));
        for (int i = 0; i < 5; i++) apart[i] = cut ? 0 : i < 3 ? shown[i] - now[i] : remainderf(shown[i] - now[i], 360);
    }
    for (int i = 0; i < 5; i++) {
        apart[i] *= expf(-dt * 7), shown[i] = now[i] + apart[i];
        if (i < 3) F32(at + 4 * i) = shown[i];
        else M32(turn + 4 * (i - 3)) = (s32)lroundf(shown[i] * U);
    }
    was = free, level = levels;
    if (static bool track = getenv("COS_TRACK"); track) { // for tests: how Harry and the view move, picture by picture
        u32 v = var(h, "Velocity");
        logf_("track %.2f %d harry %.2f %.2f %.2f speed %.1f %.1f %.1f facing %d move %s %.3f eye %.2f %.2f %.2f turn %.2f %.2f push %.0f %.0f\n", step_seconds * 1000, free, F32(place), F32(place + 4), F32(place + 8), F32(v), F32(v + 4), F32(v + 8),
              (s16)M32(var(h, "Rotation") + 4), name_at(var(h, "AnimSequence")).c_str(), real(h, "AnimFrame"), shown[0], shown[1], shown[2], shown[3], shown[4], real(h, "aForward"), hypotf(F32(var(h, "Acceleration")), F32(var(h, "Acceleration") + 4)));
    }
}
// Some platforms and doors are told to ignore what is in their way. The engine stopped them all the same, for good, at the shards
// of a broken vase for one, and with three steps in 2001 they often jumped over what they meet with today's twelve. Those arrive now.
void movers_arrive() {
    static u64 looked;
    if (!player() || now_ns() - looked < 200000000) return;
    looked = now_ns();
    static std::vector<std::pair<u32, float>> before; // who stood where at the last look: only one that stays there is stuck
    std::vector<std::pair<u32, float>> halted;
    std::vector<u32> stuck;
    each_actor([&](u32 o) {
        if (!is_a(o, "Mover") || (M8(var(o, "MoverEncroachType")) & 3) != 3 || M8(var(o, "KeyNum")) == M8(var(o, "PrevKeyNum")) || flag(o, "bInterpolating")) return;
        if (float a = real(o, "PhysAlpha"); a > 0 && a < 1) {
            halted.push_back({o, a});
            if (std::find(before.begin(), before.end(), halted.back()) != before.end()) stuck.push_back(o);
        }
    });
    before = halted;
    static u32 far_move = export_addr("Engine", "?FarMoveActor@ULevel@@UAEHPAVAActor@@VFVector@@HH@Z");
    for (u32 o : stuck) {
        u32 at = var(o, "Location"), base = var(o, "BasePos"), key = var(o, "KeyPos") + 12 * M8(var(o, "KeyNum"));
        f32a by[3];
        for (int i = 0; i < 3; i++) by[i] = F32(base + 4 * i) + F32(key + 4 * i) - F32(at + 4 * i);
        std::vector<u32> with = {o}; // and what it carries, such as its cloud of light
        each_actor([&](u32 a) { if (obj(a, "Base") == o) with.push_back(a); });
        for (u32 a : with) {
            u32 p = var(a, "Location");
            f32a to[3];
            for (int i = 0; i < 3; i++) to[i] = F32(p + 4 * i) + by[i];
            guest_call(far_move, {a, *(u32 *)&to[0], *(u32 *)&to[1], *(u32 *)&to[2], 0, 1}, obj(player(), "XLevel"));
        }
        M8(var(o, "PrevKeyNum")) = M8(var(o, "KeyNum")), F32(var(o, "PhysAlpha")) = 0;
        logf_("%s was stuck on its way, and has arrived\n", name_of(o).c_str());
    }
}
// A spell lesson moved the wand by the speed of a mouse of 2001. Here it goes exactly as far as the hand, or the finger, does.
static u32 lesson;
static float wand_x, wand_y; // where, as the lesson measures it: from the middle, 1 is the distance times .8
bool tracing() { return lesson; }
bool in_class() { return HP == 1 && in_state(player(), "SpellLearning"); } // from the teacher's first word to the grade
// A beaten Doxie turns round, flies at the camera for a quarter of a second, and is gone a tenth later. Before and after the flight
// its countdown ran below nothing, and it leapt far to the side and trembled there. Now it waits, flies, and is not seen again.
static std::vector<u32> beaten;
static void doxies_leave() {
    if (beaten.empty()) return;
    keep_living(beaten);
    for (u32 d : beaten)
        if (in_state(d, "KillDoxie") && real(d, "fDestroyFlyTime") < step_seconds * 1.5f) set_flag(d, "bHidden", true);
}
void lesson_tick() {
    doxies_leave();
    static u64 looked;
    static int level;
    if (HP != 1 || !player() || old_look) return void(lesson = 0);
    if (level != levels) level = levels, lesson = 0, looked = 0;
    if (lesson && !in_state(lesson, "Draw")) lesson = 0;
    if (!lesson && now_ns() - looked > 100000000 && in_state(player(), "SpellLearning")) {
        looked = now_ns();
        each_actor([](u32 a) { if (is_a(a, "SpellLearnTrigger") && in_state(a, "Draw")) lesson = a; });
        if (lesson) wand_x = real(lesson, "WandX"), wand_y = real(lesson, "WandY");
    }
    if (!lesson) return;
    float x = wand_x, y = wand_y;
    if (u32 list = var(obj(lesson, "SpellGesture"), "Points"); list && touch) { // a fingertip hides the line it follows: near it the wand leans to it
        float best = .075f, bx = x, by = y;
        for (u32 i = 0, p = M32(list), n = M32(list + 4); i + 1 < n; i++) {
            float ax = F32(p + 12 * i) - .5f, ay = .5f - F32(p + 12 * i + 4), cx = F32(p + 12 * i + 12) - .5f - ax, cy = .5f - F32(p + 12 * i + 16) - ay, l = cx * cx + cy * cy;
            float t = l > 0 ? SDL_clamp(((x - ax) * cx + (y - ay) * cy) / l, 0.f, 1.f) : 0, d = hypotf(ax + cx * t - x, ay + cy * t - y);
            if (d < best) best = d, bx = ax + cx * t, by = ay + cy * t;
        }
        x += (bx - x) * .85f, y += (by - y) * .85f;
    }
    F32(var(lesson, "WandX")) = x, F32(var(lesson, "WandY")) = y;
}
void trace_at(float x, float y) { // a finger was put down there: the wand comes to it, if that is where the shape begins
    float k = .8f * width / 2.f / tanf(last_angle * (float)M_PI / 360), tx = (x - width / 2.f) / k, ty = (240 - y) / k;
    if (hypotf(tx - wand_x, ty - wand_y) < .2f) wand_x = tx, wand_y = ty;
}
void trace_by(float dx, float dy) {
    float k = .8f * width / 2.f / tanf(last_angle * (float)M_PI / 360);
    wand_x = SDL_clamp(wand_x + dx / k, -.62f, .62f), wand_y = SDL_clamp(wand_y - dy / k, -.62f, .62f);
}
static u32 story() {
    u32 p = HP == 1 && flag(book(), "bIsOpen") ? obj(book(), "curPage") : 0;
    return p && is_a(p, "FEStoryBookPage") ? p : 0;
}
bool story_open() { return story(); }
void story_next(bool all) {
    for (int i = 0; i < (all ? 40 : 1) && story(); i++) run(story(), "GotoNextPage"); // page by page: some of them give something
}
void first_skip() {
    if (flag(hud(), "bCutSceneMode")) set_flag(console(), "bFastForwardMode", true);
}

// The game's hints name the keys of 2001. These say the same for what is in the player's hands: keyboard, controller, glass.
static const char *const HINTS[][4] = {
    {"ingame_help_01", "Press Space to jump", "Press A to jump", "Tap the arrow to jump"},
    {"ingame_help_03", "Press Space to jump", "Press A to jump", "Tap the arrow to jump"},
    {"ingame_help_04", "", "", ""}, // jumping by itself was never finished
    {"ingame_help_05", "Click to throw the Wizard Cracker", "Press X to throw the Wizard Cracker", "Tap the wand to throw the Wizard Cracker"},
    {"ingame_help_08", "Esc and Folio Magi show your Wizard Cards", "Menu and Folio Magi show your Wizard Cards", "The book at the top shows your Wizard Cards"},
    {"ingame_help_09", "Esc shows the House Cup", "Menu shows the House Cup", "The book at the top shows the House Cup"},
    {"ingame_help_10", "Hold the left button, look at it, and let go to cast", "Hold X, look at it, and let go to cast", "Tap the wand to cast, or tap the thing itself"},
    {"ingame_help_12", "Hold the left button, look at it, and let go to cast", "Hold X, look at it, and let go to cast", "Tap the wand to cast, or tap the thing itself"},
    {"ingame_help_13", "Hold the left button to play the flute", "Hold X to play the flute", "Hold the wand to play the flute"},
    {"ingame_help_15", "Hold the left button to play the flute", "Hold X to play the flute", "Hold the wand to play the flute"},
    {"ingame_help_16", "Options can turn the broom's controls round", "Options can turn the broom's controls round", "Options can turn the broom's controls round"},
    {"ingame_help_17", "Space flies faster, Shift slower", "A flies faster, X slower", "Hold the arrows to fly faster, the bars to slow down"},
    {"ingame_help_18", "Hold Space to fly faster", "Hold A to fly faster", "Hold the arrows to fly faster"},
    {"ingame_help_19", "Hold Shift to slow down", "Hold X to slow down", "Hold the bars to slow down"},
    {"ingame_help_21", "Options can turn the broom's controls round", "Options can turn the broom's controls round", "Options can turn the broom's controls round"},
    {"ingame_help_22", "Choose a square with A and D", "Choose a square with the left stick", "Choose a square with the stick"},
    {"ingame_help_23", "Press W to move there", "Push the stick up to move there", "Push the stick up to move there"},
    {"ingame_help_25", "Move the marker with W A S D", "Move the marker with the left stick", "Move the marker with the stick"},
    {"ingame_help_26", "Press Space to choose", "Press A to choose", "Tap the arrow to choose"},
    {"ingame_help_27", "Press Space to choose", "Press A to choose", "Tap the arrow to choose"},
    {"catch_snitch_text_01", "Press Space to catch the Snitch!", "Press A to catch the Snitch!", "Tap the arrows to catch the Snitch!"},
    {"catch_snitch_text_02", "Press Space to catch the Snitch!", "Press A to catch the Snitch!", "Tap the arrows to catch the Snitch!"},
    {"hit_malfoy_text", "Press Space to bump Malfoy!", "Press A to bump Malfoy!", "Tap the arrows to bump Malfoy!"},
    {"flying_key_text_01", "Press Space to catch the key!", "Press A to catch the key!", "Tap the arrows to catch the key!"},
    {"flying_key_text_02", "Press Space to catch the key!", "Press A to catch the key!", "Tap the arrows to catch the key!"}};
std::string tip; // what the game wants to say in this picture: menu.cpp writes it
static std::string for_these_hands(const std::string &t) {
    static std::map<std::string, const char *const *> known;
    if (known.empty())
        for (auto &h : HINTS) known[game_text("Pickup", h[0])] = h;
    auto i = known.find(t);
    return i == known.end() ? t : i->second[touch ? 3 : pad_used() ? 2 : 1];
}

void init_first() {
    hook("Tick", "Doxie1", [](Call &k) {
        k.go();
        if (in_state(k.self, "KnockBack") && real(k.self, "strength") <= 0 && std::find(beaten.begin(), beaten.end(), k.self) == beaten.end())
            beaten.push_back(k.self), F32(var(k.self, "fDestroyFlyTime")) = 1000; // until it has turned round, and really starts
    });
    hook("Draw", "baseWarning", [](Call &k) {
        no_flat(!old_look), k.go(), no_flat(false);
        if (!old_look) tip = for_these_hands(text(k.self, "DisplayText"));
    });
    // The menu book and the letters are made for 640 x 480: they get that much canvas, in the middle.
    hook("RenderUWindow", "HPConsole", in_the_middle);
    hook("ScaleAndDraw", "FEBook", [](Call &k) {
        extern bool grow;
        grow = true, k.go(), grow = false;
    });
    // He turned like the hand of a clock, always at the same speed, and stopped dead. Now he swings round and comes to rest.
    hook("UpdateRotation", "Harry", [](Call &k) {
        static float at, spin; // degrees, and degrees a second
        static u64 last;
        u32 want = var(k.self, "ScreenRelativeMovementYaw"), is = var(k.self, "ViewRotation") + 4;
        if (!first_free() || !flag(k.self, "bScreenRelativeMovement") || !in_state(k.self, "PlayerWalking") || M8(var(k.self, "Physics")) == 2) return k.go(); // 2: in the air
        const float w = 18;
        float dt = SDL_clamp(step_seconds, .001f, .05f), old = (s16)M32(is) / U;
        if (now_ns() - last > 150000000 || fabsf(remainderf(at - old, 360)) > .1f) at = old, spin = 0;
        last = now_ns();
        s32 was = M32(want);
        float x = going ? remainderf(at - (s16)was / U, 360) : -spin / w, e = expf(-w * dt), t = (spin + w * x) * dt, to = (x + t) * e - x;
        spin = SDL_clamp((spin - w * t) * e, -800.f, 800.f), at = remainderf(at + SDL_clamp(to, -800 * dt, 800 * dt), 360);
        M32(is) = M32(want) = (s32)lroundf(at * U) & 65535;
        k.go();
        M32(want) = was;
    });
    // Until he had come round he ran sideways or backwards for a moment, and lost half his speed: he always runs ahead.
    for (const char *f : {"PlayRunning", "TweenToRunning"})
        hook(f, "Harry", [](Call &k) {
            u32 a = var(k.self, "Acceleration");
            float is[3], y = (s16)M32(var(k.self, "Rotation") + 4) * (float)M_PI / 32768;
            memcpy(is, &F32(a), 12);
            if (first_free()) F32(a) = cosf(y), F32(a + 4) = sinf(y), F32(a + 8) = 0;
            k.go();
            memcpy(&F32(a), is, 12);
        });
    // Harry goes where the keys point in the picture.
    hook("PlayerMove", "Harry", [](Call &k) {
        u32 c = cam(), ahead = var(k.self, "aForward"), side = var(k.self, "aSideMove");
        if (!first_free() || flag(k.self, "bReverseInput")) return k.go();
        float x, y, s = F32(side), l;
        if (!play_way(x, y)) x = (s > 0) - (s < 0), y = (real(k.self, "aForMove") > 0) - (real(k.self, "aForMove") < 0);
        l = hypotf(x, y), going = l > 0;
        const float most = 6000 * SDL_min(l, 1.f); // what running straight ahead gave
        if (l > 0) F32(ahead) = most * y / l, F32(side) = most * x / l * .8f; // the game weighs them by .08 and .1
        else F32(ahead) = F32(side) = 0;
        bool relative = flag(k.self, "bScreenRelativeMovement");
        u32 r = var(c, "Rotation");
        s32 old[2] = {(s32)M32(r), (s32)M32(r + 4)};
        M32(r) = 0, M32(r + 4) = (s32)lroundf(yaw * U) & 65535;
        set_flag(k.self, "bScreenRelativeMovement", true);
        if (aiming()) F32(var(k.self, "aTurn")) = 0;
        k.go();
        set_flag(k.self, "bScreenRelativeMovement", relative);
        M32(r) = old[0], M32(r + 4) = old[1];
        if (obj(k.self, "CarryingActor")) set_flag(console(), "bSpacePressed", false); // Space jumps now; the wand throws
        // With one thumb the view comes round by itself, or Harry would go sideways for ever; and it finds its height again.
        if (l > 0 && touch && settings.center && !looking()) yaw += x / l * (y < -.5f * l ? .35f : 1) * 62 * step_seconds;
        if (l > 0 && settings.center && now_ns() - hand > 2500000000) pitch += (-9 - pitch) * (1 - expf(-step_seconds * 1.5f));
    });
    // Aiming: the game looks along a line from Harry; it gets the one that ends where the player looks.
    hook("setTarget", "Target", [](Call &k) {
        u32 h = player();
        float to[3], from[3];
        if (!first_free()) return k.go();
        aim_line(to);
        for (int i = 0; i < 3; i++) from[i] = F32(var(h, "Location") + 4 * i), to[i] -= from[i];
        float y = atan2f(to[1], to[0]) * 180 / (float)M_PI, p = atan2f(to[2], hypotf(to[0], to[1])) * 180 / (float)M_PI;
        s32 turn = (s32)lroundf(y * U) & 65535;
        M32(var(h, "Rotation") + 4) = M32(var(h, "ViewRotation") + 4) = M32(var(h, "DesiredRotation") + 4) = turn;
        F32(var(h, "SmoothMouseX")) = F32(var(h, "SmoothMouseY")) = 0, set_flag(k.self, "bNoMove", true);
        M32(var(k.self, "TargetPitch")) = (s32)SDL_clamp(p * U, -8000.f, 12000.f);
        k.go();
    });
    // Scenes: whole pictures instead of borders, and the words where our own letters are.
    hook("DrawCutSceneBoarder", "HPHud", [](Call &k) {
        extern std::string said;
        if (old_look) return k.go();
        u32 much = var(k.self, "fCutSceneBoarderOffset"), what = part(k.self, "curIconMessage", "Message");
        u32 speaks = part(k.self, "curIconMessage", "valid");
        bool scene = flag(k.self, "bCutSceneMode"), words_now = speaks && M32(speaks) & 1;
        float dt = SDL_min(step_seconds, .1f), is = F32(much);
        no_flat(true), k.go(), no_flat(false);
        is += ((scene ? 60 : 0) - is) * (1 - expf(-dt * 7));
        F32(much) = is, border_here(is / 60);
        words[1].clear(), words[0] = words_now && M32(what + 4) ? utf8(M32(what)) : "";
        if (!words[0].empty()) said = words[0];
        if (skipping()) words[0].clear();
    });
    hook("DrawIconMessages", "HPHud", [](Call &k) {
        no_flat(!old_look), k.go(), no_flat(false);
    });
    for (auto [f, c] : {std::pair{"DrawHudItems", "HPHud"}, {"DrawHealth", "HPHud"}, {"DrawCountdown", "HPHud"}, {"DrawEnemyHealth", "HPHud"}})
        hook(f, c, [](Call &k) { // clear of notches and round corners
            bool was = in_corner;
            in_corner = true, no_flat(flag(console(), "bNoDrawWorld") || real(obj(player(), "Level"), "TimeSeconds") < .4f); // not alone on a black screen
            k.go();
            in_corner = was, no_flat(false);
        });
    hook("Paint", "baseHudItem", [](Call &k) { // they slid a fifth of the way with every picture: that was at 30 a second
        static std::map<u32, float> last;
        u32 at = var(k.self, "yOffset");
        auto [i, fresh] = last.try_emplace(k.self, F32(at));
        if (!old_look) F32(at) = i->second + (F32(at) - i->second) * 5 * (1 - expf(-SDL_min(step_seconds, .1f) * 6.7f));
        i->second = F32(at);
        k.go();
    });
    // The game could run through its scenes, but only for its makers, and only while they held a key.
    hook("StopFastforward", "HPConsole", [](Call &k) {
        bool on = skipping();
        k.go();
        if (on && flag(hud(), "bCutSceneMode")) set_flag(k.self, "bFastForwardMode", true);
    });
}
