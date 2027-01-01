// Puts the engine's libraries into the game's memory, connects them, and starts our launcher.
#include "rt.h"
#include "pack.h"
#include "video.h"
#include "menu.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <condition_variable>
#include <execinfo.h>
#include <future>
#include <mach/mach_time.h>
#include <map>
#include <mutex>
#include <signal.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <thread>
#include <time.h>
#include <unistd.h>
#if TARGET_OS_OSX
#include <CoreGraphics/CoreGraphics.h>
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <objc/runtime.h>
#endif

thread_local Ctx *cur;
bool trace;
std::string game_dir;

static Fn *code_map;
#define THUNKS 0xFE000000u
static std::vector<Fn> thunks;
static std::map<Fn, u32> thunk_of;

void logf_(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    va_end(a);
}
void quit(int code) {
    fflush(nullptr);
    _exit(code);
}
static std::string log_file; // of the app; tests write to the terminal
static void keep_report() {  // the log of a game that ended badly stays, next to the saved games
    if (log_file.empty()) return;
    fflush(nullptr);
    char when[64];
    time_t t = time(nullptr);
    strftime(when, sizeof when, "/crash %Y-%m-%d %H.%M.%S.txt", localtime(&t));
    link(log_file.c_str(), (log_file.substr(0, log_file.rfind('/')) + when).c_str());
}
static void backtrace_guest() {
    void *at[64];
    int n = backtrace(at, 64);
    char **line = backtrace_symbols(at, n);
    for (int i = 2; i < n; i++) {
        char name[64];
        const char *hex = strstr(line[i], "0x");
        if (hex && sscanf(hex, "%*s %63s", name) == 1) fprintf(stderr, "%s ", name);
    }
    fprintf(stderr, "\n");
    if (!cur) return;
    static const char *r[] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
    for (int i = 0; i < 8; i++) fprintf(stderr, "%s=%08x ", r[i], cur->r[i]);
    fprintf(stderr, "\n");
}
void fatal(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    fprintf(stderr, "FATAL: ");
    vfprintf(stderr, fmt, a);
    fprintf(stderr, "\n");
    va_end(a);
    backtrace_guest();
    keep_report();
    quit(3);
}
static void on_crash(int sig, siginfo_t *si, void *) {
    signal(sig, SIG_DFL);
    fprintf(stderr, "crash: signal %d, game address %#llx\n", sig, (unsigned long long)si->si_addr - MB);
    backtrace_guest();
    keep_report();
    quit(4);
}
void bad_insn(Ctx *c, u32 addr) { fatal("untranslated or invalid instruction at %#x", addr); }
void clobbered(Ctx *c, u32 ret, u32 b, u32 p, u32 s, u32 d) {
    logf_("call before %x changed registers: ebx %x>%x ebp %x>%x esi %x>%x edi %x>%x\n", ret, b, c->r[3], p, c->r[5], s,
          c->r[6], d, c->r[7]);
}
void call_addr(Ctx *c, u32 a) {
    if (a - CODE_LO < CODE_HI - CODE_LO) {
        if (Fn f = code_map[a - CODE_LO]) return f(c);
    } else if (a >= THUNKS && (a - THUNKS) / 16 < thunks.size())
        return thunks[(a - THUNKS) / 16](c);
    fatal("call to unknown address %#x, returning to %#x", a, M32(c->r[ESP]));
}
u32 thunk_addr(Fn f) {
    auto it = thunk_of.find(f);
    if (it != thunk_of.end()) return it->second;
    thunks.push_back(f);
    return thunk_of[f] = THUNKS + (u32)(thunks.size() - 1) * 16;
}
u32 guest_call(u32 fn, std::initializer_list<u32> args, u32 self) {
    Ctx *c = cur;
    u32 save[8];
    memcpy(save, c->r, sizeof save);
    c->r[ESP] -= 4 * (u32)args.size();
    u32 p = c->r[ESP];
    for (u32 v : args) M32(p) = v, p += 4;
    c->r[ESP] -= 4;
    M32(c->r[ESP]) = 0xDEAD;
    if (self) c->r[ECX] = self;
    call_addr(c, fn);
    u32 r = c->r[EAX];
    memcpy(c->r, save, sizeof save);
    return r;
}

