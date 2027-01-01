# How it works

## From the disc to a program

`remaster.py` unpacks the disc, checks that the engine's libraries are the ones it knows, and calls `tools/recomp.py`. That reads Core, Engine, Fire, Render, Editor, Window, WinDrv, D3DDrv and ALAudio, 32,000 functions, and writes each as a C++ function that does the same to a small model of the old processor (`src/cpu.h`). Functions listed in `src/replaced.txt` are done by us instead, by their real names.

The game believes it has 4 GB of memory of its own, at a fixed distance in ours, so an address of 2002 is an address plus a constant.

## Standing in for 2002

| | |
|---|---|
| `src/kernel.cpp`, `crt.cpp`, `user.cpp` | Windows: files, threads, windows, keys, mouse |
| `src/throw.cpp` | C++ exceptions, as Microsoft laid them out |
| `src/render.cpp` | The graphics driver, in OpenGL 4.1 or ES 3. All light pictures lie on one sheet, so that walls of one kind are drawn together |
| `src/sound.cpp` | OpenAL and Ogg Vorbis |
| `src/launcher.cpp` | What `Game.exe` did: memory, settings, start, main loop; and the files in which levels remember what you did there |
| `src/quick.cpp` | Parts of the engine that do the same as before, but quicker: sorting what was just loaded, and marking what is still in use when a level goes. Both were checked against the engine's own, side by side in the same game |

## The remaster

The game's rules are written in UnrealScript, and those scripts still run as they are. `src/script.h` can read and set their variables, call their functions, and wrap them.

| | |
|---|---|
| `src/wide.cpp` | The lens, scenes without borders, what was glued to 640 points, the camera's body |
| `src/aim.cpp` | Finds what a spell is meant for: one tap instead of steering a cursor |
| `src/letters.mm` | The game's fonts, drawn again |
| `tools/skin.py` | The stone, the serpent and the golden frames of the menus, made from your copy |
| `src/pack.cpp`, `lib/blood` | The game's files at half their size and the same to the bit, unpacked while they are read: pictures, voices each in their own way. `art/ahead.txt` says what each level reads, so that it is ready in time; `tools/ahead.py` makes it from test runs. Made from [`blood`](https://github.com/michaelDinelle/kq8-remastered/tree/main/blood) in the King's Quest repository |
| `art/ahead.txt` | What each level reads, and where, so that all cores can start on it at once. Made by `tools/ahead.py` |
| `src/menu.cpp`, `ui.cpp` | Start menu, options, saved games, subtitles, the pointer; the butterfly beside the start menu is ours, all other art is the game's |
| `src/touch.cpp` | Fingers |
| `src/malfoid.cpp` | Someone else plays Malfoy. The insides of two models change places in memory, so that scripts and saved games notice nothing. Her face follows the mood each line is marked with |
| `art/malfoid.blood`, `tools/doll.py` | Her model, made with Bloodshot; and the packer that puts her on Draco's bones and paints her hair with strands of his, from your copy |
| `src/film.cpp` | Films for the page: every picture lasts exactly a sixtieth of a second, however long it takes |
