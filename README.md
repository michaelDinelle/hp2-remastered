# Harry Potter and the Chamber of Secrets (2002), native

The PC game runs on Unreal Engine 1 (version 433, changed by KnowWonder). Its libraries are translated from x86 to C++
and compiled for this computer; Windows, Direct3D, OpenAL and the game's launcher are replaced by our own code. Nothing
of the game is, or may be, in this repository.

    ../game            the installed game, laid out from the player's disc (System, Maps, Textures, Sounds, Music, Help)
    tools/recomp.py    translates Core, Engine, Fire, Render, Editor, Window, WinDrv, D3DDrv and ALAudio
    src/replaced.txt   functions of theirs that we do ourselves, by their real names
    src/launcher.cpp   what Game.exe did: memory, files, settings, start, main loop
    src/render.cpp     the graphics driver (OpenGL)      src/sound.cpp   the mixer and Ogg Vorbis
    src/user.cpp       window, keyboard, mouse           src/throw.cpp   C++ exceptions as Microsoft laid them out
    src/script.cpp     COS_CALLS=1 lists every call the game's scripts make

Build: `python tools/recomp.py ../game/System build/gen` (needs pefile, capstone), `make -j build/chamber`, `./app.sh`.
Test: `./run.sh 30 Entryhall_hub.unr` runs unseen and silent; COS_SCRIPT=file gives it input (see `script()` in
user.cpp). `python3 tests/levels.py build/chamber ../game build/levels` opens all 42 levels.

`Game.exe` is the one file under SafeDisc. It is not read, unpacked or needed: it held only the launcher and the start
menu (New Game, Load Game, Options), which is why there is no start menu yet and the app begins in Privet Drive.

Cutscene scripts belong in `System/Cutscenes`; without them scenes stay black.