// --- what the libraries ask of Windows ---
static std::map<std::string, Fn> &registry() {
    static std::map<std::string, Fn> m;
    return m;
}
void reg(const char *name, Fn f) { registry()[name] = f; }
static Fn real_fn[640];
template <int I> static void traced(Ctx *c) {
    u32 sp = c->r[ESP];
    if (!real_fn[I]) fatal("not written yet: %s (from %#x)", import_table[I].name, M32(sp));
    logf_("%s(%x,%x,%x,%x) from %x\n", import_table[I].name, M32(sp + 4), M32(sp + 8), M32(sp + 12), M32(sp + 16), M32(sp));
    real_fn[I](c);
    logf_("  = %x\n", c->r[EAX]);
}
template <int... I> static void fill_traced(Fn *t, std::integer_sequence<int, I...>) { ((t[I] = traced<I>), ...); }

// --- memory: size classes, four per doubling; blocks are reused, never returned ---
static u32 heap_top = 0x20000000;
static u32 free_list[128];
static std::mutex heap_mx;
static int size_class(u32 &n) {
    n = (n + 15) & ~15u;
    if (n < 64) n = 64;
    int e = 31 - __builtin_clz(n);
    u32 q = 1u << (e - 2), k = (n - (1u << e) + q - 1) / q;
    n = (1u << e) + k * q;
    return e * 4 + k;
}
u32 gmalloc(u32 want) {
    std::lock_guard l(heap_mx);
    if (want > 0x40000000) return 0;
    u32 n = want;
    int k = size_class(n);
    u32 p = free_list[k];
    if (p)
        free_list[k] = M32(p);
    else {
        p = heap_top + 16;
        if (p + n > 0xF0000000u || p + n < p) fatal("out of memory for the game");
        heap_top += n + 16;
    }
    M32(p - 16) = want;
    M32(p - 12) = k;
    M32(p - 8) = 0xA110C8ED;
    memset(&M8(p), 0, n);
    return p;
}
void gfree(u32 p) {
    if (!p) return;
    std::lock_guard l(heap_mx);
    if (M32(p - 8) != 0xA110C8ED) return logf_("bad free %x\n", p);
    int k = M32(p - 12);
    M32(p - 8) = 0;
    M32(p) = free_list[k];
    free_list[k] = p;
}
u32 gsize(u32 p) { return M32(p - 16); }
u32 grealloc(u32 p, u32 n) {
    if (!p) return n ? gmalloc(n) : 0;
    if (!n) return gfree(p), 0;
    u32 room = n;
    if (size_class(room) == (int)M32(p - 12)) return M32(p - 16) = n, p;
    u32 q = gmalloc(n);
    memcpy(&M8(q), &M8(p), std::min(n, gsize(p)));
    gfree(p);
    return q;
}

// --- threads take turns ---
static std::mutex gm;
static std::condition_variable gcv;
static u64 next_ticket, serving;
void gil_lock() {
    std::unique_lock l(gm);
    u64 t = next_ticket++;
    gcv.wait(l, [&] { return serving == t; });
}
void gil_unlock() {
    {
        std::lock_guard l(gm);
        serving++;
    }
    gcv.notify_all();
}
static void setup_thread(Ctx &c) {
    u32 size = 0x400000, st = gmalloc(size), tib = gmalloc(4096);
    c = {};
    c.fcw = 0x27f;
    c.fsbase = tib;
    c.r[ESP] = st + size - 256;
    M32(tib) = 0xffffffff;
    M32(tib + 4) = st + size;
    M32(tib + 8) = st;
    M32(tib + 0x18) = tib;
    cur = &c;
}
void run_guest_thread(u32 fn, u32 arg) {
    Ctx c;
    gil_lock();
    setup_thread(c);
    guest_call(fn, {arg});
    gil_unlock();
    cur = nullptr;
}
u64 now_ns() { return filming() ? film_clock() : SDL_GetTicksNS() + 1000000000; }
// A processor of exactly 1000 MHz. The engine asks for it a million times a second: this is the same time as above by a shorter way.
u64 cpu_cycles() {
    static const mach_timebase_info_data_t unit = [] { mach_timebase_info_data_t u; return mach_timebase_info(&u), u; }();
    static const u64 ahead = SDL_GetTicksNS() + 1000000000 - mach_absolute_time() * unit.numer / unit.denom;
    return filming() ? film_clock() : mach_absolute_time() * unit.numer / unit.denom + ahead;
}
u32 ticks() { return (u32)(now_ns() / 1000000); }
double load80(u32 a) {
    u64 m = M64(a);
    u16 se = M16(a + 8);
    int e = se & 0x7fff;
    double v = (!e && !m) ? 0 : ldexp((double)m, e - 16383 - 63);
    return se & 0x8000 ? -v : v;
}
void store80(u32 a, double v) {
    int e = 0;
    double m = frexp(fabs(v), &e);
    M64(a) = v ? (u64)ldexp(m, 64) : 0;
    M16(a + 8) = (v ? e - 1 + 16383 : 0) | (signbit(v) ? 0x8000 : 0);
}

