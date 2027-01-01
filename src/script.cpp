#include "script.h"
#include "native.h"
#include <unordered_map>
#include <map>
#include <algorithm>

enum { O_Name = 0x20, O_Class = 0x24, F_Super = 0x28, F_Next = 0x2c, S_Children = 0x38, S_Size = 0x3c, P_Offset = 0x48, P_Mask = 0x5c };
static std::string entry(u32 e) { return e ? utf8(e + 0xc) : "None"; }
std::string name_of(u32 o) { return o ? entry(M32(o + O_Name)) : "-"; }
std::string name_at(u32 address) { return address ? entry(M32(address)) : "None"; }
u32 class_of(u32 o) { return M32(o + O_Class); }
bool is_a(u32 o, const char *cls) {
    for (u32 c = o ? class_of(o) : 0; c; c = M32(c + F_Super))
        if (!strcasecmp(name_of(c).c_str(), cls)) return true;
    return false;
}
static u32 find_field(u32 cls, const char *name) {
    struct Key {
        u32 c;
        std::string n;
        bool operator<(const Key &o) const { return c != o.c ? c < o.c : n < o.n; }
    };
    static Cache<std::map<Key, u32>> known;
    auto [i, fresh] = known.now().try_emplace({cls, name}, 0);
    if (fresh)
        for (u32 s = cls; s && !i->second; s = M32(s + F_Super))
            for (u32 f = M32(s + S_Children); f; f = M32(f + F_Next))
                if (!strcasecmp(name_of(f).c_str(), name)) {
                    i->second = f;
                    break;
                }
    return i->second;
}
u32 var(u32 o, const char *name, u32 *mask) {
    u32 p = o ? find_field(class_of(o), name) : 0;
    if (!p) return 0;
    if (mask) *mask = M32(p + P_Mask);
    return o + M32(p + P_Offset);
}
u32 part(u32 o, const char *record, const char *member) {
    u32 p = o ? find_field(class_of(o), record) : 0, m = p ? find_field(M32(p + P_Mask) /* here: which structure */, member) : 0;
    return m ? o + M32(p + P_Offset) + M32(m + P_Offset) : 0;
}
u32 state_of(u32 o) {
    u32 frame = o ? M32(o + 0xc) : 0, node = frame ? M32(frame + 0x1c) : 0;
    return node ? M32(node + O_Name) : 0;
}
void each_actor(const std::function<void(u32)> &f) {
    static u32 at; // where a level keeps its list: its first actor is the LevelInfo
    u32 level = obj(player(), "XLevel"), info = obj(player(), "Level");
    if (!level) return;
    for (u32 o = 0x28; !at && o < 0x60; o += 4)
        if (u32 d = M32(level + o); d > 0x10000 && d < 0xf0000000 && M32(d) == info) at = o;
    if (!at) return;
    for (u32 i = 0, n = M32(level + at + 4); i < n; i++)
        if (u32 a = M32(M32(level + at) + 4 * i)) f(a);
}
void keep_living(std::vector<u32> &v) {
    std::vector<u32> alive;
    std::sort(v.begin(), v.end());
    each_actor([&](u32 a) { if (std::binary_search(v.begin(), v.end(), a)) alive.push_back(a); });
    v.swap(alive);
}
bool flag(u32 o, const char *name) {
    u32 m = 0, a = var(o, name, &m);
    return a && M32(a) & m;
}
void set_flag(u32 o, const char *name, bool on) {
    u32 m = 0, a = var(o, name, &m);
    if (a) M32(a) = on ? M32(a) | m : M32(a) & ~m;
}
std::string text(u32 o, const char *name) {
    u32 a = var(o, name);
    return a && M32(a + 4) ? utf8(M32(a)) : "";
}
static u32 core(const char *n) { return export_addr("Core", n); }
void each_object(const std::function<void(u32)> &f) {
    static u32 all = core("?GObjObjects@UObject@@0V?$TArray@PAVUObject@@@@A");
    for (u32 i = 0; i < M32(all + 4); i++)
        if (u32 o = M32(M32(all) + 4 * i)) f(o);
}
u32 find_object(const char *cls, const char *name) {
    u32 r = 0;
    each_object([&](u32 o) {
        if (!r && !strcasecmp(name_of(o).c_str(), name) && is_a(o, cls)) r = o;
    });
    return r;
}
u32 load_object(const char *cls, const char *name) {
    static u32 load = core("?StaticLoadObject@UObject@@SAPAV1@PAVUClass@@PAV1@PBG2KPAVUPackageMap@@@Z"), root = core("?AddToRoot@UObject@@QAEXXZ");
    static std::map<std::string, u32> known;
    auto [i, fresh] = known.try_emplace(std::string(cls) + " " + name);
    if (!fresh) return i->second;
    u32 n = gwide(name);
    i->second = guest_call(load, {find_object("Class", cls), 0, n, 0, 2 /* silently */, 0});
    gfree(n);
    if (i->second) guest_call(root, {}, i->second); // or it is thrown away with the level
    return i->second;
}
bool name_lives(u32 address) {
    static u32 all = core("?Names@FName@@0V?$TArray@PAUFNameEntry@@@@A");
    u32 e = address ? M32(address) : 0;
    return !e || (M32(e) < M32(all + 4) && M32(M32(all) + 4 * M32(e)) == e);
}
u32 fname(const char *n) {
    static Cache<std::map<std::string, u32>> made;
    auto [i, fresh] = made.now().try_emplace(n, 0);
    if (fresh) {
        static u32 at = gmalloc(8);
        u32 w = gwide(n);
        guest_call(core("??0FName@@QAE@PBGW4EFindName@@@Z"), {w, 1}, at);
        gfree(w);
        i->second = M32(at);
    }
    return i->second;
}
u32 run(u32 o, const char *function, std::initializer_list<Value> args) {
    static u32 find = core("?FindFunction@UObject@@QAEPAVUFunction@@VFName@@H@Z"), process = core("?ProcessEvent@UObject@@UAEXPAVUFunction@@PAX1@Z");
    u32 f = o ? guest_call(find, {fname(function), 0}, o) : 0;
    if (!f) return logf_("no script function %s in %s\n", function, name_of(o).c_str()), 0;
    u32 room = gmalloc(M32(f + S_Size) + 64), back = 0;
    std::vector<u32> strings;
    for (u32 p = M32(f + S_Children); p; p = M32(p + F_Next)) {
        std::string n = name_of(p);
        if (n == "ReturnValue") back = M32(p + P_Offset) + 1;
        for (const Value &a : args)
            if (!strcasecmp(n.c_str(), a.name)) {
                if (a.s) put_string(room + M32(p + P_Offset), a.s), strings.push_back(room + M32(p + P_Offset));
                else M32(room + M32(p + P_Offset)) = a.v;
            }
    }
    guest_call(process, {f, room, 0}, o);
    u32 r = back ? M32(room + back - 1) : 0;
    for (u32 s : strings) gfree(M32(s));
    gfree(room);
    return r;
}

