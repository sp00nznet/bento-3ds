# Making a package

A package is a folder in `pkgs/`:

| File | What it is |
|---|---|
| `PKG` | `version=1.1` and `about=one line`. A `bundle=<path>` line copies in a file built elsewhere (`pkgs/nedflix` takes nedflix.3dsx that way) |
| `main.lua` | The program |
| `icon.txt` | Its tile: 12 lines of 12 characters. `#` ink, `r` red, `b` blue, `y` yellow, `g` green, `w` white, `d` grey, `.` nothing |
| anything else | `require` finds `.lua` files beside `main.lua` |

The tile's second line is `about=` up to the first colon, 18 characters at most.

In `main.lua`:

- `arg` holds the words typed after the name.
- `APP.dir` is the installed folder and `APP.data` the package's own data folder.
- When the window is closed, `w:wait` gives nil, `"closed"`: save what's worth keeping and end. **Stop** in Tasks closes it the
  same way, and interrupts what hasn't ended 3 seconds later.
- `APP.restored` is true when BENTO reopened it with the session: don't start making noise.

**To ship it:** raise `version=`, run `python tools/pkg_publish.py` (or `python tools/pkg_publish.py todo` for one), then
commit and push `.bento-pkgs/`. `pkg update` picks it up. `--share DIR` writes to `DIR/.bento-pkgs` instead.

**To learn from:** `pkgs/todo` and `pkgs/life` are small. `pkgs/gopher` and `pkgs/irc` use windows and the network,
`pkgs/vnc` draws pixels.

## What a package can call

Besides what's below there are Lua's own libraries and the shell commands (`ls`, `cp`, `open`...). Everything that waits yields to
the desktop, so nothing blocks it.

`bento.notify`, `bento.clip` and `w:focused` came with 0.10. A package that should run on older ones tests for them first:
`if bento.notify then`.

### Windows

| Call | Does |
|---|---|
| `w = bento.window(title, [w, h])` | Opens a window. It stays up after the program ends, until X |
| `w:title(s)`, `w:status(s)` | The title bar; a line at the bottom |
| `w:rows()`, `w:cols()` | Its size in characters |
| `w:isopen()`, `w:close()` | |
| `w:focused()` | Whether it's the window in front |
| `w:font('big' \| 'small')` | The 6x10 font (cells 6x12) for reading, or the usual 5x8 |
| `w:book('left' \| 'right' \| false)` | A 240x400 page filling the top screen, for a console held on its side with the top screen on that side. The D-pad is turned to match. `false` makes it a window again |

### Lines of text

| Call | Does |
|---|---|
| `w:add(text, [color])` → n | Appends a line, wrapped to the window. Colors: `ink dim title link sel alert` |
| `w:set(n, text, [color])`, `w:clear()`, `w:count()` | Changes line n; empties; counts |
| `w:select(n)`, `w:select()` | Highlights line n (0: none) and scrolls it into view; which one it is |
| `w:top(n)`, `w:top()` | Scrolls line n to the top; which one is there |
| `w:follow(true)` | Keeps the newest line in view, for chat |

### Keys and typing

| Call | Does |
|---|---|
| `w:wait([ms])` → key | `"up"`, `"down"`, `"left"`, `"right"`, `"enter"`, `"back"`, `"esc"`, `"tab"`, a character, `"^c"`, or `"line", text`. nil after `ms`; nil, `"closed"` when the window is gone |
| `w:input(p, [text])` → text or nil | Asks for one line and waits |
| `w:prompt(p, [text])`, `w:prompt(nil)` | An input line that stays (Enter queues a `"line"` event); hides it |

### Pixels

| Call | Does |
|---|---|
| `w:canvas(w, h)` → w, h | Turns the window into an RGB565 picture, up to 512x512 |
| `w:canvas(false)` | Back to lines |
| `w:blit(x, y, w, h, data)` | Writes w*h little-endian RGB565 pixels, clipped |
| `w:fill(x, y, w, h, rgb565)` | Fills |
| `w:pointer(x, y)`, `w:pointer()` | A crosshair over the picture; hides it |
| `w, h, pixels = bento.image(data[, maxw, maxh])` | Decodes a JPEG or PNG, shrunk to fit, for `w:blit` |

### Network

| Call | Does |
|---|---|
| `bento.get(url)` → data or nil, err | An `http(s)://` or `nfs://` file. Certificates aren't checked |
| `status, body = bento.http(method, url[, headers, body])` | Any request, with headers like `{['Authorization'] = '...'}`, and the body whatever the status. nil, err with no answer |
| `bento.download(url, path)` | Queues a download to the SD card, through `path.part`. One that stops goes on from there |
| `bento.downloads()`, `bento.cancel(path)` | The queue, as a list of `{url, path, got, size, state, err}` (state: `waiting`, `getting`, `done`, `failed`); drops one |
| `c = bento.tcp(host, port)` → c or nil, err | Connects (8 s limit) |
| `c = bento.tls(host, port)`, `c:fingerprint()` | The same over TLS 1.2. The certificate is **not** checked against any authority: compare its SHA-256 fingerprint with one you kept |
| `c:send(s)`, `c:recv([ms])`, `c:close()` | `recv` waits for data, or gives `""` after `ms`; nil, `"closed"` at the end |

### Music

| Call | Does |
|---|---|
| `bento.music.play(list[, i[, from]])` | Plays a list of songs (paths or URLs; MP3, Ogg) from song i, `from` seconds in. nil, why without the sound firmware |
| `bento.music.status()` | `{state, path, index, count, pos, len, err}`. State is `stopped`, `loading`, `playing` or `paused`; pos and len are seconds |
| `bento.music.pause([on])`, `stop()`, `skip(n)`, `seek(s)` | Pauses (or toggles); stops; moves n songs; jumps to s seconds |
| `bento.music.volume([percent])` | The volume, 25 to 400. Sets it when given |

### Files, the desktop and the rest

| Call | Does |
|---|---|
| `bento.open(path)` | Opens a file in the app its kind belongs to, as A in Files does |
| `bento.archive(path)`, `bento.unpack(path, name)` | The files in a zip, rar or 7z; one of them as a string |
| `bento.notify(text)` | A notice on the top screen for a few seconds, under the app's name. Meant for when its window isn't in front |
| `bento.clip([text])` → text | The clipboard, set first when given |
| `bento.start(line)` | Runs a shell line as a background task |
| `bento.launch(path [, back])` | Starts a `.3dsx`. With `back`, BENTO's own path is the program's argv[1], so it can start BENTO again |
| `bento.keep(args...)` | What the session reopens this app with, instead of the words it was started with. Call it before opening the window, and leave passwords out |
| `sleep(ms)` | Waits without blocking |
| `bento.base64(s)`, `bento.vncauth(password, challenge)` | Base64; VNC's DES answer to a 16-byte challenge |
