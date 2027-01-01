#include "game.h"
// OpenAL32.dll and vorbisfile.dll: the few functions the engine uses, mixed here and played through SDL.
#include "rt.h"
#include "native.h"
#include "video.h"
#include <fcntl.h>
#include <map>
#include <mutex>
#include <vorbis/vorbisfile.h>

enum { AL_RELATIVE = 0x202, AL_PITCH = 0x1003, AL_POSITION, AL_DIRECTION, AL_VELOCITY, AL_LOOPING, AL_BUFFER = 0x1009, AL_GAIN,
       AL_ORIENTATION = 0x100f, AL_STATE, AL_INITIAL, AL_PLAYING, AL_PAUSED, AL_STOPPED, AL_QUEUED, AL_PROCESSED,
       AL_REFERENCE = 0x1020, AL_ROLLOFF, AL_MAX_DISTANCE = 0x1023, AL_FREQUENCY = 0x2001, AL_BITS, AL_CHANNELS, AL_SIZE };
struct Buffer {
    std::vector<float> pcm; // two channels if stereo
    int rate = 22050, channels = 1, bits = 16;
    int from = 0, to = 0; // the part that repeats, if not all of it
};
struct Source {
    std::vector<u32> queue;
    u32 at = 0;       // which of the queue plays
    double pos = 0;   // sample inside it
    int state = AL_INITIAL;
    bool loop = false, relative = false, again = false, tune = false; // tune: fed again and again, as music is
    bool flat = false; // not in the world: side says where, -1 left to 1 right
    float side = 0, pitch = 1, gain = 1, place[3] = {}, reference = 1, rolloff = 1, farthest = 1e9f, left = 0, right = 0;
};
static std::map<u32, Buffer> buffers;
static std::map<u32, Source> sources;
static float ear[3], facing[6] = {0, 0, -1, 0, 1, 0}, master = 1;
static u32 next_id = 1;
static std::mutex mx;
static SDL_AudioStream *out;
#define TAPS 16
static float filter[257][TAPS]; // between two samples lies a curve, not a straight line

