# Throne of Darkness, recompiled

A native version of Throne of Darkness (2001) for macOS 15 (Apple silicon), Windows 10 and 11, and Linux:
smooth motion, widescreen, anti-aliasing, a redrawn interface and controller support.

## How to play

You need your own copy: GOG's release, version 1.2.18. No game files are included.

- **With RecompLauncher**: pick GOG's installer (`setup_throne_of_darkness….exe`) or the installed game's folder, then press Play.
- **On its own**: start the program, click "Import game files…", choose the same, then "Play".

## The sharper interface

The interface, icons, faces and letters are redrawn on your own computer, from your own game files, with
[Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) running on the graphics card. This happens once: about 15 minutes on a fast Mac,
an hour or more on a slow graphics card, and 530 MB of disk space (`art.pak`). It goes on while the launcher's window is open, stops while
you play, and carries on the next time. You don't have to wait for it: the game uses what is drawn so far.

## Controller

Any controller works, together with mouse and keyboard. Pick one in the launcher, or leave it on Automatic: the one you pressed last.
The left stick walks, the right stick moves the pointer, the D-pad steps through menus. "Buttons…", beside the controller, sets what
each button does; RecompLauncher has the same under Show Advanced Options. It is kept in `userdata/controller.txt`, which also takes any key's name.

## Recomp Achievements

Started by RecompLauncher, the game reports finished quests to [Recomp Achievements](https://recomplauncher.com/achievements).
[achievements.json](achievements.json) is a draft of the list. To try it without the launcher, start the game with `RL_ACH_TEST=achievements.json`.

## Files

The imported game, saves, settings, art and logs are kept in `~/Library/Application Support/Throne of Darkness` (macOS),
`~/.local/share/Throne of Darkness` (Linux), or next to the program (Windows).
`throne.log` is the last run; `throne.1.log` to `throne.5.log` are the ones before.

## Without the window

`--prepare --game=PATH` imports, with its progress on stdout; with `--art` it draws the sharper interface as well. `--play` starts the imported game.
Everything is kept in `RECOMPLAUNCHER_DATA` when that is set. [recomplauncher.json](recomplauncher.json) describes this to RecompLauncher.

## Building

A static recompilation: `tools/recomp.py` turns the game's x86 code into C, once, and the runtime in `runtime/` stands in for Windows, DirectDraw,
Miles and Bink. [patches.txt](patches.txt) lists the changes made to the game. The translated code comes from the game, is made on your computer and is not
in this repository. Needed: a Mac, the installed GOG game (`GAME=folder`), Python with `capstone`, glslang and SPIRV-Cross; mingw-w64 for Windows;
Docker for Linux. SDL3, FFmpeg and innoextract come from their official sources (`tools/libs.sh`, `tools/innoextract.sh`, `linux/build-libs.sh`).

```sh
make translate GAME=folder
make app maczip windows linux    # into build/out, or GAMES in local.mk
```

## Credits

[SDL](https://libsdl.org), [FFmpeg](https://ffmpeg.org), [innoextract](https://constexpr.org/innoextract/), [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN),
[Recomp Achievements](https://recomplauncher.com/achievements), rcheevos, cJSON, [Dear ImGui](https://github.com/ocornut/imgui),
[stb_image](https://github.com/nothings/stb), [Roboto](https://fonts.google.com/specimen/Roboto) and
[Capstone](https://www.capstone-engine.org); each keeps its own licence.

## Licence

Copyright (C) 2026 avalon-biskup. The code made for this project is under the [GNU General Public License, version 3](LICENSE): you may use, change and
share it, as long as what you share stays under the same licence, with its source.

It doesn't cover what belongs to others: the game, the code translated from it, its artwork (the header picture and the icon), and the libraries above. As an
additional permission under section 7 of the GPL, you may combine this project's code with the code translated from Throne of Darkness, and share the result.

A fan project, not made or approved by the game's makers or owners. Throne of Darkness, its name and its artwork, including the header picture, belong to them.
