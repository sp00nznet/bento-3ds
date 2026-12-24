# BENTO

A small desktop for the 3DS, in the spirit of Damn Small Linux: one homebrew app that takes over both screens
with its own windows, taskbar, launcher and apps. It runs on top of the 3DS system software, so Wi-Fi, sound,
the GPU and sleep keep working.

![BENTO](docs/hero.gif)

## Install
1. A 3DS with [Luma3DS](https://github.com/LumaTeam/Luma3DS) and the Homebrew Launcher.
2. Copy `bento.3dsx` from the [latest release](https://github.com/sp00nznet/bento-3ds/releases) to `sdmc:/3ds/`.
3. For music and podcasts, dump the sound firmware once with DSP1 (`sdmc:/3ds/dspfirm.cdc`).
4. Start BENTO, open Packages in the menu (or type `pkg` in a Shell) and install what you like. Packages come
   from this repo's [`.bento-pkgs/`](.bento-pkgs) over HTTPS; nothing else needs setting up.

- **Top screen:** the desktop. Windows can overlap; the status bar shows the focused window, Wi-Fi, battery and the clock.
- **Bottom screen:** the taskbar (MENU / DESK / KEYS, then one button per window), and below it one of:
  - **MENU**: the launcher: a page of BENTO's own tiles (Files, 3DS apps, Shell, Notes, Trash, Packages, About, Close all, Exit), then your installed apps
  - **DESK**: the desktop in miniature: tap a window to focus it, drag it to move it, drag its corner to resize, double-tap its title to maximize; under it, the focused window's buttons, if it has any (Files does)
  - **KEYS**: a touch keyboard with Shift and Ctrl; keys go to the focused window. It comes up by itself when a typing app opens
- **It remembers (0.9):** your windows come back where they were, in the same order, after a restart, a power-off or a
  program you started (`3ds/bento/session`): folders, files, shells and apps. An app starts again rather than being
  frozen, so it shows what it would when you open it; music doesn't start playing by itself. Hold L while BENTO starts
  to leave them closed. If BENTO goes down within 10 seconds of opening them, the next start leaves them closed by itself.
- **Power on into BENTO (0.9):** see below.
- **Net apps, as packages:** each opens its own window.
  - `gopher [host[:port][/type/selector]]`: a Gopher browser (default gopher.floodgap.com).
  - `gemini [url]`: a Gemini browser over TLS. Certificates are trusted on first use: each site's fingerprint is
    kept in `data/gemini/known_hosts`, and a changed one stops and asks before going on.
  - `irc [server [port [nick [#channel]]]]`: an IRC client (plain-text port 6667; remembered for next time).
  - `vnc host[:display] [password]`: a VNC viewer (raw 16-bit pixels, no password or a VNC password). It shows a
    window-sized piece of the remote screen 1:1 and pans at the edges; arrows move the pointer, A/B/Tab click left,
    right, middle, Ctrl+T switches to sending keys.
- **Readers (0.7), as packages:**
  - `comics [comic | folder | picture]`: comics (.cbz, .cbr, or any zip/rar/7z of pictures), folders of pictures and
    single JPEG/PNG pictures (default `sdmc:/comics`). Left/Right or A turn the page, Up/Down scroll it, `z` fits the
    width or the whole page, `g` goes to a page.
  - `books [book.epub | book.txt | folder]`: EPUB and plain-text books, a page at a time in a bigger font (default
    `sdmc:/books`). Right/Down/A next page, Left/Up back, `f` big or small font, `c` goes to a chapter.
  - **Book mode**, in both: `r` turns the page for holding the console on its side like a book, top screen on the
    left, then on the right, then back. The page fills the top screen (240x400) and the D-pad turns with it.
  - Each keeps your place in every comic and book (`data/comics/places`, `data/books/places`).
- **Podcasts and writing (0.8), as packages, the 3DS versions of our Android apps:**
  - `deadzone [folder]`: podcasts kept on the SD card (default `sdmc:/podcasts`). Feeds are the URLs in
    `feeds.txt` there (one a line; an OPML file works too), and each show is a folder of its own. Nothing waits on
    the network but a refresh (`u`): the library, the episode lists and playing what's downloaded all work with no
    signal. A on an episode downloads it (in the background, on into `NAME.part`; a stalled one picks up where it
    stopped) or plays it from where you were. Audio copied into a show's folder from elsewhere
    (`0007 - Ep 7 The Quarry (2016).mp3`) is matched to the feed's episodes by title; what doesn't match is listed
    anyway. Left/Right jump 15 s back / 30 s on, `x` marks played, `d` twice deletes.
  - `octoquill [folder]`: write in a GitHub repo with no signal (default `sdmc:/octoquill`, with a `token` file and a
    `repos.txt` of `owner/name [branch]`). `s` copies a repo's text files to the card, A edits one in the Editor,
    `c` commits it: the commit goes into an outbox first and is sent through GitHub's Contents API (one `PUT`, no
    git) when it can be, so a commit made offline lands on the next `s`. A file changed on GitHub too is a
    conflict that waits: `o` commits yours over it, `t` takes theirs and keeps yours as `NAME.mine`.
  - `nedflix [server:port token]` (0.8.2, New 3DS only): starts the Nedflix player (its own .3dsx, in the package),
    after saving `sdmc:/3ds/nedflix.cfg` when given the server and its LAN_TOKEN. BENTO closes, and Nedflix starts
    BENTO again when you quit it: `bento.launch(path, true)` passes BENTO's path as the program's argv[1].
- **Music (0.6):** `music [folder | file | list.m3u]` (a package) plays MP3 and Ogg Vorbis from the SD card
  (default `sdmc:/music`), or from the share through an `.m3u` of `nfs://` or `http://` URLs. A plays from the picked
  song to the end of the folder. Songs stream as they play, so length doesn't matter (an hour's podcast is fine);
  only an `http://` song is fetched whole first (32 MB at most). Left/Right skip, `[` `]` jump 10 s, space or A on the playing song pauses. The music
  goes on when the window closes: the status bar shows the song and time, and the ♪ button at the taskbar's right end
  brings up the **MUSIC panel** on the bottom screen (0.8.1; it also comes up when a song starts): a bar to tap or drag
  to any place in the song, back / -15 s / pause / +30 s / next / stop, and volume (25-400%, 200% to start: the 3DS
  speaker is quiet; a limiter keeps it from clipping; kept in `3ds/bento/volume`). Needs the sound firmware every Luma setup should have: `sdmc:/3ds/dspfirm.cdc`, which DSP1 dumps once.
