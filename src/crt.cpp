// MSVCRT.dll: the C library, with 16-bit text.
#include "rt.h"
#include "pack.h"
#include <algorithm>
#include <map>
#include <sys/stat.h>
#include <time.h>

typedef char16_t w16;
static inline w16 *W(u32 a) { return a ? (w16 *)&M8(a) : nullptr; }
u32 wlen(u32 a) {
    u32 n = 0;
    while (M16(a + 2 * n)) n++;
    return n;
}
std::string utf8(u32 a) {
    std::string o;
    if (!a) return o;
    for (; M16(a); a += 2) {
        u32 v = M16(a);
        if (v >= 0xd800 && v < 0xdc00 && M16(a + 2)) v = 0x10000 + ((v & 0x3ff) << 10 | (M16(a + 2) & 0x3ff)), a += 2;
        if (v < 0x80)
            o += (char)v;
        else if (v < 0x800)
            o += (char)(0xc0 | v >> 6), o += (char)(0x80 | (v & 63));
        else if (v < 0x10000)
            o += (char)(0xe0 | v >> 12), o += (char)(0x80 | (v >> 6 & 63)), o += (char)(0x80 | (v & 63));
        else
            o += (char)(0xf0 | v >> 18), o += (char)(0x80 | (v >> 12 & 63)), o += (char)(0x80 | (v >> 6 & 63)),
                o += (char)(0x80 | (v & 63));
    }
    return o;
}
std::u16string utf16(const std::string &s) {
    std::u16string o;
    for (size_t i = 0; i < s.size();) {
        u8 b = s[i];
        int n = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
        u32 v = n == 1 ? b : b & (0xff >> (n + 1));
        for (int k = 1; k < n && i + k < s.size(); k++) v = v << 6 | (s[i + k] & 63);
        i += n;
        if (v < 0x10000)
            o += (char16_t)v;
        else
            o += (char16_t)(0xd800 + (v - 0x10000 >> 10)), o += (char16_t)(0xdc00 + (v - 0x10000 & 0x3ff));
    }
    return o;
}
u32 gwide(const std::string &s) {
    std::u16string w = utf16(s);
    u32 p = gmalloc((u32)w.size() * 2 + 2);
    memcpy(&M8(p), w.data(), w.size() * 2);
    return p;
}
void put_wide(u32 to, u32 size, const std::string &s) {
    if (!size) return;
    std::u16string w = utf16(s).substr(0, size - 1);
    memcpy(&M8(to), w.data(), w.size() * 2);
    M16(to + 2 * (u32)w.size()) = 0;
}
std::u16string format_wide(u32 f, u32 a) {
    std::u16string o;
    for (; M16(f); f += 2) {
        if (M16(f) != '%') {
            o += (w16)M16(f);
            continue;
        }
        std::string spec = "%";
        int size = 0; // 1: h, 2: l, 3: I64
        for (f += 2;; f += 2) {
            u16 k = M16(f);
            if (k == '*')
                spec += std::to_string((s32)M32(a)), a += 4;
            else if (k && k < 128 && strchr("-+ #0123456789.", k))
                spec += (char)k;
            else if (k == 'h')
                size = 1;
            else if (k == 'l' || k == 'w')
                size = 2;
            else if (k == 'I' && M16(f + 2) == '6')
                size = 3, f += 4;
            else
                break;
        }
        char b[512];
        u16 k = M16(f);
        switch (k) {
        case 0: return o;
        case '%': o += '%'; break;
        case 'c':
        case 'C': o += (w16)M32(a), a += 4; break;
        case 's':
        case 'S': {
            u32 p = M32(a);
            a += 4;
            bool narrow = size == 1 || (k == 'S' && size != 2);
            std::u16string s;
            size_t dot = spec.find('.'), most = dot == spec.npos ? ~0ull : strtoul(spec.c_str() + dot + 1, 0, 10);
            if (!p) s = u"(null)";
            for (u32 i = 0; p && i < most; i++) {
                u16 x = narrow ? M8(p + i) : M16(p + 2 * i);
                if (!x) break;
                s += (w16)x;
            }
            int width = atoi(spec.c_str() + 1);
            size_t pad = abs(width) > (int)s.size() ? abs(width) - s.size() : 0;
            if (width < 0) s.append(pad, u' ');
            else s.insert(0, pad, u' ');
            o += s;
            break;
        }
        case 'e':
        case 'E':
        case 'f':
        case 'g':
        case 'G':
            snprintf(b, sizeof b, (spec + (char)k).c_str(), F64(a));
            a += 8;
            for (char *p = b; *p; p++) o += (w16)*p;
            break;
        default:
            if (size == 3)
                snprintf(b, sizeof b, (spec + "ll" + (char)k).c_str(), M64(a)), a += 8;
            else {
                if (k == 'p') spec = "%08", k = 'X';
                u32 v = M32(a);
                if (size == 1) v = k == 'd' || k == 'i' ? (u32)(s16)v : (u16)v;
                snprintf(b, sizeof b, (spec + (char)k).c_str(), v), a += 4;
            }
            for (char *p = b; *p; p++) o += (w16)*p;
        }
    }
    return o;
}

