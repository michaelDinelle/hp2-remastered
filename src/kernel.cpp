// KERNEL32.dll and the few functions from other parts of Windows that have nothing to do with windows.
#include "rt.h"
#include "pack.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <map>
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// The game believes it lives in C:\cos; what belongs to the player is in C:\user.
static std::string user_dir() {
    static std::string d = [] {
        const char *e = getenv("COS_HOME");
        std::string h = e ? e : game_dir + "/../home";
        mkdir(h.c_str(), 0755), mkdir((h + "/Save").c_str(), 0755);
        return h;
    }();
    return d;
}
static std::string any_case(std::string p) { // Windows does not care about capitals; an iPad does
    if (!access(p.c_str(), F_OK)) return p;
    static std::map<std::string, std::map<std::string, std::string>> known; // the game's folders never change
    size_t from = game_dir.size();
    if (p.compare(0, from, game_dir)) return p;
    std::string out = game_dir;
    while (from < p.size()) {
        while (from < p.size() && p[from] == '/') from++;
        size_t to = std::min(p.find('/', from), p.size());
        std::string part = p.substr(from, to - from), low = part;
        for (char &c : low) c = tolower(c);
        auto [i, fresh] = known.try_emplace(out);
        if (fresh)
            if (DIR *d = opendir(out.c_str())) {
                while (dirent *e = readdir(d)) {
                    std::string n = e->d_name, l = n;
                    for (char &c : l) c = tolower(c);
                    i->second[l] = n;
                }
                closedir(d);
            }
        auto f = i->second.find(low);
        out += "/" + (f == i->second.end() ? part : f->second);
        from = to;
    }
    return out;
}
std::string host_path(std::string p) {
    for (char &c : p)
        if (c == '\\') c = '/';
    if (!strncasecmp(p.c_str(), "c:/user/harry potter ii", 23)) return user_dir() + p.substr(23); // our own folder is enough
    if (HP == 1 && !strncasecmp(p.c_str(), "c:/user/harry potter", 20)) return user_dir() + p.substr(20);
    if (!strncasecmp(p.c_str(), "c:/user", 7)) return user_dir() + p.substr(7);
    if (HP == 1) { // it kept the player's files among its own
        size_t cut = p.rfind('/');
        std::string name = p.substr(cut == p.npos ? 0 : cut + 1), folder = cut == p.npos ? "" : p.substr(cut > 4 ? cut - 4 : 0, cut > 4 ? 4 : cut);
        if (!strcasecmp(name.c_str(), "Game.ini") || !strcasecmp(name.c_str(), "User.ini")) return user_dir() + "/" + name;
        if (!strcasecmp(folder.c_str(), "save")) { // the pictures of the places came with the game
            std::string own = user_dir() + "/Save/" + name, given = any_case(game_dir + "/Save/" + name);
            return access(own.c_str(), F_OK) && !access(given.c_str(), F_OK) ? given : own;
        }
        if (!strcasecmp(name.c_str(), "save")) return user_dir() + "/Save";
    }
    if (!strncasecmp(p.c_str(), "c:/cos", 6)) return any_case(game_dir + p.substr(6));
    if (p.size() > 1 && p[1] == ':') return any_case(game_dir + "/" + p.substr(p.size() > 2 && p[2] == '/' ? 3 : 2));
    return any_case(game_dir + "/System/" + p);
}

static u32 last_error;
struct Handle {
    int file = -1;
    Packed_ small; // a packed file, and where its reader is
    int64_t at = 0;
    pthread_t thread = 0;
};
static std::map<u32, Handle> handles;
static u32 next_handle = 0x100;

static u32 folder_path(u32 kind, u32 to, bool wide) {
    if (wide)
        put_wide(to, 260, "C:\\user");
    else
        strcpy(S(to), "C:\\user");
    return 0;
}
static std::map<std::string, u32> &extra() { // functions the game looks up by name in libraries it opens itself
    static std::map<std::string, u32> m = {
        {"SHGetFolderPathA", thunk_addr(&native<+[](u32, u32 k, u32, u32, u32 to) { return folder_path(k, to, false); }, STD_>)},
        {"SHGetFolderPathW", thunk_addr(&native<+[](u32, u32 k, u32, u32, u32 to) { return folder_path(k, to, true); }, STD_>)},
    };
    return m;
}
static u32 open_library(const std::string &n) {
    if (u32 b = load_library(n)) return b;
    if (strcasestr(n.c_str(), "shfolder") || strcasestr(n.c_str(), "shell32")) return 0x7f000000;
    logf_("no library %s\n", n.c_str());
    last_error = 126;
    return 0;
}
static u32 find_export(u32 lib, u32 name) {
    if (name < 0x10000) return 0;
    if (lib == 0x7f000000) return extra().count(S(name)) ? extra()[S(name)] : 0;
    for (const Module *m = modules; m->name; m++)
        if (m->base == lib) return export_addr(m->name, S(name));
    return 0;
}
static u32 open_file(const std::string &p, u32 access, u32 how) {
    static const int make[] = {0, O_CREAT | O_EXCL, O_CREAT | O_TRUNC, 0, O_CREAT, O_TRUNC};
    Packed_ small = access & 0x40000000 || how != 3 ? nullptr : look_packed(host_path(p).c_str());
    int f = small ? -1 : open(host_path(p).c_str(), (access & 0x40000000 ? O_RDWR : O_RDONLY) | make[how > 5 ? 0 : how], 0644);
    if (f < 0 && !small) return last_error = 2, -1;
    u32 h = next_handle++;
    handles[h].file = f, handles[h].small = small;
    return h;
}

