<h1 align="center">Harry Potter and the Chamber of Secrets, remastered</h1>
<p align="center">
  The PC game of 2002, running natively on <b>Mac, iPad and iPhone</b>.<br>
  True widescreen, sharp letters, modern controls, touch. No emulator, no Wine: the original game code, translated for today's processors.
</p>
<p align="center">
  <a href="LICENSE"><img src="media/badges/license.svg" alt="MIT license"></a>
  <a href="https://x.com/michaeldinelle"><img src="media/badges/x.svg" alt="Follow @michaeldinelle on X"></a>
  <a href="https://ko-fi.com/michaeldinelle"><img src="media/badges/kofi.svg" alt="Support on Ko-fi"></a>
</p>

<p align="center"><img src="media/then-and-now.webp" width="860" alt="The portraits of the grand staircase: 2002 on the left, today on the right"></p>

**This project contains no part of the game.** You bring your own disc, and everything is made on your computer from it.

## Make it yours

You need a Mac and your copy of the PC game (the edition of the United Kingdom, 2002).

```bash
./remaster "/path/to/your disc.iso"
```

A drive with the disc in it, or a folder with the installed game, will do as well. About a minute later *Chamber of Secrets.app* lies in this folder. If a free tool is missing, it says which one and how to get it.

On an iPad or iPhone, with Xcode and your Apple Account added to it:

```bash
./remaster --for ipad
```

Or open the folder in a coding agent, tell it where your disc is and say *"make this for me"*. [AGENTS.md](AGENTS.md) tells it the rest.

## What is new

| | 2002 | Now |
|---|---|---|
| **Picture** | 640 x 480, 4:3 | Any screen at full sharpness with smooth edges, and more of Hogwarts at the sides instead of a stretched one |
| **Scenes** | Black borders above and below | Fill the screen. All can be skipped, straight to the next place |
| **Letters and icons** | Drawn for 480 lines | Drawn again, four times as fine |
| **Camera** | Followed the mouse an eighth of a second later, and looked into walls | Turns with your hand, keeps off the walls. What comes too close fades |
| **Menus** | A separate little program | A start menu over the living castle, options that show what they change, saved games with a picture and a place |
| **Controls** | Arrow keys and a pointer | Also WASD, controllers and fingers. Every menu works with arrows and Enter |
| **Malfoy** | Draco | Draco or, if you like, Malfoid: *Options, Game, The cast*. The same lines, moves and scenes |
| **Loading** | Long enough to read the tip | Under a second |
| **Icon** | Hedwig in 64 x 64 points | The same Hedwig, restored from your disc to 1024 x 1024 |

Spells, creatures, jumps and secrets are untouched. If you miss 2002: *Options, Picture, Look, Original 2002*.

<table>
  <tr><td><img src="media/hall.webp" alt="The entrance hall"></td><td><img src="media/duel.webp" alt="A duel with Draco"></td></tr>
  <tr><td><img src="media/quidditch.webp" alt="Quidditch"></td><td><img src="media/basilisk.webp" alt="The basilisk"></td></tr>
  <tr><td><img src="media/menu.webp" alt="The start menu over the castle at night"></td><td><img src="media/options.webp" alt="Options: the field of view, with the hall as it will look"></td></tr>
</table>

## Controls

| | Keyboard and mouse | Controller | Fingers |
|---|---|---|---|
| **Move** | W A S D or arrows | Left stick | Stick on the left; the view follows |
| **Look** | Mouse | Right stick | Drag anywhere |
| **Cast** | Left button | X, right trigger | Wand |
| **Jump** | Right button | A | Arrow |
| **Drink a potion, next spell in a duel** | Space | Y | Flask, when you have one; tap a spell |
| **Map, menu** | Tab, Esc | Back, Start | Star, book |
| **Skip a scene** | Enter | B | *Skip* |

Every key can be changed under *Options, Controls*.

## Where it runs

| | What you need | How it was tested |
|---|---|---|
| **Mac** | macOS 11 or newer | All 42 levels and a rough run through every chapter on Apple silicon with macOS 27 |
| **iPad, iPhone** | iOS 16 or newer | Installed and started on an iPad Pro (M4); the rest in the simulator, in the shapes of an iPad and an iPhone |
| **Controllers** | What SDL knows, which is nearly all | The code is there; no real one has been held in hand yet |

<p align="center"><img src="media/ipad.webp" width="620" alt="Quidditch on an iPad: a stick on the left, the snitch on the right"></p>

If something goes wrong, the game keeps a report next to your saved games, in *Library/Application Support/Chamber of Secrets*.

## How it works

The game runs on Unreal Engine 1. The project reads the engine's own libraries on your disc and writes the same steps as C++, which is compiled for your processor. Around that stands a small stand-in for Windows, for the 3D card and for the sound card of 2002, and around that the remaster. The copy-protected launcher is never read: it held only the start menu, which is new here anyway. [More](docs/how-it-works.md).

## Fair and square

- Harry Potter belongs to its author and to Warner Bros., the game to Electronic Arts. This is a fan's work, not made, supported or approved by any of them.
- You need your own copy. The finished app contains the game, so **do not pass it on**.
- The code here is under the [MIT license](LICENSE); [other people's work](THIRD-PARTY.md) under theirs.
