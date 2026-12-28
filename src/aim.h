// What Harry's wand is meant for, in both games: aim.cpp.
#pragma once
#include "script.h"
void init_aim();
bool aiming();                  // the wand is up
bool aim_line(float *to);       // where the wand points: at what it holds on to (true), or straight ahead in the picture
void aim_frame();               // once a picture: looks for things that answer to a spell
void aim_draw();                // the mark on what a tap would hit
bool aim_tap(float x, float y); // a finger touched the picture there: a spell for it, if it answers to one
void aim_let(bool tapped);      // the wand is let go; a tap was too short to find anything: it stays up until it has
void aim_moved();               // the hand moves the aim itself
bool on_picture(const float *p, float &x, float &y); // wide.cpp: where that place is in the picture just painted
bool play_way(float &x, float &y); // user.cpp: where the stick points; false: nobody holds it
bool looking();                 // touch.cpp: a finger turns the view
void first_turn(float around, float up); // degrees
