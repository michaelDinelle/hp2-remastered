// Drawing on top of the game's picture, in its own art. Units: 480 lines, `width` across; x and y from the top left.
#pragma once
#include "rt.h"
struct Picture {
    unsigned id = 0;
    int w = 0, h = 0;
};
const Picture &picture(const char *name);     // from the game: "HP2_Menu.Icons.HP2Options"
Picture make_picture(const void *rgba, int w, int h, bool sharp = false);
void drop_picture(Picture &p);
enum { LEFT, CENTER, RIGHT };
enum { BOOK, BOLD, ITALIC, TITLE };           // styles of letters
typedef u32 Color;                            // 0xRRGGBBAA
void ui_onto(unsigned fbo, int x, int y, int w, int h); // where it all goes: the window itself, at its full sharpness
float ui_fineness();                                       // points there for each of our units
void ui_begin();
void ui_fire(const char *name, float x, float y, float w, float h); // one of the game's living textures
void ui_add(bool on); // light added to what is there: black is clear
void ui_end();
void ui_show(unsigned to, int x, int y, int w, int h, int all_w, int all_h, float bright); // the finished picture, in the window; bright: 0.5 is as the game drew it
void ui_picture(const Picture &p, float x, float y, float w, float h, Color c = 0xffffffff, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1);
void ui_rect(float x, float y, float w, float h, Color top, Color bottom);
static inline void ui_rect(float x, float y, float w, float h, Color c) { ui_rect(x, y, w, h, c, c); }
float ui_text(const std::string &s, float size, float x, float y, int align = LEFT, Color top = 0xffffffff, Color bottom = 0, int style = BOOK); // y: base line; returns the width
float text_width(const std::string &s, float size, int style = BOOK);
std::vector<std::string> wrap(const std::string &s, float size, float w, int style = BOOK);
void ui_frame(float x, float y, float w, float h, float alpha = 1, bool blue = false); // the game's gold wood with night sky, or blue paper, inside
void ui_clip(float x = 0, float y = 0, float w = 0, float h = 0); // only inside this; nothing: everywhere again
void ui_world(float x, float y, float w, float h, float u0 = 0, float v0 = 0, float u1 = 1, float v1 = 1); // the game itself, small, as it looks now, or a part of it
void ui_blur(float amount);                   // the game's picture behind everything goes soft and dark

// letters.mm
bool draw_letters(const std::string &s, int style, float px, std::vector<u32> &rgba, int &w, int &h, float &advance, float &ascent);
struct Cell { // a letter in one of the game's fonts
    int x, y, w, h;
};
bool sharpen_page(const std::vector<u32> &px, int w, int h, int first, const std::vector<Cell> &cells, int by, bool sans, std::vector<u32> &out);
