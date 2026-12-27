// A picture as wide as the window: a wider lens, and everything flat in its place.
#include "native.h"
#include "script.h"
#include "video.h"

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
bool hurrying;        // the scene is being skipped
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
// its 4:3 picture, and what is left has the form of today's screens: those we show whole, without borders.
void frame_size(Ctx *c) {
    u32 f = c->r[ECX], actor = obj(M32(f), "Actor"), at = actor ? var(actor, "FovAngle") : 0;
    if (old_look) return frame_size_game(c);
    float was = at ? F32(at) : 0, k = (float)width / height / (4 / 3.f);
    if (at && was > 1 && was < 170) {
        float film = SDL_min(k, 4 / 3.f);      // the borders leave three quarters of the height
        float wide = k > 1 ? k * lens : 1;
        F32(at) = atanf(tanf(was * (float)M_PI / 360) * (wide + (k / film - wide) * border)) * 360 / (float)M_PI;
    }
    frame_size_game(c);
    if (at) F32(at) = was;
}
bool grow; // render.cpp: this tile is a piece of a background
void flat(float x, float y, float w, float h, u32 abgr); // render.cpp: a plain rectangle, in the game's own order of drawing
static void in_the_middle(Call &k) {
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
void frame_master(Ctx *c) {
    u32 sp = c->r[ESP];
    if (view.on) {
        for (int i = 0; i < 3; i++) F32(sp + 8 + 4 * i) = view.at[i], M32(sp + 20 + 4 * i) = view.turn[i];
        if (u32 a = var(player(), "FovAngle"); a && view.angle) F32(a) = view.angle;
    }
    frame_master_game(c);
}
void init_wide() {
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
    // The camera only asks for walls straight between itself and Harry, and then slides along them so closely that it looks
    // into them. Ours has a body: a box that must fit on the way.
    hook("CheckCollisionWithWorld", "BaseCam", [](Call &k) {
        k.go();
        if (old_look) return;
        static u32 check = export_addr("Engine", "?SingleLineCheck@ULevel@@UAEHAAUFCheckResult@@PAVAActor@@ABVFVector@@2KV4@E@Z"), hit = gmalloc(64), from = gmalloc(12);
        u32 to = var(k.self, "vDestPosition"), target = var(obj(k.self, "CamTarget"), "Location"), harry = player();
        const float body = 11;
        u32 half;
        memcpy(&half, &body, 4), memcpy(&M8(from), &M8(target), 12);
        memset(&M8(hit), 0, 64), F32(hit + 36) = 1;
        if (guest_call(check, {hit, harry, to, from, 4 /* the level itself */, half, half, half, 0}, obj(harry, "XLevel"))) return;
        float t = SDL_clamp(F32(hit + 36), 0.f, 1.f), way = 0;
        for (int i = 0; i < 3; i++) {
            float a = F32(from + 4 * i), d = (F32(to + 4 * i) - a) * t;
            F32(to + 4 * i) = a + d, way += d * d;
        }
        F32(var(k.self, "fDestLookAtDistance")) = F32(var(k.self, "fCurrLookAtDistance")) = sqrtf(way);
    });
    hook("DrawText", "CutSceneManager", [](Call &k) {
        if (old_look) return k.go();
        words[0] = text(k.self, "strText"), words[1] = text(k.self, "strCutCommentText"), hurrying = flag(k.self, "bShowFF"); // menu.cpp writes them
        no_tiles = true;
        k.go();
        no_tiles = false;
    });
    // Harry on the loading screen, not stretched
    hook("DrawLevelAction", "baseConsole", [](Call &k) {
        extern void loading_picture();
        u8 action = M8(var(obj(player(), "Level"), "LevelAction")); // 1: loading
        if (old_look || !(action == 1 || (action && flag(player(), "bShowLoadingScreen")))) return k.go();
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
    hook("DrawBorder", "CutSceneManager", [](Call &k) {
        float most = 480 * .125f;
        border = SDL_clamp(real(k.self, "fCurrBorderHeight") / most, 0.f, 1.f);
        border_drawn = !old_look;
        no_tiles = !old_look;
        k.go();
        no_tiles = false;
    });
}
