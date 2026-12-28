// Someone else can play Draco: a model of ours (art/malfoid.blood, tools/doll.py), in everything he wears.
// The scripts ask for his model by its name, and saved games keep it. So it stays what it is, and only what is inside changes
// places with hers: scenes, duels, matches and saved games need not know.
#include "script.h"
#include "menu.h"
#include "video.h"
#include <map>

static u32 load(const char *kind, const char *name) { return run(player(), "DynamicLoadObject", {{"ObjectName", 0, name}, {"ObjectClass", find_object("Class", kind)}, {"MayFail", 1}}); }

static const char *const parts[][2] = {{"HPModels.skDracoMesh", "Malfoid.MalfoidMesh"}, {"HPModels.skDracoQuidMesh", "Malfoid.MalfoidQuidMesh"}, {"HPModels.skdracosnakeMesh", "Malfoid.MalfoidSnakeMesh"}};

// --- her face ---
// Every line of the game is marked with a mood, and its scripts ask for an expression to go with it; but nearly nobody was ever
// given any. She has them: tools/doll.py says how far each point of it goes in each mood, in System/Malfoid.faces.
enum Mood { MAD, SHOCKED, SMUG, DISGUSTED, MOODS, CALM = -1 };
struct Spot {
    u32 pair;
    float go[MOODS][3], rest[3];
};
struct Face {
    u32 at = 0; // where the engine keeps the points of this model, each as its bone sees it
    std::vector<Spot> spots;
} faces[3];
static double spoke, until; // her line
static Mood feels = CALM;   // what is in it
static float much;          // and how much of it
static Mood asked = MOODS;  // by a test
static u32 loaded[3][2];
static bool plays;

