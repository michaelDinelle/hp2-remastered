// The game itself is in build/ipad/libgame.a; its main() comes from src/main.cpp by way of SDL.
int SDL_main(int, char **);
int (*const game_entry)(int, char **) = SDL_main; // so that the linker looks for it
