# For agents

This project turns the player's own disc of Harry Potter and the Chamber of Secrets (PC, 2002) into a native app. Nothing of the game is, or may ever be, in the repository.

## Someone hands you the game

```bash
./remaster "/path/to/disc.iso"   # a drive or an installed folder will do as well; less than a minute
./remaster --for simulator       # or ipad: needs Xcode, and an Apple Account in it
./remaster --check               # afterwards the finished game opens every level, unseen
```

- If a tool is missing it stops and says how to install it. Ask before you install anything.
- It accepts one edition of the engine's libraries. Do not work around that: names and offsets in `src` belong to it.
- `Game.exe` is copy-protected. It is not read, and must not be.
- For an iPad: ask first, and never while they are playing.

## Someone wants a change

Read [docs/how-it-works.md](docs/how-it-works.md), then the file it names.

- `./remaster --program` builds only `build/mac/chamber`; `./run.sh SECONDS MAP.unr` runs it unseen and silent.
- `python3 tools/uc.py build/game/System build/uc Core Engine UWindow HGame` writes out the game's scripts, to read. Most answers are there.
- `COS_SCRIPT=file` gives a run its input: `milliseconds command`, all of them in `script()` in `src/user.cpp`. `chapter GSTATE070 Grounds_hub.unr` goes to a place *as the story does*; opening a map by itself shows the end of the story, with Harry in disguise.
- `tests/levels.py` opens all levels, `tests/story.py` plays roughly through every chapter, `tests/saves.py` saves and continues, `tests/menus.py` wanders through the menus and must find its way back. At most two games at a time, never with a window or sound.
- The player's saved games lie in `~/Library/Application Support/Chamber of Secrets`. Test with `COS_HOME` elsewhere.
- A hook on a script function must call `go()`, or the script never moves on.
