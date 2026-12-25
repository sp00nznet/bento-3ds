# BENTO

![BENTO: a tiny desktop for your 3DS](docs/images/banner.png)

A small desktop for the 3DS, in the spirit of Damn Small Linux: one homebrew app that takes over both screens with
its own windows, taskbar, launcher and apps. It runs on top of the 3DS system software, so Wi-Fi, sound, the GPU and
sleep keep working.

<p align="center">
<a href="docs/images/desktop.png"><img src="docs/images/desktop.png" width="24%" alt="A desktop on two screens"></a>
<a href="docs/images/music.png"><img src="docs/images/music.png" width="24%" alt="Music that plays on"></a>
<a href="docs/images/apps.png"><img src="docs/images/apps.png" width="24%" alt="Install the apps you like"></a>
<a href="docs/images/comics.png"><img src="docs/images/comics.png" width="24%" alt="Read comics"></a>
<a href="docs/images/books.png"><img src="docs/images/books.png" width="24%" alt="Read books"></a>
<a href="docs/images/code.png"><img src="docs/images/code.png" width="24%" alt="Write apps on the console"></a>
<a href="docs/images/settings.png"><img src="docs/images/settings.png" width="24%" alt="Make it yours"></a>
<a href="docs/images/tasks.png"><img src="docs/images/tasks.png" width="24%" alt="See what's running"></a>
</p>

