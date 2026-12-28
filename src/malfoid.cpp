// Someone else can play Draco: a model of ours (art/malfoid.blood, tools/doll.py), in everything he wears.
// The scripts ask for his model by its name, and saved games keep it. So it stays what it is, and only what is inside changes
// places with hers: scenes, duels, matches and saved games need not know.
#include "script.h"
#include "menu.h"
#include "video.h"

static u32 load(const char *kind, const char *name) { return run(player(), "DynamicLoadObject", {{"ObjectName", 0, name}, {"ObjectClass", find_object("Class", kind)}, {"MayFail", 1}}); }

void malfoid_tick() { // before every picture
    static bool plays;
    if (plays == settings.malfoid || !player()) return;
    static const char *const parts[][2] = {{"HPModels.skDracoMesh", "Malfoid.MalfoidMesh"}, {"HPModels.skDracoQuidMesh", "Malfoid.MalfoidQuidMesh"}, {"HPModels.skdracosnakeMesh", "Malfoid.MalfoidSnakeMesh"}};
    static u32 keep = export_addr("Core", "?AddToRoot@UObject@@QAEXXZ"), loaded[3][2];
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 2; k++)
            if (!loaded[i][k]) {
                u32 m = load("SkeletalMesh", parts[i][k]);
                if (!m) {
                    logf_("no model %s\n", parts[i][k]);
                    settings.malfoid = plays;
                    return;
                }
                guest_call(keep, {}, m), loaded[i][k] = m; // or it would be thrown out between levels, with the other's inside
            }
    static const u32 inside[][2] = {{0x28, 0x54}, {0x84, 0x90}, {0xa8, 0xc0}, {0xd8, 0x250}}; // between them lie four empty lists that know their file
    for (auto &m : loaded)
        for (auto &r : inside)
            for (u32 at = r[0]; at < r[1]; at += 4) std::swap(M32(m[0] + at), M32(m[1] + at));
    plays = settings.malfoid;
    logf_("Malfoy is played by %s\n", plays ? "Malfoid" : "Draco");
}

// Whoever plays him, turning before the camera: for the options.
void malfoid_stage(bool on, bool titled) {
    static u32 figure, level;
    static bool ours;
    u32 h = player(), here = obj(h, "XLevel");
    if (figure && here != level) figure = 0; // it went with its level
    if (!on || !h) {
        static u32 destroy = export_addr("Engine", "?DestroyActor@ULevel@@UAEHPAVAActor@@H@Z");
        if (figure) guest_call(destroy, {figure, 0}, here);
        if (ours) view.on = ours = false;
        figure = 0;
        return;
    }
    if (!titled && !ours) { // where the game's own camera stands
        u32 cam = obj(h, "Cam"), at = cam ? var(cam, "Location") : var(h, "Location"), to = cam ? var(cam, "rCurrRotation") : var(h, "Rotation");
        for (int i = 0; i < 3; i++) view.at[i] = F32(at + 4 * i), view.turn[i] = i ? (s32)M32(to + 4 * i) : 0;
        view.angle = 70, view.on = ours = true;
    }
    if (!figure) {
        static u32 spawn = export_addr("Engine", "?SpawnActor@ULevel@@UAEPAVAActor@@PAVUClass@@VFName@@PAV2@PAVAPawn@@VFVector@@VFRotator@@2HH@Z");
        figure = guest_call(spawn, {load("Class", "Engine.Effects"), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}, here), level = here;
        if (!figure) return;
        M32(var(figure, "Mesh")) = load("SkeletalMesh", "HPModels.skDracoMesh");
        M8(var(figure, "DrawType")) = 2, M8(var(figure, "AmbientGlow")) = 110, F32(var(figure, "LifeSpan")) = 0;
        set_flag(figure, "bHidden", false);
        static u32 play = export_addr("Engine", "?PlayAnim@AActor@@QAEHVFName@@_NMMMW4EAnimType@@0@Z");
        guest_call(play, {fname("Idle"), 1, 0x3f800000, 0, 0, 0, 0}, figure);
    }
    static float last; // in the middle of a game the world stands still behind the options; not so on this stage
    static u64 then;
    f32a &frame = F32(var(figure, "AnimFrame"));
    float dt = SDL_min((SDL_GetTicks() - then) / 1000.f, .1f);
    if (frame == last) frame = fmodf(frame + real(figure, "AnimRate") * dt, 1);
    last = frame, then = SDL_GetTicks();
    float yaw = view.turn[1] * (float)M_PI / 32768, up = view.turn[0] * (float)M_PI / 32768, far = 66;
    f32a p[3];
    p[0] = view.at[0] + far * cosf(up) * cosf(yaw), p[1] = view.at[1] + far * cosf(up) * sinf(yaw), p[2] = view.at[2] + far * sinf(up) - 66; // its feet; the camera looks at the tie
    guest_call(export_addr("Engine", "?FarMoveActor@ULevel@@UAEHPAVAActor@@VFVector@@HH@Z"), {figure, *(u32 *)&p[0], *(u32 *)&p[1], *(u32 *)&p[2], 0, 1}, here);
    M32(var(figure, "Rotation") + 4) = view.turn[1] + 32768 + (int)(fmodf(SDL_GetTicks() / 1000.f, 7) / 7 * 65536);
}
