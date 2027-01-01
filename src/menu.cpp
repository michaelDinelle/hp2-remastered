#include "menu.h"
#include "gl.h"
#include "touch.h"
#include "aim.h"
#include "first.h"
#include "script.h"
#include "ui.h"
#include "video.h"
#include <algorithm>
#include <dirent.h>
#include <filesystem>
#include <functional>
#include <future>
#include <map>
#include <stdarg.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

Settings settings;
enum Page { NONE, START, LOAD, OPTIONS, LEVEL, ASK, PAUSE, BROOM };
struct Row {
    std::string label, value, help;
    std::function<void()> act;           // Enter or a click
    std::function<void(int)> turn;       // left and right
    float slider = -1;                   // 0..1, or none
    std::function<void(float)> drag;
    const char *section = nullptr;       // a heading above it
    bool live = false;                   // ...which is the world itself
    std::function<void()> show;          // what it does, in the card's window
    const char *on = nullptr, *off = nullptr; // a choice of two
    bool is = false;
    bool shut = false;                   // not yet to be had
};
static Page page, behind[4];
static int hot_behind[4], depth, hot, tab, grab = -1;
static bool above;         // the arrows are in the bar on top...
static int cell;           // ...at this part of it: 0 is the way back, then the pages
static float scroll, wish; // how far the list has moved up, and how far it should
static std::vector<Row> rows;
static float mouse_x = -1, mouse_y = -1, opened, glide;
static bool dragging, titled; // titled: there is no game behind the menu
static bool league;           // the first game's own pages for it are open; the start menu waits behind them
static std::string question;
static std::function<void()> yes;
static float seconds() { return now_ns() / 1e9f; }
bool menu_open() { return page != NONE; }