Also on itch.io: **[sp00nz.itch.io/bento](https://sp00nz.itch.io/bento)**

**On this page:** [Install](#install) · [Using it](#using-it) · [Built in](#built-in) · [Packages](#packages) ·
[Power on into BENTO](#power-on-into-bento) · [Build](#build)

**More:** [the packages, one by one](docs/packages.md) · [making a package](docs/making-packages.md) ·
[testing](docs/testing.md) · [the plan](docs/plan.md)

## Install

1. You need a 3DS or 2DS with [Luma3DS](https://github.com/LumaTeam/Luma3DS) and the Homebrew Launcher.
2. Copy `bento.3dsx` from the [latest release](https://github.com/sp00nznet/bento-3ds/releases) or
   [itch.io](https://sp00nz.itch.io/bento) to `sdmc:/3ds/`.
3. For music, podcasts and BENTO's chimes, run DSP1 once. It saves the sound firmware as `sdmc:/3ds/dspfirm.cdc`.
4. Start BENTO, open **Packages** in the menu and install what you like: `pkg install music`.

Packages come from this repo over HTTPS. Nothing else needs setting up.

## Using it

The **top screen** is the desktop. Windows can overlap, and the status bar shows the focused window, the song that's
playing, Wi-Fi, battery and the clock. Notices come up under it for a few seconds.

The **bottom screen** has the taskbar, with a button for each window, and one of these below it:

| Panel | What it is |
|---|---|
| **MENU** | The launcher: a page of BENTO's own tiles, then pages of your installed apps |
| **DESK** | The desktop in miniature. Tap a window to focus it, drag it to move it, drag its corner to resize it, double-tap its title to maximize it. The focused window's buttons are underneath, if it has any |
| **KEYS** | A touch keyboard with Shift and Ctrl. It comes up by itself when a typing app opens |
| **MUSIC** | The player's controls, behind the ♪ button while a song is on |

The console's buttons work the same everywhere:

| Button | Does |
|---|---|
| D-pad, A, B | Arrows, Enter and Back in the focused window. The D-pad and B repeat when held |
| L / R | Previous / next window |
| Circle pad | Move the focused window |
| SELECT | Maximize / restore |
| X | Close the focused window (twice if it has unsaved changes) |
| Y | Keyboard on / off |
| START | The menu |

**Your windows come back** where they were after a restart, a power-off or a program you started. An app starts again
rather than being frozen, and music doesn't start playing by itself. Hold L while BENTO starts to leave them closed. If
BENTO goes down within 10 seconds of opening them, the next start leaves them closed by itself. They're kept in
`sdmc:/3ds/bento/session`.

**One clipboard** serves everything. Copy in Files, a Shell, the Editor or an app's window, and Ctrl+V pastes it wherever
you're typing. A file copied in Files pastes as its path.

**Notices** say what happened while you were elsewhere: a copy or a download finished, somebody on IRC said your name, the
battery is nearly empty.

## Built in

### Files

Browse the SD card. Type a name to jump to it, A opens it, B goes up a folder.

A file opens in the app its kind belongs to: songs in `music`; comics, archives and pictures in `comics`; EPUBs in
`books`; text in the Editor; anything else in the Viewer. If that app isn't installed, Files says which one it needs,
and A again shows the bytes.

| Button under DESK | Key | Does |
|---|---|---|
| Copy, Cut, Paste | Ctrl+C, X, V | Files, or folders with everything in them. A name that's taken gets ` (2)`. **Stop** drops a copy that's running |
| Rename | Ctrl+R | Type the new name, Enter. Esc doesn't |
| Delete | Ctrl+D | Moves it to the **Trash** |
| Folder | Ctrl+N | Makes a new one |

A copy is made as `NAME.copying` and renamed when it's whole, so a half-made one never looks finished.

The Trash (`sdmc:/3ds/bento/trash`) has a tile in the menu. There the last two buttons are **Erase** and **Empty**,
each asked twice. To take something back, Cut it and Paste it where it goes. Files won't move, rename or delete
`Nintendo 3DS`, `luma`, `boot.firm`, `boot.3dsx` or BENTO's own folder.

### Shell

A Lua 5.4 prompt. File commands work as plain words, and anything else is Lua:

```
cp a.txt notes/
2^10
for i = 1, 3 do print(i) end
```

- **Files:** `ls`, `cd`, `pwd`, `cat`, `cp`, `mv`, `rm`, `mkdir`, `rmdir`
- **Apps:** `open`, `edit`, `view`, `files`, `run f.lua`, `launch f.3dsx`, `start <app>`, `pkg`, and any installed
  package by its name
- **The rest:** `clear`, `help`, `boot`, `sleep(ms)`

Up and Down go through history, Ctrl+U and Ctrl+D scroll, Ctrl+C stops what's running. A long or endless script never
freezes the desktop. Each shell has its own Lua state and folder, and `require` looks in `sdmc:/3ds/bento/lib/`.

`start <app> [args]` runs something in the background, as the menu's tiles do. If it prints anything or fails, a Shell
window shows what it said.

Under DESK it has **Copy** (what the last command said), **Paste**, **Clear** and, while something runs, **Stop**.

### Editor

Plain text. Tabs and CRLF are kept, and new lines are indented like the one above. Ctrl+S saves,
through a `.tmp` file so a crash can't cost you both copies. Long lines wrap; Ctrl+W
scrolls sideways instead. Closing with unsaved changes takes a second X, and Close all and Exit leave such a window
open. **Notes** in the menu opens `sdmc:/3ds/bento/notes.txt`.

| Button under DESK | Key | Does |
|---|---|---|
| Select | Ctrl+K | Starts a selection at the cursor; the arrows stretch it, Esc drops it |
| All | Ctrl+A | Selects everything |
| Copy, Cut, Paste | Ctrl+C, X, V | With nothing selected, Copy and Cut take the cursor's line |
| Save | Ctrl+S | Saves |
| | Ctrl+Z | Undoes what you did since the cursor last moved, or the last cut or paste. Again: brings it back |

### Tasks

What's running and how much memory it holds: apps, Shells, the song, a file copy, and the other open windows. A shows
one, and under DESK are **Show**, **Stop** and **Close all**.

Stop asks nicely first, by closing the app's windows. One that hasn't ended 3 seconds later is interrupted, and one that
ignores that too is dropped.

### Settings

| Setting | |
|---|---|
| Colors | Bento, Night, Matcha or Tide |
| Wallpaper | Dots, plain, or a JPEG or PNG you put in `sdmc:/3ds/bento/wallpaper`. It fills the screen |
| Brightness | Five steps, or as the console has it. The console's own comes back when BENTO ends |
| Clock | 24 or 12 hours |
| Chimes | A tune when BENTO starts and one at Exit. Any button skips them |
| Windows come back | Whether they do after a restart |
| Power on into BENTO | [See below](#power-on-into-bento) |
| About this console | Its model, kernel, memory, SD space, battery, Wi-Fi and uptime |
| Start with BENTO | Any installed app, one by one |

### Viewer

Shows text, or hex for binaries (the first 512 KB).

### Starting other homebrew

A twice on a `.3dsx` in Files, or `launch path.3dsx` in a Shell, starts it through Luma3DS's homebrew loader, the way the
Homebrew Launcher does. BENTO closes first, and unsaved work blocks it.

## Packages

`pkg` in a Shell, or **Packages** in the menu, lists what there is.

```
pkg install <name>    pkg update    pkg remove <name>    pkg installed
```

An installed package has a tile on the menu's Apps pages, and runs by its name in a Shell.

| Package | What it does |
|---|---|
| [`music`](docs/packages.md#music) | Plays MP3 and Ogg from the card or a share, and keeps playing with its window closed |
| [`deadzone`](docs/packages.md#deadzone) | Podcasts that work with no signal: downloads, resumes, keeps your place |
| [`books`](docs/packages.md#books-and-comics) | EPUB and plain-text books |
| [`comics`](docs/packages.md#books-and-comics) | CBZ, CBR and folders of pictures |
| [`octoquill`](docs/packages.md#octoquill) | Write in a GitHub repo offline, and commit when there's a signal |
| [`nedflix`](docs/packages.md#nedflix) | Starts the Nedflix player (New 3DS only) |
| [`gopher`](docs/packages.md#gopher-gemini-and-irc) | A Gopher browser |
| [`gemini`](docs/packages.md#gopher-gemini-and-irc) | A Gemini browser over TLS |
| [`irc`](docs/packages.md#gopher-gemini-and-irc) | An IRC client |
| [`vnc`](docs/packages.md#vnc) | A VNC viewer |
| `todo`, `life` | A to-do list and Conway's Life: small examples to read |

Downloads run in the background. An install that fails leaves the old copy alone, and a package's own data is never
touched by installs, updates or removes.

## Power on into BENTO

`boot on` in a Shell, or the row in Settings, makes BENTO `sdmc:/boot.3dsx`, the file Luma3DS's homebrew loader starts when it isn't told which.
From then on, a program you start from BENTO comes back to BENTO when it ends (if it was built with a current libctru).

To have the console start there too:

1. Hold SELECT while turning the console on.
2. Set **Hbmenu autoboot** to **3DS** and press START. This needs the Homebrew Launcher Loader title most Luma setups
   have.

Exit in BENTO's menu goes to the HOME Menu. To undo it, use `boot off` and set the Luma option back to Off.

- The old `boot.3dsx` (the Homebrew Launcher) is kept as `sdmc:/3ds/hbmenu.3dsx`, under **3DS apps**.
- When you update `sdmc:/3ds/bento.3dsx`, BENTO copies it over at its next start and runs it at the one after.
- **If BENTO won't start:** turn the Luma option off, or copy `3ds/hbmenu.3dsx` back over `boot.3dsx`.

*Tested in an emulator as far as that goes (the files, not the loader), but not yet on a console.*

## Build

`./build.sh` builds in the `devkitpro/devkitarm` container (Docker) and copies the result to `build/out/<ver>/`.

- `NOPUB=1 ./build.sh` only builds.
- `SHARE=DIR ./build.sh` also puts it on a PULLDOWN share as **bento**.

The tests drive BENTO in the Azahar emulator: see [docs/testing.md](docs/testing.md).

Logs are in `sdmc:/3ds/bento/log.txt`, and BETA LINE's in `sdmc:/3ds/beta/logs/bento/`.

## Credits

BENTO's own code is MIT licensed. What it's built with:

- The font code is GIBSON POCKET's, and the fonts are public domain.
- Lua 5.4.7 (MIT) is in `third_party/lua`.
- minimp3 (CC0) and stb_vorbis (public domain) decode music.
- libarchive, libjpeg-turbo and libpng, from devkitPro's portlibs, open comics and books.
- libnfs 8.0.1 (LGPL-2.1) is a submodule, built by `third_party/libnfs-3ds`.

The full list, with licences, is in [PROVENANCE.md](PROVENANCE.md).