// Functions of the engine's own read what they are asked from a script: this is one, just long enough.
static void native(u32 o, const char *exec, std::initializer_list<u8> code, void *result = nullptr, u32 size = 0) {
    static u32 frame = gmalloc(64), at = gmalloc(64), to = gmalloc(64);
    memset(&M8(frame), 0, 64), memset(&M8(to), 0, 64);
    std::copy(code.begin(), code.end(), &M8(at));
    M32(frame + 8) = o, M32(frame + 0xc) = at;
    guest_call(export_addr("Engine", exec), {frame, to}, o);
    if (result) memcpy(result, &M8(to), size);
}
void world_box(u32 o, float *box) { native(o, "?execGetWorldCollisionBox@AActor@@QAEXAAUFFrame@@QAX@Z", {0x27 /* true */, 0x16 /* that is all */}, box, 24); }
void loop_anim(u32 o, const char *move) {
    u32 n = fname(move);
    native(o, "?execLoopAnim@AActor@@QAEXAAUFFrame@@QAX@Z", {0x21 /* a name */, (u8)n, (u8)(n >> 8), (u8)(n >> 16), (u8)(n >> 24), 0xb, 0xb, 0xb, 0xb, 0xb /* the rest as usual */, 0x16});
}

// --- hooks ---
int sweeps;
void sweep(Ctx *c) { // the first is between the empty level every start begins with and the one behind the start menu: there is nothing to throw away yet
    if (!sweeps++) return void(c->r[ESP] += 4);
    extern bool sweeping; // quick.cpp
    sweeping = true;
    sweep_game(c);
    sweeping = false;
}
struct Hook {
    std::string cls;
    void (*around)(Call &);
};
static std::unordered_map<std::string, std::vector<Hook>> &hooks() {
    static std::unordered_map<std::string, std::vector<Hook>> h;
    return h;
}
void hook(const char *function, const char *cls, void (*around)(Call &)) { hooks()[function].push_back({cls, around}); }
void Call::go() { script_call_game(c); }
void script_call(Ctx *c) {
    static bool show = getenv("COS_CALLS");
    static int depth;
    static Cache<std::unordered_map<u32, std::vector<Hook> *>> known; // by function, so that nearly all calls cost one look
    u32 self = c->r[ECX], fn = M32(c->r[ESP] + 12);
    if (show) logf_("%*s%s.%s\n", depth, "", name_of(self).c_str(), name_of(fn).c_str());
    auto [i, fresh] = known.now().try_emplace(fn, nullptr);
    if (fresh)
        if (auto h = hooks().find(name_of(fn)); h != hooks().end()) i->second = &h->second;
    depth++;
    void (*around)(Call &) = nullptr;
    if (i->second)
        for (Hook &h : *i->second)
            if (is_a(self, h.cls.c_str())) around = h.around;
    if (around) {
        Call k = {c, self, fn, M32(c->r[ESP] + 8)};
        around(k);
    } else
        script_call_game(c);
    depth--;
}
u32 player() { return obj(viewport, "Actor"); }
u32 console() { return obj(viewport, "Console"); }
u32 book() { return obj(console(), "menuBook"); }