static void loudness(const Source &s, float &l, float &r) {
    float d[3], q = 0;
    for (int i = 0; i < 3; i++) d[i] = s.place[i] - (s.relative ? 0 : ear[i]), q += d[i] * d[i];
    q = sqrtf(q);
    float k = SDL_clamp(q, s.reference, s.farthest), g = s.gain * master;
    float under = s.reference + s.rolloff * (k - s.reference);
    if (under > 0) g *= s.reference / under;
    float pan = 0;
    if (s.flat) g = s.gain, pan = s.side;
    else if (q > .0001f) {
        const float *f = facing, *u = facing + 3;
        float side[3] = {f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0]};
        float n = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        if (n > 0) pan = (d[0] * side[0] + d[1] * side[1] + d[2] * side[2]) / (n * q);
    }
    pan *= .8f; // nobody hears with one ear only
    l = g * sqrtf((1 - pan) / 2) * 1.414f, r = g * sqrtf((1 + pan) / 2) * 1.414f;
}
float heard[2][HEARD]; // how loud it was: music, and all the rest; the last moments, 25 to a second
int heard_at;
static float loudest[2];
static void mix(float *to, int frames) {
    std::lock_guard g(mx);
    for (auto &[id, s] : sources) {
        if (s.state != AL_PLAYING) continue;
        float l, r;
        loudness(s, l, r);
        float dl = (l - s.left) / frames, dr = (r - s.right) / frames; // no clicks
        for (int i = 0; i < frames && s.state == AL_PLAYING;) {
            if (s.at >= s.queue.size()) {
                s.state = AL_STOPPED;
                break;
            }
            Buffer &b = buffers[s.queue[s.at]];
            int n = (int)b.pcm.size() / b.channels;
            if (s.loop && b.to > b.from && s.pos >= b.to) s.pos -= b.to - b.from;
            if (s.pos >= n || !n) {
                s.pos = n ? s.pos - n : 0;
                if (s.loop && s.queue.size() == 1 && n) continue;
                s.at++;
                continue;
            }
            int k = (int)s.pos;
            const float *f = filter[(int)((s.pos - k) * 256)];
            float v[2] = {};
            for (int c = 0; c < b.channels; c++)
                for (int t = 0; t < TAPS; t++) {
                    int x = k + t - TAPS / 2 + 1;
                    const Buffer *from = &b;
                    if (x < 0 && s.at > 0 && !s.loop) from = &buffers[s.queue[s.at - 1]], x += (int)from->pcm.size() / from->channels; // no seam between the pieces of a long one
                    if (x >= n && s.at + 1 < s.queue.size() && from == &b) from = &buffers[s.queue[s.at + 1]], x -= n;
                    int m = (int)from->pcm.size() / from->channels;
                    if (x < 0 || x >= m) x = s.loop && from == &b ? (x + n) % n : x < 0 ? 0 : m - 1;
                    if (from->channels == b.channels && m) v[c] += from->pcm[x * b.channels + c] * f[t];
                }
            if (b.channels == 1) v[1] = v[0];
            s.left += dl, s.right += dr;
            to[2 * i] += v[0] * s.left, to[2 * i + 1] += v[1] * s.right;
            float &most = loudest[!s.tune];
            most = SDL_max(most, SDL_max(fabsf(v[0] * s.left), fabsf(v[1] * s.right)));
            s.pos += (double)b.rate * s.pitch / 48000;
            i++;
        }
        s.left = l, s.right = r;
    }
}
// In the first game every child in a crowd has footsteps almost as loud as Harry's voice, and they add up. What is louder
// than somebody speaking is held back, two thirds of what it is too much; quickly, and it is let go slowly.
static void level(float *b, int frames) {
    static float power, gain = 1;
    const float speech = .1f * .1f;
    for (int i = 0; i < frames; i++, b += 2) {
        float now = (b[0] * b[0] + b[1] * b[1]) / 2;
        power += (now - power) * (now > power ? 1 / 480.f : 1 / 16800.f); // 10 and 350 ms
        if (i % 32 == 0) gain = power > speech ? powf(power / speech, -1 / 3.f) : 1;
        b[0] *= gain, b[1] *= gain;
    }
}
void sound_mix(float *b, int frames) {
    memset(b, 0, frames * 8);
    mix(b, frames);
    if (HP == 1) level(b, frames);
    static int n;
    if ((n += frames) >= 48000 / 25) {
        for (int k : {0, 1}) heard[k][heard_at] = loudest[k], loudest[k] = 0;
        heard_at = (heard_at + 1) % HEARD, n = 0;
    }
    for (int i = 0; i < frames * 2; i++) {
        float &v = b[i];
        v = v > .8f ? .8f + .2f * tanhf((v - .8f) * 5) : v < -.8f ? -.8f + .2f * tanhf((v + .8f) * 5) : v;
    }
}
static void SDLCALL feed(void *, SDL_AudioStream *st, int more, int) {
    static std::vector<float> b;
    int frames = more / 8;
    if (frames <= 0) return;
    b.resize(frames * 2);
    sound_mix(b.data(), frames);
    SDL_PutAudioStreamData(st, b.data(), frames * 8);
}
static void start() {
    if (out) return;
    for (int p = 0; p <= 256; p++) {
        float sum = 0;
        for (int t = 0; t < TAPS; t++) {
            double x = t - TAPS / 2 + 1 - p / 256.0, w = .5 + .5 * cos(M_PI * x / (TAPS / 2.0));
            sum += filter[p][t] = (float)((fabs(x) < 1e-9 ? 1 : sin(M_PI * x) / (M_PI * x)) * w);
        }
        for (float &v : filter[p]) v /= sum;
    }
    if (filming()) return;
    if (hidden) SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy"); // tests are never heard. Not by setenv: SDL has read the environment by now
    SDL_AudioSpec spec = {SDL_AUDIO_F32, 2, 48000};
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO) || !(out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, nullptr)))
        return logf_("no sound: %s\n", SDL_GetError());
    logf_("sound goes to %s\n", SDL_GetCurrentAudioDriver());
    SDL_ResumeAudioStreamDevice(out);
}
static void set(Source &s, u32 what, const float *v) {
    switch (what) {
    case AL_PITCH: s.pitch = v[0]; break;
    case AL_GAIN: s.gain = v[0]; break;
    case AL_POSITION: memcpy(s.place, v, 12); break;
    case AL_REFERENCE: s.reference = v[0]; break;
    case AL_ROLLOFF: s.rolloff = v[0]; break;
    case AL_MAX_DISTANCE: s.farthest = v[0]; break;
    }
}
static std::map<u32, OggVorbis_File *> tunes;
FILE *host_file(u32 h);