void init_kernel() {
    STD("GetLastError", () { return last_error; });
    STD("GetTickCount", () { return ticks(); });
    STD("timeGetTime", () { return ticks(); });
    STD("QueryPerformanceFrequency", (u32 p) -> u32 { return M64(p) = 1000000000, 1; });
    STD("QueryPerformanceCounter", (u32 p) -> u32 { return M64(p) = now_ns(), 1; });
    STD("Sleep", (u32 ms) {
        Unlocked u;
        SDL_DelayPrecise(ms * 1000000ull);
    });
    STD("LoadLibraryA", (u32 n) { return open_library(S(n)); });
    STD("LoadLibraryW", (u32 n) { return open_library(utf8(n)); });
    STD("FreeLibrary", (u32) -> u32 { return 1; });
    STD("GetProcAddress", (u32 lib, u32 name) { return find_export(lib, name); });
    STD("GetModuleHandleW", (u32) -> u32 { return 0x400000; });
    STD("GetModuleFileNameA", (u32, u32 to, u32) -> u32 { return strcpy(S(to), "C:\\cos\\System\\Game.exe"), 22; });
    STD("GetModuleFileNameW", (u32, u32 to, u32 n) -> u32 { return put_wide(to, n, "C:\\cos\\System\\Game.exe"), 22; });
    STD("FindResourceA", (u32, u32, u32) -> u32 { return 0; });
    STD("LoadResource", (u32, u32) -> u32 { return 0; });
    STD("LockResource", (u32) -> u32 { return 0; });
    auto version = [](u32) {};
    STD("GetVersionExA", (u32 p) -> u32 { return M32(p + 4) = 5, M32(p + 8) = 1, M32(p + 12) = 2600, M32(p + 16) = 2, 1; });
    STD("GetVersionExW", (u32 p) -> u32 { return M32(p + 4) = 5, M32(p + 8) = 1, M32(p + 12) = 2600, M32(p + 16) = 2, 1; });
    STD("GetSystemInfo", (u32 p) {
        memset(&M8(p), 0, 36);
        M32(p + 4) = 4096, M32(p + 8) = 0x10000, M32(p + 12) = 0x7ffeffff, M32(p + 16) = 1, M32(p + 20) = 1;
        M32(p + 24) = 586, M32(p + 28) = 0x10000, M16(p + 32) = 6;
    });
    STD("GlobalMemoryStatus", (u32 p) {
        u32 v[] = {32, 10, 1u << 30, 900u << 20, 2u << 30, 0x70000000, 0x7ffe0000, 0x70000000};
        memcpy(&M8(p), v, 32);
    });
    STD("GetProcessWorkingSetSize", (u32, u32 a, u32 b) -> u32 { return M32(a) = 200 << 12, M32(b) = 1 << 28, 1; });
    STD("GetProcessTimes", (u32, u32 a, u32 b, u32 k, u32 u) -> u32 {
        return M64(a) = M64(b) = M64(k) = 0, M64(u) = now_ns() / 100, 1;
    });
    STD("GetCurrentProcess", () -> u32 { return -1; });
    STD("GetComputerNameA", (u32 to, u32 n) -> u32 { return strcpy(S(to), "HOGWARTS"), M32(n) = 8, 1; });
    STD("GetComputerNameW", (u32 to, u32 n) -> u32 { return put_wide(to, M32(n), "HOGWARTS"), M32(n) = 8, 1; });
    STD("GetUserNameA", (u32 to, u32 n) -> u32 { return strcpy(S(to), "Player"), M32(n) = 7, 1; });
    STD("GetUserNameW", (u32 to, u32 n) -> u32 { return put_wide(to, M32(n), "Player"), M32(n) = 7, 1; });
    STD("GetLocalTime", (u32 p) {
        time_t t = time(nullptr);
        tm l = *localtime(&t);
        int v[] = {l.tm_year + 1900, l.tm_mon + 1, l.tm_wday, l.tm_mday, l.tm_hour, l.tm_min, l.tm_sec, 0};
        for (int i = 0; i < 8; i++) M16(p + 2 * i) = v[i];
    });
    STD("OutputDebugStringW", (u32 s) { logf_("%s", utf8(s).c_str()); });
    STD("SetConsoleCtrlHandler", (u32, u32) -> u32 { return 1; });
    STD("ExitProcess", (u32 code) { quit(code); });
    STD("GlobalAlloc", (u32, u32 n) { return gmalloc(n); });
    STD("MultiByteToWideChar", (u32, u32, u32 s, s32 n, u32 to, u32 room) -> u32 {
        u32 k = n < 0 ? (u32)strlen(S(s)) + 1 : n;
        if (!room) return k;
        k = SDL_min(k, room);
        for (u32 i = 0; i < k; i++) M16(to + 2 * i) = M8(s + i);
        return k;
    });
    STD("WideCharToMultiByte", (u32, u32, u32 s, s32 n, u32 to, u32 room, u32, u32) -> u32 {
        u32 k = n < 0 ? wlen(s) + 1 : n;
        if (!room) return k;
        k = SDL_min(k, room);
        for (u32 i = 0; i < k; i++) M8(to + i) = M16(s + 2 * i) < 256 ? M16(s + 2 * i) : '?';
        return k;
    });
    STD("FormatMessageW", (u32, u32, u32 code, u32, u32 to, u32 n, u32) -> u32 { return put_wide(to, n, "error"), 5; });
    STD("FormatMessageA", (u32, u32, u32 code, u32, u32 to, u32 n, u32) -> u32 { return strcpy(S(to), "error"), 5; });
    STD("CreateDirectoryW", (u32 p, u32) -> u32 { return !mkdir(host_path(utf8(p)).c_str(), 0755); });
    STD("CreateFileA", (u32 p, u32 access, u32, u32, u32 how, u32, u32) { return open_file(S(p), access, how); });
    STD("CreateFileW", (u32 p, u32 access, u32, u32, u32 how, u32, u32) { return open_file(utf8(p), access, how); });
    STD("ReadFile", (u32 h, u32 to, u32 n, u32 got, u32) -> u32 {
        ssize_t k = -1;
        if (handles.count(h) && handles[h].small) {
            Handle &x = handles[h];
            k = std::clamp<int64_t>(packed_size(*x.small) - x.at, 0, n);
            if (read_packed(*x.small, x.at, &M8(to), k)) x.at += k;
            else k = -1;
        } else if (handles.count(h)) k = read(handles[h].file, &M8(to), n);
        if (got) M32(got) = k < 0 ? 0 : (u32)k;
        return k >= 0;
    });
    STD("CloseHandle", (u32 h) -> u32 {
        if (auto i = handles.find(h); i != handles.end()) {
            if (i->second.file >= 0) close(i->second.file);
            handles.erase(i);
        }
        return 1;
    });
    STD("CreateThread", (u32, u32, u32 fn, u32 arg, u32, u32 id) -> u32 {
        struct Start {
            u32 fn, arg;
        };
        u32 h = next_handle++;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 16 << 20);
        pthread_create(&handles[h].thread, &a, [](void *p) -> void * {
            Start s = *(Start *)p;
            delete (Start *)p;
            return run_guest_thread(s.fn, s.arg), nullptr;
        }, new Start{fn, arg});
        if (id) M32(id) = h;
        logf_("thread at %#x\n", fn);
        return h;
    });
    STD("ExitThread", (u32) {
        gil_unlock();
        pthread_exit(nullptr);
    });
    for (const char *lock : {"InitializeCriticalSection", "DeleteCriticalSection", "EnterCriticalSection", "LeaveCriticalSection"}) reg(lock, &native<+[](u32) {}, STD_>); // it has only one thread
    STD("GlobalFree", (u32 p) -> u32 { return gfree(p), 0; });
    STD("GlobalAddAtomW", (u32) -> u32 { return 0xc123; });
    STD("OutputDebugStringA", (u32 s) { logf_("%s", S(s)); });
    STD("RegCreateKeyExW", (u32, u32, u32, u32, u32, u32, u32, u32 out, u32) -> u32 { return M32(out) = 1, 0; });
    STD("RegCloseKey", (u32) -> u32 { return 0; });
    STD("CoCreateGuid", (u32 p) -> u32 { return arc4random_buf(&M8(p), 16), 0; });
    STD("CoInitialize", (u32) -> u32 { return 0; });
    STD("CoUninitialize", () {});
    STD("ShellExecuteA", (u32, u32, u32, u32, u32, u32) -> u32 { return 33; });
    STD("ShellExecuteW", (u32, u32, u32, u32, u32, u32) -> u32 { return 33; });
    STD("RegOpenKeyW", (u32, u32, u32 out) -> u32 { return M32(out) = 0, 2; });
    STD("RegCreateKeyW", (u32, u32, u32 out) -> u32 { return M32(out) = 1, 0; });
    STD("RegQueryValueExW", (u32, u32, u32, u32, u32, u32) -> u32 { return 2; });
    STD("RegSetValueExW", (u32, u32, u32, u32, u32, u32) -> u32 { return 0; });
    STD("RegDeleteValueW", (u32, u32) -> u32 { return 0; });
}
