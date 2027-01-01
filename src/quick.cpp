// Parts of the engine that do the same as before, but quicker.
#include "rt.h"
#include "native.h"
#include <algorithm>
#include <unordered_map>
#include <vector>

// The engine sorts what it has just loaded by its file, and there by its place. It does so again after every object it reads, for thousands of them,
// and looked both up at every comparison, through four pointers each.
struct Loaded {
    u32 object, file;
    s32 place;
};
static Loaded about(u32 o) {
    u32 file = M32(o + 0x10);
    return {o, file, file ? (s32)M32(M32(file + 0x84) + 36 * M32(o + 0x14) + 0x18) : 0};
}
REPLACE_C(sort_loaded, (u32 first, s32 count) {
    if (count < 2) return;
    Loaded now = about(M32(M32(sort_loaded_at + 0x26))); // what the engine is reading: what comes after it goes first
    std::vector<Loaded> v;
    v.reserve(count);
    bool clear = true; // is there one right order only?
    for (s32 i = 0; i < count; i++) {
        v.push_back(about(M32(first + 4 * i)));
        if (v[i].file == now.file && v[i].place == now.place) clear = false;
    }
    auto compare = [&](const Loaded &a, const Loaded &b) -> s32 {
        if (a.file != b.file) return a.file == now.file ? -1 : b.file == now.file ? 1 : a.file > b.file ? 1 : -1;
        if (a.file == now.file && a.place > now.place && b.place < now.place) return -1;
        if (a.file == now.file && a.place < now.place && b.place > now.place) return 1;
        return a.place - b.place;
    };
    auto done = [&] {
        for (s32 i = 0; i < count; i++) M32(first + 4 * i) = v[i].object;
    };
    std::vector<s32> runs{0}; // nearly always they are in order already, or in a few pieces that are
    for (s32 i = 1; clear && i < count && runs.size() < 8; i++) {
        s32 c = compare(v[i - 1], v[i]);
        if (!c) clear = false;
        if (c > 0) runs.push_back(i);
    }
    if (clear && runs.size() < 8) {
        auto before = [&](const Loaded &a, const Loaded &b) { return compare(a, b) < 0; };
        for (size_t i = 1; i < runs.size(); i++) std::inplace_merge(v.begin(), v.begin() + runs[i], i + 1 < runs.size() ? v.begin() + runs[i + 1] : v.end(), before);
        bool strictly = true;
        for (s32 i = 1; i < count && runs.size() > 1; i++) strictly &= before(v[i - 1], v[i]);
        if (strictly) return done();
    }
    struct Part { // otherwise the engine's own steps, so that the outcome is its own, too, wherever two are equal
        Loaded *min, *max;
    } stack[32] = {{&v[0], &v[count - 1]}}, *top = stack;
    for (; top >= stack; top--) {
        auto [min, max] = *top;
        for (;;) {
            s64 n = max - min + 1;
            if (n <= 8) {
                for (; max > min; max--) {
                    Loaded *most = min;
                    for (Loaded *i = min + 1; i <= max; i++)
                        if (compare(*i, *most) > 0) most = i;
                    std::swap(*most, *max);
                }
                break;
            }
            std::swap(min[n / 2], min[0]);
            Loaded *a = min, *b = max + 1;
            for (;;) {
                while (++a <= max && compare(*a, *min) <= 0) {}
                while (--b > min && compare(*b, *min) >= 0) {}
                if (a > b) break;
                std::swap(*a, *b);
            }
            std::swap(*min, *b);
            bool left = min + 1 < b, right = max > a; // the larger part waits
            if (b - 1 - min >= max - a) {
                if (left) *top++ = {min, b - 1};
                if (!right) break;
                min = a;
            } else {
                if (right) *top++ = {a, max};
                if (!left) break;
                max = b - 1;
            }
        }
    }
    done();
})

// At every level change the engine marks whatever can still be reached from the level, and throws away the rest. For that it looked at every variable
// of every object, those it inherits, too. But a number, a text or a yes refers to nothing, and what is marked need not be visited again.
bool sweeping; // script.cpp
struct Variable {
    u32 property, read, offset, each, count; // read: the property's own function for one of them
    bool object;                             // it refers to one, and does nothing else
};
static std::unordered_map<u32, std::vector<Variable>> variables; // by class or structure, for one sweep
static u32 marker;                                               // the sweep's archive, by its table of functions
static u32 landing(u32 f) { return M8(f) == 0xe9 ? f + 5 + M32(f + 1) : f; } // where a jump leads
static const std::vector<Variable> &variables_of(u32 type, u32 archive) {
    auto [i, fresh] = variables.try_emplace(type);
    if (!fresh) return i->second;
    static const u32 base = export_addr("Core", "?PrivateStaticClass@UProperty@@0VUClass@@A"), object = landing(export_addr("Core", "?SerializeItem@UObjectProperty@@UBEXAAVFArchive@@PAX@Z"));
    static const std::vector<u32> plain = [] {
        std::vector<u32> v;
        for (const char *kind : {"Bool", "Byte", "Float", "Int", "Str"}) v.push_back(landing(export_addr("Core", ("?SerializeItem@U" + std::string(kind) + "Property@@UBEXAAVFArchive@@PAX@Z").c_str())));
        return v;
    }();
    std::vector<Variable> all;
    for (u32 f = M32(type + 0x38); f; f = M32(f + 0x2c)) {
        u32 cls = M32(f + 0x24), flags = M32(f + 0x3c);
        while (cls && cls != base) cls = M32(cls + 0x28);
        if (!cls || flags & 0x1000 || (flags & 0x2000 && M32(archive + 0x1c))) continue; // as the engine does
        u32 read = M32(M32(f) + 0x7c), to = landing(read);
        if (std::find(plain.begin(), plain.end(), to) == plain.end()) all.push_back({f, read, M32(f + 0x48), M32(f + 0x38), M32(f + 0x34), to == object});
    }
    if (u32 above = guest_call(M32(M32(type) + 0x6c), {}, type)) {
        auto &inherited = variables_of(above, archive);
        all.insert(all.end(), inherited.begin(), inherited.end());
    }
    return variables[type] = std::move(all);
}
void read_variables(Ctx *c) {
    u32 sp = c->r[ESP], archive = M32(sp + 4), at = M32(sp + 8);
    static int sweep;
    if (extern int sweeps; sweeping && sweep != sweeps) sweep = sweeps, marker = M32(archive), variables.clear(); // it begins with the marking
    if (!sweeping || M32(archive) != marker || (s32)M32(archive + 4) < 0x4c) return read_variables_game(c);
    for (const Variable &v : variables_of(c->r[ECX], archive))
        for (u32 k = 0; k < v.count; k++) {
            u32 place = at + v.offset + k * v.each;
            if (u32 o = v.object ? M32(place) : 0; v.object && (!o || !(M32(o + 0x1c) & 0x402))) continue; // none, or marked and to be kept
            guest_call(v.read, {archive, place}, v.property);
        }
    c->r[ESP] = sp + 12;
}