// --- pictures of ours ---
std::string art_dir() {
    const char *b = SDL_GetBasePath();
    std::string d = std::string(b ? b : "") + "art/";
    if (const char *e = getenv("COS_ART")) d = e;
    return d;
}
static SDL_Surface *read_picture(const std::string &name) {
    SDL_Surface *s = SDL_LoadPNG((art_dir() + name).c_str()), *c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888) : nullptr;
    SDL_DestroySurface(s);
    return c;
}
static std::map<std::string, std::future<SDL_Surface *>> coming;
void pictures_ahead() { // those of the start menu: the other cores read them while the first level loads
    for (const char *name : {"title.png", "butterfly.png", "pointer.png", "dot.png"}) coming[name] = std::async(std::launch::async, read_picture, std::string(name));
}
const Picture &our_picture(const char *name) {
    static std::map<std::string, Picture> known;
    auto [i, fresh] = known.try_emplace(name);
    if (fresh)
        if (SDL_Surface *s = coming[name].valid() ? coming[name].get() : read_picture(name)) {
            i->second = make_picture(s->pixels, s->w, s->h);
            glTexParameterf(GL_TEXTURE_2D, 0x84FE, 16); // it turns: narrow does not mean small
            SDL_DestroySurface(s);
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
#define HOME HP == 1 ? "C:\\user\\Harry Potter" : "C:\\user\\Harry Potter II"
static std::string home() { return host_path(HOME); }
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
            {"subtitles", 0, &s.subtitles}, {"screen sync", 0, &s.sync}, {"original look", 0, &s.old_look}, {"shake", 0, &s.shake}, {"malfoid", 0, &s.malfoid}, {"broom", 0, &s.broom},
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
void window_is(bool whole) { // however it was done: with the green button, too. Or the next level would undo it
    if (settings.full != whole) settings.full = whole, save_settings();
}
static void apply() { // to the game: called after a change, and in every new level
    const Settings &s = settings;
    lens = s.lens;
    u32 h = player();
    if (!h) return;
    const float whole = HP == 1 ? 255 : 1;
    tell(HP == 1 ? "set ini:Engine.Engine.AudioDevice MusicVolume %.0f" : "set ini:Engine.Engine.AudioDevice MusicVolume %f", s.music * whole);
    tell(HP == 1 ? "set ini:Engine.Engine.AudioDevice SoundVolume %.0f" : "set ini:Engine.Engine.AudioDevice SoundVolume %f", s.sound * whole);
    set_flag(h, "bInvertBroomPitch", s.broom);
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
static std::string place_name(const std::string &level) {
    if constexpr (HP == 1) { // it knows them itself
        std::string n = game_text("Dobby", "n_" + level.substr(0, level.find('.'))), t = game_text("HPMenu", "level_name_" + n);
        return t.empty() ? "Hogwarts" : t;
    }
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
static int current;
static std::string place_of(int n) { // the level a saved game is in
    char b[100] = "";
    if (FILE *f = fopen((slot_dir(n) + "/place.txt").c_str(), "r")) fgets(b, 100, f), fclose(f);
    return b;
}
std::string loaded_place;
static std::string level_here() { // once it is loaded from a saved game the engine calls it by that file's name
    std::string n = name_of(M32(obj(player(), "XLevel") + 0x18));
    return strncasecmp(n.c_str(), "save", 4) ? n : loaded_place;
}
static void find_slots() {
    for (Slot &s : slots) drop_picture(s.shot);
    slots.clear();
    for (int n = 1; n < 100; n++) {
        struct stat st;
        if (stat((slot_dir(n) + "/Save0.usa").c_str(), &st)) continue;
        Slot s = {n, st.st_mtime, place_name(place_of(n))};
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
    std::string p = std::string(HOME) + "\\Save\\Game " + std::to_string(n) + "\\";
    u32 sys = M32(export_addr("Core", "?GSys@@3PAVUSystem@@A")), all = var(sys, "Paths"), paths = all ? M32(all) : 0;
    u32 save = var(sys, "SavePath"), other = HP == 1 ? var(sys, "CachePath") : save + 12; // the second engine has another one behind it, the slot's, without a name
    if (!save || !other) return logf_("the engine has no path for saved games\n");
    put_string(save, p), put_string(other, p);
    for (u32 i = 0; paths && i < M32(all + 4); i++)
        if (utf8(M32(paths + 12 * i)).find(".usa") != std::string::npos) put_string(paths + 12 * i, p + "*.usa");
}
static std::vector<u32> small;
static const int SW = 480, SH = 270;
extern bool grab_small(std::vector<u32> &to, int w, int h); // render.cpp
static std::string pictured; // a game saved as its level began: its picture is taken when there is something to see
static float picture_at;
static void write_picture(const std::string &d) {
    if (small.empty()) return;
    SDL_Surface *s = SDL_CreateSurfaceFrom(SW, SH, SDL_PIXELFORMAT_ABGR8888, small.data(), SW * 4), *b = SDL_ConvertSurface(s, SDL_PIXELFORMAT_BGR24);
    SDL_SaveBMP(b, (d + "/picture.bmp").c_str()), SDL_DestroySurface(s), SDL_DestroySurface(b);
}
void remember_picture() {
    static float last;
    if (page != NONE || seconds() - last < .4f || !player() || flag(player(), "bShowLoadingScreen") || flag(book(), "bIsOpen")) return;
    last = seconds();
    grab_small(small, SW, SH);
    if (!pictured.empty() && last > picture_at && !flag(console(), "bNoDrawWorld")) write_picture(pictured), pictured.clear();
}
void saved(const std::string &file) {
    std::string d = file.substr(0, file.rfind('/'));
    if (FILE *f = fopen((d + "/place.txt").c_str(), "w")) fputs(HP == 1 ? level_here().c_str() : text(obj(player(), "Level"), "LevelEnterText").c_str(), f), fclose(f); // 0x18: the file it came from
    if (float t = real(obj(player(), "Level"), "TimeSeconds"); HP == 1 && t < 3) pictured = d, picture_at = seconds() + 2.5f;
    else write_picture(d);
}

// --- the game's own sounds for menus ---
static void play(const char *name, float volume) {
    u32 sound = settings.sound ? load_object("Sound", ("HPSounds." + std::string(name)).c_str()) : 0;
    if (!sound) return;
    static u32 library, how = HP == 1 ? export_addr("Galaxy", "?PlaySoundW@UGalaxyAudioSubsystem@@UAEHPAVAActor@@HPAVUSound@@VFVector@@MMM@Z")
                                      : export_addr("ALAudio", "?PlaySound@UALAudioSubsystem@@UAEHPAVAActor@@HPAVUSound@@VFVector@@MMMHMM@Z");
    if (!library) each_object([](u32 o) { if (is_a(o, HP == 1 ? "GalaxyAudioSubsystem" : "ALAudioSubsystem")) library = o; });
    auto bits = [](float f) { u32 b; return memcpy(&b, &f, 4), b; };
    u32 h = player(), at = var(h, "Location");
    // as the game's menu book does it: heard anywhere, also while the world stands still; each replaces the one before
    if constexpr (HP == 1) return library && h ? void(guest_call(how, {h, 0x7f0006, sound, M32(at), M32(at + 4), M32(at + 8), bits(volume), bits(100000), bits(1)}, library)) : void();
    if (library && h) guest_call(how, {h, 0x7f0006, sound, M32(at), M32(at + 4), M32(at + 8), bits(volume), bits(100000), bits(1), 0x114, 0, 0}, library);
}

// --- moving between pages ---
static void show(Page p) { page = p, hot = 0, grab = -1, above = dragging = false, scroll = wish = 0, opened = seconds(); }
static void go(Page p) { hot_behind[depth & 3] = hot, behind[depth++ & 3] = page, show(p); }
static void still(bool on) { // the world, while our page is open
    if constexpr (HP == 1) run(player(), "SetPause", {{"bPause", on}});
}
static void back() {
    if (page == START) return;
    if (page == PAUSE) still(false);
    if (page == OPTIONS) save_settings();
    int was = depth > 0 ? hot_behind[(depth - 1) & 3] : 0;
    show(depth > 0 ? behind[--depth & 3] : NONE);
    hot = was;
}
static float curtain; // since when a new level is on its way: the old one must not blink through
static void close_all() { still(false), depth = 0, page = NONE, titled = false, view.on = false; }
static void ask(const std::string &q, std::function<void()> f) { question = q, yes = f, go(ASK), hot = 1; }
static void travel(const char *level) {
    if (u32 b = book())
        if (flag(b, "bIsOpen")) run(b, "CloseBook");
    if constexpr (HP == 1) tell("open %s", level); // ChangeLevel would save the game there
    else run(console(), "ChangeLevel", {{"lev", 0, level}, {"flag", 0}});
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
    if constexpr (HP == 1) { // its story book opens first
        u32 pages = obj(book(), "SlotPage");
        run(pages, "SetSelectedSlot", {{"Slot", 0}});
        run(book(), "OpenBook", {{"PageName", 0, "SLOT"}}), run(pages, "CreateSelectedSlot");
        return;
    }
    travel("PrivetDr.unr");
}
static void pitch_pages() { // the first game's own, which begin a match
    save_settings();
    run(obj(book(), "SlotPage"), "SetSelectedSlot", {{"Slot", (u32)-1}});
    run(book(), "OpenBook", {{"PageName", 0, "QUIDMATCH"}});
}
static void to_pitch() { league = false, close_all(), curtain = seconds(); }
static void play_practice() {
    pitch_pages(), to_pitch(), set_flag(book(), "bPlayingQuidditch", true);
    run(book(), "RunURL", {{"bTravelItems", 0}, {"levURL", 0, "Lev_Tut2.unr"}});
}
static void play_league() {
    pitch_pages(), league = true, page = NONE;
    run(obj(book(), "QuidMatchPage"), "NewMatch"), run(obj(book(), "QuidMatchPage"), "SetCurScreen", {{"screenName", 0, "INSTRUCTIONS"}});
}
static void close_book() {
    set_flag(book(), "bCameFromStoryBook", false); // or it opens the story again
    if (flag(book(), "bIsOpen")) run(book(), "CloseBook");
}
static bool pitch_start() { // that page's first picture: ours instead
    u32 p = obj(book(), "curPage");
    return is_a(p, "FEQuidMatchPage") && !strcasecmp(text(p, "curScreen").c_str(), "START");
}
static void folio() {
    close_all();
    if (u32 p = obj(book(), "curPage")) run(p, "HideWindow");
    M32(var(book(), "curPage")) = obj(book(), "ReportPage"); // its arrow leads to the page before: our pause
    run(book(), "OpenBook", {{"PageName", 0, "FOLIO"}});
}
static void load(int n) {
    use_slot(current = n), loaded_place = place_of(n);
    close_all();
    if (u32 b = book())
        if (flag(b, "bIsOpen")) run(b, "CloseBook");
    curtain = seconds();
    if constexpr (HP == 1) run(obj(book(), "SlotPage"), "SetSelectedSlot", {{"Slot", 0}}), run(obj(book(), "SlotPage"), "LoadSelectedSlot");
    else console("LoadGame 0");
}
void open_options() { depth = 0, page = NONE, go(OPTIONS); }
void open_load() { depth = 0, page = NONE, find_slots(), go(LOAD); }
static void to_title() {
    travel(START_LEVEL), titled = true, depth = 0, find_slots(), show(START);
    if constexpr (HP == 1) run(book(), "ChangePageNamed", {{"Name", 0, "MAIN"}}); // it forgets the game that was
}
void open_pause() { // instead of the game's own page for it
    if (league) return void(run(obj(book(), "QuidMatchPage"), "handleBackward"));
    if (titled || !player() || flag(console(), "bLocked")) return;
    bool reading = HP == 1 && flag(book(), "bIsOpen") && is_a(obj(book(), "curPage"), "FEFolioPage");
    if (reading) close_book();
    still(true), depth = 0, find_slots(), show(PAUSE), hot = reading;
}
static int in_picture; // the level that is shown
bool at_start() { return titled; }
void open_start() {
    if constexpr (HP == 1) each_actor([](u32 a) { if (is_a(a, "CutScene")) set_flag(a, "bPlaying", false); }); // one began as the level was loaded
    titled = true, depth = 0, find_slots(), show(START);
}
void open_leave() {
    depth = 0, page = NONE;
    ask("Leave this game? What happened since your last save will be lost.", to_title);
}

// --- keys ---
struct Action {
    const char *label, *command; // what the game calls it
};
static const Action first[] = {{"Forward", "MoveForward | Button bBroomPitchUp"}, {"Back", "MoveBackward | Button bBroomPitchDown"},
                               {"Left", "RotLeft | StrafeLeft | Button bBroomYawLeft"}, {"Right", "RotRight | StrafeRight | Button bBroomYawRight"},
                               {"Cast a spell", "AltFire"}, {"Jump", "Jump"}, {"Broom: faster", "Button bBroomBoost"}, {"Broom: slower", "Button bBroomBrake"}};
static const Action second[] = {{"Forward", "MoveForward"}, {"Back", "MoveBackward"}, {"Step left", "StrafeLeft"}, {"Step right", "StrafeRight"},
                                {"Cast a spell", "AltFire"}, {"Jump", "Jump"}, {"Drink a potion", "Button bDrinkWiggenwell"},
                                {"Map", "button bOpenMap"}, {"Skip a scene", "button bSkipCutScene"}};
static const Action *const actions = HP == 1 ? first : second;
static const int ACTIONS = HP == 1 ? SDL_arraysize(first) : SDL_arraysize(second);
static std::vector<std::string> parts(const std::string &b) { // a key can do several things at once
    std::vector<std::string> all;
    for (size_t i = 0; i < b.size();) {
        size_t e = std::min(b.find('|', i), b.size());
        std::string p = b.substr(i, e - i);
        while (!p.empty() && p[0] == ' ') p.erase(0, 1);
        while (!p.empty() && p.back() == ' ') p.pop_back();
        if (!p.empty()) all.push_back(p);
        i = e + 1;
    }
    return all;
}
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
static bool does(const std::string &b, const char *cmd) { // the first of them tells
    for (auto &p : parts(b))
        if (!strcasecmp(p.c_str(), parts(cmd)[0].c_str())) return true;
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
        auto all = parts(a.command);
        for (auto &p : parts(b))
            if (std::none_of(all.begin(), all.end(), [&](auto &x) { return !strcasecmp(x.c_str(), p.c_str()); })) rest += (rest.empty() ? "" : " | ") + p;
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
    r.label = label, r.help = help, r.value = v ? on : off, r.on = on, r.off = off, r.is = v;
    r.act = [&v] { v = !v, apply(); };
    r.turn = [&v](int) { v = !v, apply(); };
    return r;
}
// What a setting does, played in the card's window: drawn below, with the rest.
static void show_world(), show_shake(), show_window(), show_torn(), show_music(), show_sounds(), show_words(), show_speed(), show_tilt(), show_level(), show_keys(), show_spell(), show_potion(), show_malfoy(), show_broom();
static void build() {
    rows.clear();
    auto add = [](const char *l, std::function<void()> f, const char *help = "") { rows.push_back({l, "", help, f}); };
    static const char *levels[] = {"Easy", "Medium", "Hard"};
    if (page == START) {
        if (!slots.empty()) {
            rows.push_back({"Continue", "", "", [] { load(slots[0].number); }});
            rows.back().help = slots[0].place;
        }
        if constexpr (HP == 1) add("New Game", new_game, "Begin the first year at Hogwarts");
        else add("New Game", [] { go(LEVEL), hot = settings.difficulty; }, "Begin the second year at Hogwarts");
        if (!slots.empty()) add("Load Game", [] { find_slots(), go(LOAD); }, "Go back to one of your saved games");
        if constexpr (HP == 1) add("Quidditch", [] { go(BROOM); }, "Practise on the broom, or play for the cup");
        add("Options", [] { go(OPTIONS); }, "Picture, sound, controls and more");
        if (!PAD && !getenv("COS_SCRIPT")) add("Quit", [] { extern void leave(); leave(); }, "");
    } else if (page == PAUSE) {
        add("Resume", [] { back(); });
        if (!flag(book(), "bPlayingQuidditch")) add("Folio Magi", folio);
        add("Options", [] { go(OPTIONS); });
        if (!slots.empty()) add("Load Game", [] { find_slots(), go(LOAD); });
        add("Main Menu", [] { ask("Leave this game? What happened since your last save will be lost.", to_title); });
    } else if (page == LEVEL) {
        static const char *about[] = {"Spells come slowly, and enemies tire soon", "As the game was meant to be", "Spells come three times as fast, and enemies endure"};
        for (int i = 0; i < 3; i++) add(levels[i], [i] { settings.difficulty = i, new_game(); }, about[i]);
        add("Back", [] { back(); }, "");
    } else if (page == BROOM) {
        int open = (int)num(obj(book(), "QuidMatchPage"), "unlocked");
        open > 0 ? add("Broomstick Practice", play_practice, "Fly through the hoops once more") : add("Broomstick Practice", {}, "Harry has to pass his flying lesson first");
        open > 1 ? add("Quidditch League", play_league, "Play every house twice, and then the Final") : add("Quidditch League", {}, "Harry has to win his first match first");
        add("Back", [] { back(); });
        for (int i = 0; i < 2; i++) rows[i].shut = open <= i;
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
    } else if (page == ASK) {
        add("Yes", [] { auto f = yes; back(), f(); });
        add("No", [] { back(); });
    } else if (page == OPTIONS) {
        Settings &s = settings;
        const char *section = nullptr;
        auto put = [&](Row r, void (*show)() = nullptr) { r.section = section, section = nullptr, r.show = show, r.live = show == show_world || show == show_malfoy || show == show_window, rows.push_back(r); };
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
            put(choice("Look", s.old_look, "Original shows the game as it was: 640 by 480 points, black borders and all.", HP == 1 ? "Original 2001" : "Original 2002", "Remastered"), show_world);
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
            if constexpr (HP == 1) put(choice("Broom", s.broom, "Which way the broom tips. Pull back to climb is how aeroplanes do it.", "Pull back to climb", "Push to climb"), show_broom);
            if (!touch) section = "Keys";
            for (int i = 0; !touch && i < ACTIONS; i++) {
                Row r;
                r.label = actions[i].label, r.value = grab == i ? "press a key..." : keys_for(actions[i]);
                r.help = grab == i ? "Press the key or mouse button you want for this. Esc leaves it as it was." : "Press Enter, and then the key or mouse button you want for this.";
                r.act = [i] { grab = i; };
                put(r, show_keys);
            }
        } else {
            if constexpr (HP == 2) section = "Harry's year";
            Row r;
            r.label = "Difficulty", r.value = levels[SDL_clamp(s.difficulty, 0, 2)], r.help = "Medium: spells fly at Harry twice as fast as on Easy. Hard: three times. Those who chase him run faster, and his great enemies endure more.";
            r.turn = [](int d) { settings.difficulty = (settings.difficulty + d + 3) % 3, apply(); };
            r.act = [] { settings.difficulty = (settings.difficulty + 1) % 3, apply(); };
            if constexpr (HP == 2) put(r, show_spell);
            if constexpr (HP == 2) put(choice("Automatic potions", s.quaff, "Harry takes a Wiggenweld Potion by himself, if he has one, before it is too late."), show_potion);
            section = "The cast";
            put(choice("Malfoy", s.malfoid, "Who makes Harry's year miserable: Draco, as he was, or Malfoid. The same lines, the same moves, better hair.", "Malfoid", "Draco"), show_malfoy);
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
static int across() { return width > 760 ? 3 : 2; } // cards in a row of the saved games
static bool phone() {
    int w = 1, h = 1;
    SDL_GetWindowSize(window, &w, &h);
    return touch && SDL_min(w, h) < 600;
}
static float sides() { return SDL_max(SDL_max(inset_left, inset_right) + 14, 40.f); }
static Box list_box() {
    if (page == LOAD) return {0, 70, (float)width, 364};
    return {sides(), 72, (width - 2 * sides()) * .585f, touch ? 392.f : 362.f};
}
static const char *way_out() { return titled ? "\u2039 Main Menu" : "\u2039 Back"; }
static Box cell_box(int i) {
    float x = sides(), first = text_width(way_out(), 20, TITLE) + 14;
    if (!i) return {x - 6, 20, first, 38};
    for (int k = 1; k < i; k++) x += text_width(tabs[k - 1], 20, TITLE) + 34;
    return {x + first + 16, 20, text_width(tabs[i - 1], 20, TITLE) + 20, 38};
}
static Box row_box(int i);
static Box delete_box() {
    Box b = row_box(hot);
    return {b.x + b.w / 2 - 38, b.y + b.w * 9 / 16 - 34, 76, 24};
}
static float card_w() { return (width - 2 * sides() - 34 * (across() - 1)) / across(); }
static float row_h() {
    if (page == LOAD) return slots.empty() ? 40 : card_w() * 9 / 16 + 46;
    return phone() ? 44 : touch ? 38 : 30;
}
static float row_y(int i) { // in the list, before it is moved
    if (page == LOAD) return 16 + i / across() * (row_h() + 18);
    float y = 12;
    for (int k = 0; k <= i; k++) y += (rows[k].section ? k ? 34 : 26 : 0) + (k < i ? row_h() : 0);
    return y;
}
static float most() { return rows.empty() ? 0 : SDL_max(0.f, row_y((int)rows.size() - 1) + row_h() + 14 - list_box().h); }
static Box row_box(int i) {
    if (page == PAUSE) return {sides() + 22, 138.f + i * 42, 230, 40};
    if (page == START || page == LEVEL || page == BROOM) return rows.size() > 5 ? Box{inset_left + LEFT_X, 224.f + i * 35, 250, 34} : Box{inset_left + LEFT_X, 236.f + i * 39, 250, 37};
    if (page == LOAD && !slots.empty()) return {sides() + i % across() * (card_w() + 34), list_box().y + row_y(i) - scroll, card_w(), row_h()};
    if (page == ASK) return {width / 2.f - 128 + i * 132, 262, 124, 36};
    Box l = list_box();
    return {l.x, l.y + row_y(i) - scroll, l.w, row_h() - 1};
}
static bool seen(int i) { // not above or below the list's edges
    if (!paged()) return true;
    Box b = row_box(i), l = list_box();
    return b.y + b.h > l.y + 14 && b.y < l.y + l.h - 14;
}
static Box bar(int i) { // of a slider
    Box b = row_box(i);
    return {b.x + b.w * .575f, b.y + b.h / 2 - 1.5f, b.w * .28f, 3};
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
    if (page == LOAD && k != M_OK) { // cards lie side by side
        int c = across(), was = hot;
        if (k == M_LEFT && hot % c) hot--;
        if (k == M_RIGHT && hot % c < c - 1 && hot < n - 1) hot++;
        if (k == M_UP) hot < c ? (above = true, cell = 0) : hot -= c;
        if (k == M_DOWN && hot / c < (n - 1) / c) hot = SDL_min(hot + c, n - 1);
        return was != hot ? in_sight() : void();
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
static void draw_logo(float x, float y, float w, float alpha) {
    const Picture &p = our_picture("title.png");
    ui_picture(p, x, y, w, w * p.h / p.w, 0xffffff00 | (u32)(alpha * 255));
}
static bool loading; // the game shows its loading screen
static void arrow(float x, float y, float size) { // the game's golden arrow, its middle at x, y
    ui_picture(picture("HP2_Menu.Icons.HP2FolioRightOver"), x - size / 2 + sinf(seconds() * 5), y - size * .4f, size, size * .8f, 0xffffffff, 0, 0, .53f, .424f);
}
static void draw_pointer() { // what UWindowRootWindow.DrawMouse does: a hand with a wand, and the spark HPConsole puts at its tip
    float x, y;
    if (!pointer(x, y)) return;
    if constexpr (HP == 1) return ui_picture(our_picture("pointer.png"), x - 1, y - 1, 16, 24); // its arrow, painted anew by tools/skin.py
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
        static const std::string drink = "press space bar"; // Snape's lesson. Space jumps now
        if (size_t a = HP == 2 ? words[i].find(drink) : std::string::npos; a != std::string::npos)
            words[i].replace(a, drink.size(), pad_used() ? "press Y" : touch ? "tap the flask" : "press " + keys_for({"", "Button bDrinkWiggenwell"}));
        if (words[i].find_first_not_of(' ') == std::string::npos || !settings.subtitles) continue;
        static const char *large = getenv("COS_WORDS"); // for films to be seen on a phone
        const float size = large ? atof(large) : 19, step = large ? size * 1.2f : 24;
        const int face = BOOK;
        auto lines = wrap(words[i], size, SDL_min(width - (large ? 50.f : 120.f), 620.f), face);
        float y = i ? 40 : 480 - 26 - step * (lines.size() - 1), middle = width / 2.f;
        if (i) ui_rect(0, 0, width, y + step * lines.size() + 10, 0x000010a0, 0x00001000);
        else ui_rect(0, y - 60, width, 540 - y, 0x00001000, 0x000010b0);
        for (auto &l : lines) {
            for (int a = 0; a < 8; a++) ui_text(l, size, middle + 1.2f * cosf(a * (float)M_PI / 4), y + 1.2f * sinf(a * (float)M_PI / 4) + .4f, CENTER, 0x05051860, 0x05051860, face);
            ui_text(l, size, middle, y, CENTER, 0xfffaf0ff, 0xe9dcc0ff, face);
            y += step;
        }
    }
    words[0].clear(), words[1].clear();
}
static void draw_skip() { // the last picture goes dark, the next one opens; the game's hourglass only if it takes a while
    float t = since_skip(), dark = t >= 0 ? t * 5 : 1 + t * 3;
    if (dark <= 0) return;
    ui_rect(0, 0, width, 480, (u32)(SDL_min(dark, 1.f) * 255), (u32)(SDL_min(dark, 1.f) * 255));
    if constexpr (HP == 1) { // the Snitch keeps one company
        float s = seconds();
        if (t > .8f) ui_picture(picture("HPBase.Icons.Snitch"), width / 2.f - 32 + 40 * sinf(s * 2.1f), 208 + 14 * sinf(s * 4.7f), 64, 64);
        return;
    }
    static const char *glass[] = {"HP2_Menu.Icons.FF1", "HP2_Menu.Icons.FF2", "HP2_Menu.Icons.FF3"};
    if (t > .8f) ui_picture(picture(glass[(int)(seconds() * 5) % 3]), width / 2.f - 48, 240 - 48, 96, 96);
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
    ui_rect(win.x, win.y, win.w, win.h, HP == 1 ? 0x241b12ff : 0x10201aff, HP == 1 ? 0x0f0b07ff : 0x060d0aff);
    float step = win.w / HEARD, mid = win.y + win.h / 2;
    for (int i = 0; i < HEARD; i++) {
        float v = SDL_min(1.f, powf(heard[which][(heard_at + i) % HEARD], .7f) * 1.5f), h = 2 + v * win.h * .8f;
        ui_rect(win.x + i * step + step * .22f, mid - h / 2, step * .56f, h / 2, 0xfbe7b0ff, 0xc8953eff), ui_rect(win.x + i * step + step * .22f, mid, step * .56f, h / 2, 0xc8953eff, 0x5a3a12ff);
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
    ui_rect(win.x, win.y, win.w, win.h, HP == 1 ? 0x241b12ff : 0x10201aff, HP == 1 ? 0x0f0b07ff : 0x060d0aff);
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
        ui_rect(x, y + 4, w, h * k, 0x3a2408ff), ui_rect(x, y, w, h * k, 0xf0c060ff, 0x9a6420ff), ui_rect(x + 2, y + 2, w - 4, h * k - 4, HP == 1 ? 0x3b3022ff : 0x24382fff, HP == 1 ? 0x1c150dff : 0x0f1c16ff);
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
static void show_broom() { // the hand pulls, and the broom answers
    float s = -sinf((seconds() - opened) * 1.6f);
    part(.5f, .5f + .2f * (settings.broom ? s : -s), .55f);
    ui_picture(picture("HPMenu.Icons.BroomstickPracticeTexture"), win.x + win.w / 2 - 44, win.y + win.h / 2 - 44, 88, 88);
    hand(win.x + win.w * .74f, win.y + win.h * (.46f + .17f * s));
}
static void story_hints() { // what turns its pages, for a moment
    static float since;
    if (!story_open()) return void(since = 0);
    if (!since) since = seconds();
    float a = SDL_clamp(5 - (seconds() - since), 0.f, 1.f);
    if (touch || a <= 0) return;
    float x = width / 2.f - 92;
    for (auto [key, does] : {std::pair{pad_used() ? "A" : "Space", "Next page"}, {pad_used() ? "B" : "Esc", "Skip"}}) {
        float w = text_width(key, 12) + 12;
        u32 o = (u32)(a * 255);
        ui_rect(x, 455, w, 18, 0xc99a4800 | o), ui_rect(x + 1, 456, w - 2, 16, 0x1a0f0600 | o);
        ui_text(key, 12, x + w / 2, 468.5f, CENTER, 0xffe2a000 | o), x += w + 7;
        x += ui_text(does, 13, x, 469, LEFT, 0xe8dcc000 | o) + 18;
    }
}
static bool staged() { return page == OPTIONS && !above && hot < (int)rows.size() && rows[hot].label == "Malfoy"; } // a figure stands before the camera
// --- pages on the castle's wall: letters in gold on stone, and one golden frame in which, as at Hogwarts, the picture moves ---
static const Color LIGHT = 0xfbe7b0ff, LOW = 0xc8953eff, SOFT = 0xd9c49aff, FAINT = 0xb09868ff, RULE = 0xd9a44a66;
static Color faded(Color c, float a) { return (c & 0xffffff00) | (u32)((c & 255) * SDL_clamp(a, 0.f, 1.f)); }
static float gilt(const std::string &t, float size, float x, float y, int align = LEFT, float a = 1) { return ui_text(t, size, x, y, align, faded(LIGHT, a), faded(LOW, a), TITLE); }
static float ink(const std::string &t, float size, float x, float y, float w, Color c, int align = LEFT, int style = BOOK) { // as many lines as it needs
    for (auto &l : wrap(t, size, w, style)) ui_text(l, size, x, y, align, c, 0, style), y += size * 1.3f;
    return y;
}
static const Picture &glow() { // light, strongest in the middle
    static Picture p;
    if (!p.id) {
        static u32 px[64 * 64];
        for (int i = 0; i < 64 * 64; i++) {
            float d = hypotf(i % 64 - 31.5f, i / 64 - 31.5f) / 31.5f, v = d < 1 ? (1 - d) * (1 - d) * (3 - 2 * (1 - d)) : 0;
            px[i] = 0xffffff | (u32)(v * 255) << 24;
        }
        p = make_picture(px, 64, 64);
    }
    return p;
}
static void wall(float in) { // by the light of two torches that are not in the picture
    float across = SDL_min(.499f, width / 1720.f), down = SDL_min(.5f, 430.f / width);
    ui_picture(our_picture("wall.png"), 0, 0, width, 480, 0xffffff00 | (u32)(255 * in), .5f - across, .5f - down, .5f + across, .5f + down);
    float t = seconds();
    ui_add(true);
    for (int i = 0; i < 2; i++) {
        float s = t * (i ? 1.13f : 1) + i * 9, f = .8f + .09f * sinf(s * 7.3f) + .06f * sinf(s * 13.7f + 1) + .05f * sinf(s * 23.1f);
        float x = i ? width * 1.02f : width * -.02f, r = 330 + 14 * sinf(s * 5.1f);
        ui_picture(glow(), x - r, 90 - r, 2 * r, 2 * r, TORCH | (u32)(78 * f * in));
    }
    for (int i = 0; i < 9; i++) { // sparks, on their way up
        float life = fmodf(t * (.045f + .011f * (i % 4)) + i * .37f, 1), x = (i & 1 ? width * .9f : width * .1f) + 60 * sinf(i * 5.1f) + 22 * sinf(t * .8f + i * 2), a = sinf(life * (float)M_PI);
        ui_picture(glow(), x - 2.5f, 470 - 430 * life, 5, 5, EMBER | (u32)(150 * a * in));
    }
    ui_add(false);
}
static void golden(float x, float y, float w, float h, float wood = 15, Color c = 0xffffffff) { // the frame; X Y W H: the picture in it
    const Picture &p = our_picture("frame.png");
    const float k = WOOD, u[] = {0, k, 1 - k, 1}, dx[] = {x - wood, x + 1, x + w - 1, x + w + wood}, dy[] = {y - wood, y + 1, y + h - 1, y + h + wood};
    ui_picture(glow(), x - wood * 2.6f, y - wood * 1.6f, w + wood * 5.2f, h + wood * 6, 0x000000b0); // its shadow on the wall
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if (i != 1 || j != 1) ui_picture(p, dx[i], dy[j], dx[i + 1] - dx[i], dy[j + 1] - dy[j], c, u[i], u[j], u[i + 1], u[j + 1]);
}
static void plate(const std::string &t, float mid, float y, float most, float size = 12.5f, float lit = 1) { // brass, with something engraved
    size = SDL_min(size, size * (most - 20) / SDL_max(1.f, text_width(t, size, TITLE)));
    float w = SDL_min(most, text_width(t, size, TITLE) + 26), h = 20;
    auto dim = [&](Color c) { return ((u32)((c >> 24) * lit) << 24) | ((u32)((c >> 16 & 255) * lit) << 16) | ((u32)((c >> 8 & 255) * lit) << 8) | 255; };
    ui_rect(mid - w / 2 - 1, y - 1, w + 2, h + 3, 0x140a02c0), ui_rect(mid - w / 2, y, w, h, dim(0xf0cd7cff), dim(0x8d5c1eff)), ui_rect(mid - w / 2 + 1.5f, y + 1.5f, w - 3, h - 3, dim(0xd8a84cff), dim(0xa8742aff));
    ui_text(t, size, mid, y + 14.2f, CENTER, 0x2a1604ff, 0, TITLE);
}
static std::string spaced(const char *t) { // a heading's letters stand apart
    std::string o;
    for (; *t; t++) o += (char)toupper(*t), o += "\u200a";
    return o;
}
static float cap(const std::string &k, float x, float y) { // a key; returns its width
    float w = SDL_max(20.f, text_width(k, 12, TITLE) + 13);
    ui_rect(x, y, w, 20, 0xe0b05cff, 0x9a6a28ff), ui_rect(x + 1, y + 1, w - 2, 18, 0x17110aff);
    ui_text(k, 12, x + w / 2, y + 14, CENTER, LIGHT, LOW, TITLE);
    return w;
}
static float ease(int i, bool on) { // rows light up and go out softly
    static float now[64];
    float &k = now[i & 63];
    return k += ((on ? 1 : 0) - k) * (1 - expf(-step_seconds * 16));
}
static void here(float x, float y, float size) { // where one is: the Snitch, which cannot keep still, or the golden arrow
    float t = seconds(), beat = .86f + .14f * sinf(t * 38);
    if constexpr (HP == 2) return ui_picture(picture("HP2_Menu.Icons.HP2FolioRightOver"), x - 10 + 2 * sinf(t * 5), y - 7.5f, 19, 15, 0xffffffff, 0, 0, .53f, .424f);
    ui_picture(picture("HPBase.Icons.Snitch"), x - size / 2 * beat + 1.2f * sinf(t * 3.1f), y - size / 2 + 1.8f * sinf(t * 4.3f), size * beat, size);
}
static void top(const char *title) { // the way back, and the pages' names or the page's own
    for (int i = 0; i < cells(); i++) {
        Box c = cell_box(i);
        bool on = i && i - 1 == tab, lit = (above && cell == i) || (c.in(mouse_x, mouse_y) && !touch);
        const char *t = i ? tabs[i - 1] : way_out();
        if (on || lit) gilt(t, 20, c.x + 6, 46);
        else ui_text(t, 20, c.x + 6, 46, LEFT, 0xb99a62ff, 0x8a6a36ff, TITLE);
        if (on || (lit && !i)) ui_rect(c.x + 4, 57, text_width(t, 20, TITLE) + 4, 2, LIGHT, LOW);
    }
    Box c = cell_box(0);
    ui_rect(c.x + c.w + 6, 27, 1, 26, RULE), ui_rect(sides(), 64, width - 2 * sides(), 1, 0xd9a44a90);
    if (title) gilt(title, 20, c.x + c.w + 24, 46);
}
static void bottom(std::vector<std::pair<const char *, const char *>> all) {
    if (touch) return;
    ui_rect(sides(), 440, width - 2 * sides(), 1, 0xd9a44a90);
    float x = sides();
    for (auto &[k, does] : all) x += cap(k, x, 450) + 8, x += ui_text(does, 14, x, 465, LEFT, SOFT) + 22;
}
static void chosen(const Box &b, float k) { // the row one is on: a slab let into the wall
    if (k < .02f) return;
    ui_rect(b.x - 1, b.y, b.w + 2, b.h, faded(0xe3b25cff, k), faded(0xa87632ff, k)), ui_rect(b.x, b.y + 1, b.w, b.h - 2, faded(0x3b3022ff, k), faded(0x2a2117ff, k));
}
static void castle_options(float in) {
    bool pad = pad_used();
    ui_keep(), wall(in), top(nullptr);
    Box l = list_box();
    ui_clip(l.x - 30, l.y - 4, l.w + 34, l.h + 4);
    for (int i = 0; i < (int)rows.size(); i++) {
        const Row &r = rows[i];
        Box b = row_box(i);
        bool h = i == hot && !above;
        float y = b.y + b.h / 2, k = ease(i, h), mid = b.x + b.w * .74f;
        if (r.section) {
            float w = ui_text(spaced(r.section), 10.5f, b.x, b.y - 7, LEFT, 0xd0a050ff, 0x9a7030ff, TITLE);
            ui_rect(b.x + w + 10, b.y - 11, b.w - w - 10, 1, RULE);
        }
        chosen(b, k);
        if (h) here(b.x - 15, y, 27);
        h ? gilt(r.label, 16, b.x + 13, y + 5.4f) : ui_text(r.label, 16, b.x + 13, y + 5.4f, LEFT, 0xe2c98eff, 0xb08a4aff, TITLE);
        Color a = h ? LIGHT : 0xe2c98eff, z = h ? LOW : 0xb08a4aff;
        if (r.slider >= 0) {
            Box s = bar(i);
            float at = s.x + s.w * r.slider, q = 6.5f + k;
            ui_rect(s.x - 1, s.y - 1, s.w + 2, s.h + 2, 0x0c0805ff), ui_rect(s.x, s.y, s.w, s.h, 0x5a4c38ff, 0x463a2aff), ui_rect(s.x, s.y, s.w * r.slider, s.h, 0xf0c060ff, 0xc8892eff);
            ui_picture(our_picture("stick-knob.png"), at - q, y - q, 2 * q, 2 * q);
            ui_text(r.value, 14.5f, b.x + b.w - 12, y + 5, RIGHT, a, z, TITLE);
        } else {
            float size = SDL_min(15.f, 15 * b.w * .42f / SDL_max(1.f, text_width(r.value, 15, TITLE)));
            ui_text(r.value, size, mid, y + 5, CENTER, a, z, TITLE);
            if (r.turn && h) gilt("\u2039", 18, mid - b.w * .235f, y + 5.5f, CENTER), gilt("\u203a", 18, mid + b.w * .235f, y + 5.5f, CENTER);
        }
    }
    ui_clip();
    if (float m = most(); m > 0) {
        float k = l.h * l.h / (l.h + m);
        ui_rect(l.x + l.w + 9, l.y, 2, l.h, 0x5a4c3880), ui_rect(l.x + l.w + 9, l.y + (l.h - k) * scroll / m, 2, k, LIGHT, LOW);
    }
    // the picture in its frame, and what it is about
    static const char *about[] = {"What you see, and how much of it.", "What you hear.", "Your hands, and Harry's.", HP == 1 ? "Who plays whom." : "How the year goes."};
    const Row &r = rows[hot];
    float x0 = l.x + l.w + 40, w = width - sides() - x0 - 16, h = w * 480 / width, y = 102;
    win = {x0 + 1, y, w, h};
    golden(x0 + 1, y, w, h, 17);
    ui_clip(x0 + 1, y, w, h);
    !above && r.show ? r.show() : ui_world(x0 + 1, y, w, h);
    ui_clip();
    float mid = x0 + 1 + w / 2;
    y += h + 45;
    std::string name = above ? cell ? tabs[tab] : "Back" : r.label;
    gilt(name, SDL_min(21.f, 21 * (w + 20) / SDL_max(1.f, text_width(name, 21, TITLE))), mid, y, CENTER);
    y = ink(above ? cell ? about[tab] : titled ? "To the start menu." : "Back to the game." : r.help, 14, mid, y + 22, w + 26, 0xe6d3a8ff, CENTER);
    if (!above && r.on && y < 398)
        for (int i = 0; i < 2; i++) { // both, and which it is
            const char *t = i ? r.off : r.on;
            bool is = r.is == !i;
            y += 21;
            is ? gilt(std::string("\u203a ") + t + " \u2039", 15, mid, y - 8, CENTER) : ui_text(t, 15, mid, y - 8, CENTER, 0x9a8258ff, 0x7a6238ff, TITLE);
        }
    if (above) bottom({{pad ? "A" : "Enter", "Open"}, {pad ? "B" : "Esc", "Back"}});
    else bottom({{r.act ? pad ? "A" : "Enter" : "\u2039 \u203a", "Change"}, {pad ? "LB RB" : "Q E", "Pages"}, {pad ? "B" : "Esc", "Back"}});
}
static void castle_load(float in) { // a gallery
    bool pad = pad_used();
    wall(in);
    ui_clip(0, 67, width, touch ? 413 : 372);
    for (int i = 0; i < (int)rows.size(); i++) {
        Box b = row_box(i);
        if (slots.empty()) {
            gilt("The wall is still empty", 24, width / 2.f, 214, CENTER);
            ink("The game is saved as each part begins, and when Harry touches one of the glowing books.", 15, width / 2.f, 242, 380, SOFT, CENTER);
            break;
        }
        bool h = i == hot && !above;
        float k = ease(i, h), wood = 11 + 2 * k, g = 3 * k - 12, x = b.x - g, y = b.y - g, w = b.w + 2 * g, ph = b.w * 9 / 16 + 2 * g, z = .06f * k * (1 + sinf(seconds() * .7f)), u = .5f + .04f * k * sinf(seconds() * .43f);
        u32 lit = (u32)(150 + 105 * k);
        golden(x, y, w, ph, wood, lit << 24 | lit << 16 | lit << 8 | 255);
        if (slots[i].shot.id) ui_picture(slots[i].shot, x, y, w, ph, lit << 24 | lit << 16 | lit << 8 | 255, SDL_max(0.f, u - .5f + z), z, SDL_min(1.f, u + .5f - z), 1 - z); // the one you look at begins to move
        else ui_rect(x, y, w, ph, 0x1a120aff);
        plate(slots[i].place, b.x + b.w / 2, b.y + b.w * 9 / 16 - 1, b.w - 6, 12.5f, .72f + .28f * k);
        ui_text(rows[i].value, 13, b.x + b.w / 2, b.y + b.w * 9 / 16 + 36, CENTER, h ? 0xf0dfb4ff : FAINT);
    }
    if (can_delete() && !above) {
        Box d = delete_box();
        bool over = d.in(mouse_x, mouse_y) && !touch;
        ui_rect(d.x, d.y, d.w, d.h, 0xe0b05cff, 0x9a6a28ff), ui_rect(d.x + 1, d.y + 1, d.w - 2, d.h - 2, over ? 0x7a1f12ff : 0x17110af0);
        ui_text("Delete", 13, d.x + d.w / 2, d.y + 16.5f, CENTER, LIGHT, LOW, TITLE);
    }
    ui_clip();
    top("Load Game");
    std::vector<std::pair<const char *, const char *>> keys = {{pad ? "A" : "Enter", slots.empty() ? "Back" : "Load"}};
    if (can_delete()) keys.push_back({pad ? "Y" : "Del", "Delete"});
    keys.push_back({pad ? "B" : "Esc", "Back"}), bottom(keys);
}
static void big_rows() { // the words of a start: one lit, with its butterfly
    for (int i = 0; i < (int)rows.size(); i++) {
        Box b = row_box(i);
        float k = ease(i, i == hot);
        i == hot ? gilt(rows[i].label, 23 + 2 * k, b.x + 5 * k, b.y + 26) : ui_text(rows[i].label, 23, b.x + 5 * k, b.y + 26, LEFT, rows[i].shut ? 0xa89a7cff : 0xf4ead2ff, rows[i].shut ? 0x857558ff : 0xc2b18cff, TITLE);
    }
    Box b = row_box(hot);
    glide += (b.y + 18 - glide) * (fabsf(glide - b.y) > 200 ? 1 : 1 - expf(-step_seconds * 18));
    butterfly(b.x - 21, glide, 30, spin());
}
static void castle_start(float in) {
    shade_left(), draw_logo(inset_left + 18, HP == 1 ? 16 : -4, 360, in);
    if (page == LEVEL) ui_text("How brave are you?", 21, inset_left + LEFT_X, 222, LEFT, 0xe6d3a8ff, 0, ITALIC);
    big_rows();
    if (page == BROOM && hot < 2) { // the game's own shields, with their padlocks
        std::string shield = std::string("HPMenu.Icons.") + (hot ? "QuidLeague" : "BroomstickPractice") + (rows[hot].shut ? "LockedTexture" : "Texture");
        ui_picture(picture(shield.c_str()), inset_left + LEFT_X + 272, 236, 128, 128);
    }
    if (page == START && !slots.empty() && hot == 0) { // where it goes on
        float w = SDL_min(230.f, width * .28f), h = w * 9 / 16, x = width - inset_right - w - 46, y = 480 - h - 92, z = .03f * (1 + sinf(seconds() * .6f));
        golden(x, y, w, h, 14);
        if (slots[0].shot.id) ui_picture(slots[0].shot, x, y, w, h, 0xffffffff, z, z, 1 - z, 1 - z);
        else ui_rect(x, y, w, h, 0x1a120aff);
        plate(slots[0].place, x + w / 2, y + h + 14 - 8, w + 10, 13);
        char b[64];
        strftime(b, 64, "%A, %H:%M", localtime(&slots[0].when));
        ui_text(b, 14, x + w / 2, y + h + 43, CENTER, 0xf0dfb4ff);
    } else ink(rows[hot].help, 15, inset_left + LEFT_X, 458, 340, 0xe6d3a8ff, LEFT, ITALIC);
}
static void castle_pause(float in) {
    u32 h = player();
    wall(in);
    float x = sides() + 22;
    gilt("Paused", 34, x, 76), ui_text(place_name(level_here()), 16, x + 1, 100, LEFT, 0xe6d3a8ff, 0, ITALIC);
    big_rows();
    static const struct {
        const char *banner, *points;
        float cut; // of its picture, below: what is empty there
    } houses[] = {{"HP_C.Detail.1Griffenbanner", "getNumHousePointsGryffindor"}, {"HP_C.Detail.1ravenclawbanner", "getNumHousePointsRavenclaw"}, {"HP_C.Detail.1hufflepuffbanner", "getNumHousePointsHufflePuff"}, {"HP_C.Detail.1slytherinbanner", "getNumHousePointsSlytherin"}};
    static int points[4], cards, mine;
    if (static float when; seconds() - when > .5f) {
        when = seconds(), cards = (int)run(h, "getNumCards"), mine = (int)run(h, "getNumHousePointsHarry");
        for (int i = 0; i < 4; i++) points[i] = (int)run(h, houses[i].points);
    }
    int first = *std::max_element(points, points + 4);
    float grown = smooth(.1f, .9f, seconds() - opened), room = SDL_min(width * .52f, 470.f), left = width - sides() - room, step = room / 4, size = step - 10;
    ui_rect(left - 4, 51, room + 8, 5, 0xf0cd7cff, 0x7a4c16ff); // the pole they hang from
    for (float e : {left - 9.f, left + room + 1.f}) ui_picture(our_picture("stick-knob.png"), e, 48, 11, 11);
    for (int i = 0; i < 4; i++) {
        float bx = left + i * step + 5, sway = 1.6f * sinf(seconds() * .9f + i * 1.3f);
        if (first && points[i] == first) ui_add(true), ui_picture(glow(), bx - 40, 30, size + 80, size + 100, 0xffb04050), ui_add(false); // who leads
        ui_picture(picture(houses[i].banner), bx + sway * .4f, 54, size, size * 1.12f);
        gilt(std::to_string((int)(points[i] * grown + .5f)), 26, bx + size / 2, 54 + size * 1.12f + 30, CENTER);
    }
    float y = 54 + size * 1.12f + 58;
    ui_text(spaced("House Points"), 10.5f, left + room / 2, y - 6, CENTER, 0xd0a050ff, 0x9a7030ff, TITLE);
    y += 12;
    const struct {
        const char *badge, *name;
        std::string v;
    } has[] = {{"HPMenu.Icons.BeanBadgeTexture", "Every Flavour Beans", std::to_string(num(h, "numBeans"))}, {"HPMenu.Icons.CardBadgeTexture", "Wizard Cards", std::to_string(cards) + "/25"}, {"HPMenu.Icons.PointBadgeTexture", "Harry's points", std::to_string(mine)}};
    for (int i = 0; i < 3; i++) { // the badges of its own page: the ribbon is for the number
        float w = 128, bx = left + room * (i + .5f) / 3 - w / 2;
        ui_picture(picture(has[i].badge), bx, y, w, 128);
        ui_text(has[i].v, 17, bx + 65, y + 85, CENTER, 0x2a1604ff, 0, TITLE), ui_text(has[i].name, 13, bx + 65, y + 122, CENTER, SOFT);
    }
    bottom({{pad_used() ? "A" : "Enter", "Choose"}, {pad_used() ? "B" : "Esc", "Back to the game"}});
    std::string n = game_text("Dobby", "n_" + level_here()); // what is to be done here, in the game's words
    if (!n.empty()) ink(game_text("HPMenu", "objective_" + n), 14.5f, left + room / 2, 396, room - 20, 0xe6d3a8ff, CENTER, ITALIC);
}
static void castle_ask(float in) {
    wall(in);
    float x = width / 2.f - 170, y = 160;
    golden(x, y, 340, 156, 16), ui_rect(x, y, 340, 156, 0x241b12ff, 0x17110aff);
    ink(question, 17, width / 2.f, y + 42, 290, 0xf0dfb4ff, CENTER);
    for (int i = 0; i < 2; i++) {
        Box b = row_box(i);
        chosen(b, ease(i, i == hot));
        i == hot ? gilt(rows[i].label, 19, b.x + b.w / 2, b.y + 24, CENTER) : ui_text(rows[i].label, 19, b.x + b.w / 2, b.y + 24, CENTER, 0xb99a62ff, 0x8a6a36ff, TITLE);
    }
}
std::string bound_for; // launcher.cpp: where the game is going; it writes that into its log as it shows its loading screen
static float dawn;     // since when we are there
static void draw_tip() {
    extern std::string tip; // first.cpp
    static std::string last;
    static float shown;
    if (!tip.empty()) last = tip;
    shown += ((tip.empty() ? 0 : 1) - shown) * (1 - expf(-step_seconds * 10));
    tip.clear();
    if (shown < .02f || last.empty()) return;
    float size = 15.5f, w = text_width(last, size, TITLE) + 36, h = 30, x = (width - w) / 2, y = 16 - 14 * (1 - shown);
    ui_rect(x, y, w, h, faded(0xe3b25cff, shown), faded(0x8d5c1eff, shown)), ui_rect(x + 1.2f, y + 1.2f, w - 2.4f, h - 2.4f, faded(0x2a2117f0, shown), faded(0x17110af0, shown));
    gilt(last, size, x + w / 2, y + 20.5f, CENTER, shown);
}
void menu_draw() {
    bool shown = loading;
    loading = false;
    if (curtain && !shown && seconds() - curtain < 4) return ui_begin(), ui_rect(0, 0, width, 480, 0x000000ff), ui_end();
    if (HP == 1 && !bound_for.empty()) { // the game shows its loading screen
        bound_for.clear();
        return ui_begin(), ui_rect(0, 0, width, 480, 0x000000ff), ui_end();
    }
    const float dark = HP == 1 && page != START ? 1 - (seconds() - dawn) / .45f : 0; // no loading screen: a blink, and one is there
    if (page == NONE) {
        ui_begin();
        draw_skip();
        if (!game_menu_open() && !skipping()) draw_tip();
        if (dark > 0 && dark <= 1) ui_rect(0, 0, width, 480, (u32)(dark * 255), (u32)(dark * 255));
        scene_words();
        if constexpr (HP == 1) story_hints();
        aim_frame(), aim_draw();
        if (touch) touch_draw();
        if (game_menu_open() || shopping()) draw_pointer(); // the game leaves it to Windows
        if (filming()) fingers_draw();
        ui_end();
        return;
    }
    build();
    float t = seconds() - opened, in = SDL_min(1.f, t * 5);
    ui_begin();
    if (paged()) scroll += (wish - scroll) * (1 - expf(-step_seconds * 16));
    if (page == PAUSE) castle_pause(in);
    else if (page == OPTIONS) castle_options(in);
    else if (page == LOAD) castle_load(in);
    else if (page == ASK) castle_ask(in);
    else castle_start(in);
    draw_pointer();
    if (filming()) fingers_draw();
    ui_end();
}
void loading_picture() { loading = true; }

// --- the title: the castle at night, seen from the air ---
static void title_camera() {
    float t = seconds() * .06f;
    view.on = true;
    if constexpr (HP == 1) { // the Entrance Hall by torchlight
        view.at[0] = -420 + 60 * sinf(t), view.at[1] = -760 + 40 * cosf(t * .7f), view.at[2] = -150 + 22 * sinf(t * 1.3f);
        view.turn[0] = 300 + (int)(260 * sinf(t * 1.1f)), view.turn[1] = 44500 + (int)(900 * sinf(t * .9f)), view.turn[2] = 0;
        view.angle = 78;
        return;
    }
    view.at[0] = 30 + 90 * sinf(t), view.at[1] = 760 + 90 * cosf(t * .7f), view.at[2] = 440 + 30 * sinf(t * 1.3f);
    view.turn[0] = 700 + (int)(200 * sinf(t * 1.1f)), view.turn[1] = 46500 + (int)(500 * sinf(t * .9f)), view.turn[2] = 0;
    view.angle = 70;
}
void menu_tick() { // before every picture
    extern bool hide_flat;
    static bool playing;
    u32 h = player();
    if (h && levels != in_picture) {
        in_picture = levels, playing = false, curtain = 0, dawn = seconds(), apply();
    }
    if (titled && h) {
        title_camera();
        set_flag(h, "bHidden", true);
        if constexpr (HP == 1) {
            static float next, look;
            static int usual;
            static std::map<u32, std::pair<float, float>> ran; // who has been seen running, and where
            if (!playing) next = seconds() + .2f, look = usual = 0, ran.clear(), F32(var(h, "FadeRate")) = 1; // the scene we stop would have let the light in
            if (seconds() > look) {
                look = seconds() + 1;
                int people = 0;
                each_actor([&](u32 a) {
                    if (is_a(a, "CutScene")) set_flag(a, "bPlaying", false), set_flag(a, "bCanPlay", false); // nobody makes a speech behind the start menu
                    if (is_a(a, "Tut1Dumbledore")) set_flag(a, "bHidden", true);                            // who waits there for his
                    if (!is_a(a, "Pawn")) return;
                    people++;
                    if (!flag(a, "bFollowPatrolPoints")) return;
                    float x = F32(var(a, "Location")), y = F32(var(a, "Location") + 4);
                    auto [i, fresh] = ran.try_emplace(a, x, y);
                    if (usual && !fresh && fabsf(x - i->second.first) + fabsf(y - i->second.second) < 8) F32(var(a, "LifeSpan")) = .01f, ran.erase(i); // at the end of the way, against a wall
                    else i->second = {x, y};
                });
                if (!usual) usual = people;
                if (seconds() > next && people < usual + 6) {
                    static const char *events[] = {"KidPath2", "MOMDis1", "MOMDis2", "KidPath2", "MOMDis3", "MOMDis4"}; // with these the scene sends students through the hall
                    static int i;
                    const char *e = events[i++ % 6];
                    next = seconds() + 5;
                    each_actor([&](u32 a) { if (!strcasecmp(name_at(var(a, "Tag")).c_str(), e)) run(a, "Trigger", {{"Other", h}, {"EventInstigator", h}}); });
                }
            }
            if (!playing) playing = true, run(h, "ClientSetMusic", {{"NewSong", load_object("Music", "Engine.JS_HP_Title_Screen_v2")}, {"NewCdTrack", 255}, {"NewTransition", 1}});
        } else if (!playing) playing = true, run(h, "StopAllMusic", {}), run(h, "PlayMusic", {{"Song", 0, "sm_dia_Ambient02_01"}, {"FadeInTime", 0x3f000000}});
    }
    movers_arrive();
    if constexpr (HP == 1) lesson_tick();
    if constexpr (HP == 1) { // its own start menu: ours instead. It is also passed on the way from a story to a level
        static int still;
        if (league && (!flag(book(), "bIsOpen") || !is_a(obj(book(), "curPage"), "FEQuidMatchPage") || pitch_start())) league = false, close_book(), show(BROOM), hot = 1;
        still = !titled && page == NONE && flag(book(), "bIsOpen") && (is_a(obj(book(), "curPage"), "FEMainPage") || pitch_start()) && text(book(), "_URLToLoad").empty() ? still + 1 : 0;
        if (still > 2) still = 0, close_book(), to_title();
    }
    malfoid_stage(staged(), titled);
    hide_flat = (titled && !league) || page == OPTIONS || (HP == 1 && page != NONE); // in the options you see the world change behind them
    if (u32 p = obj(book(), "curPage"); p && page == NONE && is_a(p, "FEInGamePage"))
        if (u32 w = obj(p, "ConfirmQuit")) M32(var(p, "ConfirmQuit")) = 0, run(w, "Close", {{"bByParent", 0}}), open_leave();
    if (u32 cam = obj(h, "Cam"); HP == 2 && cam && !old_look) // the eye turns with the hand, not an eighth of a second later
        if (u8 mode = M8(var(cam, "CameraMode")); mode == 3 || mode == 6 || mode == 8) F32(var(cam, "CurrentSet") + 16) = 0;
    if (static bool track = getenv("COS_TRACK"); track && h && HP == 2 && obj(h, "Cam")) { // for tests: where Harry and the camera are, picture by picture
        u32 a = var(h, "Location"), b = var(obj(h, "Cam"), "Location"), v = var(h, "Velocity");
        logf_("track %.3f %.3f %.3f  %.3f %.3f %.3f  %.2f\n", F32(a), F32(a + 4), F32(a + 8), F32(b), F32(b + 4), F32(b + 8), hypotf(F32(v), F32(v + 4)));
        u32 r = var(obj(h, "Cam"), "Rotation");
        u32 t = var(obj(obj(h, "Cam"), "CamTarget"), "Location");
        logf_("lens %.2f turned %d %d mode %d target %.2f %.2f %.2f drawn %.2f\n", last_angle, (s16)M32(r), (s16)M32(r + 4), M8(var(obj(h, "Cam"), "CameraMode")), F32(t), F32(t + 4), F32(t + 8), F32(a + 8) + F32(var(h, "PrePivot") + 8) + F32(var(h, "SavedPrePivotZ")));
    }
    if (h && !settings.shake)
        if (u32 a = var(h, "shaketimer")) F32(a) = 0;
    remember_picture();
}
void menu_tell() { // for tests
    static const char *names[] = {"none", "start", "load", "options", "level", "ask", "pause", "broom"};
    std::string scenes;
    int people = 0;
    each_actor([&](u32 a) { people += is_a(a, "Pawn"); if (is_a(a, "CutScene") && flag(a, "bPlaying")) scenes += " " + name_of(a); });
    logf_("menu %s: titled %d league %d book %d %s, paused %d, in %s with %d people, scenes%s\n", levels == in_picture ? names[page] : "loading", titled, league, flag(book(), "bIsOpen"), name_of(obj(book(), "curPage")).c_str(), text(obj(player(), "Level"), "Pauser") != "", level_here().c_str(), people, scenes.c_str());
}
void init_menu() {
    load_settings();
    if constexpr (HP == 1) {
        hook("ChangePage", "FEBook", [](Call &k) { // its own pages for a pause and for options: ours instead
            static bool inside;
            bool reading = is_a(obj(k.self, "curPage"), "FEFolioPage");
            k.go();
            u32 p = obj(k.self, "curPage");
            if (inside || titled || !(is_a(p, "FEOptionsPage") || is_a(p, "FEReportPage"))) return;
            inside = true;
            run(k.self, "CloseBook"), open_pause(), hot = reading;
            inside = false;
        });
        hook("RunURL", "FEBook", [](Call &k) { // the league's next match
            if (league) to_pitch();
            k.go();
        });
        return;
    }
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
