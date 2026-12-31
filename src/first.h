// What only the first game needs: first.cpp.
#pragma once
#include "script.h"
void init_first();
void first_view(u32 at, u32 turn); // where this picture is seen from: may be changed
void first_look(float dx, float dy); // the hand turns the view, in points of the mouse
void first_face(int yaw);
bool first_free();                 // the view and the way are the player's: no scene, no broom, no duel
bool tracing();                    // a spell lesson: the hand follows a shape
bool in_class();                   // all of the lesson
void trace_by(float dx, float dy);    // so far, in the picture's own units
void trace_at(float x, float y);
void lesson_tick();                // before every picture
void movers_arrive();              // so do platforms and doors that litter has stopped
bool story_open();                 // its story book: painted pages, read aloud
void story_next(bool all);         // the next page, or straight to the end
void first_skip();                 // run the scene to its end
// wide.cpp
float room_behind(u32 harry, u32 target, const float *d, u32 speed, float turning, float full);
float clear_way(u32 from, u32 to);
extern float eye[3];
void eye_axes(float *ahead, float *right, float *up);
void border_here(float how_far); // the borders of a scene, 0 to 1
void no_flat(bool on);           // nothing flat is painted now
void in_the_middle(Call &k);
void flat(float x, float y, float w, float h, u32 abgr);
extern std::string words[2];
