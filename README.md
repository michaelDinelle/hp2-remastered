<h1 align="center">Harry Potter and the Chamber of Secrets, remastered</h1>
<p align="center">
  The PC game of 2002, native on <b>Mac, iPad and iPhone</b>.<br>
  True widescreen, modern controls, touch. No emulator.
</p>
<p align="center">
  <a href="LICENSE"><img src="media/badges/license.svg" alt="MIT license"></a>
  <a href="https://x.com/michaeldinelle"><img src="media/badges/x.svg" alt="Follow @michaeldinelle on X"></a>
  <a href="https://ko-fi.com/michaeldinelle"><img src="media/badges/kofi.svg" alt="Support on Ko-fi"></a>
</p>

<p align="center"><img src="media/then-and-now.webp" width="860" alt="The same moment in the bookshop, side by side. 2002: Draco in 4:3 with black borders. Now: Malfoid in full widescreen. Both say: Potter, you've got yourself a girlfriend!"></p>

**No part of the game is in here.** You bring your own disc, and your Mac makes the rest from it.

## Make it yours

You need a Mac and your own disc of the PC game (United Kingdom, 2002), or an `.iso` you made of it.

1. Green *Code* button, *Download ZIP*, unpack it.
2. Open Terminal, drag the file `remaster` into it, then your disc, and press Enter:

```bash
./remaster "/path/to/your disc"
```

That's all: about 15 seconds on an M4 Max, longer on an older Mac. If a free tool is missing, it tells you how to get it.

- **With an agent:** open the folder in [Claude Code](https://claude.com/claude-code) or another one and say *"make this for me"*.
- **For iPad and iPhone:** `./remaster --for ipad`, with Xcode and your Apple Account. With a free account, repeat it every seven days.

## What is new

| | 2002 | Now |
|---|---|---|
| **Picture** | 640 x 480, 4:3 | Any screen, sharp, with more of Hogwarts at the sides |
| **Controls** | Arrow keys and mouse | Also WASD, touch and controllers |
| **Camera** | Lagged, looked into walls | Turns with your hand, keeps off the walls |
| **Spells** | Steer a cursor onto the target | The target is found for you: one click, or one tap |
| **Menus** | A separate program | The castle's own stone and golden frames, with previews of what each option does |
| **Scenes** | Black borders | Full screen, and you can skip them |

Spells, creatures and secrets are untouched. Miss 2002? *Options, Picture, Look, Original 2002*.

<table>
  <tr><td><img src="media/hall.webp" alt="The entrance hall"></td><td><img src="media/duel.webp" alt="A duel with Draco"></td></tr>
  <tr><td><img src="media/ipad.webp" alt="Quidditch on an iPad: a stick on the left, the snitch on the right"></td><td><img src="media/basilisk.webp" alt="The basilisk"></td></tr>
  <tr><td><img src="media/menu.webp" alt="The start menu over the castle at night"></td><td><img src="media/options.webp" alt="Options: the field of view, with the hall as it will look"></td></tr>
</table>

## Malfoid

https://github.com/user-attachments/assets/1be41d22-cf51-4bb9-9862-889754cf8ddd

Draco's lines, moves and scenes, with a face that reacts. Draco is still the default: switch under *Options, Game, The cast*.

<details>
<summary><b>Controls</b></summary>

| | Keyboard and mouse | Controller | Fingers |
|---|---|---|---|
| **Move** | W A S D or arrows | Left stick | Stick on the left; the view follows |
| **Look** | Mouse | Right stick | Drag anywhere |
| **Cast** | Left button | X, right trigger | Tap the wand, or the thing itself |
| **Jump, next spell in a duel** | Space or right button | A | Arrow; tap a spell |
| **Drink a potion** | Q | Y | Flask, when you have one |
| **Map, menu** | Tab, Esc | Back, Start | Star, book |
| **Skip a scene** | Enter | B | *Skip* |

Every key can be changed under *Options, Controls*.
</details>

## Good to know

- **Mac:** macOS 11 or newer. All 42 levels open, and a script ran roughly through every chapter. Nobody has played the whole story by hand yet.
- **iPad, iPhone:** iOS 16 or newer. Played on an iPad Pro (M4); an iPhone only in the simulator.
- **Not tried yet:** a real controller. **Not made yet:** Windows.
- **Something broke?** [Open an issue](../../issues) with the report from *Library/Application Support/Chamber of Secrets*.

Curious? [How it works](docs/how-it-works.md). Another game? The [remaster-anything](https://github.com/michaelDinelle/remaster-anything) skill teaches your agent. Made the same way: [Philosopher's Stone](https://github.com/michaelDinelle/hp1-remastered), [Prisoner of Azkaban](https://github.com/michaelDinelle/hp3-remastered) and [King's Quest: Mask of Eternity](https://github.com/michaelDinelle/kq8-remastered).

## Fair and square

- A free fan project. Harry Potter belongs to its author and Warner Bros., the game to Electronic Arts. None of them made, support or approved this.
- The finished app contains the game, so **do not pass it on**, and please do not ask here where to download the game.
- Our code: [MIT](LICENSE). [Other people's work](THIRD-PARTY.md): under their licenses.
- You hold rights in this and want something changed? [Open an issue](../../issues) and it will be dealt with right away.
