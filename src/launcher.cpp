// Our own launcher. The game's was the only part behind copy protection, and is neither used nor needed: it gave the
// engine memory, a log, files and settings, created it, and called it for every picture. The interfaces are Unreal's.
#include "script.h"
#include "pack.h"
#include "video.h"
#include "menu.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <dirent.h>
#include <fnmatch.h>
#include <map>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

void init_wide();
void init_malfoid();
bool asleep();                // user.cpp
void sound_pause(bool pause); // sound.cpp
#define TITLE START_LEVEL "?title"
bool pump_messages(); // user.cpp: false when the player wants to leave

static u32 core(const char *n) {
    u32 a = export_addr("Core", n);
    if (!a) fatal("Core has no %s", n);
    return a;
}
static u32 object(std::initializer_list<u32> functions, u32 size = 64) { // one with a table of virtual functions
    u32 o = gmalloc(size), t = gmalloc(4 * (u32)functions.size()), i = 0;
    for (u32 f : functions) M32(t + 4 * i++) = f;
    M32(o) = t;
    return o;
}

// --- memory ---
static u32 make_malloc() {
    u32 none = METHOD((u32) {});
    return object({METHOD((u32, u32 n, u32) { return gmalloc(n); }), METHOD((u32, u32 p, u32 n, u32) { return grealloc(p, n); }),
                   METHOD((u32, u32 p) { gfree(p); }), METHOD((u32, u32 p) { return p ? gsize(p) : 0; }), METHOD((u32, u32) {}),
                   METHOD((u32) -> u32 {
                       static u32 empty = gmalloc(4);
                       return empty;
                   }),
                   none, none, none, none});
}

// --- what it reports ---
extern std::string bound_for, loaded_place; // menu.cpp
std::string art_dir();
int levels;
static void report(const std::string &s) {
    if (HP == 1 && s.compare(0, 10, "NextURL = ") == 0) bound_for = s.substr(10); // its loading screen has just been shown
    if (s.compare(0, 9, "LoadMap: ") == 0) {
        std::string level = s.substr(9, s.find_first_of(".?", 9) - 9);
        if (!strncasecmp(level.c_str(), "save", 4)) level = loaded_place.substr(0, loaded_place.find('.')); // a level out of a saved game
        level_begins(level, game_dir, art_dir() + "ahead.txt");
        if (u32 c = console(), a = c ? var(c, "FadeoutTime") : 0; a) F32(a) = .2f; // the picture goes dark before anything is loaded. It was half a second, with every door
    }
    if (s.compare(0, 10, "Load time ") == 0 && (HP == 2 || s.compare(10, 6, "Entry:"))) level_there(); // what was fetched during the empty one is for the next
    levels += s.compare(0, 10, "Load time ") == 0; // it is there. At "LoadMap: " a last picture of the old one is still to come
    static bool show = getenv("COS_LOG");
    static std::set<std::string> said; // some scripts complain at every picture: once is enough
    if (s.find("Accessed None") != std::string::npos && (said.size() > 500 || !said.insert(s).second)) return;
    if (show) logf_("| %s\n", s.c_str());
}
static u32 make_log() {
    return object({METHOD((u32, u32 text, u32) { report(utf8(text)); })});
}
static u32 make_error() {
    return object({METHOD((u32, u32 text, u32) {
                       report("Critical: " + utf8(text));
                       fatal("the engine stopped: %s", utf8(text).c_str());
                   }),
                   METHOD((u32) {})});
}
static u32 make_warn() {
    u32 yes = thunk_addr(&native<+[](u32, u32) -> u32 { return 1; }, CDECL_>);
    return object({METHOD((u32, u32 text, u32) { report(utf8(text)); }), yes, METHOD((u32, u32, u32, u32) {}), METHOD((u32) {}),
                   yes, METHOD((u32, u32) {})});
}

