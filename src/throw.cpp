// C++ exceptions, the way Microsoft's compiler of 1998 lays them out. Unreal wraps nearly every function in one, to
// say where it was when something went wrong, and uses them itself when a file or an object is missing.
#include "rt.h"

static thread_local u32 thrown, thrown_info; // what is being handled now, for a plain "throw;"

static void funclet(Ctx *c, u32 fn, u32 ebp, u32 *result = nullptr) { // a piece of a function, on that function's frame
    u32 save[8];
    memcpy(save, c->r, sizeof save);
    c->r[EBP] = ebp;
    c->r[ESP] -= 4;
    M32(c->r[ESP]) = 0xDEAD;
    call_addr(c, fn);
    if (result) *result = c->r[EAX];
    memcpy(c->r, save, sizeof save);
}
static u32 frame_info(u32 node) { // 0 for handlers of another kind
    u32 h = M32(node + 4);
    if (h < CODE_LO || h >= CODE_HI || M8(h) != 0xb8) return 0;
    u32 f = M32(h + 1);
    return M32(f) >> 8 == 0x199305 ? f : 0;
}
static void unwind(Ctx *c, u32 node, s32 to) { // run the destructors between two states
    u32 f = frame_info(node);
    if (!f) return;
    while ((s32)M32(node + 8) > to && M32(node + 8) != 0xffffffff) {
        u32 e = M32(f + 8) + 8 * M32(node + 8);
        M32(node + 8) = M32(e);
        if (u32 a = M32(e + 4)) funclet(c, a, node + 12);
    }
}
static bool fits(u32 type, u32 info) { // 0: does not fit
    if (!type || !M8(type + 8)) return true;
    u32 list = M32(info + 12);
    for (u32 i = 0; i < M32(list); i++)
        if (u32 t = M32(M32(list + 4 + 4 * i) + 4); t == type || !strcmp(S(t + 8), S(type + 8))) return true;
    return false;
}

static void raise(Ctx *c) {
    u32 object = M32(c->r[ESP] + 4), info = M32(c->r[ESP] + 8);
    if (!info) object = thrown, info = thrown_info;
    if (!info) fatal("\"throw;\" with nothing to throw");
    if (getenv("COS_THROWS"))
        logf_("throw %s from %#x\n", utf8(M32(object)).c_str(), M32(c->r[ESP]));
    for (u32 node = M32(c->fsbase); node != 0xffffffff; node = M32(node)) {
        u32 f = frame_info(node);
        if (!f) continue;
        s32 state = M32(node + 8);
        for (u32 t = M32(f + 16), end = t + 20 * M32(f + 12); t < end; t += 20) {
            if (state < (s32)M32(t) || state > (s32)M32(t + 4)) continue;
            for (u32 h = M32(t + 16), last = h + 16 * M32(t + 12); h < last; h += 16) {
                if (!fits(M32(h + 4), info)) continue;
                for (u32 n = M32(c->fsbase); n != node; n = M32(n)) unwind(c, n, -1);
                M32(c->fsbase) = node;
                unwind(c, node, M32(t));
                M32(node + 8) = M32(t + 4) + 1;
                u32 ebp = node + 12;
                if (s32 at = M32(h + 8); at && M32(h + 4)) M32(ebp + at) = M32(h) & 8 ? object : M32(object);
                u32 was = thrown, was_info = thrown_info, go;
                thrown = object, thrown_info = info;
                funclet(c, M32(h + 12), ebp, &go);
                thrown = was, thrown_info = was_info;
                throw Unwind{node, go, ebp, M32(node - 4)};
            }
        }
    }
    fatal("nobody caught: %s", utf8(M32(object)).c_str());
}
void init_throw() {
    reg("_CxxThrowException", raise);
    CDECL("__CxxFrameHandler", (u32) -> u32 { fatal("exception handler called"); });
    CDECL("_except_handler3", (u32) -> u32 { fatal("exception handler called"); });
    CDECL("?terminate@@YAXXZ", ()->void { fatal("terminate()"); });
    reg("??1type_info@@UAE@XZ", &native<+[](u32) {}, THIS_>);
    CDECL("_purecall", ()->u32 { fatal("a function that does not exist was called"); });
}
