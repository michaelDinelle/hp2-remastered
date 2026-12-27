// For the trailer: COS_FILM=folder makes every picture last exactly 1/60 second, however long it takes to draw, and
// writes a take from "take NAME" to "cut" in a script as NAME.mkv (picture) and NAME.wav's samples in NAME.f32 (sound).
#include "gl.h"
#include "video.h"
#include <SDL3/SDL.h>
#include <atomic>

static const char *folder() {
    static const char *f = getenv("COS_FILM");
    return f;
}
bool filming() { return folder(); }
static u64 pictures;
static std::atomic<u64> asked, began;
u64 film_clock() { // the real time until the first picture; then whoever waits without a picture gets on slowly as well
    if (!pictures) return SDL_GetTicksNS() + 1000000000;
    static u64 rate = getenv("COS_RATE") ? atoi(getenv("COS_RATE")) : 60; // for tests: does anything run faster with more pictures?
    return began + pictures * 1000000000 / rate + SDL_min(asked++ * 200, 16000000);
}
#if TARGET_OS_IPHONE
void take(const char *) {}
void film_picture(int, int) {}
void film_sound() {}
#else
static FILE *pic, *snd;
void take(const char *name) {
    if (pic) pclose(pic), fclose(snd), pic = snd = nullptr;
    if (!folder() || !name) return;
    extern int canvas_w, canvas_h;
    std::string d = std::string(folder()) + "/" + name;
    char c[900];
    snprintf(c, sizeof c, "ffmpeg -v error -y -f rawvideo -pix_fmt rgba -s %dx%d -r 60 -i - -vf vflip,scale=%d:1080:flags=lanczos -c:v libx264 -preset ultrafast -qp 6 -pix_fmt yuv444p '%s.mkv'", canvas_w, canvas_h, abs(canvas_w * 1080 / canvas_h - 1920) < 9 ? 1920 : (canvas_w * 540 / canvas_h) * 2, d.c_str());
    pic = popen(c, "w"), snd = fopen((d + ".f32").c_str(), "wb");
}
void film_picture(int w, int h) { // the finished canvas is bound
    if (!pictures) began = film_clock();
    pictures++, asked = 0;
    if (!pic) return;
    static std::vector<u32> p;
    p.resize(w * h);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, p.data());
    fwrite(p.data(), 4, p.size(), pic);
}
void film_sound() { // what is heard during one picture
    if (!filming()) return;
    static float b[1600];
    void sound_mix(float *to, int frames); // sound.cpp
    sound_mix(b, 800);
    if (snd) fwrite(b, 4, 1600, snd);
}
#endif
