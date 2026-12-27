// The game itself is in build/ipad/libchamber.a; its main() comes from src/main.cpp by way of SDL.
int SDL_main(int, char **);
int (*const chamber_entry)(int, char **) = SDL_main; // so that the linker looks for it