- **Apps (0.9: tiles):** installed packages have tiles with icons on the menu's Apps pages. A tap starts one in the
  background, so no shell waits on it; `start <app> [args]` does the same from a shell. A background task that prints
  anything, or fails, gets a Shell window showing it when it ends.
- **Launching (0.4):** A on a `.3dsx` in Files (twice: BENTO closes) or `launch path.3dsx` in the shell starts it
  through Luma3DS's homebrew loader, the way the Homebrew Launcher does. That's how our ports, GIBSON POCKET (SSH) and
  the Nedflix player run from BENTO. Unsaved work blocks it. It needs Luma, so it can't work in Azahar (BENTO says so).
- **Packages (0.3):** `pkg` in the shell (or Packages in the menu) lists what's on the share, and
  `pkg install <name>`, `pkg update`, `pkg remove <name>`, `pkg installed` manage it. An installed package runs by
  name (`todo add milk`). They come from this repo's `.bento-pkgs/` on GitHub, or from a PULLDOWN share if you have one (`server=` in
  `sdmc:/3ds/pulldown/config.ini`, NFS or HTTP, plus `/.bento-pkgs`); `source=` in `sdmc:/3ds/bento/pkg.cfg` overrides both. Installs land in `sdmc:/3ds/bento/apps/<name>/`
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
  - **Editor**: plain text, tabs kept, CRLF kept, auto-indent; long lines wrap (0.8; Ctrl+W scrolls sideways
    instead); Ctrl+S saves (through a `.tmp` file). Closing with
    unsaved changes takes a second X, and Close all / Exit leave such a window open. Notes in the menu opens
    `sdmc:/3ds/bento/notes.txt`.
  - **Files**: browse the SD card, type a name to jump to it. A opens a file in the app its kind belongs to (0.9): songs
    in `music`, comics, archives and pictures in `comics`, EPUBs in `books`, text in the Editor, anything else in the
    Viewer (`open <file>` in the shell does the same). If that app isn't installed it says which one, and A again shows
    the bytes. The buttons under DESK (0.9), or Ctrl+C, X, V, R, D, N on the keyboard:
    - **Copy**, **Cut**, **Paste**: files, or folders with everything in them. A name that's taken gets ` (2)`. A copy is
      made as `NAME.copying` and renamed when it's whole, on its own thread; **Stop** drops it.
    - **Rename**, **Folder** (a new one): type the name, Enter; Esc doesn't.
    - **Delete** puts it in the **Trash** (`sdmc:/3ds/bento/trash`, a tile in the menu). There the last two buttons are
      **Erase** and **Empty**, each asked twice; to take something back, Cut it and Paste it where it goes.
    - It won't move, rename or delete `Nintendo 3DS`, `luma`, `boot.firm`, `boot.3dsx` or BENTO's own folder.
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

