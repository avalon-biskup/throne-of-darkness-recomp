<div align="center">

<img src="assets/header.jpg" alt="Throne of Darkness" width="100%">

# Throne of Darkness Recomp

**Seven samurai, one Dark Warlord, and a picture that finally does them justice.**<br>
Play the 2001 action RPG on a modern Mac, Windows or Linux PC: widescreen, smooth and sharp.

![macOS 15+](https://img.shields.io/badge/macOS-15%2B%20·%20Apple%20silicon-1f6feb?style=flat-square&logo=apple)
![Windows](https://img.shields.io/badge/Windows-10%20and%2011%20·%2064--bit-0078d4?style=flat-square)
![Linux](https://img.shields.io/badge/Linux-x86--64%20·%20AppImage-e95420?style=flat-square&logo=linux&logoColor=white)
![Smooth motion](https://img.shields.io/badge/motion-smooth%2060%20fps-2ea043?style=flat-square)
![Controllers](https://img.shields.io/badge/controllers-experimental-8957e5?style=flat-square)
[![GPL v3](https://img.shields.io/badge/licence-GPL%20v3-bd0000?style=flat-square)](LICENSE)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

[**Download**](../../releases/latest) · [Before and after](#-before-and-after) · [Controllers](#-controllers-experimental) · [Get started](#-get-started) · [Help test](#-help-test-it) · [Build it](#-build-it-yourself) · [Credits](#-built-on-the-work-of-others)

</div>

<br>

<p align="center">
  <img src="docs/castle.jpg" alt="The samurai in their castle, in widescreen" width="49%">
  <img src="docs/fight.jpg" alt="A fight inside a castle, with fire arrows" width="49%">
</p>

## ✨ At a glance

| | |
|---|---|
| 🎞️ **Smooth motion** | Extra pictures between the game's own steps, at the normal game speed |
| 🖥️ **Real widescreen** | You see more of the world, with nothing stretched. The interface reaches both edges of the screen |
| 🖼️ **A redrawn interface** | Panels, icons, faces and letters, redrawn sharper on your own computer |
| 🔍 **Clean edges** | Anti-aliasing, at your screen's full resolution |
| 🎮 **Controllers, as an experiment** | Xbox, PlayStation, Switch and others. You choose what each button does |
| ⚡ **A native program** | The game's own code, compiled for your computer. No emulator, no Wine |
| 🍎🪟🐧 **macOS, Windows and Linux** | One download, nothing else to install |

## 🎨 Before and after

The same places in both: the original drawing in 4:3 on the left, this version in widescreen on the right.

**A castle's bridge:** the whole gate and its wall come into view

<p align="center">
  <img src="docs/bridge-before.jpg" alt="Bridge, before: 4:3" width="42%">
  <img src="docs/bridge-after.jpg" alt="Bridge, after: widescreen" width="56%">
</p>

**Inside a castle:** the whole room, and who is waiting in its corners

<p align="center">
  <img src="docs/tatami-before.jpg" alt="Castle, before: 4:3" width="42%">
  <img src="docs/tatami-after.jpg" alt="Castle, after: widescreen" width="56%">
</p>

**The mountain path:** more of the road ahead, and of what comes up behind

<p align="center">
  <img src="docs/mountain-before.jpg" alt="Mountain, before: 4:3" width="42%">
  <img src="docs/mountain-after.jpg" alt="Mountain, after: widescreen" width="56%">
</p>

**The lake:** a quieter moment

<p align="center">
  <img src="docs/lake-before.jpg" alt="Lake, before: 4:3" width="42%">
  <img src="docs/lake-after.jpg" alt="Lake, after: widescreen" width="56%">
</p>

<p align="center"><sub>Before: the game's own drawing, at 800x600. After: 1920x1080, with everything on. Enemies move, so they aren't in the same
place twice. Click a picture to see it full size.</sub></p>

### A sharper picture

The interface is redrawn at a higher resolution, keeping its look. The grain of 2001's limited colours is gone from it, and the edges of
characters and scenery are smooth.

<table align="center">
  <tr><th></th><th>Before</th><th>After</th></tr>
  <tr>
    <td><b>Health and faces</b></td>
    <td><img src="docs/bar-before.png" alt="Health and faces, before" width="340"></td>
    <td><img src="docs/bar-after.png" alt="Health and faces, after" width="340"></td>
  </tr>
  <tr>
    <td><b>Ki and spells</b></td>
    <td><img src="docs/potions-before.png" alt="Ki and spells, before" width="340"></td>
    <td><img src="docs/potions-after.png" alt="Ki and spells, after" width="340"></td>
  </tr>
  <tr>
    <td><b>Panels and text</b></td>
    <td><img src="docs/text-before.png" alt="Panels and text, before" width="340"></td>
    <td><img src="docs/text-after.png" alt="Panels and text, after" width="340"></td>
  </tr>
  <tr>
    <td><b>In the game</b></td>
    <td><img src="docs/samurai-before.png" alt="Samurai, before" width="340"></td>
    <td><img src="docs/samurai-after.png" alt="Samurai, after" width="340"></td>
  </tr>
</table>

<p align="center"><sub>Enlarged close-ups, both from the very same moment.</sub></p>

<p align="center"><img src="docs/panels.jpg" alt="Character and inventory, one at each side, with the game between them" width="80%"></p>

<p align="center"><sub>In widescreen, the character and the inventory open at the two sides, and you still see the game between them.</sub></p>

### Smooth motion

The game moves in steps, about 18 each second. Here, extra pictures are drawn between every two of them, with the view, characters and objects
part of the way. New poses are made between the original drawings of walking and fighting characters, their shadows, flames and spells.
The game plays at exactly the same speed. When an arm or a sword moves very far in one step, the original drawings are shown instead.

### Your choice

Widescreen, smooth motion, anti-aliasing and the redrawn interface each have their own switch. Turn everything off for the 2001 look.

## 🎮 Controllers (experimental)

> [!CAUTION]
> **Throne of Darkness was never meant to be played with a controller.** It was designed for a mouse and keyboard, and they are still the best way to
> play it. Controllers are supported only as an experimental feature: the sticks and buttons stand in for the mouse and keys. Making the game
> truly comfortable on a controller would mean modifying its engine, with auto-aim and more, and this project doesn't do that.

<img src="docs/buttons.png" alt="The window to choose what each button does" width="54%" align="right">

Plug one in at any time, and use it together with the mouse and keyboard.

**Move.** The left stick walks, the right stick moves the pointer, and up and down step through menus.

**Remap.** **Buttons…** in the launcher sets what each button does, with the names printed on your own controller.

**Pick.** Leave it on Automatic for the one you pressed last, or choose one from the list.

<br clear="right">

| Xbox | PlayStation | Switch | At first, it does this |
|---|---|---|---|
| A | Cross | B | Click: walk, attack |
| B | Circle | A | Close a panel, or open the menu |
| X | Square | Y | Right click: spells |
| Y | Triangle | X | Inventory |
| LB / RB | L1 / R1 | L / R | Stand still to attack / next samurai |
| LT / RT | L2 / R2 | ZL / ZR | Potion 1 / potion 2 |
| D-pad | D-pad | D-pad | Map, character, spells, quests |
| View / Menu | Create / Options | − / + | Tactics / menu |
| Stick presses | L3 / R3 | Stick presses | Change formation / show items on the ground |

<details>
<summary><b>Keyboard</b></summary>
<br>

| Key | Action | Key | Action |
|---|---|---|---|
| 1 to 4 | Potions | Space | Next samurai |
| I | Inventory | F1 to F4 | Pick a samurai |
| C | Character | Shift | Stand still to attack |
| S | Spells | Alt | Show items on the ground |
| M | Map | X | Switch weapons |
| Q | Quests | F | Change formation |
| T | Tactics | R | Retreat |
| D | Daimyo | 7 / 0 | Quick save / quick load |
| B / P | Blacksmith / priest | Escape | Close a panel, or menu |

Alt+Enter switches between window and full screen.

</details>

## 🚀 Get started

<img src="docs/launcher.png" alt="The launcher" width="46%" align="right">

The game itself is not included. You need **your own copy from GOG, version 1.2.18**.

1. Take the file for your computer from the [latest release](../../releases/latest), and open it.
2. Click **Import game files…** and choose GOG's installer, or the folder of the installed game. It is copied once, and yours is never changed.
3. Choose your options, then press **Play**.

The interface is redrawn while the launcher is open. You don't have to wait: the game uses what is ready.

<br clear="right">

| | 🍎 macOS | 🪟 Windows | 🐧 Linux |
|---|---|---|---|
| **Needs** | Apple silicon, macOS 15 or later | 64-bit Windows 10 or 11, a DirectX 12 graphics card | 64-bit PC, a system from 2022 or later, a Vulkan graphics driver |
| **Get** | the file ending in `macos-arm64.zip` | the file ending in `windows-x64.zip` | the file ending in `linux-x86_64.AppImage` |
| **Open** | Unzip and open it. The first time, allow it in *System Settings > Privacy & Security* | Extract the whole zip, then open `Throne of Darkness.exe`. If Windows warns: *More info*, *Run anyway* | Allow it to run as a program in its *Properties*, then open it |

> [!NOTE]
> Redrawing the interface happens once: about 15 minutes on a fast Mac, an hour or more on a slow graphics card. It takes 530 MB, stops while you
> play, and carries on the next time.

<details>
<summary><b>Where are my saves?</b></summary>
<br>

In the `userdata` folder, next to the imported game:

| System | Folder |
|---|---|
| macOS | `~/Library/Application Support/Throne of Darkness` |
| Windows | the program's own folder |
| Linux | `~/.local/share/Throne of Darkness` |

</details>

## 📋 Good to know

- **macOS** is where most of the testing was done, in every kind of area. Nobody has finished the game from start to end with it yet.
- **Windows** has been tested through CrossOver, and **Linux** in a container, not yet on real PCs.
- **Controllers** are experimental, and were tested with a simulated one.
- **The world itself** keeps its original artwork, with smooth edges. The redrawing is for the interface.
- **Recomp Achievements:** started from [RecompLauncher](https://recomplauncher.com), the game can report finished quests. The
  [list](achievements.json) is a draft.

## 🐞 Help test it

**Play it, and tell us what breaks.** Most useful right now:

- **Windows and Linux**, on any real PC: does it import, start and play?
- **Real controllers** of every make.
- **Later areas, quests and bosses**, up to the Dark Warlord.

Found a bug? **[Open an issue](../../issues/new)** and say:

1. your system and graphics card, and which download you used
2. where you were in the game and what you were doing
3. what happened, with a screenshot if it shows on screen
4. the log: `throne.log`, in the folder listed under "Where are my saves?" (`throne.1.log` to `throne.5.log` are the runs before)

"It works" reports help too.

> [!WARNING]
> Issues can be read by everyone, and a log can show your computer's user name. Take it out first if you mind.

## 🔧 Build it yourself

This is a **static recompilation**. A tool reads the 2001 Windows program once and turns its x86 instructions into C, which is then compiled for
each system. A small runtime written for this project stands in for Windows, DirectDraw, and the sound and movie libraries.

```sh
make translate GAME=folder    # turn the game's code into C
make app maczip               # macOS
make windows                  # Windows, from a Mac with mingw-w64
make linux                    # Linux, in a Docker container
```

What to install first, and how it all works, is in **[docs/BUILDING.md](docs/BUILDING.md)**.

> [!NOTE]
> The translated code comes from the game itself. It is made on your computer and is not in this repository.

## 🧱 Built on the work of others

| Project | What it does here |
|---|---|
| [SDL](https://libsdl.org) | Window, graphics card, sound and controllers |
| [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) | The network that redraws the interface |
| [FFmpeg](https://ffmpeg.org) | Movies and music |
| [innoextract](https://constexpr.org/innoextract/) | Unpacks GOG's installer |
| [Capstone](https://www.capstone-engine.org) | Reads the game's instructions during translation |
| [Recomp Achievements](https://recomplauncher.com/achievements), with [rcheevos](https://github.com/RetroAchievements/rcheevos) and [cJSON](https://github.com/DaveGamble/cJSON) | Achievements |
| [Dear ImGui](https://github.com/ocornut/imgui), [stb_image](https://github.com/nothings/stb) and [Roboto](https://fonts.google.com/specimen/Roboto) | The Linux launcher |
| [AppImage runtime](https://github.com/AppImage/type2-runtime) | Makes the Linux version a single file |

**Made for this project:** the translator, the runtime, widescreen, smooth motion, controller support, the launchers, and the packaging for the three
systems.

## 📄 Licence

Copyright (C) 2026 avalon-biskup. The code made for this project is free software under the **[GNU General Public License, version 3](LICENSE)**: use it,
change it and share it, as long as what you share stays under the same licence, with its source.

It doesn't cover what belongs to others: the game, the code translated from it, its artwork (the header, the icon and the pictures here), and the projects
above, which keep their own licences. As an additional permission under section 7 of the GPL, you may combine this project's code with the code translated
from Throne of Darkness, and share the result.

---

<div align="center">
<sub>A fan project, not made or approved by the game's makers or owners. Throne of Darkness, its name and its artwork belong to them.</sub>
</div>
