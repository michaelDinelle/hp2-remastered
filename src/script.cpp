#include "script.h"
#include "native.h"
#include <unordered_map>
#include <map>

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
    static std::map<Key, u32> known;
    auto [i, fresh] = known.try_emplace({cls, name}, 0);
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
u32 fname(const char *n) {
    static std::map<std::string, u32> made;
    auto [i, fresh] = made.try_emplace(n, 0);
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

// --- hooks ---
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
    static std::unordered_map<u32, std::vector<Hook> *> known; // by function, so that nearly all calls cost one look
    u32 self = c->r[ECX], fn = M32(c->r[ESP] + 12);
    if (show) logf_("%*s%s.%s\n", depth, "", name_of(self).c_str(), name_of(fn).c_str());
    auto [i, fresh] = known.try_emplace(fn, nullptr);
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
