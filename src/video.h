#pragma once
#include <SDL3/SDL.h>
extern SDL_Window *window; // the one real window
extern bool hidden;        // for tests: nothing on the screen, no sound
void make_window(int w, int h);
void sound_ready(); // before anything is opened to play on
extern int width, height;          // the game's own picture: 480 lines
void check_shape();                // call it often: follows the window
void keep_beat(bool now = false); // with the screen the window is on
void screenshot(const char *path); // at the end of the next picture
void console(const char *command); // as if typed into the engine's console
struct View {
    bool on = false;
    float at[3] = {};
    int turn[3] = {}; // up, around, tilt; 65536 is a whole turn
    float angle = 0;
};
extern View view;
void original_look(bool on);
extern bool old_look;
// film.cpp
bool filming();
enum { HEARD = 40 };
extern float heard[2][HEARD]; // sound.cpp: how loud music and the rest were, 25 times a second
extern int heard_at;
extern float step_seconds; // how long this step of the game is
u64 film_clock();
void take(const char *name); // null ends it
void film_picture(int w, int h);
void film_sound();
void to_picture(float &x, float &y);
extern bool in_corner;
extern float inset_left, inset_right, nudge_y; // nudge: what is drawn now moves down this far
bool skipping();       // the scene is run to its end as fast as it goes
float since_skip();    // seconds since that began; negative: since it ended, or long ago
bool film_borders();    // the game has its borders for scenes in the picture
bool game_menu_open(); // the game's own book of menus
bool pad_used(); // the last thing touched was a controller
bool pointer(float &x, float &y); // where the mouse points in the picture; false: nobody uses one
bool shopping();       // someone offers something: yes or no
bool flying();         // on a broom or in the car
bool dueling();
bool learning();       // a spell lesson: arrows follow the shape
extern float lens, last_angle; // the player's wish; how wide the last picture was, in degrees