// --- libraries ---
std::string art_dir();
static void load_image(const Module &m) {
    std::string path = host_path(std::string(m.name) + ".dll");
    std::vector<u8> d;
    if (!read_whole(path.c_str(), d)) fatal("cannot open %s", path.c_str());
    auto r32 = [&](u32 o) {
        u32 v;
        memcpy(&v, &d[o], 4);
        return v;
    };
    u32 pe = r32(0x3c), sections = r32(pe + 6) & 0xffff, opt = r32(pe + 20) & 0xffff;
    memcpy(&M8(m.base), d.data(), 0x400);
    for (u32 i = 0; i < sections; i++) {
        u32 h = pe + 24 + opt + i * 40;
        memcpy(&M8(m.base + r32(h + 12)), &d[r32(h + 20)], r32(h + 16));
    }
    u32 delta = m.base - r32(pe + 24 + 28);
    for (u32 b = m.base + r32(pe + 24 + 96 + 40), end = b + r32(pe + 24 + 96 + 44); delta && b < end; b += M32(b + 4))
        for (u32 e = b + 8; e < b + M32(b + 4); e += 2)
            if (M16(e) >> 12 == 3) M32(m.base + M32(b) + (M16(e) & 0xfff)) += delta;
}
u32 export_addr(const char *lib, const char *name) {
    for (const Module *m = modules; m->name; m++) {
        if (strcasecmp(m->name, lib)) continue;
        u32 e = m->base + M32(m->base + M32(m->base + 0x3c) + 24 + 96), names = m->base + M32(e + 32);
        for (int lo = 0, hi = M32(e + 24) - 1; lo <= hi;) {
            int mid = (lo + hi) / 2, c = strcmp(name, S(m->base + M32(names + 4 * mid)));
            if (!c) return m->base + M32(m->base + M32(e + 28) + 4 * M16(m->base + M32(e + 36) + 2 * mid));
            (c < 0 ? hi : lo) = c < 0 ? mid - 1 : mid + 1;
        }
    }
    return 0;
}
u32 load_library(const std::string &path) {
    static std::map<u32, bool> started;
    std::string n = path.substr(path.find_last_of("\\/") + 1);
    if (size_t dot = n.rfind('.'); dot != n.npos) n.resize(dot);
    for (const Module *m = modules; m->name; m++)
        if (!strcasecmp(m->name, n.c_str())) {
            if (!started[m->base]) {
                started[m->base] = true;
                guest_call(m->entry, {m->base, 1, 0});
            }
            return m->base;
        }
    return 0;
}