// --- files ---
struct Archive { // our part of one, by the address of its object
    std::string path;
    std::vector<u8> data;
    Packed_ small; // instead of data, if the file is packed: only what is wanted is unpacked
    size_t at = 0;
    size_t size() const { return small ? packed_size(*small) : data.size(); }
    bool write = false, bad = false;
};
static std::map<u32, Archive> archives;
static u32 archive_table;
// What a level remembers, NAME_pa.usa. Those of our first versions lack the names and garble the level: only marked ones count.
static const char MARK[] = "with names";
static bool memory(const std::string &p) { return p.size() > 7 && !strcasecmp(p.c_str() + p.size() - 7, "_pa.usa"); }
static void close_archive(u32 o) {
    auto i = archives.find(o);
    if (i == archives.end()) return;
    Archive &a = i->second;
    if (a.write) {
        FILE *f = fopen(a.path.c_str(), "wb");
        if (f) fwrite(a.data.data(), 1, a.data.size(), f), fwrite(MARK, 1, memory(a.path) ? sizeof MARK : 0, f), fclose(f);
        a.write = false;
    }
}
static u32 make_archive(Archive &&a) {
    if (!archive_table) {
        archive_table = gmalloc(21 * 4);
        memcpy(&M8(archive_table), &M8(core("??_7FArchive@@6B@")), 21 * 4);
        auto put = [](int i, u32 f) { M32(archive_table + 4 * i) = f; };
        put(0, METHOD((u32 o, u32 also_free) {
                close_archive(o);
                archives.erase(o);
                if (also_free & 1) gfree(o);
                return o;
            }));
        put(1, METHOD((u32 o, u32 p, s32 n) {
                Archive &a = *(Archive *)M64(o + 0x30);
                if (n <= 0) return;
                if (a.write) {
                    if (a.at + n > a.data.size()) a.data.resize(a.at + n);
                    memcpy(&a.data[a.at], &M8(p), n);
                } else {
                    size_t k = a.at < a.size() ? std::min<size_t>(n, a.size() - a.at) : 0;
                    if (!a.small) memcpy(&M8(p), a.data.data() + a.at, k);
                    else if (!read_packed(*a.small, a.at, &M8(p), k)) k = 0;
                    if (k < (size_t)n) memset(&M8(p + (u32)k), 0, n - k), M32(o + 0x2c) = 1;
                }
                a.at += n;
            }));
        put(7, METHOD((u32 o, u32 name) { // names, as text. The engine leaves them out: it relied on the original launcher, and a level one came back to had forgotten all
                std::string n = M32(o + 0x14) ? name_at(name) : "";
                u8 length = (u8)SDL_min(n.size(), 255ul), is = 0;
                static u32 room = gmalloc(256);
                M8(room) = length, guest_call(M32(archive_table + 4), {room, 1}, o), is = M8(room);
                if (M32(o + 0x14)) memcpy(&M8(room), n.data(), is);
                guest_call(M32(archive_table + 4), {room, is}, o);
                if (M32(o + 0x10)) M32(name) = fname(std::string((const char *)&M8(room), is).c_str());
                return o;
            }));
        put(10, METHOD((u32 o) { return (u32)((Archive *)M64(o + 0x30))->at; }));
        put(11, METHOD((u32 o) { return (u32)((Archive *)M64(o + 0x30))->size(); }));
        put(12, METHOD((u32 o) -> u32 {
                Archive &a = *(Archive *)M64(o + 0x30);
                return a.at >= a.size();
            }));
        put(13, METHOD((u32 o, u32 at) { ((Archive *)M64(o + 0x30))->at = at; }));
        put(19, METHOD((u32 o) -> u32 { return close_archive(o), !M32(o + 0x2c); }));
        put(20, METHOD((u32 o) { return M32(o + 0x2c); }));
    }
    u32 o = gmalloc(0x40);
    guest_call(core("??0FArchive@@QAE@XZ"), {}, o);
    M32(o) = archive_table;
    M32(o + (a.write ? 0x14 : 0x10)) = 1; // loading or saving
    M32(o + 0x1c) = 1;                    // persistent
    Archive &kept = archives[o] = std::move(a);
    M64(o + 0x30) = (u64)&kept;
    return o;
}
static bool read_file(const std::string &p, std::vector<u8> &d) {
    struct stat s;
    if (stat(p.c_str(), &s) || S_ISDIR(s.st_mode)) return false;
    return read_whole(p.c_str(), d);
}
static bool make_folder(std::string p, bool tree) {
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    if (tree)
        for (size_t i = game_dir.size() + 1; (i = p.find('/', i)) != p.npos; i++) mkdir(p.substr(0, i).c_str(), 0755);
    return !mkdir(p.c_str(), 0755) || errno == EEXIST;
}
void put_string(u32 to, const std::string &s) { // into an FString
    u32 n = s.empty() ? 0 : (u32)utf16(s).size() + 1;
    M32(to) = grealloc(M32(to), 2 * n);
    M32(to + 4) = M32(to + 8) = n;
    put_wide(M32(to), n, s);
}
static u32 find_files(u32 to, const std::string &pattern, bool files, bool folders) {
    std::string p = host_path(pattern);
    size_t cut = p.rfind('/');
    std::string dir = p.substr(0, cut), mask = p.substr(cut + 1);
    if (mask == "*.*") mask = "*";
    std::vector<std::string> found;
    if (DIR *d = opendir(dir.c_str())) {
        while (dirent *e = readdir(d)) {
            struct stat s;
            if (*e->d_name == '.' || fnmatch(mask.c_str(), e->d_name, FNM_CASEFOLD) || stat((dir + "/" + e->d_name).c_str(), &s))
                continue;
            if (S_ISDIR(s.st_mode) ? folders : files) found.push_back(e->d_name);
        }
        closedir(d);
    }
    std::sort(found.begin(), found.end());
    u32 n = (u32)found.size(), a = n ? gmalloc(12 * n) : 0;
    for (u32 i = 0; i < n; i++) put_string(a + 12 * i, found[i]);
    M32(to) = a, M32(to + 4) = M32(to + 8) = n;
    return to;
}
static std::string path(u32 p) {
    static bool show = getenv("COS_FILES");
    if (show) logf_("file %s\n", utf8(p).c_str());
    return host_path(utf8(p));
}
static u32 make_files() {
    return object({
        METHOD((u32, u32 p, u32 flags, u32) -> u32 {
            Archive a;
            a.path = path(p);
            if (!(a.small = look_packed(a.path.c_str())) && !read_file(a.path, a.data)) {
                if (flags & 1) fatal("cannot read %s", a.path.c_str());
                return 0;
            }
            if (memory(a.path)) {
                if (at_start()) return 0; // what is seen behind the start menu belongs to no game
                size_t n = a.data.size();
                if (n < sizeof MARK || memcmp(&a.data[n - sizeof MARK], MARK, sizeof MARK)) return logf_("%s is of an older version: the level begins anew\n", a.path.c_str()), 0;
                a.data.resize(n - sizeof MARK);
            }
            return make_archive(std::move(a));
        }),
        METHOD((u32, u32 p, u32 flags, u32) -> u32 {
            Archive a;
            a.path = path(p), a.write = true;
            if (flags & 8 && read_file(a.path, a.data)) a.at = a.data.size(); // append
            FILE *f = fopen(a.path.c_str(), "ab");
            if (!f) return 0;
            fclose(f);
            return make_archive(std::move(a));
        }),
        METHOD((u32, u32 p) -> u32 {
            struct stat s;
            return stat(path(p).c_str(), &s) || S_ISDIR(s.st_mode) ? -1 : (u32)size_packed(path(p).c_str(), s.st_size);
        }),
        METHOD((u32, u32 p, u32 must, u32) -> u32 { return !unlink(path(p).c_str()) || !must; }),
        METHOD((u32, u32 to, u32 from, u32 replace, u32, u32, u32) -> u32 {
            std::vector<u8> d;
            if (!read_file(path(from), d)) return 0;
            FILE *f = fopen(path(to).c_str(), "wb");
            if (!f) return 0;
            fwrite(d.data(), 1, d.size(), f);
            return !fclose(f);
        }),
        METHOD((u32, u32 to, u32 from, u32, u32, u32) -> u32 {
            std::string t = path(to);
            if (rename(path(from).c_str(), t.c_str())) return 0;
            if (t.size() > 9 && t.substr(t.size() - 9) == "Save0.usa") saved(t);
            return 1;
        }),
        METHOD((u32, u32 p) -> u64 {
            struct stat s;
            return stat(path(p).c_str(), &s) ? 0 : (u64)s.st_mtime;
        }),
        METHOD((u32, u32 p) -> u32 { return 1; }),
        METHOD((u32, u32 p, u32 tree) -> u32 { return make_folder(path(p), tree); }),
        METHOD((u32, u32 p, u32 must, u32 tree) -> u32 { return !rmdir(path(p).c_str()) || !must; }),
        METHOD((u32, u32 to, u32 p, u32 files, u32 folders) { return find_files(to, utf8(p), files, folders); }),
        METHOD((u32, u32) -> u32 { return 1; }),
        METHOD((u32, u32 to) {
            M32(to) = M32(to + 4) = M32(to + 8) = 0;
            put_string(to, "C:\\cos\\System");
            return to;
        }),
        METHOD((u32, u32) {}),
    });
}

