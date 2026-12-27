#include "menu.h"
#include "gl.h"
#include "touch.h"
#include "script.h"
#include "ui.h"
#include "video.h"
#include <algorithm>
#include <dirent.h>
#include <functional>
#include <map>
#include <stdarg.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

Settings settings;
enum Page { NONE, START, LOAD, OPTIONS, LEVEL, ASK };
struct Row {
    std::string label, value, help;
    std::function<void()> act;           // Enter or a click
    std::function<void(int)> turn;       // left and right
    float slider = -1;                   // 0..1, or none
    std::function<void(float)> drag;
    bool on = true;
};
static Page page, behind[4];
static int hot_behind[4], depth, hot, top, tab, grab = -1;
static std::vector<Row> rows;
static float mouse_x = -1, mouse_y = -1, opened, glide;
static bool dragging, titled; // titled: there is no game behind the menu
static std::string question;
static std::function<void()> yes;
static float seconds() { return now_ns() / 1e9f; }
bool menu_open() { return page != NONE; }

// --- pictures of ours ---
static std::string art_dir() {
    const char *b = SDL_GetBasePath();
    std::string d = std::string(b ? b : "") + "art/";
    if (const char *e = getenv("COS_ART")) d = e;
    return d;
}
const Picture &our_picture(const char *name) {
    static std::map<std::string, Picture> known;
    auto [i, fresh] = known.try_emplace(name);
    if (fresh)
        if (SDL_Surface *s = SDL_LoadPNG((art_dir() + name).c_str())) {
            SDL_Surface *c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888);
            i->second = make_picture(c->pixels, c->w, c->h);
            glTexParameterf(GL_TEXTURE_2D, 0x84FE, 16); // it turns: narrow does not mean small
            SDL_DestroySurface(s), SDL_DestroySurface(c);
        }
    return i->second;
}
void butterfly(float x, float y, float size, float turn, Color c = 0xffffffff) { // x, y: its middle; turn: around its long axis
    const Picture &p = our_picture("butterfly.png"); // the ribs' front, the ribs' sides, the glass
    float co = cosf(turn), si = sinf(turn), thick = size * .068f, near = co < 0 ? -thick : thick;
    auto layer = [&](float z, int cell, float light) {
        float w = size * (fabsf(co) < .07f ? copysignf(.07f, co) : co); // from the edge it is still a slab
        auto lit = [&](int k) { return (u32)SDL_min((c >> k & 255) * light, 255.f) << k; };
        ui_picture(p, x + z * si - w / 2, y - size / 2, w, size, lit(24) | lit(16) | lit(8) | (c & 255), (cell + .01f) / 3, 0, (cell + .99f) / 3, 1);
    };
    float side = 1 + .3f * fabsf(si);
    int n = SDL_clamp((int)(thick * fabsf(si) * ui_fineness() * 1.4f), 2, 48); // so many slices of metal in each half, the glass nearer to the front
    for (int i = 0; i < n; i++) layer(-near + near * i / n, 1, (.6f + .35f * i / n) * side);
    for (int i = 0; i < n; i++) {
        if (i == n / 2) layer(near / 2, 2, .85f + .4f * fabsf(co));
        layer(near * i / n, 1, (.95f + .3f * i / n) * side);
    }
    layer(near, 0, .8f + .3f * SDL_max(0.f, cosf((co < 0 ? turn + (float)M_PI : turn) + .5f)));
}
static float spin() { return seconds() * 2.1f; }

