// Shared by everything we wrote in place of Windows and of the game's launcher.
#pragma once
#include <TargetConditionals.h>
constexpr bool PAD = TARGET_OS_IPHONE; // an iPad or iPhone
#include "cpu.h"
#include "game.h"
#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

extern thread_local Ctx *cur; // the processor of this thread
extern bool trace;
extern std::string game_dir; // the folder with System, Maps, Textures...
u32 guest_call(u32 fn, std::initializer_list<u32> args, u32 self = 0); // returns eax; self goes into ecx
u32 thunk_addr(Fn f);                                                  // an address the game can call for our function
u32 export_addr(const char *lib, const char *name);                    // 0 if there is none
u32 load_library(const std::string &name);                             // its base; starts it the first time
u32 gmalloc(u32 n);                                                    // zeroed
void gfree(u32 p);
u32 gsize(u32 p);
u32 grealloc(u32 p, u32 n);
[[noreturn]] void fatal(const char *fmt, ...);
void logf_(const char *fmt, ...);
[[noreturn]] void quit(int code);
void reg(const char *name, Fn f);
u64 now_ns();
u32 ticks();

// The game's text has 16 bits per letter, ours is UTF-8.
std::string utf8(u32 wide);
std::u16string utf16(const std::string &s);
u32 gwide(const std::string &s);                    // a copy the game can read; free it with gfree
void put_wide(u32 to, u32 size, const std::string &s); // size in letters, with the final zero
u32 wlen(u32 a);
std::u16string format_wide(u32 fmt, u32 args);
std::string host_path(std::string p); // "..\Maps\x.unr", as the game sees it from its System folder

// One thread runs the game's code at a time; waiting lets the others.
void gil_lock();
void gil_unlock();
struct Unlocked {
    Unlocked() { gil_unlock(); }
    ~Unlocked() { gil_lock(); }
};
void run_guest_thread(u32 fn, u32 arg);

static inline char *S(u32 a) { return a ? (char *)&M8(a) : nullptr; }
template <class T> static inline T rdarg(u32 &sp) {
    T v;
    memcpy(&v, &M8(sp), sizeof v);
    sp += sizeof v;
    return v;
}
static inline void fpush(Ctx *c, double v) {
    c->top = (c->top - 1) & 7;
    c->st[c->top] = v;
}
static inline double fpop(Ctx *c) {
    double v = c->st[c->top];
    c->top = (c->top + 1) & 7;
    return v;
}
enum Kind { CDECL_, STD_, THIS_ };
template <class R> static inline void give(Ctx *c, R r) {
    if constexpr (std::is_floating_point_v<R>)
        fpush(c, r);
    else {
        c->r[EAX] = (u32)r;
        if constexpr (sizeof(R) == 8) c->r[EDX] = (u32)((u64)r >> 32);
    }
}
template <Kind K, class R, class... A> void do_call(Ctx *c, R (*f)(A...)) {
    u32 sp = c->r[ESP] + 4;
    std::tuple<A...> a{rdarg<A>(sp)...};
    if constexpr (std::is_void_v<R>)
        std::apply(f, a);
    else
        give(c, std::apply(f, a));
    c->r[ESP] = K == CDECL_ ? c->r[ESP] + 4 : sp;
}
template <class R, class T, class... A> void do_method(Ctx *c, R (*f)(T, A...)) { // the object comes in ecx
    u32 sp = c->r[ESP] + 4;
    std::tuple<T, A...> a{(T)c->r[ECX], rdarg<A>(sp)...};
    if constexpr (std::is_void_v<R>)
        std::apply(f, a);
    else
        give(c, std::apply(f, a));
    c->r[ESP] = sp;
}
template <auto F, Kind K> void native(Ctx *c) {
    if constexpr (K == THIS_)
        do_method(c, F);
    else
        do_call<K>(c, F);
}
#define STD(name, ...) reg(name, &native<+[] __VA_ARGS__, STD_>)
#define CDECL(name, ...) reg(name, &native<+[] __VA_ARGS__, CDECL_>)
#define METHOD(...) thunk_addr(&native<+[] __VA_ARGS__, THIS_>)
#define REPLACE_C(name, ...) \
    void name(Ctx *c) { do_call<CDECL_>(c, +[] __VA_ARGS__); } // the same for a plain function
#define REPLACE(name, ...) \
    void name(Ctx *c) { do_method(c, +[] __VA_ARGS__); } // for a function listed in replaced.txt

void init_crt();
void init_kernel();
void init_user();
void init_sound();
void init_throw();
void launch(const std::string &command_line);
