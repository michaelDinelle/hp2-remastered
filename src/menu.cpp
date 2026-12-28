#include "menu.h"
#include "gl.h"
#include "touch.h"
#include "script.h"
#include "ui.h"
#include "video.h"
#include <algorithm>
#include <dirent.h>
#include <filesystem>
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
    const char *section = nullptr;       // a heading above it
    std::function<void()> show;          // what it does, in the card's window
};
static Page page, behind[4];
static int hot_behind[4], depth, hot, tab, grab = -1;
static bool above;         // the arrows are in the bar on top...
static int cell;           // ...at this part of it: 0 is the way back, then the pages
static float scroll, wish; // how far the list has moved up, and how far it should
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
            {"subtitles", 0, &s.subtitles}, {"screen sync", 0, &s.sync}, {"original look", 0, &s.old_look}, {"shake", 0, &s.shake}, {"malfoid", 0, &s.malfoid},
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

// --- the game's own sounds for menus ---
static void play(const char *name, float volume) {
    static std::map<std::string, u32> known;
    auto [i, fresh] = known.try_emplace(name);
    if (fresh) i->second = run(player(), "DynamicLoadObject", {{"ObjectName", 0, ("HPSounds." + std::string(name)).c_str()}, {"ObjectClass", find_object("Class", "Sound")}});
    if (!i->second || !settings.sound) return;
    static u32 library, how = export_addr("ALAudio", "?PlaySound@UALAudioSubsystem@@UAEHPAVAActor@@HPAVUSound@@VFVector@@MMMHMM@Z");
    if (!library) each_object([](u32 o) { if (is_a(o, "ALAudioSubsystem")) library = o; });
    auto bits = [](float f) { u32 b; return memcpy(&b, &f, 4), b; };
    u32 h = player(), at = var(h, "Location");
    // as the game's menu book does it: heard anywhere, also while the world stands still; each replaces the one before
    if (library && h) guest_call(how, {h, 0x7f0006, i->second, M32(at), M32(at + 4), M32(at + 8), bits(volume), bits(100000), bits(1), 0x114, 0, 0}, library);
}

