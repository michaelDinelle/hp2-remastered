#pragma once
#include <SDL3/SDL.h>
extern SDL_Window *window; // the one real window
extern bool hidden;        // for tests: nothing on the screen, no sound
void make_window(int w, int h);
void window_size(int &w, int &h); // in the game's pixels
void screenshot(const char *path); // at the end of the next picture
void console(const char *command); // as if typed into the engine's console