static void read_faces() {
    FILE *f = fopen((game_dir + "/System/Malfoid.faces").c_str(), "rb");
    for (int i = 0; f && i < 3; i++) {
        struct {
            u32 pairs;
            float first[3];
            u32 n;
        } h;
        if (fread(&h, sizeof h, 1, f) != 1) break;
        for (u32 o = 0x28; o < 0x250; o += 4) // the list with as many points as that, beginning with this one
            if (u32 to = M32(loaded[i][1] + o); M32(loaded[i][1] + o + 4) == h.pairs && to > 0x10000 && !memcmp(&M32(to), h.first, 12)) faces[i].at = to;
        faces[i].spots.resize(h.n);
        for (auto &s : faces[i].spots) {
            if (fread(&s, 4 + sizeof s.go, 1, f) != 1) faces[i].at = 0;
            if (faces[i].at) memcpy(s.rest, &M32(faces[i].at + 12 * s.pair), 12);
        }
        if (!faces[i].at) logf_("no face for %s\n", parts[i][1]);
    }
    if (f) fclose(f);
}
static std::string plain(const std::string &s) { // letters only: how a line is written on the screen differs in blanks
    std::string o;
    for (char c : s)
        if (isalnum((unsigned char)c)) o += tolower(c);
    return o;
}
static Mood mood_of_line(float &much) { // the game's list of lines says it: PC_Drc_HouseCup_17=[Happy]What?!
    static std::map<std::string, std::string> marks;
    if (marks.empty()) {
        std::string all;
        if (FILE *f = fopen((game_dir + "/System/hpdialog.int").c_str(), "rb")) {
            for (int c; (c = fgetc(f)) != EOF;) all += c;
            fclose(f);
        }
        for (size_t a = 0; (a = all.find("=[", a)) != std::string::npos; a += 2) {
            size_t b = all.find_first_of("\r\n", a), e = all.find(']', a);
            if (e < b) marks[plain(all.substr(e + 1, b - e - 1))] = plain(all.substr(a, e - a));
        }
    }
    extern std::string said;
    std::string line = plain(said), mark = marks.count(line) ? marks[line] : "";
    if (mark == "mad" || line.find("howmanytimes") != std::string::npos) return MAD; // that one is marked as normal, but listen to it
    if (mark == "happy") return SHOCKED;                                               // it stands for surprised, too
    if (mark == "sad") return DISGUSTED;                                               // what makes others sad only annoys a Malfoy
    if (mark != "sarcastic") much = .5f;                                               // normal: with them there is always a little of it
    return SMUG;
}
static bool plays_malfoy(u32 o) {
    u32 m = obj(o, "Mesh");
    return m && (m == loaded[0][0] || m == loaded[1][0] || m == loaded[2][0]);
}
static void make_faces() {
    static float is[MOODS];
    static double then;
    double now = now_ns() / 1e9;
    float dt = SDL_clamp(now - then, 0, .1);
    then = now;
    Mood mood = CALM;
    if (now >= spoke && now < until) {
        if (now > spoke + .05 && feels == CALM) much = 1, feels = mood_of_line(much); // by now the line is on the screen; it will be gone before the feeling is
        mood = asked < MOODS ? asked : feels;
    }
    else { // in some scenes the body says it
        much = 1;
        static std::vector<u32> actors;
        static double looked;
        static u32 level;
        u32 here = obj(player(), "XLevel");
        if (now - looked > .5 || level != here) {
            actors.clear(), looked = now, level = here;
            static std::map<u32, bool> pawns;
            each_object([&](u32 o) {
                auto [c, fresh] = pawns.try_emplace(class_of(o), false);
                if (fresh) c->second = is_a(o, "Pawn");
                if (c->second && obj(o, "XLevel") == here && !flag(o, "bHidden") && plays_malfoy(o)) actors.push_back(o);
            });
        }
        for (u32 o : actors) {
            std::string move = name_at(var(o, "AnimSequence"));
            if (!strcasecmp(move.c_str(), "disgust")) mood = DISGUSTED;
            if (!strcasecmp(move.c_str(), "negative")) mood = MAD;
            if (!strcasecmp(move.c_str(), "positive")) mood = SMUG;
        }
    }
    bool moved = false;
    for (int m = 0; m < MOODS; m++) {
        float want = m == mood ? much : 0, step = dt / (m == mood ? .18f : .45f), was = is[m]; // quick to come, slow to go
        is[m] = want > was ? SDL_min(want, was + step) : SDL_max(want, was - step), moved |= is[m] != was;
    }
    if (moved)
        for (auto &f : faces)
            for (auto &s : f.spots)
                for (int k = 0; f.at && k < 3; k++) {
                    float to = s.rest[k];
                    for (int m = 0; m < MOODS; m++) to += is[m] * is[m] * (3 - 2 * is[m]) * s.go[m][k];
                    F32(f.at + 12 * s.pair + 4 * k) = to;
                }
}

void malfoid_tick() { // before every picture
    if (plays && player()) make_faces();
    if (plays == settings.malfoid || !player()) return;
    static u32 keep = export_addr("Core", "?AddToRoot@UObject@@QAEXXZ");
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 2; k++)
            if (!loaded[i][k]) {
                u32 m = load("SkeletalMesh", parts[i][k]);
                if (!m) {
                    logf_("no model %s\n", parts[i][k]);
                    settings.malfoid = plays;
                    return;
                }
                guest_call(keep, {}, m), loaded[i][k] = m; // or it would be thrown out between levels, with the other's inside
            }
    if (!faces[0].at) read_faces();
    static const u32 inside[][2] = {{0x28, 0x54}, {0x84, 0x90}, {0xa8, 0xc0}, {0xd8, 0x250}}; // between them lie four empty lists that know their file
    for (auto &m : loaded)
        for (auto &r : inside)
            for (u32 at = r[0]; at < r[1]; at += 4) std::swap(M32(m[0] + at), M32(m[1] + at));
    plays = settings.malfoid;
    logf_("Malfoy is played by %s\n", plays ? "Malfoid" : "Draco");
}

