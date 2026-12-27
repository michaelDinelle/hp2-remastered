// Letters, from the typefaces of the system: for our own menus, and to redraw the game's fonts of 2002 at today's size.
#include "ui.h"
#import <CoreGraphics/CoreGraphics.h>
#import <CoreText/CoreText.h>
#import <Foundation/Foundation.h>
#include <algorithm>
#include <map>
#include <vector>

static CTFontRef font(int style, float px) {
    static std::map<std::pair<int, int>, CTFontRef> made;
    auto [i, fresh] = made.try_emplace({style, (int)(px * 8)}, nullptr);
    if (fresh) {
        static const CFStringRef names[] = {CFSTR("TimesNewRomanPSMT"), CFSTR("TimesNewRomanPS-BoldMT"), CFSTR("TimesNewRomanPS-ItalicMT"), CFSTR("Cochin-Bold"), CFSTR("Verdana")};
        i->second = CTFontCreateWithName(names[style], px, nullptr);
    }
    return i->second;
}
bool draw_letters(const std::string &s, int style, float px, std::vector<u32> &out, int &w, int &h, float &advance, float &ascent) {
    @autoreleasepool {
        NSDictionary *a = @{(id)kCTFontAttributeName : (__bridge id)font(style, px), (id)kCTForegroundColorFromContextAttributeName : @YES};
        NSAttributedString *t = [[NSAttributedString alloc] initWithString:[NSString stringWithUTF8String:s.c_str()] ?: @"?" attributes:a];
        CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)t);
        CGFloat up, down, lead;
        advance = (float)CTLineGetTypographicBounds(line, &up, &down, &lead);
        int pad = (int)(px * .25f) + 2;
        w = (int)ceilf(advance) + 2 * pad, h = (int)ceil(up + down) + 2 * pad, ascent = (float)up + pad;
        out.assign(w * h, 0);
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
        CGContextRef c = CGBitmapContextCreate(out.data(), w, h, 8, w * 4, rgb, (uint32_t)kCGImageAlphaPremultipliedLast);
        CGContextSetRGBFillColor(c, 1, 1, 1, 1);
        CGContextSetTextPosition(c, pad, h - ascent);
        CTLineDraw(line, c);
        CGContextRelease(c), CGColorSpaceRelease(rgb), CFRelease(line);
        for (u32 &p : out) p |= 0xffffff; // white, with the shape in its transparency
        advance = (float)w - 2 * pad;
    }
    return true;
}

// Every letter of a page is drawn again into the box its old points filled, `by` times as fine.
bool sharpen_page(const std::vector<u32> &px, int w, int h, int first, const std::vector<Cell> &cells, int by, bool sans, std::vector<u32> &out) {
    auto ink = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && (px[y * w + x] >> 24) > 40 && (px[y * w + x] & 0xffffff); };
    struct Box {
        int l = 9999, t = 9999, r = -1, b = -1;
    };
    auto box = [&](const Cell &c) {
        Box o;
        for (int y = c.y; y < c.y + c.h; y++)
            for (int x = c.x; x < c.x + c.w; x++)
                if (ink(x, y)) o.l = std::min(o.l, x), o.r = std::max(o.r, x + 1), o.t = std::min(o.t, y), o.b = std::max(o.b, y + 1);
        return o;
    };
    CTFontRef f = font(sans ? 4 : BOOK, 100);
    auto path = [&](int code) -> CGPathRef {
        UniChar u = (UniChar)code;
        CGGlyph g;
        return CTFontGetGlyphsForCharacters(f, &u, &g, 1) && g ? CTFontCreatePathForGlyph(f, g, nullptr) : nullptr;
    };
    out.assign(w * by * h * by, 0);
    CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = CGBitmapContextCreate(out.data(), w * by, h * by, 8, w * by * 4, rgb, (uint32_t)kCGImageAlphaPremultipliedLast);
    CGContextSetRGBFillColor(c, 1, 1, 1, 1);
    // One scale and one base line for the whole font, from its capitals and figures: they all stand on the line.
    int drawn = 0;
    std::vector<double> scales, bases;
    for (int pass = 0; pass < 2 && scales.empty(); pass++)
        for (size_t i = 0; i < cells.size(); i++) {
            int code = first + (int)i;
            bool standing = pass ? code > 32 && strchr("bdhklitfn", code) : (code >= 'A' && code <= 'Z' && code != 'J' && code != 'Q') || (code >= '0' && code <= '9');
            Box o = box(cells[i]);
            CGPathRef p = standing && code < 128 && o.r >= 0 ? path(code) : nullptr;
            if (!p) continue;
            CGRect g = CGPathGetPathBoundingBox(p);
            scales.push_back((o.b - o.t) / g.size.height), bases.push_back(o.b - cells[i].y + g.origin.y * scales.back());
            CGPathRelease(p);
        }
    auto middle = [](std::vector<double> v) { return std::sort(v.begin(), v.end()), v.empty() ? 0 : v[v.size() / 2]; };
    static std::map<int, std::pair<double, double>> known; // by the height of its letters, for pages without any of those
    int tall = 0;
    for (const Cell &k : cells) tall = std::max(tall, k.h < 128 ? k.h : 0);
    double s = middle(scales), base = middle(bases);
    if (s > 0) known[tall] = {s, base};
    else if (known.count(tall)) s = known[tall].first, base = known[tall].second;
    else return CGContextRelease(c), CGColorSpaceRelease(rgb), false;
    for (size_t i = 0; i < cells.size(); i++) {
        const Cell &k = cells[i];
        if (k.w <= 0 || k.h <= 0 || k.w > 128 || k.h > 128) continue;
        Box o = box(k);
        if (o.r < 0) continue;
        CGPathRef p = path(first + (int)i);
        if (!p) return CGContextRelease(c), CGColorSpaceRelease(rgb), false; // a letter we do not have: keep the old page
        CGRect g = CGPathGetPathBoundingBox(p);
        if (g.size.width > 0 && g.size.height > 0) {
            double sx = std::clamp((o.r - o.l) / g.size.width, s * .92, s * 1.1), cx = (o.l + o.r) / 2.0;
            CGAffineTransform m = CGAffineTransformMake(sx * by, 0, 0, s * by, (cx - (g.origin.x + g.size.width / 2) * sx) * by, (h - k.y - base) * by);
            CGPathRef q = CGPathCreateCopyByTransformingPath(p, &m);
            CGContextSaveGState(c);
            CGContextClipToRect(c, CGRectMake(k.x * by, (h - k.y - k.h) * by, k.w * by, k.h * by));
            CGContextAddPath(c, q), CGContextFillPath(c);
            CGContextRestoreGState(c);
            CGPathRelease(q), drawn++;
        }
        CGPathRelease(p);
    }
    CGContextRelease(c), CGColorSpaceRelease(rgb);
    return drawn > 0; // color times transparency, as the game blends its highlighted pictures
}