#define L std::lock_guard g(mx)
void init_sound() {
    CDECL("alcOpenDevice", (u32) -> u32 { return start(), 1; });
    CDECL("alcCreateContext", (u32, u32) -> u32 { return 1; });
    CDECL("alcMakeContextCurrent", (u32) -> u32 { return 1; });
    CDECL("alcDestroyContext", (u32) -> u32 { return 0; });
    CDECL("alcCloseDevice", (u32) -> u32 { return 0; });
    CDECL("alGetError", () -> u32 { return 0; });
    CDECL("alDistanceModel", (u32) {});
    CDECL("alDopplerFactor", (float) {});
    CDECL("alListenerfv", (u32 what, u32 p) {
        L;
        if (what == AL_POSITION) memcpy(ear, &M8(p), 12);
        if (what == AL_ORIENTATION) memcpy(facing, &M8(p), 24);
        if (what == AL_GAIN) master = F32(p);
    });
    CDECL("alGenBuffers", (u32 n, u32 p) {
        L;
        for (u32 i = 0; i < n; i++) M32(p + 4 * i) = next_id, buffers[next_id++];
    });
    CDECL("alDeleteBuffers", (u32 n, u32 p) {
        L;
        for (u32 i = 0; i < n; i++) buffers.erase(M32(p + 4 * i));
    });
    CDECL("alBufferData", (u32 id, u32 format, u32 data, u32 size, u32 rate) {
        L;
        Buffer &b = buffers[id];
        b.channels = format >= 0x1102 ? 2 : 1, b.bits = format & 1 ? 16 : 8, b.rate = rate;
        u32 n = size / (b.bits / 8);
        b.pcm.resize(n);
        for (u32 i = 0; i < n; i++) b.pcm[i] = b.bits == 16 ? (s16)M16(data + 2 * i) / 32768.f : (M8(data + i) - 128) / 128.f;
    });
    CDECL("alGetBufferi", (u32 id, u32 what, u32 p) {
        L;
        Buffer &b = buffers[id];
        M32(p) = what == AL_FREQUENCY ? b.rate : what == AL_BITS ? b.bits : what == AL_CHANNELS ? b.channels : what == AL_SIZE ? (u32)b.pcm.size() * b.bits / 8 : 0;
    });
    CDECL("alGenSources", (u32 n, u32 p) {
        L;
        for (u32 i = 0; i < n; i++) M32(p + 4 * i) = next_id, sources[next_id++];
    });
    CDECL("alDeleteSources", (u32 n, u32 p) {
        L;
        for (u32 i = 0; i < n; i++) sources.erase(M32(p + 4 * i));
    });
    CDECL("alSourcef", (u32 id, u32 what, float v) {
        L;
        set(sources[id], what, &v);
    });
    CDECL("alSourcefv", (u32 id, u32 what, u32 p) {
        L;
        float v[3];
        memcpy(v, &M8(p), 12);
        set(sources[id], what, v);
    });
    CDECL("alSourcei", (u32 id, u32 what, u32 v) {
        L;
        Source &s = sources[id];
        if (what == AL_LOOPING) s.loop = v;
        if (what == AL_RELATIVE) s.relative = v;
        if (what == AL_BUFFER) {
            s.queue.clear(), s.at = 0, s.pos = 0, s.again = s.tune = false;
            if (v) s.queue.push_back(v);
        }
    });
    CDECL("alGetSourcei", (u32 id, u32 what, u32 p) {
        L;
        Source &s = sources[id];
        M32(p) = what == AL_STATE ? s.state : what == AL_QUEUED ? (u32)s.queue.size() : what == AL_PROCESSED ? s.state == AL_STOPPED ? (u32)s.queue.size() : s.at
                 : what == AL_BUFFER ? s.at < s.queue.size() ? s.queue[s.at] : 0 : what == AL_LOOPING ? s.loop : 0;
    });
    CDECL("alSourcePlay", (u32 id) {
        L;
        Source &s = sources[id];
        if (s.state != AL_PAUSED) s.at = s.state == AL_STOPPED ? 0 : s.at, s.pos = 0, loudness(s, s.left, s.right);
        s.state = AL_PLAYING;
    });
    CDECL("alSourceStop", (u32 id) {
        L;
        sources[id].state = AL_STOPPED;
    });
    CDECL("alSourcePause", (u32 id) {
        L;
        if (sources[id].state == AL_PLAYING) sources[id].state = AL_PAUSED;
    });
    CDECL("alSourceRewind", (u32 id) {
        L;
        sources[id].state = AL_INITIAL, sources[id].at = 0, sources[id].pos = 0;
    });
    CDECL("alSourceQueueBuffers", (u32 id, u32 n, u32 p) {
        L;
        for (u32 i = 0; i < n; i++) sources[id].queue.push_back(M32(p + 4 * i));
        sources[id].tune = sources[id].again, sources[id].again = true;
    });
    CDECL("alSourceUnqueueBuffers", (u32 id, u32 n, u32 p) {
        L;
        Source &s = sources[id];
        for (u32 i = 0; i < n && !s.queue.empty(); i++) {
            M32(p + 4 * i) = s.queue[0];
            s.queue.erase(s.queue.begin());
            if (s.at) s.at--;
        }
    });

    CDECL("ov_open", (u32 file, u32 vf, u32 start, u32 bytes) -> s32 {
        FILE *f = host_file(file);
        auto *t = new OggVorbis_File;
        if (static bool tell = getenv("COS_MUSIC"); tell && f) { // which pieces play, and when
            char path[1024] = "";
            fcntl(fileno(f), F_GETPATH, path);
            logf_("music %u ms: starts %s\n", ticks(), strrchr(path, '/') + 1);
        }
        if (int e = f ? ov_open_callbacks(f, t, start ? S(start) : nullptr, bytes, OV_CALLBACKS_NOCLOSE) : OV_EREAD) return delete t, e;
        tunes[vf] = t;
        return 0;
    });
    CDECL("ov_clear", (u32 vf) -> s32 {
        if (static bool tell = getenv("COS_MUSIC"); tell && tunes.count(vf)) logf_("music %u ms: one ends\n", ticks());
        if (auto i = tunes.find(vf); i != tunes.end()) ov_clear(i->second), delete i->second, tunes.erase(i);
        return 0;
    });
    CDECL("ov_read", (u32 vf, u32 to, s32 n, s32 big, s32 word, s32 sign, u32 stream) -> s32 {
        if (!tunes.count(vf)) return OV_EINVAL;
        int s = 0;
        long k = ov_read(tunes[vf], S(to), n, big, word, sign, &s);
        if (stream) M32(stream) = s;
        return (s32)k;
    });
    CDECL("ov_info", (u32 vf, s32 link) -> u32 {
        if (!tunes.count(vf)) return 0;
        static u32 at = gmalloc(32);
        vorbis_info *i = ov_info(tunes[vf], link);
        u32 v[] = {(u32)i->version, (u32)i->channels, (u32)i->rate, (u32)i->bitrate_upper, (u32)i->bitrate_nominal, (u32)i->bitrate_lower, 0, 0};
        return memcpy(&M8(at), v, 32), at;
    });
    CDECL("ov_pcm_total", (u32 vf, s32 link) -> s64 { return tunes.count(vf) ? ov_pcm_total(tunes[vf], link) : 0; });
    CDECL("ov_time_total", (u32 vf, s32 link) -> double { return tunes.count(vf) ? ov_time_total(tunes[vf], link) : 0; });
    CDECL("ov_time_seek", (u32 vf, double t) -> s32 { return tunes.count(vf) ? ov_time_seek(tunes[vf], t) : OV_EINVAL; });
}
void sound_pause(bool pause) {
    static bool was;
    if (pause == was || !out) return;
    was = pause;
    pause ? SDL_PauseAudioStreamDevice(out) : SDL_ResumeAudioStreamDevice(out);
}

