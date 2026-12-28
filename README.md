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

https://github.com/user-attachments/assets/aade559b-0efb-4e2e-b29a-be1a882f7bde

**This project contains no part of the game.** You bring your own disc, and everything is made on your computer from it.

## Make it yours

You need a Mac and your own disc of the PC game: the edition of the United Kingdom, 2002. It has not been sold new for many years, so look on your shelf, or for a used one.

1. **Get this project.** Green *Code* button, *Download ZIP*, unpack it.
2. **Hand it your disc.** Put the disc into a drive, open Terminal, drag the file `remaster` into it, then the disc, and press Enter:

```bash
./remaster "/path/to/your disc"
```

An image you made of your disc (`.iso`) or a folder with the installed game will do as well. A moment later *Chamber of Secrets.app* lies in this folder: about 15 seconds on an M4 Max, longer on an older Mac. If a free tool is missing, it says which one and how to get it.

### Or let an agent do it

Open the folder in [Claude Code](https://claude.com/claude-code) or another coding agent, tell it where your disc is and say *"make this for me"*. [AGENTS.md](AGENTS.md) tells it the rest.

### On your iPad or iPhone

With Xcode and your Apple Account added to it (a free one works, but Apple then asks you to repeat this every seven days):

```bash
./remaster --for ipad
```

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

### Malfoid

<p align="center"><img src="media/malfoid.webp" width="520" alt="Malfoid, cross, startled, amused and unimpressed"></p>

Somebody else can make Harry's year miserable: *Options, Game, The cast*. She is a model of our own, built to the rules of 2002, with Draco's lines, moves and scenes. The game marks every line with a mood and asks for a face to match, but for most of its people those faces were never there. Hers are. If you change nothing, Draco stays Draco.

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
| **iPad, iPhone** | iOS 16 or newer | Played on an iPad Pro (M4); an iPhone only in the simulator |
| **Controllers** | What SDL knows, which is nearly all | The code is there; no real one has been held in hand yet |
| **Windows** | | Not made yet |

<p align="center"><img src="media/ipad.webp" width="620" alt="Quidditch on an iPad: a stick on the left, the snitch on the right"></p>

If something goes wrong, the game keeps a report next to your saved games, in *Library/Application Support/Chamber of Secrets*. Please [attach it to an issue](../../issues). Nobody has played the whole story by hand in this version yet.

## How it works

The game runs on Unreal Engine 1. The project reads the engine's own libraries on your disc and writes the same steps as C++, which is compiled for your processor. Around that stands a small stand-in for Windows, for the 3D card and for the sound card of 2002, and around that the remaster. The copy-protected launcher is never read: it held only the start menu, which is new here anyway. [More](docs/how-it-works.md).

## Do this to another game

Most of what was learned here is written down as a skill for coding agents: [remaster-game](.claude/skills/remaster-game/SKILL.md). Its first pupil was [King's Quest: Mask of Eternity](https://github.com/michaelDinelle/kq8-remastered).

## Fair and square

- Harry Potter belongs to its author and to Warner Bros., the game to Electronic Arts. This is a fan's work, free, and not made, supported or approved by any of them. Pictures and the film show the game to explain what this does.
- You need your own copy. The finished app contains the game, so **do not pass it on**. Please do not ask here where to download the game, either.
- The code here is under the [MIT license](LICENSE); [other people's work](THIRD-PARTY.md) under theirs.
- If you hold rights in any of this and want something changed, [open an issue](../../issues) and it will be looked at at once.
