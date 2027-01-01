// The game's scripts and objects, by the names they have in the scripts (tools/uc.py writes those out).
#pragma once
#include "rt.h"
#include <functional>
#include <vector>

std::string name_of(u32 object);
std::string name_at(u32 address); // of a variable that holds a name
bool name_lives(u32 address);     // or has the engine freed it? For tests
u32 fname(const char *name); // the number the engine knows a name by
// What is remembered by an address of the engine's: a class, a function, a name. When a level goes the engine frees those nobody
// uses, and something else comes to lie there: so after each sweep a Cache starts anew.
extern int sweeps;
template <class M> struct Cache : M {
    int at = 0;
    M &now() {
        if (at != sweeps) this->clear(), at = sweeps;
        return *this;
    }
};
u32 class_of(u32 object);
bool is_a(u32 object, const char *cls);
u32 var(u32 object, const char *name, u32 *mask = nullptr); // address of a variable, 0 if there is none
u32 local(u32 frame_locals, u32 function, const char *name); // the same for a function's parameter
static inline u32 obj(u32 o, const char *n) { u32 a = o ? var(o, n) : 0; return a ? M32(a) : 0; }
static inline s32 num(u32 o, const char *n) { return (s32)obj(o, n); }
static inline float real(u32 o, const char *n) { u32 a = o ? var(o, n) : 0; return a ? F32(a) : 0; }
bool flag(u32 object, const char *name);
u32 part(u32 object, const char *record, const char *member); // address of a member of a structure among its variables
u32 state_of(u32 object); // the name of the state it is in, as fname() gives it
void world_box(u32 actor, float *box); // the room it takes: least x y z, most x y z
void loop_anim(u32 actor, const char *move); // again and again
void each_actor(const std::function<void(u32)> &f); // everything in this level
void keep_living(std::vector<u32> &actors); // whoever was destroyed since is taken out: its memory may already be something else
void set_flag(u32 object, const char *name, bool on);
std::string text(u32 object, const char *name);
void put_string(u32 to, const std::string &s); // into one of the engine's strings
u32 find_object(const char *cls, const char *name);
u32 load_object(const char *cls, const char *name); // "Sound", "HPSounds.menu_sfx.GUI_Esc_Click3": from its file if need be, and kept
void each_object(const std::function<void(u32)> &f);
struct Value {
    const char *name;
    u32 v;
    const char *s = nullptr;
};
u32 run(u32 object, const char *function, std::initializer_list<Value> args = {}); // calls it; returns its result, if any. Only functions written in script

// around: called instead of a script function. It must call go() once, for the original: that also moves the script on.
// result: where its answer goes.
struct Call {
    Ctx *c;
    u32 self, function, result;
    void go();
};
void hook(const char *function, const char *cls, void (*around)(Call &));

// The usual ones, 0 before a level has begun.
extern u32 viewport;
extern int levels; // how many were loaded so far. One can lie at the address of the one before: that does not tell them apart
u32 player();  // harry
u32 console(); // HPConsole
u32 book();    // FEBook, the menu book
