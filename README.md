# BENTO

A small desktop for the 3DS, in the spirit of Damn Small Linux: one homebrew app that takes over both screens
with its own windows, taskbar, launcher and apps. It runs on top of the 3DS system software, so Wi-Fi, sound,
the GPU and sleep keep working.

![tour](docs/screenshots/resized.png)

- **Top screen:** the desktop. Windows can overlap; the status bar shows the focused window, Wi-Fi, battery and the clock.
- **Bottom screen:** the taskbar (MENU / DESK / KEYS, then one button per window), and below it one of:
  - **MENU**: the launcher (Files, 3DS apps, Shell, Notes, About, Close all, Exit)
  - **DESK**: the desktop in miniature: tap a window to focus it, drag it to move it, drag its corner to resize, double-tap its title to maximize
  - **KEYS**: a touch keyboard with Shift and Ctrl; keys go to the focused window. It comes up by itself when a typing app opens
- **Apps (0.2):**
  - **Shell**: a Lua 5.4 prompt. `ls`, `cd`, `pwd`, `cat`, `cp`, `mv`, `rm`, `mkdir`, `rmdir`, `edit`, `view`, `files`,
    `run f.lua`, `clear`, `help` work as plain commands (`cp a.txt notes/`); anything else is Lua (`2^10`,
    `for i=1,3 do print(i) end`). Each line runs as a coroutine that yields every few ms, so a long or endless script
    never freezes the desktop; Ctrl+C stops it. `sleep(ms)` waits without blocking. Up/Down is history, Ctrl+U/D
    scrolls. `require` looks in `sdmc:/3ds/bento/lib/`. Each shell has its own Lua state and folder.
  - **Editor**: plain text, tabs kept, CRLF kept, auto-indent; Ctrl+S saves (through a `.tmp` file). Closing with
    unsaved changes takes a second X, and Close all / Exit leave such a window open. Notes in the menu opens
    `sdmc:/3ds/bento/notes.txt`.
  - **Files**: browse the SD card, type a name to jump to it; A opens text in the Editor and anything else in the Viewer.
  - **Viewer**: text, or hex for binaries; first 512 KB.
  - **About**: console model, kernel, memory, SD space, battery, Wi-Fi, uptime.

| Button | Does |
|---|---|
| D-pad, A, B | arrows, Enter, Back to the focused window (B in Files goes up a folder); D-pad and B repeat when held |
| L / R | previous / next window |
| Circle pad | move the focused window |
| SELECT | maximize / restore |
| X | close the focused window (twice if it has unsaved changes) |
| Y | keyboard on / off |
| START | the menu |

Plan and later steps: [docs/plan.md](docs/plan.md).

## Build and test
- `./build.sh`: builds in the `devkitpro/devkitarm` container, copies to `F:/builds/bento-3ds/<ver>/`, and puts it on
  the share as **bento** for PULLDOWN. `NOPUB=1 ./build.sh` only builds.
- `python tools/azahar_run.py tour` (desktop) and `python tools/azahar_run.py shell` (Shell and Editor): drive BENTO in
  Azahar through the autopilot (`sdmc:/3ds/bento/auto.txt`, commands listed in `source/main.c`), save
  `docs/screenshots/*.png` and check the log (under the autopilot, shell output is copied there as `| ` lines).
  Each prints PASS or FAIL. `script --script <file>` runs any autopilot file without checks.

Logs: `sdmc:/3ds/bento/log.txt`, plus BETA LINE's `sdmc:/3ds/beta/logs/bento/`.

The font code is GIBSON POCKET's, the fonts are public domain, and Lua 5.4.7 is vendored in `third_party/lua`
(MIT; see PROVENANCE.md). MIT licensed.