// --- the contents of a sound ---
// The engine can leave them in their file until they are wanted, and fetches them itself. But it did so only for servers, where nobody hears
// anything. A level has hundreds of sounds, and few are ever heard. The first game plays its music out of them even as the level goes, so there
// they must be whole.
void snd_read(Ctx *c) {
    if constexpr (HP == 1) return snd_read_game(c);
    static u32 lazy = export_addr("Core", "?GLazyLoad@@3HA");
    u32 was = M32(lazy), lips = c->r[ECX] + 0x44;
    M32(lazy) = 1;
    snd_read_game(c);
    M32(lazy) = was;
    // how the mouth moves is small, and read without asking: fetched now, and then as if it had never been left behind
    if (u32 file = M32(lips + 4); file && (s32)M32(lips + 8) > 0) {
        guest_call(M32(M32(lips)), {}, lips);              // Load
        guest_call(M32(M32(file) + 15 * 4), {lips}, file); // DetachLazyLoader
    }
}

// --- the older game: the mixer inside Galaxy.dll ---
// The engine's half of that library decides what is heard, how loud and from where. It asks these few for the rest.
struct Voice {
    u32 source, sample;
    bool stream = false, over = false;
};
static std::map<u32, Voice> voices;
struct Sample {
    u32 buffer;
    bool stream;
};
static std::map<u32, Sample> samples;
static u32 more; // the engine's function that hands over the next piece of a long one: voice, where to, bytes
static float effects = 1;
enum { S_Rate = 0x3c, V_Side = 0x16 }; // what the engine itself reads and writes
REPLACE_C(glx_nothing, ()->u32 { return 0; })
REPLACE_C(glx_voices, (u32 n)->u32 { return n; })
REPLACE_C(glx_callback, (u32 f)->u32 { return more = f, start(), 0; })
REPLACE_C(glx_volume, (u32 v, u32)->u32 { return effects = v * v / 16384.f, 0; }) // twice, as the original's mixer did
REPLACE_C(glx_info, (u32 version, u32 driver)->u32 {
    static u32 us = gwide("our own mixer");
    return M32(version) = M32(driver) = us, 0;
})
REPLACE_C(glx_load, (u32 file, u32 how)->u32 { // a WAV in memory; of a long one only its head
    u32 p = M32(file + 8), end = p + M32(file + 12), at = p + 12, data = 0, bytes = 0;
    if (memcmp(&M8(p), "RIFF", 4)) return 0;
    Buffer b;
    for (; at + 8 <= end; at += 8 + (M32(at + 4) + 1 & ~1)) {
        u32 n = M32(at + 4), in = at + 8;
        if (!memcmp(&M8(at), "fmt ", 4)) {
            b.channels = M16(in + 2), b.rate = M32(in + 4), b.bits = M16(in + 14);
            if (M16(in) != 1) logf_("sound: unknown format %d\n", M16(in));
        } else if (!memcmp(&M8(at), "smpl", 4) && n >= 60 && M32(in + 28)) b.from = M32(in + 44), b.to = M32(in + 48) + 1;
        else if (!memcmp(&M8(at), "data", 4)) data = in, bytes = SDL_min(n, end - in);
    }
    bool stream = how & 8;
    u32 n = stream ? 0 : bytes / (b.bits / 8);
    b.pcm.resize(n);
    for (u32 i = 0; i < n; i++) b.pcm[i] = b.bits == 16 ? (s16)M16(data + 2 * i) / 32768.f : (M8(data + i) - 128) / 128.f;
    if (b.to > (int)n / b.channels) b.to = n / b.channels;
    u32 s = gmalloc(0x48);
    M32(s) = 0x504d4153, M32(s + S_Rate) = b.rate;
    L;
    samples[s] = {next_id, stream}, buffers[next_id++] = std::move(b);
    return s;
})
static void drop(u32 v) {
    auto i = voices.find(v);
    if (i == voices.end()) return;
    L;
    Source &s = sources[i->second.source];
    if (i->second.stream)
        for (u32 b : s.queue) buffers.erase(b);
    sources.erase(i->second.source), voices.erase(i), gfree(v);
}
REPLACE_C(glx_unload, (u32 s)->u32 {
    std::vector<u32> gone;
    for (auto &[v, x] : voices)
        if (x.sample == s) gone.push_back(v);
    for (u32 v : gone) drop(v);
    L;
    if (samples.count(s)) buffers.erase(samples[s].buffer), samples.erase(s), gfree(s);
    return 0;
})
static void set_voice(u32 v, s32 rate, s32 loud, s32 side) {
    L;
    Voice &x = voices[v];
    Source &s = sources[x.source];
    if (rate > 0) s.pitch = (float)rate / buffers[samples[x.sample].buffer].rate;
    if (loud >= 0) s.gain = loud / 32767.f * (s.tune ? .8f : effects); // the other slider is for effects only
    if (side >= 0) s.side = side > 0x8000 ? 0 : (side - 0x4000) / 16384.f * .8f; // beyond: behind
}
static void feed_voice(u32 v) { // a second and a half ahead, so that a level can load meanwhile
    Voice &x = voices[v];
    if (!x.stream || x.over || !more) return;
    Buffer like;
    float ahead = 0;
    {
        L;
        like = buffers[samples[x.sample].buffer];
        Source &s = sources[x.source];
        while (s.at > 1) buffers.erase(s.queue[0]), s.queue.erase(s.queue.begin()), s.at--;
        for (u32 i = s.at; i < s.queue.size(); i++) ahead += (float)buffers[s.queue[i]].pcm.size() / like.channels / like.rate;
    }
    const u32 frames = like.rate / 4, bytes = frames * like.channels * like.bits / 8;
    static u32 room = gmalloc(1 << 18);
    for (int k = 0; k < 3 && ahead < 1.5f && !x.over; k++, ahead += .25f) {
        u32 got = guest_call(more, {v, room, bytes});
        x.over = (s32)got < (s32)bytes;
        if ((s32)got <= 0) break;
        Buffer b = like;
        b.pcm.resize(got / (b.bits / 8));
        for (u32 i = 0; i < b.pcm.size(); i++) b.pcm[i] = b.bits == 16 ? (s16)M16(room + 2 * i) / 32768.f : (M8(room + i) - 128) / 128.f;
        L;
        sources[x.source].queue.push_back(next_id), buffers[next_id++] = std::move(b);
    }
    L;
    Source &s = sources[x.source];
    if (s.state == AL_INITIAL && !s.queue.empty()) loudness(s, s.left, s.right), s.state = AL_PLAYING;
}
REPLACE_C(glx_start, (u32, u32 sample, s32 rate, s32 loud, s32 side, u32 first)->u32 {
    if (!samples.count(sample)) return 0;
    u32 v = gmalloc(0xa0);
    {
        L;
        Sample &x = samples[sample];
        voices[v] = {next_id, sample, x.stream};
        Source &s = sources[next_id++];
        s.flat = true, s.tune = side < 0;
        if (!x.stream) s.queue = {x.buffer}, s.loop = buffers[x.buffer].to > 0;
    }
    set_voice(v, rate, loud, side < 0 ? 0x4000 : side);
    L;
    if (static bool tell = getenv("COS_VOICES"); tell) { // for tests: what starts, and how loud
        const auto &pcm = buffers[samples[sample].buffer].pcm;
        float sum = 0, peak = 0;
        for (float x : pcm) sum += x * x, peak = SDL_max(peak, fabsf(x));
        logf_("voice %u ms: loud %d side %d rate %d stream %d, %.2f s, rms %.3f peak %.3f\n", ticks(), loud, side, rate, samples[sample].stream, pcm.size() / (float)SDL_max(1, buffers[samples[sample].buffer].channels) / SDL_max(1, buffers[samples[sample].buffer].rate), pcm.empty() ? 0 : sqrtf(sum / pcm.size()), peak);
    }
    if (Source &s = sources[voices[v].source]; !samples[sample].stream) loudness(s, s.left, s.right), s.state = AL_PLAYING;
    return v;
})
REPLACE_C(glx_control, (u32 v, s32 rate, s32 loud, s32 side)->u32 {
    if (voices.count(v)) set_voice(v, rate, loud, side), feed_voice(v);
    return 0;
})
REPLACE_C(glx_voice, (u32 v, u32 what, u32, u32)->u32 { // 2: does it still play
    if (what != 2 || !voices.count(v)) return 0;
    Voice &x = voices[v];
    L;
    int state = sources[x.source].state;
    return state == AL_PLAYING || (state == AL_INITIAL && !x.over) || (x.stream && !x.over);
})
REPLACE_C(glx_stop, (u32 v)->u32 { return drop(v), 0; })
