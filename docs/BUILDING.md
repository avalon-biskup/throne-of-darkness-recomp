# Building Throne of Darkness Recomp

## What you need

- A Mac with Apple silicon and Xcode's command line tools: all three versions are built from it.
- GOG's Throne of Darkness 1.2.18, installed or unpacked. Give its folder as `GAME`.
- Python with `capstone`, `glslang`, SPIRV-Cross, CMake and Ninja.
- `mingw-w64` for the Windows version, Docker for the Linux version.
- SDL3, FFmpeg and innoextract, from their official sources: `tools/libs.sh`, `tools/innoextract.sh` and `linux/build-libs.sh` build them, and say where they look for
  the downloads.

```sh
make translate GAME=folder
make app maczip windows linux
```

The packages go to `build/out`. A file `local.mk` can set another folder (`GAMES = ...`) and another Docker command (`DOCKER = ...`).

## How it works

| Folder | What is in it |
|---|---|
| `tools/` | `recomp.py` turns the x86 code into C, in `generated/`. The other tools read the game's files and make the packages |
| `runtime/` | What the game expects from Windows, DirectDraw, Miles and Bink, the drawing with the graphics card, controllers and achievements |
| `shaders/` | Drawing, and the network that redraws the interface |
| `launcher/` | The launchers: `mac` (SwiftUI), `win` (Win32), `linux` (SDL and Dear ImGui), and `pc`, what the last two share |
| `patches.txt` | Every change made to the game's own code while it is translated |

`runtime/buttons.h` is the one list of controller buttons and what they can do. After changing it, run `python3 tools/buttons.py`, which updates
`recomplauncher.json`.

## Files the player has

The imported game, saves, settings, art and logs are kept in `~/Library/Application Support/Throne of Darkness` (macOS),
`~/.local/share/Throne of Darkness` (Linux), or next to the program (Windows).

- `userdata/settings.txt`: the launcher's settings
- `userdata/controller.txt`: what each button does. It also takes the name of any key
- `art.pak`: the redrawn interface
- `throne.log`: the last run; `throne.1.log` to `throne.5.log` are the ones before

## Without the window

`--prepare --game=PATH` imports, with its progress on stdout; with `--art` it redraws the interface as well. `--play` starts the imported game. Everything is kept in
`RECOMPLAUNCHER_DATA` when that is set. [recomplauncher.json](../recomplauncher.json) describes this to RecompLauncher.

To try the achievements without RecompLauncher, start the game with `RL_ACH_TEST=achievements.json`.