// --- settings ---
typedef std::vector<std::pair<std::string, std::string>> Section;
struct Ini {
    std::string path;
    std::vector<std::pair<std::string, Section>> sections;
    bool changed = false;
};
struct Config {
    std::string system, user;
    std::map<std::string, Ini> files; // by lower-case path
};
static std::map<u32, Config> configs;
static bool same(const std::string &a, const std::string &b) { return !strcasecmp(a.c_str(), b.c_str()); }
static void parse(Ini &ini, const std::vector<u8> &d) {
    std::string t;
    if (d.size() > 1 && d[0] == 0xff && d[1] == 0xfe) {
        u32 p = gmalloc((u32)d.size() + 2);
        memcpy(&M8(p), &d[2], d.size() - 2);
        t = utf8(p);
        gfree(p);
    } else
        for (u8 c : d) { // Windows' western letters
            if (c < 0x80) t += (char)c;
            else t += (char)(0xc0 | c >> 6), t += (char)(0x80 | (c & 63));
        }
    for (size_t i = 0; i < t.size();) {
        size_t e = t.find_first_of("\r\n", i);
        if (e == t.npos) e = t.size();
        std::string l = t.substr(i, e - i);
        i = e + 1;
        if (l.size() > 1 && l[0] == '[' && l.back() == ']')
            ini.sections.push_back({l.substr(1, l.size() - 2), {}});
        else if (size_t eq = l.find('='); eq != l.npos && !ini.sections.empty()) {
            std::string k = l.substr(0, eq), v = l.substr(eq + 1);
            while (!k.empty() && k.back() == ' ') k.pop_back();
            while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
            if (v.size() > 1 && v[0] == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            ini.sections.back().second.push_back({k, v});
        }
    }
}
static void modern_keys(Ini &f) { // once: today's hands are on W A S D, and Space jumps. Afterwards they are the player's own
    static const Section first = {{"W", "MoveForward | Button bBroomPitchUp"}, {"S", "MoveBackward | Button bBroomPitchDown"},
                                 {"A", "RotLeft | StrafeLeft | Button bBroomYawLeft"}, {"D", "RotRight | StrafeRight | Button bBroomYawRight"},
                                 {"Space", "Jump | Button bBroomBoost"}, {"Shift", "Button bBroomBrake"}, {"Enter", ""}, {"Z", ""}},
                         second = {{"Space", "Jump | Button bBroomAction | Button bDuelCycleSpell"}}; // as the right mouse button. It drank potions, as Q does
    for (auto &[name, s] : f.sections)
        if (same(name, "Remaster")) return;
    for (auto &[name, s] : f.sections) {
        if (!same(name, "Engine.Input")) continue;
        for (auto &k : HP == 1 ? first : second) {
            auto i = std::find_if(s.begin(), s.end(), [&](auto &x) { return same(x.first, k.first); });
            if (i == s.end()) s.push_back(k);
            else if (HP == 1 || same(i->second, "Button bDrinkWiggenwell | button bDuelCycleSpell")) i->second = k.second;
        }
        f.sections.push_back({"Remaster", {{"Keys", "1"}}}), f.changed = true;
        return;
    }
}
static Ini *ini(u32 o, u32 name, bool make = false) {
    Config &c = configs[o];
    std::string n = name ? utf8(name) : c.system;
    if (same(n, "User")) n = c.user;
    if (same(n, "System")) n = c.system;
    if (n.find('.', n.find_last_of("\\/") == n.npos ? 0 : n.find_last_of("\\/")) == n.npos) n += ".ini";
    std::string key = host_path(n);
    for (char &k : key) k = (char)tolower(k);
    auto i = c.files.find(key);
    if (i == c.files.end()) {
        Ini f;
        f.path = host_path(n);
        std::vector<u8> d;
        bool there = read_file(f.path, d);
        if (there) parse(f, d);
        else if (!make) return nullptr;
        if (key.size() > 9 && !key.compare(key.size() - 9, 9, "/user.ini")) modern_keys(f);
        i = c.files.emplace(key, f).first;
    }
    return &i->second;
}
std::string game_text(const char *file, const std::string &key) { // what the game says in its own language: HPMenu.int, [text]
    static std::map<std::string, Ini> known;
    auto [i, fresh] = known.try_emplace(file);
    if (std::vector<u8> d; fresh && read_file(host_path(std::string("C:\\cos\\System\\") + file + ".int"), d)) parse(i->second, d);
    for (auto &[name, s] : i->second.sections)
        for (auto &[k, v] : s)
            if (same(k, key)) return v;
    return "";
}
static Section *section(Ini *f, const std::string &name, bool make = false) {
    if (!f) return nullptr;
    for (auto &s : f->sections)
        if (same(s.first, name)) return &s.second;
    if (!make) return nullptr;
    f->sections.push_back({name, {}});
    return &f->sections.back().second;
}
static const std::string *ours(const std::string &section, const std::string &key) { // what we know better than the file
    static const std::map<std::string, std::string> all = {
        {"engine.engine/gamerenderdevice", "D3DDrv.D3DRenderDevice"},
        {"engine.engine/windowedrenderdevice", "D3DDrv.D3DRenderDevice"},
        {"engine.engine/renderdevice", "D3DDrv.D3DRenderDevice"},
        {"galaxy.galaxyaudiosubsystem/usedirectsound", "False"}, // its other way out, sound.cpp
        {"galaxy.galaxyaudiosubsystem/outputrate", "44100Hz"},
        {"firstrun/firstrun", "433"},
    };
    std::string n = section + "/" + key;
    for (char &c : n) c = (char)tolower(c);
    auto i = all.find(n);
    return i == all.end() ? nullptr : &i->second;
}
static const std::string *value(u32 o, u32 s, u32 k, u32 file) {
    if (const std::string *v = HP == 1 ? ours(utf8(s), utf8(k)) : nullptr) return v;
    if (Section *x = section(ini(o, file), utf8(s))) {
        std::string key = utf8(k);
        for (size_t i = x->size(); i-- > 0;) // of several with one name the engine means the last
            if (same((*x)[i].first, key)) return &(*x)[i].second;
    }
    return nullptr;
}
static void set_value(u32 o, u32 s, u32 k, const std::string &v, u32 file) {
    Ini *f = ini(o, file, true);
    Section *x = section(f, utf8(s), true);
    std::string key = utf8(k);
    for (size_t i = x->size(); i-- > 0;)
        if (same((*x)[i].first, key)) {
            if ((*x)[i].second != v) (*x)[i].second = v, f->changed = true;
            return;
        }
    x->push_back({key, v});
    f->changed = true;
}
static void save_inis(Config &c) {
    for (auto &[key, f] : c.files) {
        if (!f.changed) continue;
        std::u16string t = u"\xfeff";
        for (auto &[name, s] : f.sections) {
            t += utf16("[" + name + "]\r\n");
            for (auto &[k, v] : s) t += utf16(k + "=" + v + "\r\n");
            t += u"\r\n";
        }
        if (FILE *o = fopen(f.path.c_str(), "wb")) fwrite(t.data(), 2, t.size(), o), fclose(o);
        f.changed = false;
    }
}
// A whole section as the engine's own TMultiMap<FString, FString>: pairs {next with this hash, key, value} and a table.
static u32 section_map(Section *x) {
    if (!x) return 0;
    static std::map<Section *, std::pair<Section, u32>> made;
    auto &[was, m] = made[x];
    if (m && was == *x) return m;
    if (m) { // the settings changed: a new one; the engine never keeps the old
        for (u32 i = 0; i < M32(m + 4); i++) gfree(M32(M32(m) + 28 * i + 4)), gfree(M32(M32(m) + 28 * i + 16));
        gfree(M32(m)), gfree(M32(m + 12)), gfree(m);
    }
    was = *x;
    static u32 crc = core("?GCRCTable@@3PAKA");
    u32 n = (u32)x->size(), slots = 8;
    while (slots < n) slots *= 2;
    m = gmalloc(20);
    u32 pairs = n ? gmalloc(28 * n) : 0, table = gmalloc(4 * slots);
    M32(m) = pairs, M32(m + 4) = M32(m + 8) = n, M32(m + 12) = table, M32(m + 16) = slots;
    memset(&M8(table), 0xff, 4 * slots);
    for (u32 i = 0; i < n; i++) {
        u32 h = 0, p = pairs + 28 * i;
        for (char16_t c : utf16((*x)[i].first)) {
            if (c >= 'a' && c <= 'z') c -= 32;
            h = h >> 8 ^ M32(crc + 4 * ((h ^ c) & 255));
            h = h >> 8 ^ M32(crc + 4 * ((h ^ c >> 8) & 255));
        }
        put_string(p + 4, (*x)[i].first);
        put_string(p + 16, (*x)[i].second);
        M32(p) = M32(table + 4 * (h & (slots - 1)));
        M32(table + 4 * (h & (slots - 1))) = i;
    }
    return m;
}
static u32 make_config() {
    u32 destroy = METHOD((u32 o, u32) { return o; });
    u32 o = object({
        METHOD((u32 o, u32 s, u32 k, u32 to, u32 f) -> u32 {
            const std::string *v = value(o, s, k, f);
            if (v) M32(to) = same(*v, "True") || same(*v, "Yes") || same(*v, "On") || atoi(v->c_str());
            return v != 0;
        }),
        METHOD((u32 o, u32 s, u32 k, u32 to, u32 f) -> u32 {
            const std::string *v = value(o, s, k, f);
            if (v) M32(to) = atoi(v->c_str());
            return v != 0;
        }),
        METHOD((u32 o, u32 s, u32 k, u32 to, u32 f) -> u32 {
            const std::string *v = value(o, s, k, f);
            if (v) F32(to) = (float)atof(v->c_str());
            return v != 0;
        }),
        METHOD((u32 o, u32 s, u32 k, u32 to, u32 f) -> u32 {
            const std::string *v = value(o, s, k, f);
            if (v) put_string(to, *v);
            return v != 0;
        }),
        METHOD((u32 o, u32 s, u32 k, u32 to, u32 size, u32 f) -> u32 {
            const std::string *v = value(o, s, k, f);
            if (size) M16(to) = 0;
            if (v) put_wide(to, size, *v);
            return v != 0;
        }),
        METHOD((u32 o, u32 s, u32 k, u32 f) -> u32 {
            static u32 buffer[16], next;
            u32 &b = buffer[next++ % 16];
            if (!b) b = gmalloc(8192);
            const std::string *v = value(o, s, k, f);
            put_wide(b, 4096, v ? *v : "");
            return b;
        }),
        METHOD((u32 o, u32 s, u32 to, u32 size, u32 f) -> u32 {
            Section *x = section(ini(o, f), utf8(s));
            if (size) M16(to) = 0;
            if (!x) return 0;
            u32 at = to, end = to + 2 * size - 4;
            for (auto &[k, v] : *x) {
                std::u16string l = utf16(k + "=" + v);
                if (at + 2 * l.size() + 2 > end) break;
                memcpy(&M8(at), l.data(), 2 * l.size());
                at += 2 * (u32)l.size();
                M16(at) = 0, at += 2;
            }
            M16(at) = 0;
            return 1;
        }),
        METHOD((u32 o, u32 s, u32 make, u32, u32 f) {
            u32 m = section_map(section(ini(o, f, make), utf8(s), make));
            if (getenv("COS_INI")) logf_("section %s in %s: %d\n", utf8(s).c_str(), utf8(f).c_str(), m ? M32(m + 4) : -1);
            return m;
        }),
        METHOD((u32 o, u32 s, u32 f) {
            Ini *i = ini(o, f);
            if (Section *x = section(i, utf8(s))) x->clear(), i->changed = true;
        }),
        METHOD((u32 o, u32 s, u32 k, u32 v, u32 f) { set_value(o, s, k, v ? "True" : "False", f); }),
        METHOD((u32 o, u32 s, u32 k, u32 v, u32 f) { set_value(o, s, k, std::to_string((s32)v), f); }),
        METHOD((u32 o, u32 s, u32 k, float v, u32 f) {
            char b[48];
            snprintf(b, 48, "%f", v);
            set_value(o, s, k, b, f);
        }),
        METHOD((u32 o, u32 s, u32 k, u32 v, u32 f) { set_value(o, s, k, utf8(v), f); }),
        METHOD((u32 o, u32 read, u32) {
            save_inis(configs[o]);
            if (read) configs[o].files.clear();
        }),
        METHOD((u32 o, u32 f) {}),
        METHOD((u32 o, u32 system, u32 user, u32) {
            configs[o].system = utf8(system);
            configs[o].user = utf8(user);
        }),
        METHOD((u32 o) { save_inis(configs[o]); }),
        METHOD((u32, u32) {}),
        destroy,
    });
    return o;
}

// --- start and loop ---
static void set(const char *lib, const char *name, u32 v) {
    if (u32 a = export_addr(lib, name)) M32(a) = v;
}
void console(const char *command) { // as if typed in: the game's own commands and the engine's
    static u32 table = export_addr("WinDrv", "??_7UWindowsViewport@@6BFExec@@@"), exec = export_addr("WinDrv", "?Exec@UWindowsViewport@@UAEHPBGAAVFOutputDevice@@@Z");
    u32 at = 0x28;
    while (at < 0x40 && M32(viewport + at) != table) at += 4;
    u32 line = gwide(command);
    guest_call(exec, {line, M32(core("?GLog@@3PAVFOutputDevice@@A"))}, viewport + at);
    gfree(line);
}
// Pictures appear at the screen's even beat, but the clock is read whenever the last one happened to be ready: 4 ms, then
// 10, then 8. Steps like that are seen as a tremble. So the game gets the usual length, and what is left over bit by bit.
float step_seconds = 1 / 60.f;
static float even(float real) {
    static float usual, owed;
    if (skipping()) return HP == 1 ? 1 / 20.f : real; // it has no other hurry
    if (filming()) return real;
    if (real > .07f || usual == 0) return usual = SDL_min(real, 1 / 60.f), owed = 0, real; // a level was loading
    usual += (real - usual) * .06f, owed += real - usual;
    float back = SDL_clamp(owed * .08f, usual * -.12f, usual * .12f);
    owed -= back;
    return usual + back;
}
void launch(const std::string &command_line) {
    for (const char *l : {"Core", "Engine", "Window"}) load_library(l);
    set("Core", "?hInstance@@3PAUHINSTANCE__@@A", 0x400000);
    set("Window", "?hInstanceWindow@@3PAUHINSTANCE__@@A", 0x400000);
    u32 config = thunk_addr(&native<+[]() -> u32 { return make_config(); }, CDECL_>);
    guest_call(core("?appInit@@YAXPBG0PAVFMalloc@@PAVFOutputDevice@@PAVFOutputDeviceError@@PAVFFeedbackContext@@"
                    "PAVFFileManager@@P6APAVFConfigCache@@XZH@Z"),
               {gwide("Game"), gwide(command_line), make_malloc(), make_log(), make_error(), make_warn(), make_files(), config, 1});
    logf_("the engine's core is up\n");
    if (getenv("COS_FILES")) {
        u32 sys = M32(core("?GSys@@3PAVUSystem@@A"));
        for (u32 i = 0; i < M32(sys + 0x74); i++) logf_("path %d at %x: %s\n", i, M32(M32(sys + 0x70) + 12 * i), utf8(M32(M32(sys + 0x70) + 12 * i)).c_str());
    }
    for (const char *n : {"?GIsClient@@3HA", "?GIsServer@@3HA", "?GIsScriptable@@3HA", "?GIsStarted@@3HA", "?GIsGuarded@@3HA"})
        set("Core", n, 1);
    set("Core", "?GIsEditor@@3HA", 0);
    guest_call(export_addr("Window", "?InitWindowing@@YAXXZ"), {});

    u32 base = guest_call(export_addr("Engine", "?StaticClass@UGameEngine@@SAPAVUClass@@XZ"), {});
    u32 cls = guest_call(core("?StaticLoadClass@UObject@@SAPAVUClass@@PAV2@PAV1@PBG2KPAVUPackageMap@@@Z"),
                         {base, 0, gwide("ini:Engine.Engine.GameEngine"), 0, 1, 0});
    u32 outer = guest_call(core("?GetTransientPackage@UObject@@SAPAVUPackage@@XZ"), {});
    u32 engine = guest_call(core("?StaticConstructObject@UObject@@SAPAV1@PAVUClass@@PAV1@VFName@@K1PAVFOutputDevice@@@Z"),
                            {cls, outer, 0, 0, 0, M32(core("?GError@@3PAVFOutputDeviceError@@A"))});
    guest_call(export_addr("Engine", "?Init@UGameEngine@@UAEXXZ"), {}, engine);
    logf_("the engine runs\n");
    init_wide();
    init_malfoid();
    init_menu();
    void init_steps();
    init_steps();
    if (command_line.find(TITLE) != std::string::npos) open_start();

    set("Core", "?GIsRunning@@3HA", 1);
    u32 stop = core("?GIsRequestingExit@@3HA"), tick = export_addr("Engine", "?Tick@UGameEngine@@UAEXM@Z");
    u32 rate = export_addr("Engine", "?GetMaxTickRate@UGameEngine@@UAEMXZ");
    for (u64 last = now_ns(); !M32(stop) && pump_messages();) {
        if (asleep()) {
            sound_pause(true);
            Unlocked u;
            SDL_Delay(40);
            last = now_ns();
            continue;
        }
        sound_pause(false);
        u64 t = now_ns();
        float dt = step_seconds = even((float)((t - last) / 1e9));
        last = t;
        u32 bits;
        memcpy(&bits, &dt, 4);
        guest_call(tick, {bits}, engine);
        film_sound();
        float work = (now_ns() - t) / 1e6f;
        static u32 told, slow; // seen as a stutter: a player's log tells where, once a second
        static float worst;
        if (work > 25) slow++, worst = SDL_max(worst, work);
        if (slow && ticks() - told > 1000) logf_("%u slow, the longest %.0f ms, %u ms after the start\n", slow, worst, told = ticks()), slow = 0, worst = 0;
        guest_call(rate, {}, engine);
        extern bool hidden;
        static double beat = getenv("COS_BEAT") ? atof(getenv("COS_BEAT")) : 0; // for tests
        double most = fpop(cur), limit = beat ? beat : hidden ? 120 : 190; // the engine takes less than 5 ms for 5 ms: beyond 200 pictures a second everything would hurry
        if (!filming() && !skipping())
            if (s64 left = (s64)(last + 1e9 / (most > 0 ? SDL_min(most, limit) : limit)) - (s64)now_ns(); left > 0) {
                Unlocked u;
                SDL_DelayPrecise(left);
            }
        if (static bool pace = getenv("COS_PACE"); pace) logf_("pace %.3f work %.3f\n", dt * 1000, work);
    }
    set("Core", "?GIsRunning@@3HA", 0);
    guest_call(core("?appPreExit@@YAXXZ"), {});
}
