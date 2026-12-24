# The packages

Install one with `pkg install <name>` in a Shell. Each opens its own window, from its tile in the menu or by its name in a
Shell. Square brackets mark what you can leave out.

[music](#music) · [deadzone](#deadzone) · [books and comics](#books-and-comics) · [octoquill](#octoquill) ·
[nedflix](#nedflix) · [gopher, gemini and irc](#gopher-gemini-and-irc) · [vnc](#vnc)

## music

`music [folder | file | list.m3u]`

Plays MP3 and Ogg Vorbis from the SD card (`sdmc:/music` unless told otherwise), or from a share through an `.m3u` of
`nfs://` or `http://` URLs. It needs `sdmc:/3ds/dspfirm.cdc`, which DSP1 saves once.

| Key | Does |
|---|---|
| A | Plays from the picked song to the end of the folder. On the playing song: pause |
| Left / Right | The song before / after |
| `[` / `]` | Back / on 10 seconds |
| Space | Pause |
| `s` | Stop |

Songs stream as they play, so length doesn't matter. Only an `http://` song is fetched whole first (32 MB at most).

The music goes on when the window closes. The status bar shows the song and the time, and the ♪ button at the taskbar's
right end brings up the **MUSIC panel**, which also comes up when a song starts:

- a bar to tap or drag to any place in the song
- back, -15 s, pause, +30 s, next and stop
- the volume, from 25 to 400%. It starts at 200% because the 3DS speaker is quiet, and a limiter keeps it from clipping.
  It's kept in `sdmc:/3ds/bento/volume`

## deadzone

`deadzone [folder]`

Podcasts kept on the SD card (`sdmc:/podcasts` unless told otherwise). Put the feeds' URLs in `feeds.txt` there, one a
line; an OPML file works too. Each show is a folder of its own.

| Key | Does |
|---|---|
| `u` | Refreshes the feeds. Nothing else waits on the network |
| A | Downloads an episode, or plays it from where you were |
| Left / Right | Back 15 s / on 30 s |
| `x` | Marks it played |
| `d` twice | Deletes it |

- Downloads run in the background into `NAME.part`. One that stalls picks up where it stopped.
- The library, the episode lists and playing all work with no signal.
- Audio copied into a show's folder from elsewhere (`0007 - Ep 7 The Quarry (2016).mp3`) is matched to the feed's
  episodes by title. What doesn't match is listed anyway.

## books and comics

`books [book.epub | book.txt | folder]` opens EPUB and plain-text books, a page at a time in a bigger font (`sdmc:/books`
unless told otherwise).

| Key in books | Does |
|---|---|
| Right, Down, A | Next page |
| Left, Up | Back |
| `f` | Big or small font |
| `c` | Goes to a chapter |
| `r` | Book mode |

`comics [comic | folder | picture]` opens .cbz, .cbr or any zip, rar or 7z of pictures, folders of pictures, and single
JPEG or PNG pictures (`sdmc:/comics` unless told otherwise).

| Key in comics | Does |
|---|---|
| Left / Right, A | Turns the page |
| Up / Down | Scrolls it |
| `z` | Fits the width, or the whole page |
| `g` | Goes to a page |
| `r` | Book mode |

**Book mode** turns the page for holding the console on its side like a book: top screen on the left, then on the right,
then back. The page fills the top screen (240x400) and the D-pad turns with it.

Both keep your place in everything you open (`data/books/places` and `data/comics/places`).

## octoquill

`octoquill [folder]`

Write in a GitHub repo with no signal. The folder (`sdmc:/octoquill` unless told otherwise) needs two files:

- `token`: a GitHub token that can write to the repo
- `repos.txt`: `owner/name [branch]`, one a line

| Key | Does |
|---|---|
| `s` | Copies the repo's text files to the card, and sends what's waiting |
| A | Edits a file in the Editor |
| `c` | Commits it |
| `o` / `t` | In a conflict: commits yours over it / takes theirs, and keeps yours as `NAME.mine` |

A commit goes into an outbox first and is sent through GitHub's Contents API when it can be, so one made offline lands on
the next `s`. A file that changed on GitHub too is a conflict, and waits for you to choose.

## nedflix

`nedflix [server:port token]` (New 3DS only)

Starts the Nedflix player, which is a program of its own inside the package. Give it the server and its LAN_TOKEN once; they
are saved in `sdmc:/3ds/nedflix.cfg`. BENTO closes, and Nedflix starts it again when you quit.

## gopher, gemini and irc

- `gopher [host[:port][/type/selector]]`: a Gopher browser. It starts at gopher.floodgap.com.
- `gemini [url]`: a Gemini browser over TLS. Certificates are trusted on first use: each site's fingerprint is kept in
  `data/gemini/known_hosts`, and one that changed stops and asks before going on.
- `irc [server [port [nick [#channel]]]]`: an IRC client, plain text on port 6667. What you give it is remembered for next
  time. A private message, or somebody saying your name, puts up a notice when another window is in front.

## vnc

`vnc host[:display | ::port] [password]`

Shows a window-sized piece of the remote screen at full size and pans at its edges. It uses raw 16-bit pixels, and no
password or a VNC password. Leave the password off and it asks.

| Key | Does |
|---|---|
| D-pad | Moves the pointer |
| A / B / Tab | Clicks left / right / middle |
| Ctrl+T | Switches between moving the pointer and sending keys |

The connection isn't encrypted, so keep it to your own network.

## Where packages come from

The list is this repo's [`.bento-pkgs/`](../.bento-pkgs) on GitHub. BENTO uses a PULLDOWN share instead if the console has
one (`server=` in `sdmc:/3ds/pulldown/config.ini`, NFS or HTTP, plus `/.bento-pkgs`), and `source=` in
`sdmc:/3ds/bento/pkg.cfg` overrides both.

- An installed package is in `sdmc:/3ds/bento/apps/<name>/`. It's downloaded whole into `<name>.new/` first, so an install
  that fails leaves the old copy.
- Its own data is in `sdmc:/3ds/bento/data/<name>/`, which installs, updates and removes never touch.
- Its file list is checked, so nothing in a package's list can write outside its folder.
