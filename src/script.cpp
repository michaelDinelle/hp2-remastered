// Listening in on the game's own scripts.
#include "native.h"
#include "rt.h"

std::string name_of(u32 object) { // an UObject's name: an index into the engine's table of names
    static u32 table = export_addr("Core", "?Names@FName@@0V?$TArray@PAUFNameEntry@@@@A"), hard = export_addr("Core", "?HardcodedNames@FName@@0PAUFNameEntry@@A");
    if (!object) return "-";
    u32 e = M32(object + 0x20);
    if (!e) return "None";
    return utf8(e + 0xc);
}
void script_call(Ctx *c) {
    static bool show = getenv("COS_CALLS");
    static int depth;
    if (!show) return script_call_game(c);
    u32 self = c->r[ECX], fn = M32(c->r[ESP] + 12);
    logf_("%*s%s.%s\n", depth, "", name_of(self).c_str(), name_of(fn).c_str());
    depth++;
    script_call_game(c);
    depth--;
}
