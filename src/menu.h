// Our own menus: the start of the game, loading, options.
#pragma once
#include "rt.h"
enum MenuKey { M_UP, M_DOWN, M_LEFT, M_RIGHT, M_OK, M_BACK, M_NEXT, M_PREV, M_DELETE };
void init_menu();
bool menu_open();
void menu_press(MenuKey k);
bool menu_grab(int vk);                 // while a key is being chosen for an action
void menu_pointer(float x, float y);    // in the units of ui.h
void menu_click(bool down);
void menu_wheel(float up);
void menu_scroll(float by);             // a finger moves the list
bool menu_slides();                     // the pointer is on a slider
std::string game_text(const char *file, const std::string &key); // launcher.cpp: from its own texts
void pictures_ahead();                  // in time for the first of these:
void menu_draw();                       // once per picture, after the game's own drawing
void open_start();                      // the title
bool at_start();                        // it is there, or on its way
void open_options();
void open_pause();                      // the first game's; the second has a page of its own
void open_load();
void open_leave();
void saved(const std::string &file);    // the game has just written a saved game
void remember_picture();                // a small copy of what is on the screen, for the next saved game
struct Settings {
    float lens = 1, bright = .5f, music = .7f, sound = .8f, speed = .5f;
    bool full = false, invert = false, center = true, quaff = true, subtitles = true, sync = true, old_look = false, shake = true, malfoid = false, broom = false;
    int difficulty = 1;
};
extern Settings settings;
void malfoid_tick();                        // who plays Malfoy: puts the setting into effect
void malfoid_stage(bool on, bool titled); // shows him or her, turning, before the camera
void window_is(bool whole); // full screen, or not any more