static std::map<u32, FILE *> files;
static u32 open_file(const std::string &p, const std::string &mode) {
    std::string m = mode;
    if (m.find('b') == m.npos) m += 'b';
    FILE *f = m == "rb" ? open_packed(host_path(p).c_str()) : fopen(host_path(p).c_str(), m.c_str());
    if (!f) return 0;
    u32 h = gmalloc(32);
    files[h] = f;
    return h;
}
FILE *host_file(u32 h) { return files.count(h) ? files[h] : nullptr; }
static int fold(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int compare(u32 a, u32 b, u32 n, bool any) {
    for (u32 i = 0; i < n; i++) {
        int x = M16(a + 2 * i), y = M16(b + 2 * i);
        if (any) x = fold(x), y = fold(y);
        if (x != y) return x < y ? -1 : 1;
        if (!x) break;
    }
    return 0;
}
static u32 put_stat(const std::string &p, u32 to) {
    struct stat s;
    if (stat(host_path(p).c_str(), &s)) return -1;
    memset(&M8(to), 0, 36);
    M16(to + 6) = S_ISDIR(s.st_mode) ? 0x41ff : 0x81ff;
    M16(to + 8) = 1;
    M32(to + 20) = (u32)size_packed(host_path(p).c_str(), s.st_size);
    M32(to + 24) = M32(to + 28) = M32(to + 32) = (u32)s.st_mtime;
    return 0;
}
static tm from_guest(u32 p) {
    tm t = {};
    t.tm_sec = M32(p), t.tm_min = M32(p + 4), t.tm_hour = M32(p + 8), t.tm_mday = M32(p + 12), t.tm_mon = M32(p + 16);
    t.tm_year = M32(p + 20), t.tm_wday = M32(p + 24), t.tm_yday = M32(p + 28), t.tm_isdst = M32(p + 32);
    return t;
}
static u32 seed = 1;

void init_crt() {
    CDECL("malloc", (u32 n) { return gmalloc(n); });
    CDECL("free", (u32 p) { gfree(p); });
    CDECL("realloc", (u32 p, u32 n) { return grealloc(p, n); });
    CDECL("memcpy", (u32 d, u32 s, u32 n) { return memmove(&M8(d), &M8(s), n), d; });
    CDECL("memset", (u32 d, u32 v, u32 n) { return memset(&M8(d), v, n), d; });
    CDECL("memcmp", (u32 a, u32 b, u32 n) { return memcmp(&M8(a), &M8(b), n); });
    static auto narrow = [](u32 to, u32 fmt, u32 args) -> u32 { // through the wide one: the rules are the same
        u32 f = gwide(S(fmt));
        for (u32 p = f; M16(p); p += 2) // but there %s means a narrow string
            if (M16(p) == '%') {
                do p += 2;
                while (M16(p) && !isalpha(M16(p)) && M16(p) != '%');
                if (M16(p) == 's') M16(p) = 'S';
            }
        std::string s;
        for (char16_t c : format_wide(f, args)) s += (char)c;
        gfree(f);
        return strcpy(S(to), s.c_str()), (u32)s.size();
    };
    CDECL("vsprintf", (u32 to, u32 fmt, u32 args) { return narrow(to, fmt, args); });
    reg("sprintf", [](Ctx *c) { u32 sp = c->r[ESP]; c->r[EAX] = narrow(M32(sp + 4), M32(sp + 8), sp + 12), c->r[ESP] += 4; });
    reg("printf", [](Ctx *c) { c->r[EAX] = 0, c->r[ESP] += 4; });
    CDECL("ftell", (u32 f) { return (u32)ftell(files[f]); });
    CDECL("memmove", (u32 d, u32 s, u32 n) { return memmove(&M8(d), &M8(s), n), d; });
    CDECL("wcslen", (u32 a) { return wlen(a); });
    CDECL("wcscpy", (u32 d, u32 s) { return memmove(&M8(d), &M8(s), 2 * wlen(s) + 2), d; });
    CDECL("wcscat", (u32 d, u32 s) { return memmove(&M8(d + 2 * wlen(d)), &M8(s), 2 * wlen(s) + 2), d; });
    CDECL("wcsncpy", (u32 d, u32 s, u32 n) {
        u32 i = 0;
        for (; i < n && M16(s + 2 * i); i++) M16(d + 2 * i) = M16(s + 2 * i);
        for (; i < n; i++) M16(d + 2 * i) = 0;
        return d;
    });
    CDECL("wcschr", (u32 s, u32 k) -> u32 {
        for (;; s += 2) {
            if (M16(s) == (u16)k) return s;
            if (!M16(s)) return 0;
        }
    });
    CDECL("wcsstr", (u32 s, u32 f) -> u32 {
        for (u32 n = wlen(f);; s += 2) {
            if (!compare(s, f, n, false)) return s;
            if (!M16(s)) return 0;
        }
    });
    CDECL("wcscmp", (u32 a, u32 b) { return compare(a, b, ~0u, false); });
    CDECL("wcsncmp", (u32 a, u32 b, u32 n) { return compare(a, b, n, false); });
    CDECL("_wcsicmp", (u32 a, u32 b) { return compare(a, b, ~0u, true); });
    CDECL("_wcsnicmp", (u32 a, u32 b, u32 n) { return compare(a, b, n, true); });
    CDECL("_wcsupr", (u32 a) {
        for (u32 p = a; M16(p); p += 2)
            if (M16(p) >= 'a' && M16(p) <= 'z') M16(p) -= 32;
        return a;
    });
    CDECL("wcstoul", (u32 s, u32 end, u32 base) -> u32 {
        std::string t;
        for (u32 i = 0; M16(s + 2 * i); i++) t += M16(s + 2 * i) < 128 ? (char)M16(s + 2 * i) : '?';
        char *e;
        u32 v = (u32)strtoll(t.c_str(), &e, base);
        if (end) M32(end) = s + 2 * (u32)(e - t.c_str());
        return v;
    });
    CDECL("_wtoi", (u32 s) { return (u32)strtoll(utf8(s).c_str(), nullptr, 10); });
    CDECL("atof", (u32 s) { return atof(S(s)); });
    CDECL("strncpy", (u32 d, u32 s, u32 n) { return strncpy(S(d), S(s), n), d; });
    CDECL("strncat", (u32 d, u32 s, u32 n) { return strncat(S(d), S(s), n), d; });
    CDECL("_vsnwprintf", (u32 to, u32 n, u32 fmt, u32 args) -> s32 {
        std::u16string s = format_wide(fmt, args);
        u32 k = (u32)std::min<size_t>(s.size(), n);
        memcpy(&M8(to), s.data(), 2 * k);
        if (s.size() < n) return M16(to + 2 * k) = 0, k;
        return s.size() == n ? (s32)n : -1;
    });
    CDECL("rand", () -> u32 { return (seed = seed * 214013 + 2531011) >> 16 & 0x7fff; });
    CDECL("srand", (u32 s) { seed = s; });
    CDECL("floor", (double x) { return floor(x); });
    CDECL("ceil", (double x) { return ceil(x); });
    CDECL("_isnan", (double x) -> u32 { return x != x; });
    reg("_ftol", [](Ctx *c) {
        double x = fpop(c);
        s64 v = x >= -9223372036854775808.0 && x < 9223372036854775808.0 ? (s64)x : INT64_MIN;
        c->r[EAX] = (u32)v, c->r[EDX] = (u32)(v >> 32), c->r[ESP] += 4;
    });
    reg("_CIpow", [](Ctx *c) { double y = fpop(c), x = fpop(c); fpush(c, pow(x, y)), c->r[ESP] += 4; });
    reg("_CIfmod", [](Ctx *c) { double y = fpop(c), x = fpop(c); fpush(c, fmod(x, y)), c->r[ESP] += 4; });
    reg("_CIacos", [](Ctx *c) { fpush(c, acos(fpop(c))), c->r[ESP] += 4; });
    reg("_CIasin", [](Ctx *c) { fpush(c, asin(fpop(c))), c->r[ESP] += 4; });
    CDECL("_controlfp", (u32 v, u32 mask) -> u32 { return 0x9001f; });
    CDECL("time", (u32 p) -> u32 {
        u32 t = (u32)time(nullptr);
        if (p) M32(p) = t;
        return t;
    });
    CDECL("difftime", (u32 a, u32 b) { return (double)a - b; });
    CDECL("mktime", (u32 p) -> u32 {
        tm t = from_guest(p);
        return (u32)mktime(&t);
    });
    CDECL("gmtime", (u32 p) -> u32 {
        static u32 at = gmalloc(36);
        time_t v = M32(p);
        tm t = *gmtime(&v);
        int f[] = {t.tm_sec, t.tm_min, t.tm_hour, t.tm_mday, t.tm_mon, t.tm_year, t.tm_wday, t.tm_yday, t.tm_isdst};
        return memcpy(&M8(at), f, 36), at;
    });
    auto stamp = [](const char *f) {
        time_t t = time(nullptr);
        char b[32];
        strftime(b, 32, f, localtime(&t));
        return std::string(b);
    };
    CDECL("_wstrdate", (u32 p) { return put_wide(p, 9, "12/31/02"), p; });
    CDECL("_wstrtime", (u32 p) { return put_wide(p, 9, "12:00:00"), p; });
    CDECL("_strdate", (u32 p) { return strcpy(S(p), "12/31/02"), p; });
    CDECL("_strtime", (u32 p) { return strcpy(S(p), "12:00:00"), p; });
    CDECL("_putenv", (u32) -> u32 { return 0; });
    CDECL("_wfopen", (u32 p, u32 m) { return open_file(utf8(p), utf8(m)); });
    CDECL("fopen", (u32 p, u32 m) { return open_file(S(p), S(m)); });
    CDECL("fclose", (u32 f) -> u32 { return fclose(files[f]), files.erase(f), gfree(f), 0; });
    CDECL("fread", (u32 p, u32 z, u32 n, u32 f) { return (u32)fread(&M8(p), z, n, files[f]); });
    CDECL("fwrite", (u32 p, u32 z, u32 n, u32 f) { return (u32)fwrite(&M8(p), z, n, files[f]); });
    CDECL("fseek", (u32 f, s32 at, u32 how) { return (u32)fseek(files[f], at, how); });
    CDECL("fgetpos", (u32 f, u32 p) -> u32 { return M64(p) = ftell(files[f]), 0; });
    CDECL("_wstat", (u32 p, u32 to) { return put_stat(utf8(p), to); });
    CDECL("_stat", (u32 p, u32 to) { return put_stat(S(p), to); });
    CDECL("qsort", (u32 base, u32 n, u32 z, u32 cmp) {
        if (n < 2) return;
        u32 copy = gmalloc(n * z);
        memcpy(&M8(copy), &M8(base), n * z);
        std::vector<u32> at(n);
        for (u32 i = 0; i < n; i++) at[i] = copy + i * z;
        std::stable_sort(at.begin(), at.end(), [&](u32 a, u32 b) { return (s32)guest_call(cmp, {a, b}) < 0; });
        for (u32 i = 0; i < n; i++) memcpy(&M8(base + i * z), &M8(at[i]), z);
        gfree(copy);
    });
    CDECL("_onexit", (u32 f) { return f; });
    CDECL("__dllonexit", (u32 f, u32, u32) { return f; });
    CDECL("_initterm", (u32 a, u32 b) {
        for (; a < b; a += 4)
            if (M32(a)) guest_call(M32(a), {});
    });
}