// --- the player's choices, kept next to the saved games ---
static std::string home() { return host_path("C:\\user\\Harry Potter II"); }
struct Field {
    const char *name;
    float *f;
    bool *b;
    int *i;
};
static std::vector<Field> fields() {
    Settings &s = settings;
    return {{"lens", &s.lens}, {"brightness", &s.bright}, {"music", &s.music}, {"sounds", &s.sound}, {"mouse speed", &s.speed},
            {"full screen", 0, &s.full}, {"invert", 0, &s.invert}, {"center camera", 0, &s.center}, {"drink potions", 0, &s.quaff},
            {"subtitles", 0, &s.subtitles}, {"screen sync", 0, &s.sync}, {"original look", 0, &s.old_look}, {"shake", 0, &s.shake},
            {"difficulty", 0, 0, &s.difficulty}};
}
static void save_settings() {
    if (FILE *f = fopen((home() + "/settings.txt").c_str(), "w")) {
        for (Field &x : fields()) x.f ? fprintf(f, "%s = %.3f\n", x.name, *x.f) : fprintf(f, "%s = %d\n", x.name, x.b ? *x.b : *x.i);
        fclose(f);
    }
}
static void load_settings() {
    if (FILE *f = fopen((home() + "/settings.txt").c_str(), "r")) {
        char l[200];
        while (fgets(l, 200, f))
            for (Field &x : fields()) {
                size_t n = strlen(x.name);
                if (strncmp(l, x.name, n) || strncmp(l + n, " = ", 3)) continue;
                float v = (float)atof(l + n + 3);
                if (x.f) *x.f = v;
                if (x.b) *x.b = v != 0;
                if (x.i) *x.i = (int)v;
            }
        fclose(f);
    }
}
static void tell(const char *fmt, ...) {
    char b[300];
    va_list a;
    va_start(a, fmt), vsnprintf(b, 300, fmt, a), va_end(a);
    console(b);
}
void full_screen(bool on) {
    if (hidden || !window) return;
    if (((SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0) != on) SDL_SetWindowFullscreen(window, on);
}
static void apply() { // to the game: called after a change, and in every new level
    const Settings &s = settings;
    lens = s.lens;
    u32 h = player();
    if (!h) return;
    tell("set ini:Engine.Engine.AudioDevice MusicVolume %f", s.music);
    tell("set ini:Engine.Engine.AudioDevice SoundVolume %f", s.sound);
    set_flag(h, "bInvertMouse", s.invert), set_flag(h, "bAutoCenterCamera", s.center), set_flag(h, "bAutoQuaff", s.quaff);
    if (u32 a = var(h, "MouseSensitivity")) F32(a) = 2 + s.speed * 15; // in the middle 100 points of the mouse turn Harry by 17 degrees
    set_flag(h, "bMaxMouseSmoothing", s.old_look);
    if (u32 a = var(h, "Difficulty")) M8(a) = s.difficulty;
    keep_beat(true);
    original_look(s.old_look);
    full_screen(s.full);
}

// --- saved games: each game has a folder of its own ---
struct Slot {
    int number;
    time_t when;
    std::string place;
    Picture shot;
};
static std::vector<Slot> slots;
static std::string slot_dir(int n) { return home() + "/Save/Game " + std::to_string(n); }
static const char *place_name(const std::string &level) {
    static const char *names[][2] = {
        {"PrivetDr", "Number Four, Privet Drive"}, {"FlyingFordCutScene", "The Flying Car"}, {"Adv1Willow", "The Whomping Willow"},
        {"Entryhall_hub", "The Entrance Hall"}, {"Grandstaircase_hub", "The Grand Staircase"}, {"Grounds_hub", "The Castle Grounds"},
        {"Grounds_Night", "The Grounds at Night"}, {"Ch1Rictusempra", "The Rictusempra Challenge"}, {"Ch2Skurge", "The Skurge Challenge"},
        {"Ch3Diffindo", "The Diffindo Challenge"}, {"Ch4Spongify", "The Spongify Challenge"}, {"Ch6WizardCard", "The Bronze Card Challenge"},
        {"Ch7Gryffindor", "The Gryffindor Challenge"}, {"Adv3DungeonQuest", "The Dungeons"}, {"Adv4Greenhouse", "The Greenhouses"},
        {"Adv6Goyle", "In Search of Goyle"}, {"Adv7SlythComRoom", "The Slytherin Common Room"}, {"Adv8Forest", "The Forbidden Forest"},
        {"Adv9Aragog", "Aragog's Lair"}, {"Adv11aCorridor", "The Hidden Corridor"}, {"Adv11bSecrets", "Below the School"},
        {"Adv12Chamber", "The Chamber of Secrets"}, {"Quidditch", "The Quidditch Pitch"}, {"Quidditch_Intro", "Quidditch Practice"},
        {"Arena", "The Duelling Club"}, {"BeanRewardRoom", "The Bean Bonus Room"}, {"GreatHall_G", "The Great Hall"}, {"Sepia_Hallway", "Riddle's Memory"}};
    for (auto &n : names)
        if (!strcasecmp(n[0], level.substr(0, level.find('.')).c_str())) return n[1];
    return level.substr(0, 4) == "Duel" ? "The Duelling Club" : "Hogwarts";
}
static void find_slots() {
    for (Slot &s : slots) drop_picture(s.shot);
    slots.clear();
    for (int n = 1; n < 100; n++) {
        struct stat st;
        if (stat((slot_dir(n) + "/Save0.usa").c_str(), &st)) continue;
        Slot s = {n, st.st_mtime, "Hogwarts"};
        if (FILE *f = fopen((slot_dir(n) + "/place.txt").c_str(), "r")) {
            char b[100] = "";
            if (fgets(b, 100, f)) s.place = place_name(b);
            fclose(f);
        }
        if (SDL_Surface *p = SDL_LoadBMP((slot_dir(n) + "/picture.bmp").c_str())) {
            SDL_Surface *c = SDL_ConvertSurface(p, SDL_PIXELFORMAT_ABGR8888);
            s.shot = make_picture(c->pixels, c->w, c->h);
            SDL_DestroySurface(p), SDL_DestroySurface(c);
        }
        slots.push_back(s);
    }
    std::sort(slots.begin(), slots.end(), [](const Slot &a, const Slot &b) { return a.when > b.when; });
}
static void use_slot(int n) { // where the engine saves and loads from now on
    mkdir((home() + "/Save").c_str(), 0755), mkdir(slot_dir(n).c_str(), 0755), mkdir((slot_dir(n) + "/cache").c_str(), 0755);
    std::string p = "C:\\user\\Harry Potter II\\Save\\Game " + std::to_string(n) + "\\";
    u32 sys = M32(export_addr("Core", "?GSys@@3PAVUSystem@@A")), paths = M32(sys + 0x70);
    put_string(sys + 0x34, p), put_string(sys + 0x40, p);
    for (u32 i = 0; i < M32(sys + 0x74); i++)
        if (utf8(M32(paths + 12 * i)).find(".usa") != std::string::npos) put_string(paths + 12 * i, p + "*.usa");
}
static int current;
static std::vector<u32> small;
static const int SW = 480, SH = 270;
extern bool grab_small(std::vector<u32> &to, int w, int h); // render.cpp
void remember_picture() {
    static float last;
    if (page != NONE || seconds() - last < .4f || !player() || flag(player(), "bShowLoadingScreen") || flag(book(), "bIsOpen")) return;
    last = seconds();
    grab_small(small, SW, SH);
}
void saved(const std::string &file) {
    std::string d = file.substr(0, file.rfind('/'));
    if (FILE *f = fopen((d + "/place.txt").c_str(), "w")) fputs(text(obj(player(), "Level"), "LevelEnterText").c_str(), f), fclose(f);
    if (small.empty()) return;
    SDL_Surface *s = SDL_CreateSurfaceFrom(SW, SH, SDL_PIXELFORMAT_ABGR8888, small.data(), SW * 4), *b = SDL_ConvertSurface(s, SDL_PIXELFORMAT_BGR24);
    SDL_SaveBMP(b, (d + "/picture.bmp").c_str()), SDL_DestroySurface(s), SDL_DestroySurface(b);
}

// --- moving between pages ---
static void show(Page p) { page = p, hot = top = 0, grab = -1, dragging = false, opened = seconds(); }
static void go(Page p) { hot_behind[depth & 3] = hot, behind[depth++ & 3] = page, show(p); }
static void back() {
    if (page == START) return;
    if (page == OPTIONS) save_settings();
    int was = depth > 0 ? hot_behind[(depth - 1) & 3] : 0;
    show(depth > 0 ? behind[--depth & 3] : NONE);
    hot = was;
}
static float curtain; // since when a new level is on its way: the old one must not blink through
static void close_all() { depth = 0, page = NONE, titled = false, view.on = false; }
static void ask(const std::string &q, std::function<void()> f) { question = q, yes = f, go(ASK), hot = 1; }
static void travel(const char *level) {
    if (u32 b = book())
        if (flag(b, "bIsOpen")) run(b, "CloseBook");
    run(console(), "ChangeLevel", {{"lev", 0, level}, {"flag", 0}});
    curtain = seconds();
}
static void new_game() {
    find_slots();
    int n = 1;
    for (bool taken = true; taken; n += taken) {
        taken = false;
        for (Slot &s : slots) taken |= s.number == n;
    }
    use_slot(current = n);
    save_settings(), close_all();
    travel("PrivetDr.unr");
}
static void load(int n) {
    use_slot(current = n);
    close_all();
    if (u32 b = book())
        if (flag(b, "bIsOpen")) run(b, "CloseBook");
    curtain = seconds();
    console("LoadGame 0");
}
void open_options() { depth = 0, page = NONE, go(OPTIONS); }
void open_load() { depth = 0, page = NONE, find_slots(), go(LOAD); }
static void to_title() { travel("Grounds_Night.unr"), titled = true, depth = 0, find_slots(), show(START); }
void open_start() { titled = true, depth = 0, find_slots(), show(START); }
void open_leave() {
    depth = 0, page = NONE;
    ask("Leave this game? What happened since your last save will be lost.", to_title);
}

// --- keys ---
struct Action {
    const char *label, *command; // what the game calls it
};
static const Action actions[] = {{"Forward", "MoveForward"}, {"Back", "MoveBackward"}, {"Step left", "StrafeLeft"}, {"Step right", "StrafeRight"},
                                 {"Cast a spell", "AltFire"}, {"Jump", "Jump"}, {"Drink a potion", "Button bDrinkWiggenwell"},
                                 {"Map", "button bOpenMap"}, {"Skip a scene", "button bSkipCutScene"}};
static std::string answer(const char *command) { // what the engine's console says to it
    static u32 exec = export_addr("WinDrv", "?Exec@UWindowsViewport@@UAEHPBGAAVFOutputDevice@@@Z");
    static std::string got;
    static u32 ear = 0;
    if (!ear) {
        ear = gmalloc(8), M32(ear) = gmalloc(8);
        M32(M32(ear)) = METHOD((u32, u32 t, u32) { got += utf8(t); });
    }
    got.clear();
    u32 line = gwide(command), at = 0x28, table = export_addr("WinDrv", "??_7UWindowsViewport@@6BFExec@@@");
    while (at < 0x40 && M32(viewport + at) != table) at += 4;
    guest_call(exec, {line, ear}, viewport + at);
    gfree(line);
    return got;
}
static std::string key_name(int vk) { return answer(("KEYNAME " + std::to_string(vk)).c_str()); }
static std::string binding(int vk) { return answer(("KEYBINDING " + key_name(vk)).c_str()); }
static bool does(const std::string &b, const char *cmd) {
    for (size_t i = 0; i < b.size();) {
        size_t e = b.find('|', i);
        if (e == b.npos) e = b.size();
        std::string p = b.substr(i, e - i);
        while (!p.empty() && p[0] == ' ') p.erase(0, 1);
        while (!p.empty() && p.back() == ' ') p.pop_back();
        if (!strcasecmp(p.c_str(), cmd)) return true;
        i = e + 1;
    }
    return false;
}
static std::string nice(std::string k) {
    static const char *t[][2] = {{"LeftMouse", "Left button"}, {"RightMouse", "Right button"}, {"MiddleMouse", "Middle button"}, {"Ctrl", "Control"}, {"Escape", "Esc"}};
    for (auto &x : t)
        if (k == x[0]) return x[1];
    return k;
}
static std::string keys_for(const Action &a) {
    static std::map<std::string, std::pair<float, std::string>> known; // asking takes a moment
    auto &[when, s] = known[a.command];
    if (seconds() - when < 1 && grab < 0) return s;
    when = seconds(), s.clear();
    int n = 0;
    for (int k = 1; k < 0xe0 && n < 3; k++)
        if (does(binding(k), a.command)) s += (n++ ? ", " : "") + nice(key_name(k));
    return s.empty() ? "none" : s;
}
bool menu_grab(int vk) {
    if (grab < 0) return false;
    const Action &a = actions[grab];
    grab = -1;
    if (vk == 27) return true;
    for (int k = 1; k < 0xe0; k++) { // the old keys lose this action, and keep the others they have
        std::string b = binding(k), rest;
        if (!does(b, a.command)) continue;
        for (size_t i = 0; i < b.size();) {
            size_t e = std::min(b.find('|', i), b.size());
            std::string p = b.substr(i, e - i);
            if (!does(p, a.command)) rest += (rest.empty() ? "" : " | ") + p;
            i = e + 1;
        }
        tell("SET Input %s %s", key_name(k).c_str(), rest.c_str());
    }
    std::string b = binding(vk);
    tell("SET Input %s %s%s%s", key_name(vk).c_str(), b.c_str(), b.empty() ? "" : " | ", a.command);
    return true;
}

// --- what is on each page ---
static const char *tabs[] = {"Picture", "Sound", "Controls", "Game"};
static std::string percent(float v) { return std::to_string((int)(v * 100 + .5f)) + "%"; }
static Row slide(const char *label, float &v, float lo, float hi, float step, const char *help, std::function<std::string()> say = nullptr) {
    Row r;
    r.label = label, r.help = help, r.slider = (v - lo) / (hi - lo), r.value = say ? say() : percent(r.slider);
    r.turn = [&v, lo, hi, step](int d) { v = SDL_clamp(v + d * step, lo, hi), apply(); };
    r.drag = [&v, lo, hi](float k) { v = lo + SDL_clamp(k, 0.f, 1.f) * (hi - lo), apply(); };
    return r;
}
static Row choice(const char *label, bool &v, const char *help, const char *on = "On", const char *off = "Off") {
    Row r;
    r.label = label, r.help = help, r.value = v ? on : off;
    r.act = [&v] { v = !v, apply(); };
    r.turn = [&v](int) { v = !v, apply(); };
    return r;
}
static void build() {
    rows.clear();
    auto add = [](const char *l, std::function<void()> f, const char *help = "") { rows.push_back({l, "", help, f}); };
    static const char *levels[] = {"Easy", "Medium", "Hard"};
    if (page == START) {
        if (!slots.empty()) {
            rows.push_back({"Continue", "", "", [] { load(slots[0].number); }});
            rows.back().help = slots[0].place;
        }
        add("New Game", [] { go(LEVEL), hot = settings.difficulty; }, "Begin the second year at Hogwarts");
        if (!slots.empty()) add("Load Game", [] { find_slots(), go(LOAD); }, "Go back to one of your saved games");
        add("Options", [] { go(OPTIONS); }, "Picture, sound, controls and more");
        if (!PAD) add("Quit", [] { extern void leave(); leave(); }, "");
    } else if (page == LEVEL) {
        static const char *about[] = {"For a relaxed walk through the story", "As the game was meant to be", "Creatures hit harder and forgive less"};
        for (int i = 0; i < 3; i++) add(levels[i], [i] { settings.difficulty = i, new_game(); }, about[i]);
        add("Back", [] { back(); }, "");
    } else if (page == LOAD) {
        for (Slot &s : slots) {
            char b[64];
            strftime(b, 64, "%e %B, %H:%M", localtime(&s.when));
            int n = s.number;
            rows.push_back({s.place, b, "", [n] {
                                if (titled) load(n);
                                else ask("Load this game? What happened since your last save will be lost.", [n] { load(n); });
                            }});
        }
        if (rows.empty()) add("There are no saved games yet", [] { back(); }, "The game saves itself when you touch one of the glowing books");
    } else if (page == ASK) {
        add("Yes", [] { auto f = yes; back(), f(); });
        add("No", [] { back(); });
    } else if (page == OPTIONS) {
        Settings &s = settings;
        if (tab == 0) {
            rows.push_back(slide("Field of view", s.lens, .8f, 1.35f, .05f, "How much of the world you see around Harry", [] {
                float k = (float)width / 480 / (4 / 3.f);
                return std::to_string((int)(2 * atanf(k * settings.lens) * 180 / (float)M_PI + .5f)) + "\u00b0";
            }));
            rows.push_back(slide("Brightness", s.bright, 0, 1, .05f, "Until you can just make out the dark corners"));
            if (!PAD) rows.push_back(choice("Window", s.full, "Also with \u2318F", "Full screen", "Window"));
            rows.push_back(choice("Smooth pictures", s.sync, "Waits for the screen, so that no picture is torn"));
            rows.push_back(choice("Look", s.old_look, "As it was in 2002: 640 by 480 points, black borders and all", "Original 2002", "Remastered"));
        } else if (tab == 1) {
            rows.push_back(slide("Music", s.music, 0, 1, .05f, "The orchestra"));
            rows.push_back(slide("Sounds and voices", s.sound, 0, 1, .05f, "Spells, steps and everyone's voices"));
            rows.push_back(choice("Subtitles", s.subtitles, "What people say, in writing"));
        } else if (tab == 2) {
            rows.push_back(slide("Mouse speed", s.speed, 0, 1, .05f, "How quickly you look around"));
            rows.push_back(choice("Look up and down", s.invert, "Which way the view tips when you push the mouse away", "Inverted", "Normal"));
            rows.push_back(choice("Camera", s.center, "Whether the camera swings back behind Harry by itself", "Follows Harry", "Stays put"));
            for (int i = 0; i < (int)SDL_arraysize(actions); i++) {
                Row r;
                r.label = actions[i].label, r.value = grab == i ? "press a key..." : keys_for(actions[i]);
                r.help = grab == i ? "Esc leaves it as it was" : "Enter, then the key you want";
                r.act = [i] { grab = i; };
                rows.push_back(r);
            }
        } else {
            Row r;
            r.label = "Difficulty", r.value = levels[SDL_clamp(s.difficulty, 0, 2)], r.help = "How hard creatures hit";
            r.turn = [](int d) { settings.difficulty = (settings.difficulty + d + 3) % 3, apply(); };
            r.act = [] { settings.difficulty = (settings.difficulty + 1) % 3, apply(); };
            rows.push_back(r);
            rows.push_back(choice("Drink potions by himself", s.quaff, "Harry takes a Wiggenweld Potion before it is too late"));
            rows.push_back(choice("Shaking picture", s.shake, "When something heavy lands"));
        }
    }
    hot = SDL_clamp(hot, 0, (int)rows.size() - 1);
}

// --- where things are ---
struct Box {
    float x, y, w, h;
    bool in(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; }
};
static const float LEFT_X = 44;
static Box panel() {
    if (page == OPTIONS) return {28, 26, 440, 428};
    if (page == LOAD) return {28, 26, 440, 428};
    if (page == ASK) return {width / 2.f - 190, 160, 380, 150};
    return {0, 0, 0, 0};
}
static int fits() { return page == LOAD ? 6 : page == OPTIONS ? 10 : 20; }
static Box row_box(int i) {
    i -= top;
    if (page == START || page == LEVEL) return {LEFT_X, (page == LEVEL ? 262.f : 236.f) + i * 36, 260, 34};
    if (page == ASK) return {width / 2.f - 130 + i * 140, 262, 120, 30};
    if (page == LOAD) return {42, 78 + i * 58.f, 412, 54};
    return {42, 88 + i * 28.f, 412, 26};
}
static Box tab_box(int i) { return {42 + i * 103.f, 44, 103, 28}; }
static Box back_box() { return {42, 418, 120, 24}; }

void menu_press(MenuKey k) {
    build();
    int n = (int)rows.size();
    if (page == ASK && (k == M_LEFT || k == M_RIGHT)) k = k == M_LEFT ? M_UP : M_DOWN;
    if (k == M_UP) hot = hot > 0 ? hot - 1 : n - 1;
    if (k == M_DOWN) hot = hot < n - 1 ? hot + 1 : 0;
    if ((k == M_NEXT || k == M_PREV) && page == OPTIONS) tab = (tab + (k == M_NEXT ? 1 : 3)) % 4, hot = top = 0;
    if ((k == M_LEFT || k == M_RIGHT) && n && rows[hot].turn) rows[hot].turn(k == M_RIGHT ? 1 : -1);
    if (k == M_OK && n && rows[hot].act) rows[hot].act();
    if (k == M_BACK) back();
    if (hot < top) top = hot;
    if (hot >= top + fits()) top = hot - fits() + 1;
}
static Box bar(int i) {
    Box b = row_box(i);
    return {b.x + 196, b.y + 8, 140, 10};
}
void menu_pointer(float x, float y) {
    bool moved = fabsf(x - mouse_x) + fabsf(y - mouse_y) > .5f;
    mouse_x = x, mouse_y = y;
    if (!moved || page == NONE) return;
    build();
    if (dragging) return void(rows[hot].drag && (rows[hot].drag((x - bar(hot).x) / bar(hot).w), 0));
    for (int i = top; i < (int)rows.size() && i < top + fits(); i++)
        if (row_box(i).in(x, y)) hot = i;
}
void menu_click(bool down) {
    if (!down) return void(dragging = false);
    build();
    if (page == OPTIONS)
        for (int i = 0; i < 4; i++)
            if (tab_box(i).in(mouse_x, mouse_y)) return void((tab = i, hot = top = 0));
    if ((page == OPTIONS || page == LOAD || page == LEVEL) && back_box().in(mouse_x, mouse_y)) return back();
    for (int i = top; i < (int)rows.size() && i < top + fits(); i++) {
        if (!row_box(i).in(mouse_x, mouse_y)) continue;
        hot = i;
        if (rows[i].drag) dragging = true, rows[i].drag((mouse_x - bar(i).x) / bar(i).w);
        else if (rows[i].act) rows[i].act();
        return;
    }
}
void menu_wheel(float up) { top = SDL_clamp(top - (up > 0 ? 1 : -1), 0, SDL_max(0, (int)rows.size() - fits())); }

// --- drawing ---
static const Color GOLD = 0xffe9a8ff, DEEP = 0xe0962aff, PALE = 0xe9e4d8ff, QUIET = 0xa9b0d0ff;
static void shade_left() { // darkness under the title's words
    static Picture p;
    if (!p.id) {
        u32 px[64];
        for (int i = 0; i < 64; i++) px[i] = 0x140402 | (u32)(190 * (1 - i / 63.f) * (1 - i / 63.f)) << 24;
        p = make_picture(px, 64, 1, true);
    }
    ui_picture(p, 0, 0, 432, 480);
}
static void draw_logo(float x, float y, float h, float alpha) {
    const Picture &a = picture("HP_Titles.titles.cosLogo1"), &b = picture("HP_Titles.titles.cosLogo2");
    Color c = 0xffffff00 | (u32)(alpha * 255);
    ui_add(true);
    ui_picture(a, x, y, h, h, c), ui_picture(b, x + h, y, h, h, c);
    ui_add(false);
}
static void draw_slider(const Row &r, int i) {
    Box b = bar(i);
    ui_rect(b.x - 1.5f, b.y - 1.5f, b.w + 3, b.h + 3, 0xf0c060ff, 0x7a4a12ff);
    ui_rect(b.x, b.y, b.w, b.h, 0x0c0f2cff, 0x1a2050ff);
    ui_rect(b.x, b.y, b.w * r.slider, b.h, 0x8fe07aff, 0x2f8a2cff);
    ui_rect(b.x + b.w * r.slider - 2.5f, b.y - 3, 5, b.h + 6, 0xffe9a8ff, 0xc07a1cff);
}
static bool loading; // the game shows its loading screen
static void arrow(float x, float y, float size) { // the game's golden arrow, its middle at x, y
    ui_picture(picture("HP2_Menu.Icons.HP2FolioRightOver"), x - size / 2 + sinf(seconds() * 5), y - size * .4f, size, size * .8f, 0xffffffff, 0, 0, .53f, .424f);
}
static void draw_pointer() { // what UWindowRootWindow.DrawMouse does: a hand with a wand, and the spark HPConsole puts at its tip
    float x, y;
    if (!pointer(x, y)) return;
    ui_picture(picture("UWindow.Icons.MouseCursor"), x, y, 64, 64);
    ui_fire("HP2_Menu.Icons.WandSpark", x - 32, y - 32, 64, 64);
}
static void scene_words() { // what is said, in the middle and clear of the edges, readable on any picture
    extern std::string words[2];
    for (int i = 0; i < 2; i++) {
        for (size_t a; (a = words[i].find('<')) != std::string::npos;) { // notes for the actors, like <laugh>
            size_t b = words[i].find('>', a);
            words[i].erase(a, b == std::string::npos ? b : b - a + 1);
        }
        if (words[i].find_first_not_of(' ') == std::string::npos || !settings.subtitles) continue;
        const float size = 19, step = 24;
        auto lines = wrap(words[i], size, SDL_min(width - 120.f, 620.f));
        float y = i ? 40 : 480 - 26 - step * (lines.size() - 1), middle = width / 2.f;
        if (i) ui_rect(0, 0, width, y + step * lines.size() + 10, 0x000010a0, 0x00001000);
        else ui_rect(0, y - 60, width, 540 - y, 0x00001000, 0x000010b0);
        for (auto &l : lines) {
            for (int a = 0; a < 8; a++) ui_text(l, size, middle + 1.2f * cosf(a * (float)M_PI / 4), y + 1.2f * sinf(a * (float)M_PI / 4) + .4f, CENTER, 0x05051860, 0x05051860);
            ui_text(l, size, middle, y, CENTER, 0xf4f1ffff, 0xc9ccffff);
            y += step;
        }
    }
    words[0].clear(), words[1].clear();
}
static void draw_skip() { // the last picture goes dark, the next one opens; the game's hourglass only if it takes a while
    float t = since_skip(), dark = t >= 0 ? t * 5 : 1 + t * 3;
    if (dark <= 0) return;
    ui_rect(0, 0, width, 480, (u32)(SDL_min(dark, 1.f) * 255), (u32)(SDL_min(dark, 1.f) * 255));
    static const char *glass[] = {"HP2_Menu.Icons.FF1", "HP2_Menu.Icons.FF2", "HP2_Menu.Icons.FF3"};
    if (t > .8f) ui_picture(picture(glass[(int)(seconds() * 5) % 3]), width / 2.f - 48, 240 - 48, 96, 96);
}
void menu_draw() {
    bool shown = loading;
    loading = false;
    if (curtain && !shown && seconds() - curtain < 4) return ui_begin(), ui_rect(0, 0, width, 480, 0x000000ff), ui_end();
    if (page == NONE) {
        ui_begin();
        draw_skip();
        scene_words();
        if (touch) touch_draw();
        if (game_menu_open() || shopping()) draw_pointer(); // the game leaves it to Windows
        ui_end();
        return;
    }
    build();
    float t = seconds() - opened, in = SDL_min(1.f, t * 5);
    ui_begin();
    if (page == LOAD || page == OPTIONS) glide = 0;
    if (page == START || page == LEVEL) {
        shade_left();
        draw_logo(26, 4, 200, in);
        if (page == LEVEL) ui_text("How brave are you?", 22, LEFT_X, 246, LEFT, PALE);
        for (int i = 0; i < (int)rows.size(); i++) {
            Box b = row_box(i);
            bool h = i == hot;
            float size = h ? 27 : 24;
            ui_text(rows[i].label, size, b.x + (h ? 6 : 0), b.y + 26, LEFT, h ? GOLD : PALE, h ? DEEP : 0xb9b4a8ff, BOLD);
        }
        Box b = row_box(hot);
        glide += (b.y + 17 - glide) * (fabsf(glide - b.y) > 200 ? 1 : .25f); // it flies from row to row
        butterfly(b.x - 21, glide, 32, spin());
        ui_text(rows[hot].help, 13, LEFT_X, 456, LEFT, QUIET, 0, ITALIC);
    } else {
        if (page == ASK) ui_blur(.85f * in);
        Box p = panel();
        ui_frame(p.x, p.y, p.w, p.h, .96f * in);
        if (page == ASK) {
            float y = p.y + 44;
            for (auto &l : wrap(question, 17, p.w - 60)) ui_text(l, 17, width / 2.f, y, CENTER, PALE), y += 22;
        }
        if (page == LOAD) ui_text("Load Game", 21, 48, 66, LEFT, GOLD, DEEP, BOLD);
        if (page == OPTIONS)
            for (int i = 0; i < 4; i++) {
                Box b = tab_box(i);
                bool on = i == tab, over = b.in(mouse_x, mouse_y);
                if (on) ui_rect(b.x + 4, b.y + b.h, b.w - 8, 2, DEEP);
                ui_text(tabs[i], 18, b.x + b.w / 2, b.y + 20, CENTER, on ? GOLD : over ? PALE : QUIET, on ? DEEP : 0, on ? BOLD : BOOK);
            }
        for (int i = top; i < (int)rows.size() && i < top + fits(); i++) {
            Box b = row_box(i);
            const Row &r = rows[i];
            bool h = i == hot;
            if (h && page != ASK) ui_rect(b.x, b.y, b.w, b.h, 0x4a5cc060, 0x2c388840);
            if (page == ASK) {
                ui_text(r.label, h ? 21 : 19, b.x + b.w / 2, b.y + 21, CENTER, h ? GOLD : PALE, h ? DEEP : 0, BOLD);
                if (h) arrow(b.x + b.w / 2 - text_width(r.label, 21, BOLD) / 2 - 18, b.y + 15, 20);
                continue;
            }
            if (page == LOAD) {
                float k = 0;
                for (Slot &s : slots)
                    if (&s - slots.data() == i && s.shot.id) ui_rect(b.x + 3, b.y + 3, 86, 48, 0xc08a30ff, 0x7a4a12ff), ui_picture(s.shot, b.x + 4, b.y + 4, 84, 46), k = 94;
                ui_text(r.label, 17, b.x + k + 6, b.y + 24, LEFT, h ? GOLD : PALE, h ? DEEP : 0, h ? BOLD : BOOK);
                ui_text(r.value, 13, b.x + k + 6, b.y + 42, LEFT, QUIET);
                if (h) arrow(b.x + b.w - 20, b.y + 27, 22);
                continue;
            }
            if (h) arrow(b.x + 10, b.y + 13, 16);
            ui_text(r.label, 16, b.x + 22, b.y + 18, LEFT, h ? GOLD : PALE, h ? DEEP : 0);
            if (r.slider >= 0) draw_slider(r, i);
            else if (r.turn && h) ui_text("\u2039", 16, b.x + 186, b.y + 18, LEFT, GOLD), ui_text("\u203a", 16, b.x + b.w - 8, b.y + 18, RIGHT, GOLD);
            ui_text(r.value, 15, b.x + b.w - (r.slider >= 0 ? 10 : 22), b.y + 18, RIGHT, h ? 0xffffffff : QUIET);
        }
        if (page != ASK && hot < (int)rows.size()) {
            bool over = back_box().in(mouse_x, mouse_y);
            ui_text("\u2039 Back", 16, 48, 434, LEFT, over ? GOLD : PALE, over ? DEEP : 0, BOLD);
            ui_text(rows[hot].help, 13, 452, 434, RIGHT, QUIET, 0, ITALIC);
        }
        if (top + fits() < (int)rows.size()) ui_text("more", 11, 248, 408, CENTER, QUIET, 0, ITALIC);
    }
    draw_pointer();
    ui_end();
}
void loading_picture() { loading = true; }

// --- the title: the castle at night, seen from the air ---
static void title_camera() {
    float t = seconds() * .06f;
    view.on = true;
    view.at[0] = 30 + 90 * sinf(t), view.at[1] = 760 + 90 * cosf(t * .7f), view.at[2] = 440 + 30 * sinf(t * 1.3f);
    view.turn[0] = 700 + (int)(200 * sinf(t * 1.1f)), view.turn[1] = 46500 + (int)(500 * sinf(t * .9f)), view.turn[2] = 0;
    view.angle = 70;
}
void menu_tick() { // before every picture
    extern bool hide_flat;
    static u32 level;
    static bool playing;
    u32 h = player(), now = obj(h, "Level");
    if (now && now != level) level = now, playing = false, curtain = 0, apply();
    if (titled && h) {
        title_camera();
        set_flag(h, "bHidden", true);
        if (!playing) playing = true, run(h, "StopAllMusic", {}), run(h, "PlayMusic", {{"Song", 0, "sm_dia_Ambient02_01"}, {"FadeInTime", 0x3f000000}});
    }
    hide_flat = titled || page == OPTIONS; // in the options you see the world change behind them
    if (u32 p = obj(book(), "curPage"); p && page == NONE && is_a(p, "FEInGamePage"))
        if (u32 w = obj(p, "ConfirmQuit")) M32(var(p, "ConfirmQuit")) = 0, run(w, "Close", {{"bByParent", 0}}), open_leave();
    if (u32 cam = obj(h, "Cam"); cam && !old_look) // the eye turns with the hand, not an eighth of a second later
        if (u8 mode = M8(var(cam, "CameraMode")); mode == 3 || mode == 6 || mode == 8) F32(var(cam, "CurrentSet") + 16) = 0;
    if (static bool track = getenv("COS_TRACK"); track && h && obj(h, "Cam")) { // for tests: where Harry and the camera are, picture by picture
        u32 a = var(h, "Location"), b = var(obj(h, "Cam"), "Location"), v = var(h, "Velocity");
        logf_("track %.3f %.3f %.3f  %.3f %.3f %.3f  %.2f\n", F32(a), F32(a + 4), F32(a + 8), F32(b), F32(b + 4), F32(b + 8), hypotf(F32(v), F32(v + 4)));
        extern float last_angle;
        u32 r = var(obj(h, "Cam"), "Rotation");
        u32 t = var(obj(obj(h, "Cam"), "CamTarget"), "Location");
        logf_("lens %.2f turned %d %d mode %d target %.2f %.2f %.2f drawn %.2f\n", last_angle, (s16)M32(r), (s16)M32(r + 4), M8(var(obj(h, "Cam"), "CameraMode")), F32(t), F32(t + 4), F32(t + 8), F32(a + 8) + F32(var(h, "PrePivot") + 8) + F32(var(h, "SavedPrePivotZ")));
    }
    if (h && !settings.shake)
        if (u32 a = var(h, "shaketimer")) F32(a) = 0;
    remember_picture();
}
void init_menu() {
    load_settings();
    hook("ChangePageNamed", "FEBook", [](Call &k) { // the old options pages: ours instead
        k.go();
        u32 b = k.self, p = obj(b, "curPage");
        static bool inside;
        if (inside || !(is_a(p, "FEInputPage") || is_a(p, "FESoundVideoPage") || is_a(p, "FEOptionsPage"))) return;
        inside = true;
        tab = is_a(p, "FEInputPage") ? 2 : 0;
        run(b, "ChangePageNamed", {{"Name", 0, "INGAME"}});
        open_options();
        inside = false;
    });
    hook("ProcessTrigger", "NewMusicTrigger", [](Call &k) { // the castle under the start menu has music of its own: one piece at a time
        if (titled) set_flag(k.self, "Triggered", true), set_flag(k.self, "FadeOutAllSongs", false);
        k.go();
    });
    hook("ExitFromGame", "FEBook", [](Call &k) {
        k.go();
        to_title();
    });
}