// Whoever plays him, turning before the camera: for the options.
void malfoid_stage(bool on, bool titled) {
    static u32 figure, level;
    static bool ours;
    u32 h = player(), here = obj(h, "XLevel");
    if (figure && here != level) figure = 0; // it went with its level
    if (!on || !h) {
        static u32 destroy = export_addr("Engine", "?DestroyActor@ULevel@@UAEHPAVAActor@@H@Z");
        if (figure) guest_call(destroy, {figure, 0}, here);
        if (ours) view.on = ours = false;
        figure = 0;
        return;
    }
    if (!titled && !ours) { // where the game's own camera stands
        u32 cam = obj(h, "Cam"), at = cam ? var(cam, "Location") : var(h, "Location"), to = cam ? var(cam, "rCurrRotation") : var(h, "Rotation");
        for (int i = 0; i < 3; i++) view.at[i] = F32(at + 4 * i), view.turn[i] = i ? (s32)M32(to + 4 * i) : 0;
        view.angle = 70, view.on = ours = true;
    }
    if (!figure) {
        static u32 spawn = export_addr("Engine", "?SpawnActor@ULevel@@UAEPAVAActor@@PAVUClass@@VFName@@PAV2@PAVAPawn@@VFVector@@VFRotator@@2HH@Z");
        figure = guest_call(spawn, {load("Class", "Engine.Effects"), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, here), level = here;
        if (!figure) return;
        M32(var(figure, "Mesh")) = load("SkeletalMesh", "HPModels.skDracoMesh");
        M8(var(figure, "DrawType")) = 2, M8(var(figure, "AmbientGlow")) = 110, F32(var(figure, "LifeSpan")) = 0;
        set_flag(figure, "bHidden", false);
        static u32 play = export_addr("Engine", "?PlayAnim@AActor@@QAEHVFName@@_NMMMW4EAnimType@@0@Z");
        guest_call(play, {fname("Idle"), 1, 0x3f800000, 0, 0, 0, 0}, figure);
    }
    static float last; // in the middle of a game the world stands still behind the options; not so on this stage
    static double then;
    double now = now_ns() / 1e9;
    f32a &frame = F32(var(figure, "AnimFrame"));
    float dt = SDL_min(float(now - then), .1f);
    if (frame == last) frame = fmodf(frame + real(figure, "AnimRate") * dt, 1);
    last = frame, then = now;
    float yaw = view.turn[1] * (float)M_PI / 32768, up = view.turn[0] * (float)M_PI / 32768, far = 66;
    f32a p[3];
    p[0] = view.at[0] + far * cosf(up) * cosf(yaw), p[1] = view.at[1] + far * cosf(up) * sinf(yaw), p[2] = view.at[2] + far * sinf(up) - 66; // its feet; the camera looks at the tie
    guest_call(export_addr("Engine", "?FarMoveActor@ULevel@@UAEHPAVAActor@@VFVector@@HH@Z"), {figure, *(u32 *)&p[0], *(u32 *)&p[1], *(u32 *)&p[2], 0, 1}, here);
    M32(var(figure, "Rotation") + 4) = view.turn[1] + 32768 + (int)(fmod(now, 7) / 7 * 65536);
}

void malfoid_mood(int m) { // for tests
    much = 1, asked = m < 0 ? MOODS : (Mood)m, spoke = now_ns() / 1e9, until = spoke + (m < 0 ? 0 : 1000);
}

void init_malfoid() {
    hook("PlayFacialAnim", "Pawn", [](Call &k) { // The game wants an expression: at the beginning of every line. Most of its people have none.
        k.go();
        u32 channel = obj(k.self, "FacialAnimChannel");
        if (plays && channel && plays_malfoy(k.self)) feels = CALM, spoke = now_ns() / 1e9, until = spoke + real(channel, "TimerRate") + 2; // whole seconds, rounded down; and it lingers a little
    });
}
