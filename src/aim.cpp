// Aiming, for both games. They were made for a mouse: hold a button, bring a spark onto a small thing, let go. A thumb on glass
// does that badly and cramps. Here the wand knows what answers to a spell: it takes what is nearest to where one looks and stays
// on it, the view follows, and a tap on the wand, or on the thing itself, is a whole spell.
#include "aim.h"
#include "first.h"
#include "menu.h"
#include "native.h"
#include "touch.h"
#include "ui.h"
#include "video.h"
#include <algorithm>
#include <vector>

struct Thing {
    u32 who;
    float at[3], x, y, off, far; // where; in the picture; degrees from its middle; from Harry
    bool shown;
};
static std::vector<u32> answers;  // everything in this level that may answer to a spell
static std::vector<Thing> things; // of those, what Harry could hit from here
static u32 marked, held, wanted;  // what a tap would hit; what the raised wand stays on; whom a tap has chosen
static u64 since, let_go_at, moved;
static float shine;

bool aiming() {
    if (HP == 2) return player() && flag(player(), "bIsAiming") && !flag(player(), "bHarryUsingSword") && !dueling();
    static u64 asked;
    static bool is;
    if (u64 now = now_ns(); now - asked > 4000000) asked = now, is = player() && state_of(player()) == fname("playeraiming");
    return is;
}
static bool ours() { return !old_look && player() && !view.on && !flying() && !dueling() && !menu_open() && !game_menu_open() && !scene_on() && (HP == 1 ? first_free() : !flag(player(), "bHarryUsingSword")); }
static float reach() {
    if (HP == 2) return SDL_max(256.f, real(obj(player(), "SpellCursor"), "fLOS_Distance"));
    return flag(player(), "bExtendedTargetting") ? 1000 : 500;
}
static bool answers_to_a_spell(u32 a) {
    int spell = M8(var(a, "eVulnerableToSpell"));
    if (!spell || spell == 17 || flag(a, "bDeleteMe") || is_a(a, "harry") || is_a(a, "baseSpell") || is_a(a, "Projectile")) return false;
    return HP == 1 || is_a(a, "Pawn") || is_a(a, "GridMover") || is_a(a, "spellTrigger");
}
static bool now_open(u32 a) { // some of them only answer now and then
    int spell = M8(var(a, "eVulnerableToSpell"));
    if (!spell || spell == 17 || flag(a, "bDeleteMe") || (HP == 1 && !flag(a, "bProjTarget"))) return false;
    if (HP == 2 && !run(player(), "IsInSpellBook", {{"ESpellType", (u32)spell}})) return false;
    if (!is_a(a, "spellTrigger")) return !flag(a, "bHidden");
    if (!flag(a, "bInitiallyActive")) return false;
    if (HP == 2 && flag(a, "bHitJustFromFront")) return run(obj(player(), "SpellCursor"), "IsHarryFacingTarget", {{"aTarget", a}});
    return true;
}
static void middle_of(u32 a, float *at) {
    float box[6];
    world_box(a, box);
    u32 place = var(a, "Location"), off = var(a, "CentreOffset");
    bool good = box[3] > box[0] && box[3] - box[0] < 900;
    for (int i = 0; i < 3; i++) at[i] = good ? (box[i] + box[i + 3]) / 2 : F32(place + 4 * i) + (off ? F32(off + 4 * i) : 0);
}
static bool in_sight(const float *at) {
    static u32 a = gmalloc(12), b = gmalloc(12);
    u32 h = var(player(), "Location");
    float d = 0;
    for (int i = 0; i < 3; i++) F32(a + 4 * i) = F32(h + 4 * i), F32(b + 4 * i) = at[i], d += (at[i] - F32(h + 4 * i)) * (at[i] - F32(h + 4 * i));
    F32(a + 8) += 24;
    return clear_way(a, b) > 1 - 40 / SDL_max(80.f, sqrtf(d)); // the last bit may be inside a wall that is itself the thing
}
static const Thing *find(u32 who) {
    for (const Thing &t : things)
        if (t.who == who) return &t;
    return nullptr;
}
static const Thing *nearest(float cone, float weight) { // to the middle of the picture; WEIGHT: degrees a full reach is worth
    const Thing *best = nullptr;
    float least = 1e9;
    for (const Thing &t : things)
        if (float s = t.off + t.far / reach() * weight; t.off < cone && s < least) best = &t, least = s;
    return best;
}
static void look_around() {
    static int level;
    static u64 when;
    u64 now = now_ns();
    if (levels != level || now - when > 1500000000) {
        if (levels != level) marked = held = wanted = 0;
        level = levels, when = now, answers.clear();
        each_actor([](u32 a) { if (var(a, "eVulnerableToSpell") && answers_to_a_spell(a)) answers.push_back(a); });
    }
    else keep_living(answers);
    things.clear();
    float f[3], r[3], u[3];
    eye_axes(f, r, u);
    u32 h = var(player(), "Location");
    for (u32 a : answers) {
        u32 p = var(a, "Location");
        float dx = F32(p) - F32(h), dy = F32(p + 4) - F32(h + 4), dz = F32(p + 8) - F32(h + 8);
        if (dx * dx + dy * dy + dz * dz > reach() * reach() * 1.6f || !now_open(a)) continue;
        Thing t = {a};
        middle_of(a, t.at);
        float ahead = 0, all = 0, away = 0;
        for (int i = 0; i < 3; i++) {
            float d = t.at[i] - eye[i], e = t.at[i] - F32(h + 4 * i);
            ahead += d * f[i], all += d * d, away += e * e;
        }
        t.far = sqrtf(away), t.off = acosf(SDL_clamp(ahead / SDL_max(1.f, sqrtf(all)), -1.f, 1.f)) * 180 / (float)M_PI;
        if (t.far > reach() * .98f || !in_sight(t.at)) continue;
        t.shown = on_picture(t.at, t.x, t.y);
        things.push_back(t);
    }
}
static void turn_view(float around, float up) {
    if (HP == 1) return first_turn(around, up);
    u32 to = var(obj(player(), "Cam"), "rDestRotation");
    M32(to + 4) += (s32)lroundf(around * 65536 / 360), M32(to) = (s16)M32(to) + (s32)lroundf(up * 65536 / 360);
}
static bool by_glass() { return touch || pad_used(); }
void aim_moved() { moved = now_ns(); }
void aim_frame() {
    if (!ours()) return void((marked = held = wanted = 0, shine = 0, things.clear()));
    look_around();
    u64 now = now_ns();
    bool up = aiming();
    if (wanted && !find(wanted)) wanted = 0;
    if (up) {
        float hold = by_glass() ? 13 : 6.5f, take = by_glass() ? 9 : 4.5f;
        const Thing *h = find(held);
        if (wanted) held = wanted;
        else if (now - moved > 250000000 && by_glass()) { // nobody steers: it stays, or takes the best there is
            if (!h && !(h = find(marked))) h = nearest(28, 14);
            held = h ? h->who : 0;
        } else if (!h || h->off > hold) h = nearest(take, 3), held = h ? h->who : 0;
        // the view comes to it by itself: at once for a tap, gently while the wand is held
        if (h = find(held); h && by_glass() && now - moved > 250000000) {
            float x = h->x - width / 2.f, y = h->y - 240, k = last_angle / width;
            if (!h->shown) { // behind the edge: turn towards it
                float f[3], r[3], u[3], side = 0;
                eye_axes(f, r, u);
                for (int i = 0; i < 3; i++) side += (h->at[i] - eye[i]) * r[i];
                x = copysignf(width * .6f, side), y = 0;
            }
            float pace = 1 - expf(-step_seconds * (wanted ? 7 : 3.2f)), calm = wanted ? 30 : 46; // inside this it may move without the view
            auto soft = [&](float d) { return fabsf(d) < calm ? 0 : d - copysignf(calm, d); };
            turn_view(soft(x) * k * pace, -soft(y) * k * pace);
        }
    } else held = 0;
    if (!up && !since) { // what a tap would hit. It stays marked until something is clearly better
        const Thing *m = find(marked), *best = nearest(46, 22);
        if (!best) marked = 0;
        else if (!m || m->off > 50 || best->off + best->far / reach() * 22 + 7 < m->off + m->far / reach() * 22) marked = best->who;
    }
    if (since) { // a tap is a whole spell: the wand goes up, finds its target, and is let go
        bool there = HP == 1 ? up && now - since > 180000000 && (!wanted || (obj(player(), "rectarget") && obj(obj(player(), "rectarget"), "Victim") == wanted))
                             : up && now - since > 180000000 && (!wanted || obj(obj(player(), "SpellCursor"), "aCurrentTarget") == wanted);
        if (there || now - since > 900000000) play_button(0, false), since = 0, let_go_at = now;
    } else if (wanted && now - let_go_at > 500000000) wanted = 0;
    shine += ((marked && by_glass() && !up && !since ? 1 : 0) - shine) * (1 - expf(-step_seconds * 9));
}
static void cast_at(u32 who) {
    if (since || aiming()) return;
    wanted = who, since = now_ns(), moved = 0;
    play_button(0, true);
}
void aim_let(bool tapped) {
    if (!tapped || !ours()) return play_button(0, false);
    wanted = held ? held : marked, since = now_ns(), moved = 0;
}
bool aim_tap(float x, float y) {
    const Thing *best = nullptr;
    float least = 58; // about a fingertip
    for (const Thing &t : things)
        if (float d = t.shown ? hypotf(t.x - x, t.y - y) : 1e9f; d < least) best = &t, least = d;
    if (best) cast_at(best->who);
    return best;
}
bool aim_line(float *to) {
    static u32 a = gmalloc(12), b = gmalloc(12);
    if (const Thing *h = find(held)) return memcpy(to, h->at, 12), true;
    float f[3], r[3], u[3], along = 0;
    eye_axes(f, r, u);
    u32 p = var(player(), "Location");
    for (int i = 0; i < 3; i++) along += (F32(p + 4 * i) - eye[i]) * f[i];
    for (int i = 0; i < 3; i++) F32(a + 4 * i) = eye[i] + f[i] * SDL_max(0.f, along), F32(b + 4 * i) = eye[i] + f[i] * (along + reach());
    float free = clear_way(a, b);
    for (int i = 0; i < 3; i++) to[i] = F32(a + 4 * i) + (F32(b + 4 * i) - F32(a + 4 * i)) * free;
    return false;
}
void aim_draw() { // a small star of the game's own light over what a tap would hit
    const Thing *m = find(marked);
    if (!m || !m->shown || shine < .02f) return;
    static float x, y;
    static u32 last;
    if (last != marked) x = m->x, y = m->y, last = marked;
    float k = 1 - expf(-step_seconds * 26);
    x += (m->x - x) * k, y += (m->y - y) * k;
    extern const Picture &our_picture(const char *);
    float t = now_ns() % 100000000000 / 1e9f, s = 15 + 1.6f * sinf(t * 4);
    ui_picture(our_picture("mark.png"), x - s, y - s, 2 * s, 2 * s, 0xffffff00 | (u32)(shine * 235));
}
void aim_report() { // for tests
    logf_("aim: %d answer in this level, %d from here; marked %s, held %s, up %d\n", (int)answers.size(), (int)things.size(), name_of(marked).c_str(), name_of(held).c_str(), aiming());
    for (const Thing &t : things) logf_("  %s spell %d at %.0f %.0f %.0f, %.0f away, %.0f degrees off, on the picture %.0f %.0f\n", name_of(t.who).c_str(), M8(var(t.who, "eVulnerableToSpell")), t.at[0], t.at[1], t.at[2], t.far, t.off, t.shown ? t.x : -1, t.shown ? t.y : -1);
}
void aim_all() {
    keep_living(answers);
    for (u32 a : answers) logf_("answers: %s spell %d open %d at %.0f %.0f %.0f\n", name_of(a).c_str(), M8(var(a, "eVulnerableToSpell")), now_open(a), F32(var(a, "Location")), F32(var(a, "Location") + 4), F32(var(a, "Location") + 8));
}
void init_aim() {
    if constexpr (HP == 2) hook("UpdateCursor", "SpellCursor", [](Call &k) { // its line of sight goes through the target
        u32 ahead = var(obj(player(), "Cam"), "vForward");
        float to[3], was[3], l = 0;
        if (!ours() || !aiming() || !aim_line(to)) return k.go();
        for (int i = 0; i < 3; i++) was[i] = F32(ahead + 4 * i), to[i] -= F32(var(obj(player(), "Cam"), "Location") + 4 * i), l += to[i] * to[i];
        l = SDL_max(1.f, sqrtf(l));
        for (int i = 0; i < 3; i++) F32(ahead + 4 * i) = to[i] / l;
        k.go();
        for (int i = 0; i < 3; i++) F32(ahead + 4 * i) = was[i];
    });
}
