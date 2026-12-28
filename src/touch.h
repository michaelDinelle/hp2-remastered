// Fingers instead of keys: a fixed stick, a few medallions, looking around everywhere else.
#pragma once
#include <SDL3/SDL.h>
extern bool touch;               // this is a touch screen
void touch_event(const SDL_Event &e);
void touch_frame();              // every picture: where things are
void fingers_draw();             // in films: where the fingers are
void touch_draw();               // between ui_begin() and ui_end()
// what fingers do, from user.cpp
void play_key(int vk, bool on);
void tap_key(int vk);
void play_button(int which, bool on);
void play_look(float dx, float dy);
void play_stick(float x, float y); // to the right, ahead; 0 0: let go
void play_point(float x, float y); // the pointer, in the units of ui.h
void touch_room(float &above, float &below); // what the buttons take from above, and the stick from below; 0 without them
bool scene_on();                 // the game shows a scene that can be skipped
