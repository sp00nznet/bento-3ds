# BENTO

A small desktop for the 3DS, in the spirit of Damn Small Linux: one homebrew app that takes over both screens
with its own windows, taskbar, launcher and apps. It runs on top of the 3DS system software, so Wi-Fi, sound,
the GPU and sleep keep working.

![tour](docs/screenshots/resized.png)

- **Top screen:** the desktop. Windows can overlap; the status bar shows the focused window, Wi-Fi, battery and the clock.
- **Bottom screen:** the taskbar (MENU / DESK / KEYS, then one button per window), and below it one of:
  - **MENU**: the launcher (Files, 3DS apps, About, Close all, Exit)
  - **DESK**: the desktop in miniature: tap a window to focus it, drag it to move it, drag its corner to resize, double-tap its title to maximize
  - **KEYS**: a touch keyboard; keys go to the focused window
- **Apps (0.1):** Files (browse the SD card, type a name to jump to it), Viewer (text with tabs; hex for binaries;
  first 512 KB), About (console model, kernel, memory, SD space, battery, Wi-Fi, uptime).

| Button | Does |
|---|---|
| D-pad, A, B | arrows, Enter, Back to the focused window (B in Files goes up a folder) |
| L / R | previous / next window |
| Circle pad | move the focused window |
| SELECT | maximize / restore |
| X | close the focused window |
| Y | keyboard on / off |
| START | the menu |

Plan and later steps: [docs/plan.md](docs/plan.md).

## Build and test
- `./build.sh`: builds in the `devkitpro/devkitarm` container, copies to `F:/builds/bento-3ds/<ver>/`, and puts it on
  the share as **bento** for PULLDOWN. `NOPUB=1 ./build.sh` only builds.
- `python tools/azahar_run.py tour`: drives every feature in Azahar through the autopilot (`sdmc:/3ds/bento/auto.txt`,
  commands listed in `source/main.c`), saves `docs/screenshots/*.png` and checks the log. Prints PASS or FAIL.

Logs: `sdmc:/3ds/bento/log.txt`, plus BETA LINE's `sdmc:/3ds/beta/logs/bento/`.

The font code is GIBSON POCKET's, and the fonts are public domain (see PROVENANCE.md). MIT licensed.