// --- moving between pages ---
static void show(Page p) { page = p, hot = 0, grab = -1, above = dragging = false, scroll = wish = 0, opened = seconds(); }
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
// What a setting does, played in the card's window: drawn below, with the rest.
static void show_world(), show_shake(), show_window(), show_torn(), show_music(), show_sounds(), show_words(), show_speed(), show_tilt(), show_level(), show_keys(), show_spell(), show_potion(), show_malfoy();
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
        static const char *about[] = {"Spells come slowly, and enemies tire soon", "As the game was meant to be", "Spells come three times as fast, and enemies endure"};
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
        if (rows.empty()) add("There are no saved games yet", [] { back(); }, "The game is saved when Harry touches one of the glowing books.");
        rows[0].section = "Your games";
    } else if (page == ASK) {
        add("Yes", [] { auto f = yes; back(), f(); });
        add("No", [] { back(); });
    } else if (page == OPTIONS) {
        Settings &s = settings;
        const char *section = nullptr;
        auto put = [&](Row r, void (*show)() = nullptr) { r.section = section, section = nullptr, r.show = show, rows.push_back(r); };
        if (tab == 0) {
            section = "View";
            put(slide("Field of view", s.lens, .8f, 1.35f, .05f, "How much of the world you see to Harry's left and right. A wide view shows more, a narrow one brings everything closer.", [] {
                float k = (float)width / 480 / (4 / 3.f);
                return std::to_string((int)(2 * atanf(k * settings.lens) * 180 / (float)M_PI + .5f)) + "\u00b0";
            }), show_world);
            put(slide("Brightness", s.bright, 0, 1, .05f, "Set it so that you can only just make out what is in the dark corners."), show_world);
            put(choice("Camera shake", s.shake, "The picture trembles when something heavy lands nearby."), show_shake);
            section = "Screen";
            if (!PAD) put(choice("Window", s.full, "The whole screen, or a window beside your other ones. \u2318F changes it at any time.", "Full screen", "Window"), show_window);
            put(choice("Smooth pictures", s.sync, "Every picture waits for the screen, so that none is torn in two."), show_torn);
            put(choice("Look", s.old_look, "Original shows the game as it was in 2002: 640 by 480 points, black borders and all.", "Original 2002", "Remastered"), show_world);
        } else if (tab == 1) {
            section = "Volume";
            put(slide("Music", s.music, 0, 1, .05f, "How loud the orchestra plays."), show_music);
            put(slide("Sounds and voices", s.sound, 0, 1, .05f, "Spells, footsteps, and everyone at Hogwarts who has something to say."), show_sounds);
            section = "Words";
            put(choice("Subtitles", s.subtitles, "What people say, in writing at the foot of the picture."), show_words);
        } else if (tab == 2) {
            section = "Looking around";
            put(slide(touch ? "Speed of the view" : "Mouse speed", s.speed, 0, 1, .05f, touch ? "How far the view turns when your finger moves." : "How far the view turns when your hand moves."), show_speed);
            put(choice("Up and down", s.invert, "Which way the view tips when you push away from you.", "Inverted", "Normal"), show_tilt);
            put(choice("Camera", s.center, "Follows Harry: it levels itself while he walks, and comes round when you steer with one thumb. Stays put: only you move it.", "Follows Harry", "Stays put"), show_level);
            if (!touch) section = "Keys";
            for (int i = 0; !touch && i < (int)SDL_arraysize(actions); i++) {
                Row r;
                r.label = actions[i].label, r.value = grab == i ? "press a key..." : keys_for(actions[i]);
                r.help = grab == i ? "Press the key or mouse button you want for this. Esc leaves it as it was." : "Press Enter, and then the key or mouse button you want for this.";
                r.act = [i] { grab = i; };
                put(r, show_keys);
            }
        } else {
            section = "Harry's year";
            Row r;
            r.label = "Difficulty", r.value = levels[SDL_clamp(s.difficulty, 0, 2)], r.help = "Medium: spells fly at Harry twice as fast as on Easy. Hard: three times. Those who chase him run faster, and his great enemies endure more.";
            r.turn = [](int d) { settings.difficulty = (settings.difficulty + d + 3) % 3, apply(); };
            r.act = [] { settings.difficulty = (settings.difficulty + 1) % 3, apply(); };
            put(r, show_spell);
            put(choice("Automatic potions", s.quaff, "Harry takes a Wiggenweld Potion by himself, if he has one, before it is too late."), show_potion);
            section = "The cast";
            put(choice("Malfoy", s.malfoid, "Who makes Harry's year miserable: Draco, as in 2002, or Malfoid. The same lines, the same moves, better hair.", "Malfoid", "Draco"), show_malfoy);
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
static bool paged() { return page == OPTIONS || page == LOAD; } // these have a bar on top, a list, and a card that explains
static int cells() { return page == OPTIONS ? 5 : 1; }
static bool phone() {
    int w = 1, h = 1;
    SDL_GetWindowSize(window, &w, &h);
    return touch && SDL_min(w, h) < 600;
}
static Box page_box() {
    float side = SDL_max(SDL_max(inset_left, inset_right) + 8, 20.f), w = SDL_min(width - 2 * side, 860.f);
    return {(width - w) / 2, 14, w, (touch ? 466.f : 438.f) - 14};
}
static Box bar_box() { return {page_box().x, page_box().y, page_box().w, 46}; }
static Box list_box() {
    Box p = page_box();
    return {p.x, p.y + 52, p.w * .6f - 3, p.h - 52};
}
static Box card_box() {
    Box p = page_box();
    return {p.x + p.w * .6f + 3, p.y + 52, p.w * .4f - 3, p.h - 52};
}
static Box cell_box(int i) {
    Box b = bar_box();
    float first = 86, w = SDL_min((b.w - first - 30) / 4, 180.f);
    if (!i) return {b.x + 10, b.y + 4, first, b.h - 8};
    return {b.x + first + 18 + (i - 1) * w, b.y + 4, w, b.h - 8};
}
static Box delete_box() {
    Box c = card_box();
    return {c.x + c.w / 2 - 62, c.y + c.h - 50, 124, 30};
}
static float row_h() { return page == LOAD ? 62 : phone() ? 42 : touch ? 34 : 28; }
static float row_y(int i) { // in the list, before it is moved
    float y = 12;
    for (int k = 0; k <= i; k++) y += (rows[k].section ? k ? 34 : 26 : 0) + (k < i ? row_h() : 0);
    return y;
}
static float most() { return rows.empty() ? 0 : SDL_max(0.f, row_y((int)rows.size() - 1) + row_h() + 14 - list_box().h); }
static Box row_box(int i) {
    if (page == START || page == LEVEL) return {LEFT_X, (page == LEVEL ? 262.f : 236.f) + i * 36, 260, 34};
    if (page == ASK) return {width / 2.f - 130 + i * 140, 262, 120, 30};
    Box l = list_box();
    return {l.x + 14, l.y + row_y(i) - scroll, l.w - 28, row_h() - 1};
}
static bool seen(int i) { // not above or below the list's edges
    if (!paged()) return true;
    Box b = row_box(i), l = list_box();
    return b.y + b.h > l.y + 14 && b.y < l.y + l.h - 14;
}
static Box bar(int i) { // of a slider
    Box b = row_box(i);
    return {b.x + b.w * .53f, b.y + b.h / 2 - 2, b.w * .32f, 4};
}
static void in_sight() {
    if (!paged() || rows.empty()) return;
    float y = row_y(hot), h = list_box().h;
    wish = SDL_clamp(wish, y + row_h() + 18 - h, y - (rows[hot].section ? 38 : 14));
    wish = SDL_clamp(wish, 0.f, most());
}
static void open_page(int c) { // in the bar
    cell = c;
    if (c && c - 1 != tab) tab = c - 1, hot = 0, scroll = wish = 0, grab = -1;
}
static bool can_delete() { return page == LOAD && !slots.empty() && (titled || slots[hot].number != current); } // a game that is being played needs its place
static void ask_delete() {
    if (!can_delete()) return;
    int n = slots[hot].number;
    ask("Delete this saved game for good? \u201c" + slots[hot].place + "\u201d cannot be brought back.", [n] {
        std::error_code e;
        std::filesystem::remove_all(slot_dir(n), e);
        find_slots(), hot = 0;
    });
}

static void press(MenuKey k);
void menu_press(MenuKey k) {
    int was = hot, at = cell, part = above, on = page, old = tab;
    press(k);
    if (k == M_OK || on != page || old != tab) play("menu_sfx.GUI_Esc_Click3", .55f);
    else if (was != hot || part != above || at != cell || k == M_LEFT || k == M_RIGHT) play("menu_sfx.GUI_Esc_Rollover4", .4f);
}
static void press(MenuKey k) {
    build();
    int n = (int)rows.size();
    if (page == ASK && (k == M_LEFT || k == M_RIGHT)) k = k == M_LEFT ? M_UP : M_DOWN;
    if (k == M_BACK) return back();
    if (k == M_DELETE) return ask_delete();
    if ((k == M_NEXT || k == M_PREV) && page == OPTIONS) return open_page((tab + (k == M_NEXT ? 1 : 3)) % 4 + 1);
    if (paged() && above) {
        if (k == M_LEFT && cell > 0) open_page(cell - 1);
        if (k == M_RIGHT && cell < cells() - 1) open_page(cell + 1);
        if (k == M_OK && !cell) return back();
        if (k == M_DOWN || k == M_UP || k == M_OK) above = false, hot = k == M_UP ? n - 1 : 0;
        return in_sight();
    }
    if (paged() && ((k == M_UP && hot == 0) || (k == M_DOWN && hot == n - 1))) return above = true, cell = k == M_UP && page == OPTIONS ? tab + 1 : 0, void();
    if (k == M_UP) hot = hot > 0 ? hot - 1 : n - 1;
    if (k == M_DOWN) hot = hot < n - 1 ? hot + 1 : 0;
    if ((k == M_LEFT || k == M_RIGHT) && n && rows[hot].turn) rows[hot].turn(k == M_RIGHT ? 1 : -1);
    if (k == M_OK && n && rows[hot].act) rows[hot].act();
    in_sight();
}
void menu_pointer(float x, float y) {
    bool moved = fabsf(x - mouse_x) + fabsf(y - mouse_y) > .5f;
    mouse_x = x, mouse_y = y;
    if (!moved || page == NONE) return;
    build();
    if (dragging) return void(rows[hot].drag && (rows[hot].drag((x - bar(hot).x) / bar(hot).w), 0));
    for (int i = 0; i < (int)rows.size(); i++)
        if (row_box(i).in(x, y) && seen(i)) {
            if (hot != i && !touch) play("menu_sfx.GUI_Esc_Rollover4", .4f);
            hot = i, above = false;
        }
}
bool menu_slides() { // the pointer is on a slider
    if (!paged()) return false;
    build();
    Box b = bar(hot);
    return !above && rows[hot].drag && row_box(hot).in(mouse_x, mouse_y) && mouse_x > b.x - 14;
}
static bool click();
void menu_click(bool down) {
    if (!down) return void(dragging = false);
    if (click()) play("menu_sfx.GUI_Esc_Click3", .55f);
}
static bool click() { // something was there
    build();
    if (paged()) {
        for (int i = 0; i < cells(); i++)
            if (cell_box(i).in(mouse_x, mouse_y)) return i ? (open_page(i), above = false, true) : (back(), true);
        if (can_delete() && delete_box().in(mouse_x, mouse_y)) return ask_delete(), true;
    }
    for (int i = 0; i < (int)rows.size(); i++) {
        if (!row_box(i).in(mouse_x, mouse_y) || !seen(i)) continue;
        hot = i, above = false;
        if (rows[i].drag && mouse_x > bar(i).x - 14) dragging = true, rows[i].drag((mouse_x - bar(i).x) / bar(i).w);
        else if (rows[i].act) rows[i].act();
        return true;
    }
    return false;
}
void menu_scroll(float by) { // a finger moves the list itself
    if (paged()) build(), scroll = wish = SDL_clamp(wish + by, 0.f, most());
}
void menu_wheel(float up) {
    if (paged()) build(), wish = SDL_clamp(wish - up * 40, 0.f, most());
}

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
static const Picture &soft_line() { // a point high, bright in the middle, gone at both ends
    static Picture p;
    if (!p.id) {
        u32 px[64];
        for (int i = 0; i < 64; i++) px[i] = 0xffffff | (u32)(255 * SDL_min(1.f, SDL_min(i, 63 - i) / 14.f)) << 24;
        p = make_picture(px, 64, 1, true);
    }
    return p;
}
static void draw_slider(const Row &r, int i, bool h) {
    Box b = bar(i);
    float at = b.x + b.w * r.slider, k = h ? 7.5f : 6;
    ui_rect(b.x - 1, b.y - 1, b.w + 2, b.h + 2, 0x05071acc);
    ui_rect(b.x, b.y, b.w, b.h, 0x2a3266ff, 0x3a4488ff);
    ui_rect(b.x, b.y, b.w * r.slider, b.h, 0xffe08aff, 0xc8811eff);
    ui_picture(our_picture("stick-knob.png"), at - k, b.y + b.h / 2 - k, 2 * k, 2 * k);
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
        static const char *large = getenv("COS_WORDS"); // for films to be seen on a phone
        const float size = large ? atof(large) : 19, step = large ? size * 1.2f : 24;
        auto lines = wrap(words[i], size, SDL_min(width - (large ? 50.f : 120.f), 620.f));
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
// --- a page: the bar with the pages' names, the list, the card, and which key does what ---
static std::string spaced(const char *t) { // a heading's letters stand apart
    std::string o;
    for (; *t; t++) o += (char)toupper(*t), o += "\u200a";
    return o;
}
static void draw_bar(float in) {
    Box b = bar_box();
    ui_frame(b.x, b.y, b.w, b.h, in, true);
    for (int i = 0; i < cells(); i++) {
        Box c = cell_box(i);
        bool on = i && i - 1 == tab, lit = above && cell == i, over = c.in(mouse_x, mouse_y) && !touch;
        if (lit) ui_picture(soft_line(), c.x, c.y + 3, c.w, c.h - 6, 0x6a80e890);
        if (on) ui_picture(soft_line(), c.x + 6, c.y + c.h - 7, c.w - 12, 2, GOLD);
        ui_text(i ? tabs[i - 1] : "\u2039 Back", 18, c.x + c.w / 2, c.y + 25, CENTER, on || lit ? GOLD : over ? 0xffffffff : i ? QUIET : PALE, on || lit ? DEEP : 0, on || lit ? BOLD : BOOK);
    }
    Box c = cell_box(0);
    ui_rect(c.x + c.w + 3, c.y + 7, 1, c.h - 14, 0xe0a04070);
    if (page == LOAD) ui_text("Load Game", 19, c.x + c.w + 22, c.y + 25, LEFT, GOLD, DEEP, BOLD);
}
static void draw_list(float in) {
    Box l = list_box();
    ui_frame(l.x, l.y, l.w, l.h, .97f * in);
    ui_clip(l.x, l.y + 13, l.w, l.h - 26);
    for (int i = 0; i < (int)rows.size(); i++) {
        const Row &r = rows[i];
        Box b = row_box(i);
        bool h = i == hot && !above;
        float y = b.y + b.h / 2;
        if (r.section) {
            float w = ui_text(spaced(r.section), 11, b.x + 4, b.y - 9, LEFT, 0xe2b566ff);
            ui_rect(b.x + w + 12, b.y - 13, b.w - w - 16, 1, 0xe0a04058);
        }
        if (!seen(i)) continue;
        if (h) {
            ui_picture(soft_line(), b.x, b.y, b.w, b.h, 0x5468d078);
            ui_picture(soft_line(), b.x, b.y, b.w, 1, 0xf0c060b0), ui_picture(soft_line(), b.x, b.y + b.h - 1, b.w, 1, 0xf0c060b0);
        }
        if (page == LOAD && !slots.empty()) {
            Slot &s = slots[i];
            float pw = 92, ph = pw * SH / SW;
            ui_rect(b.x + 24, y - ph / 2 - 1, pw + 2, ph + 2, 0xc08a30ff, 0x7a4a12ff);
            if (s.shot.id) ui_picture(s.shot, b.x + 25, y - ph / 2, pw, ph);
            ui_text(r.label, 17, b.x + pw + 40, y - 3, LEFT, h ? GOLD : PALE, h ? DEEP : 0, h ? BOLD : BOOK);
            ui_text(r.value, 13, b.x + pw + 40, y + 16, LEFT, QUIET);
            if (h) arrow(b.x + 10, y, 16);
            continue;
        }
        if (h) arrow(b.x + 10, y, 16);
        ui_text(r.label, 16, b.x + 24, y + 5, LEFT, h ? GOLD : PALE, h ? DEEP : 0);
        if (r.slider >= 0) draw_slider(r, i, h), ui_text(r.value, 14, b.x + b.w - 6, y + 5, RIGHT, h ? 0xffffffff : QUIET);
        else {
            float mid = b.x + b.w * .755f;
            if (r.turn && h) ui_text("\u2039", 18, mid - b.w * .19f, y + 5, CENTER, GOLD), ui_text("\u203a", 18, mid + b.w * .19f, y + 5, CENTER, GOLD);
            ui_text(r.value, 15, mid, y + 5, CENTER, h ? 0xffffffff : QUIET);
        }
    }
    ui_clip();
    if (float m = most(); m > 0) { // how much there is, and where this is
        float h = l.h - 34, k = h * l.h / (l.h + m);
        ui_rect(l.x + l.w - 16, l.y + 17, 2, h, 0x8a94c840), ui_rect(l.x + l.w - 16, l.y + 17 + (h - k) * scroll / m, 2, k, 0xf0c060d0);
    }
}
static Box win; // the card's window
static float saw(float every) { return fmodf(seconds() - opened, every); }
static float smooth(float a, float b, float t) { return t = SDL_clamp((t - a) / (b - a), 0.f, 1.f), t * t * (3 - 2 * t); }
static void part(float cx, float cy, float zoom = .7f) { // a part of the world's picture, its middle at cx, cy
    float h = zoom / 2;
    cx = SDL_clamp(cx, h, 1 - h), cy = SDL_clamp(cy, h, 1 - h);
    ui_world(win.x, win.y, win.w, win.h, cx - h, cy - h, cx + h, cy + h);
}
static void hand(float x, float y) { ui_picture(picture("UWindow.Icons.MouseCursor"), x, y, 40, 40); }
static void show_world() { ui_world(win.x, win.y, win.w, win.h); } // it changes by itself
static void show_shake() {
    float t = saw(2.4f), k = settings.shake ? expf(-t * 4.5f) * .035f : 0;
    part(.5f + k * sinf(t * 61), .5f + k * cosf(t * 47), .9f);
}
static void show_window() { // a screen, and how much of it is the game's
    static float k = settings.full;
    k += (settings.full - k) * SDL_min(1.f, step_seconds * 9);
    ui_rect(win.x, win.y, win.w, win.h, 0x41538eff, 0x1d2342ff);
    ui_rect(win.x, win.y, win.w, 7, 0xd8dcee50), ui_rect(win.x + win.w * .28f, win.y + win.h - 13, win.w * .44f, 10, 0xd8dcee50);
    float m = (1 - k) * .14f, x = win.x + win.w * m, y = win.y + win.h * (m + .03f * (1 - k)), w = win.w * (1 - 2 * m), h = win.h * (1 - 2 * m), bar = 8 * (1 - k);
    ui_rect(x + 3, y - bar + 4, w, h + bar, 0x00000070), ui_rect(x, y - bar, w, bar + 1, 0x33363fff);
    for (int i = 0; i < 3 && k < .5f; i++) ui_picture(our_picture("dot.png"), x + 4 + i * 7, y - bar + 2, 4.5f, 4.5f, (const Color[]){0xff5f57ff, 0xfebc2eff, 0x28c840ff}[i]);
    ui_world(x, y, w, h);
}
static void show_torn() {
    auto at = [](float t) { return .5f + .15f * sinf(t * 3.4f); };
    float t = seconds() - opened, tear = settings.sync ? 0 : .5f + .42f * sinf(t * 2.3f), c = at(t), d = at(t - .2f), z = .35f;
    ui_world(win.x, win.y, win.w, win.h, c - z, .15f, c + z, .85f);
    if (tear > 0) ui_world(win.x, win.y, win.w, win.h * tear, d - z, .15f, d + z, .15f + .7f * tear); // above it is still the picture before
}
static void show_heard(int which) { // what is playing, as loud as it is
    ui_rect(win.x, win.y, win.w, win.h, 0x10143aff, 0x05071eff);
    float step = win.w / HEARD, mid = win.y + win.h / 2;
    for (int i = 0; i < HEARD; i++) {
        float v = SDL_min(1.f, powf(heard[which][(heard_at + i) % HEARD], .7f) * 1.5f), h = 2 + v * win.h * .8f;
        ui_rect(win.x + i * step + step * .22f, mid - h / 2, step * .56f, h / 2, 0xffe9a8ff, 0xe8a030ff);
        ui_rect(win.x + i * step + step * .22f, mid, step * .56f, h / 2, 0xe8a030ff, 0x8a5414ff);
    }
}
static void show_music() { show_heard(0); }
static void show_sounds() {
    static float last;
    if (seconds() - last > 2.6f) last = seconds(), play("Critters_sfx.owl_hoot01", 1);
    show_heard(1);
}
static void show_words() {
    show_world();
    if (!settings.subtitles) return;
    ui_rect(win.x, win.y + win.h - 40, win.w, 40, 0x00001000, 0x000010d0);
    ui_text("Mind the branches, Harry!", 12, win.x + win.w / 2, win.y + win.h - 11, CENTER, 0xf4f1ffff, 0xc9ccffff);
}
static void show_speed() { // the same way of the hand, and how far it takes the view
    float s = sinf((seconds() - opened) * 1.7f), far = .02f + .28f * settings.speed;
    part(.5f + far * s, .5f, .42f);
    hand(win.x + win.w * (.46f + .12f * s), win.y + win.h * .62f);
}
static void show_tilt() { // the hand goes up and down
    float s = -sinf((seconds() - opened) * 1.6f);
    part(.5f, .5f + .2f * (settings.invert ? -s : s), .55f);
    hand(win.x + win.w * .46f, win.y + win.h * (.46f + .17f * s));
}
static void show_level() { // the hand tips the view; then Harry walks on
    float t = saw(5.2f), y = smooth(.3f, 1.1f, t);
    y -= settings.center ? smooth(2.2f, 3.8f, t) : smooth(4.6f, 5.2f, t);
    part(.5f, .45f + .22f * y, .55f);
    if (t < 1.6f) hand(win.x + win.w * .46f, win.y + win.h * (.4f + .24f * smooth(.3f, 1.1f, t)));
}
static void show_keys() {
    ui_rect(win.x, win.y, win.w, win.h, 0x10143aff, 0x05071eff);
    std::vector<std::string> caps;
    std::string v = rows[hot].value;
    if (grab >= 0) v = "?";
    for (size_t i = 0; i < v.size();) {
        size_t e = std::min(v.find(", ", i), v.size());
        caps.push_back(v.substr(i, e - i)), i = e + 2;
    }
    float all = -10, x, h = 40;
    auto wide = [&](const std::string &c) { return SDL_max(h, text_width(c, 17, BOLD) + 24); };
    for (auto &c : caps) all += wide(c) + 10;
    float k = SDL_min(1.f, (win.w - 24) / all);
    x = win.x + (win.w - all * k) / 2;
    for (auto &c : caps) {
        float w = wide(c) * k, y = win.y + (win.h - h * k) / 2 + (grab >= 0 ? 2 * sinf(seconds() * 6) : 0);
        ui_rect(x, y + 4, w, h * k, 0x3a2408ff), ui_rect(x, y, w, h * k, 0xf0c060ff, 0x9a6420ff), ui_rect(x + 2, y + 2, w - 4, h * k - 4, 0x343d78ff, 0x1c2250ff);
        ui_text(c, 17 * k, x + w / 2, y + h * k / 2 + 6 * k, CENTER, GOLD, DEEP, BOLD);
        x += w + 10 * k;
    }
}
static void show_spell() { // one after the other, at the speeds they have
    show_world(), ui_rect(win.x, win.y, win.w, win.h, 0x04061c90);
    float way = win.w - 60, once = way / (62.f * (settings.difficulty + 1)), t = saw(once + .5f) / once, y = win.y + win.h * .52f, hx = win.x + win.w - 34;
    ui_picture(picture("HP2_Menu.Icons.HP2HealthOrangeInside"), hx - 6, y - 26, 52, 52, t > 1 ? 0xff5040ff : 0xffffffff);
    if (t < 1) ui_fire("HP2_Menu.Icons.WandSpark", win.x + 6 + way * t - 28, y - 28, 56, 56);
    else ui_add(true), ui_picture(our_picture("dot.png"), hx - 30, y - 34, 68, 68, 0xff704000 | (u32)(90 * SDL_max(0.f, 1 - (t - 1) * once * 2.4f))), ui_add(false);
}
static void show_potion() { // the last hit, with one potion left
    show_world(), ui_rect(win.x, win.y, win.w, win.h, 0x04061ca0);
    float t = saw(4.4f), life = 1 - .4f * smooth(.5f, .7f, t) - .6f * smooth(1.4f, 1.6f, t), y = win.y + win.h / 2 - 48, x = win.x + win.w / 2 - 66;
    bool saved_ = settings.quaff && t > 1.9f;
    if (saved_) life = smooth(2.1f, 3, t);
    ui_picture(picture("HP2_Menu.Icons.HP2HealthEmpty"), x, y, 96, 96);
    ui_picture(picture("HP2_Menu.Icons.HP2HealthOrangeInside"), x, y + 96 * (1 - life), 96, 96 * life, 0xffffffff, 0, 1 - life, 1, 1);
    float gone = saved_ ? 1 - smooth(1.9f, 2.4f, t) : 1;
    ui_picture(picture("HP2_Menu.Icons.HP2WiggenwellPotion"), x + 70 - 14 * (1 - gone), y + 22, 58, 58, 0xffffff00 | (u32)(gone * 255));
}
static void show_malfoy() { show_world(); } // the figure is in it: malfoid.cpp
static void draw_card(float in) {
    Box c = card_box();
    ui_frame(c.x, c.y, c.w, c.h, .97f * in);
    bool games = page == LOAD && !slots.empty();
    float w = c.w - 40, h = games ? w * SH / SW : SDL_min(w * 480 / width, 176.f), y = c.y + 20, mid = c.x + c.w / 2;
    if (!games) w = SDL_min(w, h * width / 480);
    win = {mid - w / 2, y, w, h};
    const Row &r = rows[hot];
    std::string title, words;
    if (above) {
        static const char *about[] = {"What you see, and how much of it.", "What you hear.", "Your hands, and Harry's.", "How the year goes."};
        title = cell ? tabs[tab] : "Back", words = cell ? about[tab] : titled ? "To the start menu." : "To the game.", y += 8;
    } else if (games) {
        char b[64];
        strftime(b, 64, "%A, %e %B %Y, %H:%M", localtime(&slots[hot].when));
        title = slots[hot].place, words = b;
    } else title = r.label, words = r.help;
    if (!above && (games || r.show)) {
        ui_rect(win.x - 2, win.y - 2, w + 4, h + 4, 0xf0c060ff, 0x7a4a12ff);
        ui_clip(win.x, win.y, win.w, win.h);
        if (!games) r.show();
        else if (slots[hot].shot.id) ui_picture(slots[hot].shot, win.x, win.y, w, h);
        ui_clip();
        y += h + 10;
    }
    y += 20;
    for (auto &l : wrap(title, 19, c.w - 36, BOLD)) ui_text(l, 19, mid, y, CENTER, GOLD, DEEP, BOLD), y += 22;
    ui_picture(soft_line(), mid - 60, y - 14, 120, 1, 0xe0a040a0);
    y += 6;
    for (auto &l : wrap(words, 14, c.w - 44)) ui_text(l, 14, mid, y, CENTER, PALE), y += 18;
    if (can_delete() && !above) {
        Box d = delete_box();
        bool over = d.in(mouse_x, mouse_y) && !touch;
        ui_rect(d.x, d.y, d.w, d.h, 0xe0a040ff, 0x7a4a12ff), ui_rect(d.x + 1, d.y + 1, d.w - 2, d.h - 2, over ? 0x343e7cff : 0x1a2050ff);
        ui_text("Delete", 15, d.x + d.w / 2, d.y + 20, CENTER, over ? GOLD : PALE);
    }
}
static void draw_hints() {
    float x = page_box().x + 4, y = 462;
    auto hint = [&](const char *key, const char *does) {
        float w = SDL_max(text_width(key, 12) + 12, 20.f);
        ui_rect(x, y - 14, w, 19, 0xc99a48ff), ui_rect(x + 1, y - 13, w - 2, 17, 0x0b0e2cff);
        ui_text(key, 12, x + w / 2, y, CENTER, 0xffe2a0ff);
        x += w + 7, x += ui_text(does, 13, x, y, LEFT, 0xc3c8e0ff) + 20;
    };
    bool pad = pad_used();
    if (above) hint(pad ? "A" : "Enter", cell ? "Open" : "Back");
    else if (page == LOAD) hint(pad ? "A" : "Enter", slots.empty() ? "Back" : "Load");
    else if (rows[hot].act || rows[hot].turn) hint(rows[hot].act ? pad ? "A" : "Enter" : "\u2039  \u203a", "Change");
    if (can_delete()) hint(pad ? "Y" : "Del", "Delete");
    if (page == OPTIONS) hint(pad ? "LB RB" : "Q  E", "Pages");
    hint(pad ? "B" : "Esc", "Back");
}
static bool staged() { return page == OPTIONS && !above && hot < (int)rows.size() && rows[hot].label == "Malfoy"; } // a figure stands before the camera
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
    if (paged()) glide = 0;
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
    } else if (page == ASK) {
        ui_blur(.85f * in);
        Box p = {width / 2.f - 190, 160, 380, 150};
        ui_frame(p.x, p.y, p.w, p.h, .96f * in);
        float y = p.y + 44;
        for (auto &l : wrap(question, 17, p.w - 60)) ui_text(l, 17, width / 2.f, y, CENTER, PALE), y += 22;
        for (int i = 0; i < 2; i++) {
            Box b = row_box(i);
            bool h = i == hot;
            ui_text(rows[i].label, h ? 21 : 19, b.x + b.w / 2, b.y + 21, CENTER, h ? GOLD : PALE, h ? DEEP : 0, BOLD);
            if (h) arrow(b.x + b.w / 2 - text_width(rows[i].label, 21, BOLD) / 2 - 18, b.y + 15, 20);
        }
    } else {
        scroll += (wish - scroll) * SDL_min(1.f, step_seconds * 16);
        static float dark = 120;
        dark += ((staged() ? 246 : 120) - dark) * SDL_min(1.f, step_seconds * 12); // the figure belongs in the card, not behind the page
        ui_blur(.9f * in), ui_rect(0, 0, width, 480, 0x04061c00 | (u32)(dark * in));
        draw_bar(in), draw_list(in), draw_card(in);
        if (!touch) draw_hints();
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
    malfoid_stage(staged(), titled);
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