// What macOS does when a window opens takes longer than much of the rest. Other cores can do a part of it before it is asked for: the graphics
// driver gets loaded for a context nobody uses, and the screens say what they can do.
static void wake_up() {
#if TARGET_OS_OSX
    if (Method m = class_getClassMethod(objc_getClass("NSWritingToolsCoordinator"), sel_registerName("isWritingToolsAvailable")))
        method_setImplementation(m, (IMP) + [](id, SEL) -> bool { return false; }); // looked for at every start, for a menu that a game does not need
    std::thread([] {
        CGLPixelFormatAttribute want[] = {kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core, kCGLPFADoubleBuffer, kCGLPFAAccelerated, {}};
        CGLPixelFormatObj f = nullptr;
        CGLContextObj c = nullptr;
        GLint n;
        if (CGLChoosePixelFormat(want, &f, &n) || !f) return;
        if (!CGLCreateContext(f, nullptr, &c)) {
            CGLSetCurrentContext(c), glGetString(GL_VERSION), CGLSetCurrentContext(nullptr);
            CGLDestroyContext(c);
        }
        CGLDestroyPixelFormat(f);
    }).detach();
    std::thread([] {
        CGDirectDisplayID d[16];
        uint32_t n = 0;
        CGGetActiveDisplayList(16, d, &n);
        for (uint32_t i = 0; i < n; i++)
            if (CFArrayRef a = CGDisplayCopyAllDisplayModes(d[i], nullptr)) CFRelease(a);
    }).detach();
#endif
}
int main(int argc, char **argv) {
    wake_up();
    setvbuf(stderr, nullptr, _IOLBF, 0);
    std::string where = argc > 1 ? argv[1] : "";
    if (argc < 2) { // opened as an app: the game lies next to it, the player's own files in the Library
        std::string home = std::string(getenv("HOME")) + (PAD ? "/Documents" : "/Library/Application Support/" GAME_NAME); // there the Files app shows the saved games
        mkdir(home.c_str(), 0755);
        setenv("COS_HOME", home.c_str(), 0);
        rename((home + "/log.txt").c_str(), (home + "/log-before.txt").c_str());
        log_file = home + "/log.txt";
        freopen(log_file.c_str(), "w", stderr);
        setvbuf(stderr, nullptr, _IOLBF, 0);
        setenv("COS_LOG", "1", 0);
        where = std::string(SDL_GetBasePath()) + "game";
    }
    game_dir = where;
    if (char b[4096]; realpath(where.c_str(), b)) game_dir = b;
    if (chdir((game_dir + "/System").c_str())) fatal("no game in %s", game_dir.c_str());
    trace = getenv("COS_TRACE");
    void *at = mmap((void *)MB, MEMORY, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (at != (void *)MB || mprotect(at, 0x10000, PROT_NONE)) fatal("no memory for the game");
    static char room[1 << 18];
    stack_t alt = {room, sizeof room, 0};
    sigaltstack(&alt, 0);
    struct sigaction sa = {};
    sa.sa_sigaction = on_crash;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT}) sigaction(s, &sa, 0);

    only_starts = true;
    level_begins("", game_dir, art_dir() + "ahead.txt"); // what every start reads
    auto images = std::async(std::launch::async, [] {
        for (const Module *m = modules; m->name; m++) load_image(*m);
    });
    make_window(640, 480); // only this thread may do it, and it takes as long as all the unpacking: the other cores do that meanwhile
    images.get();
    pictures_ahead();
    if (HP == 1 && (argc < 3 || !strcmp(argv[2], "title"))) // now the level behind the start menu, which comes right after the empty one
        level_begins(std::string(START_LEVEL).substr(0, strcspn(START_LEVEL, ".")), game_dir, art_dir() + "ahead.txt");
    code_map = (Fn *)calloc(CODE_HI - CODE_LO, sizeof(Fn));
    for (const CodeEntry *e = code_table; e->a; e++) code_map[e->a - CODE_LO] = e->f;
    for (const LinkEntry *l = link_table; l->iat; l++) M32(l->iat) = l->to;
    init_throw();
    init_crt();
    init_kernel();
    init_user();
    init_sound();
    static Fn tr[640];
    fill_traced(tr, std::make_integer_sequence<int, 640>());
    if (import_count > 640) fatal("%d imports", import_count);
    for (int i = 0; i < import_count; i++) {
        const char *n = strchr(import_table[i].name, '!') + 1;
        auto f = registry().find(n);
        real_fn[i] = f == registry().end() ? nullptr : f->second;
        import_fn[i] = trace || !real_fn[i] ? tr[i] : real_fn[i];
        M32(import_table[i].iat) = strcmp(n, "_adjust_fdiv") ? thunk_addr(import_fn[i]) : gmalloc(4);
    }
    static Ctx c;
    gil_lock();
    setup_thread(c);
    std::string line = "Game.exe"; // the engine leaves out the first word
    for (int i = 2; i < argc; i++) line += " " + std::string(argv[i]);
    if (argc < 3 || !strcmp(argv[2], "title")) line =  "Game.exe", line += " " START_LEVEL "?title"; // behind our start menu
    launch(line);
    quit(0);
}