## Power on into BENTO
`boot on` in a Shell makes BENTO `sdmc:/boot.3dsx`, the file Luma3DS's homebrew loader starts when it isn't told which.
From then on a program you start from BENTO comes back to BENTO when it ends (if it was built with a current libctru).
To have the console start there too, hold SELECT while turning it on, set **Hbmenu autoboot** to **3DS** and press START
(that needs the Homebrew Launcher Loader title most Luma setups have). Exit in BENTO's menu goes to the HOME Menu.

What was `boot.3dsx` (the Homebrew Launcher) is kept as `sdmc:/3ds/hbmenu.3dsx`, under 3DS apps; `boot off` puts it back.
When you update `sdmc:/3ds/bento.3dsx`, BENTO copies it over at its next start, and runs it at the one after.

*Tested in Azahar as far as it goes (the files, not the loader); not yet on a console.*

Plan and later steps: [docs/plan.md](docs/plan.md).

## Making a package
A package is a folder in `pkgs/` with a `PKG` file (`version=1.1`, `about=one line`) and a `main.lua`, plus any other
files (`require` finds `.lua` files beside `main.lua`). In `main.lua`, `arg` holds the words typed after the name,
`APP.dir` is the installed folder, `APP.data` the package's data folder and `APP.restored` true when BENTO reopened it
with the session (don't start making noise); `print`, `sleep(ms)`, `bento.get(url)`
and the shell commands all work. `python tools/pkg_publish.py` copies every package into `.bento-pkgs/` (commit and push it to
ship) and rewrites the index; `--share DIR` writes to `DIR/.bento-pkgs` instead; `python tools/pkg_publish.py todo` does one. Bump `version=` to ship an update: `pkg update` picks it up.
Its tile shows `about=` up to the first colon (18 characters at most) and `icon.txt`: 12 lines of 12 characters, `#` ink,
`r` red, `b` blue, `y` yellow, `g` green, `w` white, `d` grey, `.` nothing.
Examples: `pkgs/todo`, `pkgs/life`, and with windows and the network, `pkgs/gopher`, `pkgs/gemini`, `pkgs/irc`,
`pkgs/vnc`, `pkgs/music`, `pkgs/comics`, `pkgs/books`, `pkgs/deadzone`, `pkgs/octoquill`.
A `bundle=<path>` line in PKG copies in a file built elsewhere (`pkgs/nedflix` takes nedflix.3dsx from the Nedflix repo).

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
| `w:canvas(w, h)` → w, h | turns the window into an RGB565 picture (lines stop showing) |
| `w:blit(x, y, w, h, data)`, `w:fill(x, y, w, h, rgb565)` | writes w*h little-endian RGB565 pixels (clipped); fills |
| `w:pointer(x, y)` / `w:pointer()` | a crosshair over the canvas; hides it |
| `c = bento.tcp(host, port)` → c or nil, err | connects (8 s limit) |
| `c = bento.tls(host, port)`, `c:fingerprint()` | the same over TLS (mbedtls 2.28, TLS 1.2); the certificate is NOT checked against any authority: compare `c:fingerprint()` (SHA-256) with one you kept |
| `c:send(s)`, `c:recv([ms])`, `c:close()` | recv waits for data (or "" after ms); nil, `"closed"` at the end |
| `bento.get(url)` → data or nil, err | an `http(s)://` or `nfs://` file (http through libcurl: redirects, gzip, TLS 1.2; certificates not checked) |
| `status, body = bento.http(method, url[, headers, body])` | any request (`{['Authorization'] = '...'}`); the body whatever the status; nil, err with no answer |
| `bento.download(url, path)`, `bento.downloads()`, `bento.cancel(path)` | a queue of downloads to the SD card on their own thread, one at a time, through `path.part` (resumed with a Range request); the list is `{url, path, got, size, state, err}`, state waiting, getting, done or failed |
| `bento.base64(s)` | |
| `bento.start(line)` | runs a shell line as a background task |
| `bento.keep(args...)` | what the session reopens this app with, instead of the words it was started with; before its window opens. Leave passwords out |
| `bento.open(path)` | opens a file in the app its kind belongs to, as A in Files does |
| `bento.vncauth(password, challenge)` | VNC's DES answer to a 16-byte challenge |
| `w:book('left' \| 'right' \| false)` | the window becomes a 240x400 page filling the top screen, turned for a console held on its side (top screen on that side), D-pad turned to match; false makes it a window again |
| `w:font('big' \| 'small')` | the 6x10 font (cells 6x12) for reading, or the usual 5x8 |
| `w:canvas(false)` | back to lines from pixels |
| `bento.archive(path)`, `bento.unpack(path, name)` | the files in a zip/rar/7z (libarchive), and one of them as a string |
| `w, h, pixels = bento.image(data[, maxw, maxh])` | a JPEG or PNG decoded and shrunk to fit, as RGB565 for `w:blit` |
| `bento.music.play(list[, i[, from]])` | plays a list of songs (paths or URLs; MP3, Ogg) from song i on (from seconds into it), on its own thread; nil, why without the sound firmware |
| `bento.music.status()` | `{state, path, index, count, pos, len, err}`; state is stopped, loading, playing or paused; pos and len in seconds |
| `bento.music.pause([on])`, `stop()`, `skip(n)`, `seek(s)` | pause (or toggle), stop, move n songs, jump to s seconds |
| `bento.music.volume([percent])` | the volume, 25 to 400; sets it when given |
| `sleep(ms)`, `bento.launch(path [, back])`, `APP.dir`, `APP.data`, `arg` | |

Everything that waits yields to the desktop; nothing blocks it.

## Build and test
- `./build.sh`: builds in the `devkitpro/devkitarm` container (Docker) and copies to `build/out/<ver>/`;
  `SHARE=DIR` also puts it on a PULLDOWN share as **bento**. `NOPUB=1 ./build.sh` only builds.
- `python tools/azahar_run.py all` runs every scenario below, four Azahars side by side. One at a time:
  `files` (0.9: every button, awkward names, a stopped copy, the Trash, and the card compared byte for byte), `session`
  (0.9: three starts: windows opened, brought back the same, and left closed after a bad start), `boot` (0.9: on, an
  update, off, checked on the card), `tour` (desktop), `shell` (Shell and Editor), `pkg` (packages, from a local HTTP
  server standing in for the share, with a hostile package that must be refused), `net` (gopher, irc and the Apps
  tile against `tools/fake_servers.py`, and launching, which must be refused cleanly in Azahar), `gemini` (TLS,
  trust on first use, a changed certificate; checks the kept fingerprints are the real ones) and `vnc` (pixels, a
  click at a known spot, panning, keys, a password login and a wrong one) and `music` (songs made by ffmpeg: MP3
  and Ogg, stereo and mono, a broken file skipped, pause from the window and the taskbar, skip, seek, stop, playing
  on after the window closes), `comics` (a CBZ made from ffmpeg's test patterns: page order, scrolling, both fits, book
  mode both ways with the D-pad turned, a broken file, pictures in a folder) and `books` (an EPUB built by the test:
  entities, a heading, odd hrefs; pages, fonts, book mode, chapters, the place kept, a plain .txt), `deadzone`
  (`tools/fake_podcast.py`: a feed behind a token, an enclosure behind a redirect, a download that stalls halfway and
  must resume byte for byte, a copied file matched to its episode, the place kept) and `octoquill`
  (`tools/fake_github.py`: sync, edits in the Editor, commits, two conflicts resolved each way, checked against what
  "GitHub" ends up with): drive BENTO in
  a portable Azahar (`AZAHAR=` its folder, `AZAHAR_USER=` a user folder for the test) through the autopilot (`sdmc:/3ds/bento/auto.txt`, commands listed in `source/main.c`), save
  `docs/screenshots/*.png` and check the log (under the autopilot, shell output is copied there as `| ` lines).
  Each prints PASS or FAIL. `script --script <file>` runs any autopilot file without checks.

Logs: `sdmc:/3ds/bento/log.txt`, plus BETA LINE's `sdmc:/3ds/beta/logs/bento/`.

The font code is GIBSON POCKET's, the fonts are public domain, Lua 5.4.7 is vendored in `third_party/lua` (MIT),
minimp3 (CC0) and stb_vorbis (public domain) decode music, libarchive, libjpeg-turbo and libpng (from devkitPro's portlibs) open comics and books, and libnfs 8.0.1 (LGPL-2.1) is a submodule built by `third_party/libnfs-3ds`, as in PULLDOWN; see PROVENANCE.md.
BENTO's own code is MIT licensed.
