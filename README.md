# BENTO

A small desktop for the 3DS, in the spirit of Damn Small Linux: one homebrew app that takes over both screens
with its own windows, taskbar, launcher and apps. It runs on top of the 3DS system software, so Wi-Fi, sound,
the GPU and sleep keep working.

![gopher](docs/screenshots/floodgap.png)

- **Top screen:** the desktop. Windows can overlap; the status bar shows the focused window, Wi-Fi, battery and the clock.
- **Bottom screen:** the taskbar (MENU / DESK / KEYS, then one button per window), and below it one of:
  - **MENU**: the launcher (Files, 3DS apps, Shell, Notes, Packages, About, Close all, Exit)
  - **DESK**: the desktop in miniature: tap a window to focus it, drag it to move it, drag its corner to resize, double-tap its title to maximize
  - **KEYS**: a touch keyboard with Shift and Ctrl; keys go to the focused window. It comes up by itself when a typing app opens
- **Net apps (0.4), as packages:** `pkg install gopher` (a Gopher browser: `gopher [host[:port][/type/selector]]`,
  default gopher.floodgap.com) and `pkg install irc` (`irc [server [port [nick [#channel]]]]`, plain-text port 6667,
  remembered for next time). Each opens its own window.
- **Launching (0.4):** A on a `.3dsx` in Files (twice: BENTO closes) or `launch path.3dsx` in the shell starts it
  through Luma3DS's homebrew loader, the way the Homebrew Launcher does. That's how our ports, GIBSON POCKET (SSH) and
  the Nedflix player run from BENTO. Unsaved work blocks it. It needs Luma, so it can't work in Azahar (BENTO says
  so); on hardware it is untested so far.
- **Packages (0.3):** `pkg` in the shell (or Packages in the menu) lists what's on the share, and
  `pkg install <name>`, `pkg update`, `pkg remove <name>`, `pkg installed` manage it. An installed package runs by
  name (`todo add milk`). The share is PULLDOWN's (`server=` in `sdmc:/3ds/pulldown/config.ini`, NFS or HTTP) plus
  `/.bento-pkgs`; `source=` in `sdmc:/3ds/bento/pkg.cfg` overrides it. Installs land in `sdmc:/3ds/bento/apps/<name>/`
  (downloaded whole into `<name>.new/` first, so a failed install leaves the old copy); a package keeps its own data
  in `sdmc:/3ds/bento/data/<name>/` (`APP.data`), which installs, updates and removes never touch. A package's file
  list is checked, so nothing on the share can write outside its folder. Downloads run on a thread: the desktop keeps
  drawing.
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

## Making a package
A package is a folder in `pkgs/` with a `PKG` file (`version=1.1`, `about=one line`) and a `main.lua`, plus any other
files (`require` finds `.lua` files beside `main.lua`). In `main.lua`, `arg` holds the words typed after the name,
`APP.dir` is the installed folder and `APP.data` the package's data folder; `print`, `sleep(ms)`, `bento.get(url)`
and the shell commands all work. `python tools/pkg_publish.py` puts every package on the share (Y:) and rewrites the
index; `python tools/pkg_publish.py todo` does one. Bump `version=` to ship an update: `pkg update` picks it up.
Examples: `pkgs/todo`, `pkgs/life`, and with windows and the network, `pkgs/gopher`, `pkgs/irc`.

What a package can call, besides Lua's own libraries and the shell commands:

| Call | Does |
|---|---|
| `w = bento.window(title, [w, h])` | opens a window (it stays up after the program ends, until X) |
| `w:add(text, [color])` → n | appends a line (wrapped to the window); colors: `ink dim title link sel alert` |
| `w:set(n, text, [color])`, `w:clear()`, `w:count()` | changes line n, empties, counts |
| `w:select(n)` / `w:select()` | highlights line n (0: none), scrolling it into view / which one |
| `w:top(n)` / `w:top()` | scrolls line n to the top / which one |
| `w:follow(true)` | keeps the newest line in view (chat) |
| `w:title(s)`, `w:status(s)` | the title bar, a line at the bottom |
| `w:prompt(p, [text])` / `w:prompt(nil)` | an input line (Enter queues a `"line"` event); hides it |
| `w:input(p, [text])` → text or nil | asks for one line and waits |
| `w:wait([ms])` → key | `"up" "down" "left" "right" "enter" "back" "esc" "tab"`, a character, `"^c"`, or `"line", text`; nil after ms; nil, `"closed"` |
| `w:rows()`, `w:cols()`, `w:isopen()`, `w:close()` | |
| `c = bento.tcp(host, port)` → c or nil, err | connects (8 s limit) |
| `c:send(s)`, `c:recv([ms])`, `c:close()` | recv waits for data (or "" after ms); nil, `"closed"` at the end |
| `bento.get(url)` → data or nil, err | an `http://` or `nfs://` file |
| `sleep(ms)`, `bento.launch(path)`, `APP.dir`, `APP.data`, `arg` | |

Everything that waits yields to the desktop; nothing blocks it.

## Build and test
- `./build.sh`: builds in the `devkitpro/devkitarm` container, copies to `F:/builds/bento-3ds/<ver>/`, and puts it on
  the share as **bento** for PULLDOWN. `NOPUB=1 ./build.sh` only builds.
- `python tools/azahar_run.py tour` (desktop), `shell` (Shell and Editor), `pkg` (packages, from a local HTTP
  server standing in for the share, with a hostile package that must be refused) and `net` (gopher and irc against
  `tools/fake_servers.py`, and launching, which must be refused cleanly in Azahar): drive BENTO in
  Azahar through the autopilot (`sdmc:/3ds/bento/auto.txt`, commands listed in `source/main.c`), save
  `docs/screenshots/*.png` and check the log (under the autopilot, shell output is copied there as `| ` lines).
  Each prints PASS or FAIL. `script --script <file>` runs any autopilot file without checks.

Logs: `sdmc:/3ds/bento/log.txt`, plus BETA LINE's `sdmc:/3ds/beta/logs/bento/`.

The font code is GIBSON POCKET's, the fonts are public domain, Lua 5.4.7 is vendored in `third_party/lua` (MIT),
and libnfs 8.0.1 (LGPL-2.1) is a submodule built by `third_party/libnfs-3ds`, as in PULLDOWN; see PROVENANCE.md.
BENTO's own code is MIT licensed.
