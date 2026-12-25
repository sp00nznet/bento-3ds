"""Drive BENTO in Azahar through its autopilot and keep the proof (after gibson-pocket-3ds/tools/azahar_run.py).

    python tools/azahar_run.py all         every scenario, four Azahars side by side; a line for each, logs in build/tests/
    python tools/azahar_run.py tour        every step-1 feature, screenshots in docs/screenshots/
    python tools/azahar_run.py title       just boot it and grab the window

Writes auto.txt into sdmc:/3ds/bento in a portable Azahar copy (F:/tools/azahar/bento-0), seeds a few files to
browse, starts the .3dsx, turns each "shot <name>" in the app's log.txt into docs/screenshots/<name>.png, then checks
the log against the tour's expectations. Exits 1 on a failure.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
AZ = Path(os.environ.get("AZAHAR", "F:/tools/azahar/azahar-windows-msvc-2126.2"))   # a portable Azahar
INST = Path(os.environ.get("AZAHAR_USER", "F:/tools/azahar/bento-0"))   # its user folder, for this test

# Windows cascade from (8,18) in steps of (16,12). DESK draws the top screen at 0.8 from y=24 on the bottom screen.
TOUR = r"""wait 1500
shot boot
tap 160 54
wait 400
shot apps
type bento
button A
wait 300
type rea
button A
wait 400
panel DESK
shot viewer
button DOWN
button DOWN
button SELECT
wait 200
shot maximized
button SELECT
drag 60 52 100 60
wait 300
shot moved
drag 308 196 268 166
wait 300
shot resized
button L
wait 200
shot cycled
button B
wait 300
shot up
button X
wait 200
button START
tap 57 166
wait 300
button DOWN
button DOWN
button DOWN
button DOWN
button DOWN
button DOWN
button DOWN
button A
wait 300
shot about
button L
button L
button Y
tap 300 100
wait 200
shot keys
button START
tap 265 166
"""
# Step 2: the Shell (file commands, Lua, a runaway loop stopped with Ctrl+C, sleep) and the Editor (new file, save,
# the unsaved-changes guard). "|" lines in the log are the shell's output.
SHELL = r"""wait 1000
tap 265 54
wait 300
shot shell-open
type help
key Enter
type cd 3ds/bento
key Enter
type ls
key Enter
type mkdir t
key Enter
type cp readme.txt t
key Enter
type mv t/readme.txt t/r2.txt
key Enter
type ls t
key Enter
type cat t/r2.txt
key Enter
wait 500
type rm t/r2.txt
key Enter
type rmdir t
key Enter
type ls
key Enter
type 2^10
key Enter
type for i=1,3 do print(i*i) end
key Enter
type pwd
key Enter
wait 300
shot shell-cmds
type while true do end
key Enter
wait 1500
shot shell-running
key Ctrl
type c
wait 300
type sleep(300) print('woke')
key Enter
wait 800
type cat nothere.txt
key Enter
type edit hello.txt
key Enter
wait 300
type hello bento
key Enter
type second line
key Ctrl
type s
wait 300
shot editor
button X
wait 200
type cat hello.txt
key Enter
wait 300
type edit hello.txt
key Enter
wait 300
type x
button X
wait 200
shot guard
button X
wait 200
type view readme.txt
key Enter
wait 300
shot shell-view
button X
wait 200
shot shell-end
button START
tap 265 166
"""
SHELL_EXPECT = [
    r"\| BENTO shell, Lua 5\.4\.7",
    r"\| files:  ls",
    r"\| shots/ +auto\.txt +log\.txt +readme\.txt",
    r"\| r2\.txt",
    r"\| line 59 col col",
    r"\| 1024\.0",
    r"\| 1\n.*\| 4\n.*\| 9",
    r"\| sdmc:/3ds/bento/?$",
    r"shot shell-running \(2 windows, top: Shell ",
    r"\| (shell:1: )?interrupted",
    r"\| woke",
    r"\| sdmc:/3ds/bento/nothere\.txt: No such file",
    r"saved sdmc:/3ds/bento/hello\.txt, 2 lines",
    r"\| hello bento\n.*\| second line",
    r"shot guard \(3 windows, top: \*hello\.txt - Editor",
    r"shot shell-view \(3 windows, top: View - readme\.txt",
    r"shot shell-end \(2 windows, top: Shell ",
    r"launch Exit",
    r"\d quit$",
]
# Step 3: packages, from a local HTTP server standing in for the share (pkg_publish.py writes it), including an old
# todo already installed with its data (an update must keep the data) and a hostile package whose MANIFEST climbs out.
PKG = r"""wait 1000
tap 265 110
idle
wait 300
shot pkg-list
type pkg install life
key Enter
idle
type life 3
key Enter
idle
shot life
type pkg update
key Enter
idle
type todo add buy milk
key Enter
idle
type todo
key Enter
idle
type pkg install evil
key Enter
idle
type pkg list
key Enter
idle
shot pkg-after
type pkg remove life
key Enter
idle
type pkg installed
key Enter
idle
type life
key Enter
idle
shot pkg-end
type pkg install nedflix
key Enter
idle
type nedflix 10.0.0.9:3000 tok
key Enter
idle
shot nedflix
button START
tap 265 166
"""
# Step 4: apps with windows over TCP (gopher, irc against tools/fake_servers.py) and launching a .3dsx, which must
# be refused cleanly here (Azahar has no Luma loader) from the shell and, after the confirm, from Files.
NET = r"""wait 1000
tap 265 54
wait 300
type gopher 127.0.0.1:7070
key Enter
wait 1500
shot gopher-menu
button A
wait 1200
shot gopher-text
button B
wait 300
button DOWN
button DOWN
button A
wait 300
type bento
key Enter
wait 1200
shot gopher-search
button X
idle
type irc 127.0.0.1 6667 tester #bento
key Enter
wait 2000
type hello
key Enter
wait 1200
type psst tester
key Enter
button L
wait 1500
shot notice
button R
type /me waves
key Enter
wait 500
shot irc
type /quit bye
key Enter
idle
button X
wait 200
type launch sdmc:/3ds/bento/fake.3dsx
key Enter
idle
type files sdmc:/3ds/bento
key Enter
idle
type fake
button A
wait 200
shot launch-armed
button A
wait 300
shot launch-refused
button X
button START
tap 98 206
wait 500
shot apps-list
tap 265 54
idle
wait 300
shot apps-started
button START
tap 36 206
tap 265 166
"""
NET_EXPECT = [
    r"\+ TXT About this hole",
    r"\+ DIR A submenu",
    r"shot gopher-menu \(3 windows, top: Gopher - 127\.0\.0\.1/ ",
    r"\+ This is a gopher text file\.",
    r"shot gopher-text \(3 windows, top: Gopher - 127\.0\.0\.1/about\.txt ",
    r"\+ you searched for: bento",
    r"shot gopher-search \(3 windows, top: Gopher - 127\.0\.0\.1/search ",
    r"\+ \d\d:\d\d connected as tester",
    r"\+ \d\d:\d\d <alice> hi from alice",
    r"\+ \d\d:\d\d <tester> hello",
    r"\+ \d\d:\d\d <alice> you said: hello",
    r"notice: irc: <alice> you said: psst tester",     # named, with another window in front
    r"\+ \d\d:\d\d \* tester waves",
    r"shot irc \(3 windows, top: IRC - 127\.0\.0\.1 ",
    r"\| launching needs Luma3DS's homebrew loader",
    r"launch refused: launching needs.*launch refused: launching needs",
    r"shot launch-refused \(3 windows, top: Files - bento ",
    r"menu: 3 apps in ",
    r"shot apps-list \(2 windows, top: Shell ",
    r"launch todo",                                    # the third tile
    r"\| nothing to do",
    r"shot apps-started \(3 windows, top: Shell ",
    r"launch Exit",
    r"\d quit$",
]
NET_SERVER_EXPECT = [r"^NICK tester$", r"^PONG :fake-ping$", r"^JOIN #bento$", r"^PRIVMSG #bento :hello$",
                     r"^PRIVMSG #bento :\x01ACTION waves\x01$", r"^QUIT :bye$"]

# TLS and Gemini against tools/fake_servers.py: gemtext, input (10), a redirect (31), trust on first use for
# 127.0.0.1, and 127.0.0.1:1966 seeded with a wrong fingerprint: refused on Esc, then accepted with "yes".
GEMINI = r"""wait 1000
tap 265 54
wait 300
type gemini gemini://127.0.0.1/
key Enter
wait 3000
shot gem-home
button DOWN
button A
wait 2000
type bento
key Enter
wait 2500
shot gem-ask
button B
wait 300
button DOWN
button A
wait 3000
shot gem-redir
button X
idle
type gemini gemini://127.0.0.1:1966/
key Enter
wait 3000
key Esc
wait 500
shot gem-refused
button X
idle
type gemini gemini://127.0.0.1:1966/
key Enter
wait 3000
type yes
key Enter
wait 3000
shot gem-accepted
button X
idle
button START
tap 265 166
"""
GEMINI_EXPECT = [
    r"\+ Test capsule",
    r"\+ > A page",
    r"\+ ~ Gopher hole",
    r"\+ pre text",
    r"\+ - item",
    r"\+ \| quote",
    r"= first visit: remembered 127\.0\.0\.1's certificate",
    r"\+ Hello, bento!",
    r"\+ This is the page\.",
    r"shot gem-redir \(3 windows, top: Gemini - 127\.0\.0\.1/page ",
    r"= error: certificate changed; not trusted",
    r"shot gem-accepted \(3 windows, top: Gemini - 127\.0\.0\.1:1966/ ",
    r"launch Exit",
    r"\d quit$",
]

# VNC against tools/fake_servers.py: the first frame, a click at a known spot, panning at the edge, keys mode,
# a password login (5941, "bento", DES both ways: mbedtls here, cryptography there) and a wrong password.
VNC = r"""wait 1000
tap 265 54
wait 300
type vnc 127.0.0.1:40
key Enter
wait 5000
shot vnc
button LEFT
button LEFT
button LEFT
button LEFT
button LEFT
button A
wait 1500
shot vnc-click
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
button RIGHT
wait 3000
shot vnc-panned
key Ctrl
type t
type hi
key Enter
wait 500
button X
idle
type vnc 127.0.0.1:41 wrong
key Enter
wait 3000
shot vnc-wrong
button X
idle
type vnc 127.0.0.1:41 bento
key Enter
wait 5000
shot vnc-auth
button START
tap 265 166
"""
VNC_EXPECT = [
    r"= 800x600 at 0,0  pointer mode",
    r"= 800x600 at 99,0  pointer mode",
    r"= 800x600 at 99,0  keys mode",
    r"= refused: wrong password",
    r"launch Exit",
    r"\d quit$",
]
VNC_SERVER_EXPECT = [r"^req full 0 0 398 200$", r"^ptr 159 100 1$", r"^ptr 159 100 0$", r"^req full 99 0 398 200$", r"^key 1 104$", r"^key 1 105$", r"^key 1 65293$", r"^auth ok$", r"^auth bad$"]

COMICS = r"""wait 1000
tap 265 54
wait 300
type comics
key Enter
wait 2500
shot comics-list
button DOWN
button DOWN
button A
wait 5000
shot comics-page1
button DOWN
wait 500
button RIGHT
wait 4000
shot comics-page2
type z
wait 4000
shot comics-whole
type z
wait 3000
type r
wait 4000
shot comics-book-left
button UP
wait 4000
type r
wait 4000
shot comics-book-right
type r
wait 3000
type g
type 3
key Enter
wait 4000
shot comics-goto
button B
wait 1500
button UP
button A
wait 3000
button UP
button A
wait 1500
button A
wait 4000
shot comics-photo
button B
wait 1000
button X
idle
button START
tap 265 166
"""
COMICS_EXPECT = [
    r"\+ Pics/\n.*\+   Broken\.cbz\n.*\+   Test Comic\.cbz",
    r"= 1/3  0%  fit width",                 # page1.jpg, 800x1200: 398 wide, taller than the window
    r"= 1/3  37%  fit width",                # Down scrolled three quarters of a window
    r"= 2/3  0%  fit width",                 # page2.png (Right)
    r"= 2/3  whole page",                    # z
    r"= 2/3  fit width$",                    # book mode: 240 wide, the whole page fits
    r"= 2/3  fit width$(.*\n)*?.*= 1/3  fit width$",   # the D-pad's Up is Left, held like a book: back a page
    r"= 3/3  0%  fit width",                 # g 3: page10.jpg, after page2 (natural order)
    r"\+   Test Comic\.cbz  \(page 3\)",       # the place was kept
    r"= Unrecognized archive format|= .*[Ff]ormat",   # Broken.cbz
    r"= 1/2  ",                              # Pics/a photo.jpg, one of two pictures
    r"launch Exit",
    r"\d quit$",
]

MUSIC = r"""wait 1000
tap 265 54
wait 300
type music
key Enter
wait 2000
shot music
button DOWN
button A
wait 2500
shot music-playing
wait 12000
button A
wait 1500
button A
wait 1000
panel MUSIC
tap 135 125
wait 1000
button RIGHT
wait 2000
button LEFT
wait 1500
type ]
wait 2500
type s
wait 1000
button UP
button A
wait 1000
button B
wait 1000
button DOWN
button A
wait 1500
button X
wait 1500
shot music-bg
type music sdmc:/podcasts/long.mp3
key Enter
wait 3000
type ]
wait 300
type ]
wait 300
type ]
wait 1500
shot music-long
panel MUSIC
tap 160 77
wait 1500
tap 290 170
wait 300
shot music-panel
tap 287 125
wait 1000
button X
button START
tap 265 166
"""
MUSIC_EXPECT = [
    r"\+ More/",
    r"music: sdmc:/music/01 one\.mp3 \(44100 Hz, 2 ch, 4 s\)",
    r"= > 01 one  0:01 / 0:04  \(1 of 4\)",
    r"= > 01 one  0:03 / 0:04  \(1 of 4\)",
    r"music: sdmc:/music/02 two\.ogg \(22050 Hz, 2 ch, 3 s\)",
    r"= > 02 two  0:01 / 0:03  \(2 of 4\)",
    r"music: not an MP3",
    r"music: sdmc:/music/04 three\.mp3 \(32000 Hz, 1 ch, 2 s\)",
    r"= > 04 three  0:01 / 0:02  \(4 of 4\)",
    r"= A plays",                                   # the folder ran out
    r"= \|\| 01 one  0:0\d / 0:04",                 # A on the playing song pauses
    r"= \|\| 01 one[^\n]*\n(.*\n)*?.*= > 01 one",   # and the MUSIC panel's button goes on
    r"= > 02 two[^\n]*\n(.*\n)*?.*= > 01 one[^\n]*\n(.*\n)*?.*= > 02 two",   # next, previous, then ] ran 01 out
    r"= > 02 two[^\n]*\n(.*\n)*?.*= A plays",       # s stopped it
    r"\+   deep",                                   # into More/ and back
    r"shot music-bg \(2 windows, top: Shell",       # the window closed, the music didn't
    r"music: sdmc:/podcasts/long\.mp3 \(44100 Hz, 1 ch, (299\d|300\d) s\)",   # 48 MB, streamed; no Info tag, so its length is from the bitrate
    r"= > long  0:3\d / (49:5\d|50:0\d)",              # three jumps of 10 s
    r"= > long  2[45]:\d\d / [^\n]*\n(.*\n)*?.*= A plays",   # a tap mid-bar, then the panel's stop
    r"launch Exit",
    r"\d quit$",
]

DEADZONE = r"""wait 1000
tap 265 54
wait 300
type deadzone sdmc:/dz
key Enter
wait 2000
shot deadzone
type u
wait 3000
button A
wait 1500
shot deadzone-show
button A
wait 32000
button A
wait 6000
button B
wait 800
button A
wait 1000
button DOWN
button A
wait 500
button DOWN
wait 1200
button A
wait 9000
shot deadzone-playing
type x
wait 1200
button DOWN
type d
wait 300
type d
wait 500
button B
wait 1000
type q
wait 500
button START
tap 265 166
"""
DEADZONE_EXPECT = [
    r"\+ My Test Copy  \(2 here\)",
    r"\+ TestShow  \(not fetched yet\)",
    r"= Test & Show: 3 episodes",
    r"\+ Test & Show  \(2 here\)",
    r"\+      2026-12-03  Episode 3: Long one",       # newest first
    r"\+      2026-11-20  Episode 2 & Friends",       # CDATA
    r"\+   \*  2016-03-12  Episode 1: The Start",     # "0001 - Episode 1 - The Start (3 12 16).mp3", matched
    r"\+   \*  bonus",                                # matches nothing, kept
    r"= 2:08  getting \d\.\d of [12]\.\d MB",
    r"= 2:08  failed: [^\n]*\(A tries again\)",       # the host dropped it halfway
    r"download sdmc:/dz/My Test Copy/2026-12-03 Episode 3 Long one\.mp3: 2\d{6} bytes",
    r"\+   \*  2026-12-03  Episode 3: Long one",       # back out and in: it's here now
    r"notice: Downloads: 1 failed$",
    r"notice: Downloads: here: 2026-12-03 Episode 3 Long one\.mp3",
    r"= m4a: not MP3 or Ogg",
    r"= 0:40  at 0:20  A plays",
    r"music: sdmc:/dz/My Test Copy/0001 - Episode 1 - The Start \(3 12 16\)\.mp3",
    r"= 0:40  at 0:2[4-9]  A plays",                  # from 0:17, kept as it plays
    r"= 0:40  played  A plays",
    r"= d again deletes it",
    r"\+ Test & Show  \(2 here\)[^\n]*\n(.*\n)*?.*launch Exit",
    r"launch Exit",
    r"\d quit$",
]

OCTOQUILL = r"""wait 1000
tap 265 54
wait 300
type octoquill sdmc:/oq
key Enter
wait 2000
type s
wait 5000
shot octoquill
button A
wait 800
button A
wait 500
button A
wait 1000
type Rain.
key Enter
key Ctrl
type s
wait 300
button X
wait 3500
shot octoquill-changed
type c
wait 500
key Enter
wait 3000
button DOWN
button A
wait 1000
type More.
key Enter
key Ctrl
type s
wait 300
button X
wait 3500
type c
wait 500
type Second pass
key Enter
wait 3000
shot octoquill-conflict
type o
wait 3000
button B
wait 500
button DOWN
button A
wait 1000
type Mine.
key Enter
key Ctrl
type s
wait 300
button X
wait 3500
type c
wait 500
key Enter
wait 3000
type t
wait 3000
type s
wait 3000
type q
wait 500
button START
tap 265 166
"""
OCTOQUILL_EXPECT = [
    r"\+ me/novel  \(not synced: s\)",
    r"= me/novel: 0 sent, 3 fetched, 1 not text",          # README and two chapters; not cover.png, not .github/
    r"\+ chapters/",
    r"\+   01 start\.md",
    r"\+ \* 01 start\.md",                                   # saved in the editor: changed
    r"= committed: Update 01 start\.md",
    r"\+ \* 02 next\.md",
    r"= queued; it goes when it can \(chapters/02 next\.md changed on GitHub too",
    r"\+ ! 02 next\.md",
    r"= committed over it",
    r"\+   02 next\.md",
    r"= queued; it goes when it can \(README\.md changed on GitHub too",
    r"= took theirs; yours is README\.md\.mine",
    r"= me/novel: 0 sent, 0 fetched",
    r"launch Exit",
    r"\d quit$",
]

PKG_EXPECT = [
    r"\| from http://127\.0\.0\.1:8399/\.bento-pkgs$",
    r"\| life +1\.1 +the Game of Life",
    r"\| todo +1\.1 +a to-do list.*\[update: 0\.9\]",
    r"\| +main\.lua +\d+ bytes",
    r"\| life 1\.1 installed",
    r"\| generation 3 of 3",
    r"\| 1 updated",
    r"\| added #2",
    r"\| +1\. keep me\n.*\| +2\. buy milk",
    r"\| bad path in package: \.\./\.\./evil\.txt",
    r"\| todo +1\.1 +a to-do list[^\n]*\[installed\]",
    r"\| removed life",
    r"\| todo +1\.1$",
    r"\| sdmc:/> life\n[^|]*\| life: no such command",
    r"\| nedflix 1\.1 installed",
    r"\| saved sdmc:/3ds/nedflix\.cfg\n[^|]*\| starting Nedflix \.\.\.\n[^|]*\| launching needs Luma3DS's homebrew loader",
    r"launch Exit",
    r"\d quit$",
]
EXPECT = [
    r"shot boot \(1 windows, top: Files - sdmc:/",
    r"launch 3DS apps",
    r"shot apps \(2 windows, top: Files - 3ds ",
    r"shot viewer \(3 windows, top: readme\.txt - Editor at 40,42 300x180\)",
    r"shot maximized \(3 windows, top: readme\.txt - Editor at 0,12 400x228\)",
    r"shot moved \(3 windows, top: readme\.txt - Editor at (8[8-9]|9[0-2]),(5[0-4]) 300x180\)",
    r"shot resized \(3 windows, top: readme\.txt - Editor at \d+,\d+ 25[0-2]x14[2-5]\)",
    r"shot cycled \(3 windows, top: Files - bento ",
    r"shot up \(3 windows, top: Files - 3ds ",
    r"shot about \(4 windows, top: About BENTO",
    r"shot keys \(4 windows, top: Files - 3ds ",   # the Enter key, tapped
    r"launch Exit",
    r"\d quit$",
]


# 0.9: Files' buttons (Copy 27, Cut 80, Paste 133, Rename 186, Delete 239, Folder 292, all at y 224) and what opens what.
# sdmc:/ft has deep/, a.txt, big.bin, an EPUB with an awkward name, and a song with no music package to play it.
FILES = r"""wait 1000
type ft
button A
wait 300
panel DESK
wait 200
shot files-buttons
type odd
button A
wait 3000
shot files-epub
button X
wait 300
type song
button A
wait 300
shot files-needs
button A
wait 300
button X
wait 200
type a.t
tap 27 224
tap 133 224
wait 1000
shot files-copied
tap 186 224
wait 300
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
type b note.txt
shot files-rename
key Enter
wait 600
tap 186 224
type ?
key Enter
wait 300
tap 186 224
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
key Bksp
type a.txt
key Enter
wait 600
tap 292 224
wait 200
type box
key Enter
wait 600
type a.t
tap 80 224
type box
button A
wait 200
tap 133 224
wait 600
button B
wait 1100
type deep
tap 27 224
button A
wait 200
tap 133 224
wait 300
button B
wait 1100
type box
button A
wait 200
tap 133 224
wait 2500
button B
wait 1100
type big
tap 27 224
tap 133 224
tap 27 224
wait 1500
type song
tap 239 224
wait 600
type b n
tap 239 224
wait 600
button B
wait 1100
type 3ds
tap 239 224
wait 300
shot files-fixed
type ft
button A
wait 300
button START
tap 160 110
wait 400
panel DESK
wait 200
shot files-trash
type song
tap 80 224
button L
wait 200
tap 133 224
wait 600
button R
wait 200
type b n
tap 239 224
wait 200
tap 239 224
wait 600
button L
type odd
tap 239 224
wait 600
button R
wait 200
tap 292 224
wait 200
tap 292 224
wait 800
shot files-emptied
button START
tap 265 166
"""
FILES_EXPECT = [
    r"shot files-buttons \(1 windows, top: Files - ft ",
    r"open sdmc:/ft/odd \]\] it's\.epub with books",
    r"\+ Chapter One",
    r"files: needs the music package",
    r"op: copied a \(2\)\.txt",
    r"op: renamed to b note\.txt",
    r"files: bad name b note\.txt\?",
    r"files: can't rename: File exists",
    r"op: made box",
    r"op: moved a\.txt",
    r"files: a folder can't go inside itself",
    r"op: copied deep",
    r"op: stopped; nothing was copied",
    r"op: to the Trash: song\.mp3",
    r"op: to the Trash: b note\.txt",
    r"files: the console needs that where it is",
    r"shot files-trash \(2 windows, top: Files - trash ",
    r"op: moved song\.mp3",
    r"files: again: gone for good, b note\.txt",
    r"op: erased b note\.txt",
    r"op: to the Trash: odd",
    r"files: again: erases everything in the Trash",
    r"op: erased everything in the Trash",
    r"launch Exit",
    r"\d quit$",
]

# 0.9: the session, in three starts. The first opens Files, Music (playing), a Shell in its folder, a maximized Editor
# and a book, and exits. The second must have them all back, in place and in order, with no music. Then the file is
# marked as if BENTO had gone down while opening it: the third must start clean and say so.
SESSION = [r"""wait 1000
type music
button A
wait 300
type 01
button A
wait 2500
panel DESK
drag 60 52 120 90
wait 300
button START
tap 265 54
wait 300
type cd 3ds/bento
key Enter
type start books sdmc:/books/Plain.txt
key Enter
wait 2500
button L
wait 200
type edit readme.txt
key Enter
wait 300
button SELECT
wait 300
shot ses-before
button START
wait 200
tap 98 206
wait 300
shot ses-apps
tap 36 206
tap 265 166
""", r"""wait 5000
shot ses-back
button SELECT
wait 200
shot ses-under
button SELECT
wait 200
quit
""", r"""wait 5000
shot ses-clean
quit
"""]
SESSION_EXPECT = [
    r"music: sdmc:/music/01 one\.mp3",
    r"shot ses-before \(5 windows, top: readme\.txt - Editor at 0,12 400x228\)",
    r"launch Exit",
    r"=== start 2 ===(.*\n)*?.*session: 5 windows back, 0 gone",
    r"=== start 2 ===(.*\n)*?.*shot ses-back \(5 windows, top: readme\.txt - Editor at 0,12 400x228\)",
    r"=== start 3 ===(.*\n)*?.*session: not opened again \(BENTO didn't last with it\)",
    r"=== start 3 ===(.*\n)*?.*\| Your windows were left closed",
    r"=== start 3 ===(.*\n)*?.*shot ses-clean \(2 windows, top: Shell ",
]

# 0.9: BENTO as sdmc:/boot.3dsx, checked on the card after each start: on (the launcher there is kept), an updated
# BENTO copied over at the next start, off (the launcher is back).
BOOT = [r"""wait 1000
tap 265 54
wait 300
type boot
key Enter
idle
type boot check
key Enter
idle
type boot on
key Enter
idle
shot boot-on
type boot check
key Enter
idle
quit
""", r"""wait 1000
tap 265 54
wait 300
type boot check
key Enter
idle
quit
""", r"""wait 1000
tap 265 54
wait 300
type boot off
key Enter
idle
type boot off
key Enter
idle
quit
"""]
BOOT_EXPECT = [
    r"\| off: programs end in the Homebrew Launcher",
    r"\| BENTO is sdmc:/boot\.3dsx now",
    r"\| The Homebrew Launcher is sdmc:/3ds/hbmenu\.3dsx",
    r"=== start 2 ===(.*\n)*?.*\| BENTO was updated",
    r"=== start 3 ===(.*\n)*?.*\| The Homebrew Launcher is sdmc:/boot\.3dsx again",
    r"=== start 3 ===(.*\n)*?.*\| BENTO is not set up as sdmc:/boot\.3dsx",
]


# 0.10: the clipboard, from Files to the Shell to the Editor and back; the Editor's selection and undo; a notice when a
# copy ends behind another window. In DESK, the Shell's buttons are Copy 53, Paste 160, Clear 266.
CLIP = r"""wait 1000
type ft
button A
wait 300
panel DESK
type a.t
tap 27 224
wait 200
button START
tap 265 54
wait 300
type cat 
key Ctrl
type v
key Enter
idle
panel DESK
wait 100
tap 53 224
wait 200
shot clip-shell
type edit note.txt
key Enter
idle
wait 300
key Ctrl
type v
key Enter
type beta
key Enter
type gamma
button UP
key Ctrl
type k
button LEFT
button LEFT
button LEFT
button LEFT
panel DESK
wait 200
shot clip-select
key Ctrl
type x
key Ctrl
type v
key Ctrl
type a
wait 100
shot clip-all
type x
wait 100
shot clip-typed-over
key Ctrl
type z
button DOWN
key Ctrl
type v
key Ctrl
type s
wait 300
shot clip-saved
button L
button L
wait 200
tap 133 224
wait 200
type deep
tap 27 224
tap 133 224
button L
wait 4000
shot clip-notice
button START
tap 265 166
"""
CLIP_EXPECT = [
    r"files: copying a\.txt; now Paste",
    r"\| sdmc:/> cat sdmc:/ft/a\.txt",                 # Files' file, pasted as a path
    r"\| alpha",
    r"notice: Shell: copied what cat said",
    r"shot clip-select \(3 windows, top: \*note\.txt - Editor",
    r"saved sdmc:/note\.txt, 3 lines",
    r"files: nothing to paste: Copy or Cut first",     # text copied since took the file's place
    r"notice: Files: copied deep \(2\)",
    r"launch Exit",
    r"\d quit$",
]


def clip_setup(d):
    files_setup(d)
    (d.parent.parent / "note.txt").unlink(missing_ok=True)   # from a run that was cut short


def clip_check(d):
    note = d.parent.parent / "note.txt"
    got = note.read_bytes() if note.exists() else b"(missing)"
    note.unlink(missing_ok=True)
    return [] if got == b"alpha\nbeta\ngammabeta" else [f"note.txt is {got!r}"]


# 0.10: Tasks and Settings, in four starts. "polite" ends when its window closes (and says so on the card), "stuck" never
# does, whatever it's told. Settings: Night, a picture, the 12-hour clock, polite starting with BENTO. The second start
# must look so and start polite; the third has it from the session, once; the fourth is told not to bring windows back.
TASKS = [r"""wait 1000
tap 265 54
wait 300
type start polite
key Enter
wait 700
button L
type start stuck
key Enter
wait 500
button START
tap 160 166
wait 300
shot tasks
tap 160 224
wait 800
tap 160 224
wait 400
shot tasks-stopping
wait 6500
shot tasks-stopped
button START
tap 265 54
wait 300
type while true do pcall(function() while true do end end) end
key Enter
wait 300
key Ctrl
type c
wait 3500
shot tasks-ctrl-c
button X
wait 200
button START
tap 57 166
wait 300
button RIGHT
button DOWN
button RIGHT
button RIGHT
button DOWN
button RIGHT
button DOWN
button RIGHT
wait 1500
shot settings
button DOWN
button DOWN
button DOWN
button DOWN
button DOWN
button RIGHT
wait 200
shot settings-apps
wait 1500
quit
""", r"""wait 4000
shot set-back
quit
""", r"""wait 4000
shot set-session
quit
""", r"""wait 4000
shot set-alone
tap 160 166
wait 300
tap 266 224
wait 1000
shot set-closed
quit
"""]
TASKS_EXPECT = [
    r"shot tasks \(5 windows, top: Tasks at",
    r"tasks: stop polite: Polite",
    r"tasks: stop stuck: Stuck",
    r"stop: dropped stuck",
    r"shot tasks-stopped \(3 windows, top: Tasks at",    # and their windows with them; no Shell popped up
    r"\| stopped: it ignored the interrupt",              # the same in a Shell, with Ctrl+C
    r"stop: dropped while",
    r"wallpaper hills\.png: 512x341",
    r"settings: Night, wallpaper hills\.png, brightness \d, clock 12, chimes 1, windows 1, start polite $",
    r"settings: kept",
    r"=== start 2 ===(.*\n)*?.*start with BENTO: polite",
    r"=== start 2 ===(.*\n)*?.*wallpaper hills\.png: 512x341",
    r"=== start 2 ===(.*\n)*?.*shot set-back \(5 windows, top: Polite at",
    r"=== start 3 ===(.*\n)*?.*session: 5 windows back, 0 gone",
    r"=== start 3 ===(.*\n)*?.*shot set-session \(5 windows, top: Polite at",
    r"=== start 4 ===(.*\n)*?.*start with BENTO: polite",
    r"=== start 4 ===(.*\n)*?.*shot set-alone \(2 windows, top: Polite at",
    r"=== start 4 ===(.*\n)*?.*shot set-closed \(0 windows",
]


# 0.11: the splash and the chimes, in three starts. With the chime, then turned off, on and off again in Settings; off at
# the next start; and on, but back from a program (as the file says after a launch): quiet going in, the chime at Exit.
CHIME = [r"""wait 1250
shot splash
wait 2500
shot chime-desktop
panel MENU
tap 57 166
wait 300
button DOWN
button DOWN
button DOWN
button DOWN
button RIGHT
wait 300
button RIGHT
wait 300
shot chime-settings
button RIGHT
wait 1500
panel MENU
tap 265 166
""", r"""wait 500
quit
""", r"""wait 2000
panel MENU
tap 265 166
wait 700
shot splash-exit
"""]
CHIME_EXPECT = [
    r"splash: in, chime\n(.*\n)*?.*shot splash \((.*\n)*?.*shot chime-desktop \(1 windows, top: Files",
    r"chimes 0, (.*\n)*?.*chimes 1, (.*\n)*?.*chimes 0, ",
    r"splash: out, chimes are off",
    r"=== start 2 ===(.*\n)*?.*splash: in, chimes are off",
    r"=== start 3 ===(.*\n)*?.*splash: in, back from a program",
    r"=== start 3 ===(.*\n)*?.*splash: out, chime\n(.*\n)*?.*shot splash-exit (.*\n)*?.*splash: the chime played out\n(.*\n)*?.*\d quit",
]


def chime_setup(d):
    fw = d.parent / "dspfirm.cdc"
    if not fw.exists():
        fw.write_bytes(b"\0" * 1024)


def chime_between(d, start, kept):
    s = (d / "settings").read_bytes() if (d / "settings").exists() else b""
    want = b"\nchimes=yes\nback=no\n" if start == 3 else b"\nchimes=no\nback=no\n"
    if start == 2:
        (d / "settings").write_bytes(s.replace(want, b"\nchimes=yes\nback=yes\n")[:4096])
    return [] if want in s and len(s) == 4096 else [f"the settings after start {start}: {s[:120]!r}, {len(s)} bytes"]


def tasks_setup(d):
    from PIL import Image, ImageDraw
    for name, body in {"polite": "local w = bento.window('Polite', 160, 90)\nw:add('here')\nwhile true do\n  local k, why = w:wait(100)\n"
                                 "  if why == 'closed' then local f = io.open(APP.data .. '/bye', 'w') f:write('bye') f:close() return end\nend\n",
                       "stuck": "local w = bento.window('Stuck', 160, 90)\nwhile true do pcall(function() while true do end end) end\n"}.items():
        (d / "apps" / name).mkdir(parents=True)
        (d / "apps" / name / "main.lua").write_text(body)
        (d / "apps" / name / "VERSION").write_text("test\n")
    (d / "wallpaper").mkdir()
    im = Image.new("RGB", (900, 600), (92, 148, 190))   # sky, sun, hills
    dr = ImageDraw.Draw(im)
    dr.ellipse((640, 90, 760, 210), fill=(250, 214, 120))
    dr.ellipse((-200, 330, 620, 1100), fill=(74, 120, 82))
    dr.ellipse((330, 390, 1200, 1200), fill=(52, 92, 70))
    im.save(d / "wallpaper" / "hills.png")


def tasks_between(d, start, kept):
    s, bad = (d / "settings").read_bytes() if (d / "settings").exists() else b"", []
    if len(s) != 4096 or not s.startswith(b"theme=Night\nwallpaper=hills.png\n") or b"\nstart= polite \n" not in s:
        bad.append(f"the settings after start {start}: {s[:120]!r}, {len(s)} bytes")
    if start == 1 and not (d / "data" / "polite" / "bye").exists():
        bad.append("polite never got to end by itself")
    if start == 3:
        if "start with BENTO" in kept["log"]:
            bad.append("polite was started twice")
        (d / "settings").write_bytes(s.replace(b"windows=yes\n", b"windows=no\n\n"))
    return bad


def files_setup(d):
    books_setup(d)
    ft = d.parent.parent / "ft"
    if ft.exists():
        shutil.rmtree(ft)
    (ft / "deep" / "er").mkdir(parents=True)
    (ft / "deep" / "er" / "x.bin").write_bytes(bytes(range(256)) * 12000)
    (ft / "deep" / "y.txt").write_text("y")
    (ft / "a.txt").write_text("alpha")
    (ft / "big.bin").write_bytes(b"big!" * (16 << 20))   # 64 MB: Stop lands before it's done
    (ft / "song.mp3").write_bytes(b"ID3\0 not played")
    shutil.copy(d.parent.parent / "books" / "Alice Test.epub", ft / "odd ]] it's.epub")


def files_check(d):
    ft, bad = d.parent.parent / "ft", []
    got = sorted(p.relative_to(ft).as_posix() for p in ft.rglob("*"))
    want = ["big.bin", "box", "box/a.txt", "box/deep", "box/deep/er", "box/deep/er/x.bin", "box/deep/y.txt",
            "deep", "deep/er", "deep/er/x.bin", "deep/y.txt", "song.mp3"]
    if got != want:
        bad.append(f"sdmc:/ft holds {got}")
    elif (ft / "box/deep/er/x.bin").read_bytes() != (ft / "deep/er/x.bin").read_bytes() or (ft / "box/a.txt").read_text() != "alpha":
        bad.append("a copy isn't the same, byte for byte")
    if not (d / "trash").is_dir() or list((d / "trash").iterdir()):
        bad.append("the Trash isn't there and empty")
    return bad


def session_setup(d):
    music_setup(d)
    books_setup(d)


def session_between(d, start, kept):   # after each start: what's on the card
    s = (d / "session").read_bytes()
    bad = [] if s.startswith(b"ok\n") and len(s) == 16384 else [f"the session file after start {start}: {s[:4]!r}, {len(s)} bytes"]
    body = s.rstrip(b"\n").decode().splitlines()[2:]   # the windows; line 2 is the panel
    if start == 1:
        kept["windows"] = body
        cmds = [l.split(" ", 5)[5] for l in body]
        want = ["files sdmc:/music", 'app bento.app("music","sdmc:/music/01 one.mp3")', "app bento.app([[books]],[[sdmc:/books/Plain.txt]])"]
        bad += [f"not in the session: {w}" for w in want if w not in cmds]
        if not cmds[-1:] == ["edit sdmc:/3ds/bento/readme.txt"] or not any(re.match(r"shell sdmc:/3ds/bento/?$", c) for c in cmds):
            bad.append(f"the session is {cmds}")
    if start == 2:
        if body != kept["windows"]:
            bad.append("the windows came back different:\n  " + "\n  ".join(kept["windows"]) + "\nnow\n  " + "\n  ".join(body))
        if "music: sdmc:" in kept["log"]:
            bad.append("the song started again by itself")
        (d / "session").write_bytes(b"try\n" + s[3:-1])
    return bad


def boot_setup(d):
    sd = d.parent.parent
    (sd / "3ds" / "hbmenu.3dsx").unlink(missing_ok=True)
    (sd / "boot.3dsx").write_bytes(b"3DSX the Homebrew Launcher")
    shutil.copy(HERE / "bento.3dsx", sd / "3ds" / "bento.3dsx")


def boot_between(d, start, kept):
    sd, bad = d.parent.parent, []
    def data(p):
        return (sd / p).read_bytes() if (sd / p).exists() else None
    ours, hb = data("3ds/bento.3dsx"), b"3DSX the Homebrew Launcher"
    if start < 3 and (data("boot.3dsx") != ours or data("3ds/hbmenu.3dsx") != hb):
        bad.append(f"after start {start}, boot.3dsx isn't BENTO or the launcher wasn't kept")
    if start == 3 and (data("boot.3dsx") != hb or data("3ds/hbmenu.3dsx") is not None or (d / "boot").exists()):
        bad.append("boot off didn't put the launcher back")
    if data("boot.3dsx.new") is not None:
        bad.append("boot.3dsx.new was left behind")
    if start == 1:
        (sd / "3ds" / "bento.3dsx").write_bytes(ours + b"newer")   # an update arrives
    if start == 3:
        (sd / "3ds" / "bento.3dsx").unlink()
        (sd / "boot.3dsx").unlink()
    return bad


def instance():
    if not (INST / "azahar.exe").exists():
        shutil.copytree(AZ, INST, ignore=shutil.ignore_patterns("*.zip"))
    user = INST / "user"
    (user / "config").mkdir(parents=True, exist_ok=True)
    src = Path(os.environ["APPDATA"]) / "Azahar"
    for sub in ["sysdata", "nand"]:
        if (src / sub).exists() and not (user / sub).exists():
            shutil.copytree(src / sub, user / sub)
    ini = (src / "config" / "qt-config.ini").read_text(encoding="utf-8")
    ini = ini.replace("use_gdbstub=true", "use_gdbstub=false").replace("confirmClose=true", "confirmClose=false")
    if os.environ.get("AZAHAR_API"):   # 2 = Vulkan, for when the desktop has no OpenGL (a locked or remote session)
        ini = ini.replace("graphics_api\\default=true", "graphics_api\\default=false")
        ini = re.sub(r"(?m)^graphics_api=\d+", "graphics_api=" + os.environ["AZAHAR_API"], ini)
    (user / "config" / "qt-config.ini").write_text(ini, encoding="utf-8")
    d = user / "sdmc" / "3ds" / "bento"
    d.mkdir(parents=True, exist_ok=True)
    for left in ("apps", "data", "trash", "session", "settings", "wallpaper", "boot", "notes.txt", "hello.txt", "fake.3dsx"):   # each run starts clean (pkg_setup seeds its own)
        if (d / left).is_dir():
            shutil.rmtree(d / left)
        else:
            (d / left).unlink(missing_ok=True)
    # something to browse and view: a text file with tabs and more lines than a window
    (d / "readme.txt").write_text("BENTO test file\n" + "".join(f"line {i}\tcol\tcol\n" for i in range(2, 61)))
    return d


def net_setup(d, names=("gopher", "irc", "todo")):
    """Packages installed straight from pkgs/, a fake .3dsx to launch, and the fake servers running."""
    import tempfile
    net_setup_pkgs(d, names)
    (d / "fake.3dsx").write_bytes(b"3DSX not really")
    log = Path(tempfile.mkdtemp(prefix="bento-net-")) / "irc.log"
    proc = subprocess.Popen([sys.executable, str(HERE / "tools" / "fake_servers.py"), str(log)])
    for _ in range(50):   # the certificates take a moment
        if Path(str(log) + ".fingerprints").exists():
            return proc, log
        if proc.poll() is not None:
            break
        time.sleep(0.2)
    proc.kill()   # go no further: something real may be listening where BENTO would connect and type
    print("MISSING: tools/fake_servers.py didn't start (a port is taken?)\nFAIL")
    sys.exit(1)


def books_setup(d):
    """The books package, an EPUB built here (an XML declaration, entities, a heading, a %20 href, a ../ href) and a
    hard-wrapped .txt, in sdmc:/books."""
    import zipfile
    net_setup_pkgs(d, ("books",))
    b = d.parent.parent / "books"
    if b.exists():
        shutil.rmtree(b)
    b.mkdir()
    head = '<?xml version="1.0" encoding="utf-8"?>\n<!DOCTYPE html>\n<html xmlns="http://www.w3.org/1999/xhtml"><head><title>x</title><style>p { margin: 0 }</style></head><body>\n'
    words = "the quick brown fox jumps over the lazy dog while the band plays on and on into the night".split()
    paras = "".join(f"<p>Paragraph {i}: " + " ".join(words[(i + k) % len(words)] for k in range(60)) + ".</p>\n" for i in range(1, 13))
    ch1 = head + "<h1>Chapter One</h1>\n<p>&ldquo;Hello,&rdquo; said Alice &amp; the &lt;cat&gt;.</p>\n" + paras + "</body></html>"
    ch2 = head + "<h2>Chapter Two</h2><p>Dash&#x2014;here and caf&#233;.</p></body></html>"
    ch3 = head + "<h2>Chapter Three</h2><p>The end.</p></body></html>"
    opf = ('<?xml version="1.0"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/">'
           "<dc:title>Alice Test</dc:title></metadata><manifest>"
           '<item id="c1" href="ch1.xhtml" media-type="application/xhtml+xml"/>'
           "<item id='c2' href='text/ch%202.xhtml' media-type='application/xhtml+xml'/>"
           '<item id="c3" href="../OEBPS/ch3.xhtml" media-type="application/xhtml+xml"/>'
           '<item id="css" href="style.css" media-type="text/css"/>'
           '</manifest><spine><itemref idref="c1"/><itemref idref="c2"/><itemref idref="c3"/></spine></package>')
    with zipfile.ZipFile(b / "Alice Test.epub", "w") as z:
        z.writestr("mimetype", "application/epub+zip")
        z.writestr("META-INF/container.xml", '<?xml version="1.0"?><container><rootfiles><rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
        z.writestr("OEBPS/content.opf", opf)
        z.writestr("OEBPS/ch1.xhtml", ch1)
        z.writestr("OEBPS/text/ch 2.xhtml", ch2)
        z.writestr("OEBPS/ch3.xhtml", ch3)
    (b / "Plain.txt").write_text("This is the first paragraph\nof the plain text book.\n\nSecond paragraph here.\n")


BOOKS = r"""wait 1000
tap 265 54
wait 300
type books
key Enter
wait 2500
shot books-list
button A
wait 3000
shot books-page
button RIGHT
wait 1000
button B
wait 1000
button A
wait 3000
type f
wait 1500
shot books-small
type r
wait 1500
shot books-book-left
type r
wait 1500
shot books-book-right
type r
wait 1500
type c
type 2
key Enter
wait 2500
shot books-ch2
button B
wait 1000
button DOWN
button A
wait 2500
shot books-txt
button B
wait 1000
button X
idle
button START
tap 265 166
"""
BOOKS_EXPECT = [
    r"\+   Alice Test\.epub\n.*\+   Plain\.txt",
    r"\+ Chapter One",
    r"said Alice & the <cat>\.",            # entities decoded
    r"= ch 1/3  p 1/5  6%",                   # the big font: 65 columns, 16 lines a page
    r"= ch 1/3  p 2/5",
    r"\+   Alice Test\.epub  \(started\)",
    r"= ch 1/3  p 2/5[^\n]*\n(.*\n)*?.*= ch 1/3  p 2/5",   # reopened where it was left
    r"= ch 1/3  p 1/4",                       # the small font: 78 columns, 20 lines; the top paragraph is on page 1 now
    r"= ch 2/3  p 1/1",                       # c 2, through text/ch%202.xhtml
    r"\+ Chapter Two",
    r"\+ Dash.{1,3}here and caf.{1,2}\.",     # numeric entities to UTF-8
    r"\+ This is the first paragraph of the plain text book\.",   # hard-wrapped lines joined
    r"launch Exit",
    r"\d quit$",
]


def comics_setup(d):
    """The comics package, a CBZ of ffmpeg's test patterns (page1, page2, page10, plus junk), a broken one, pictures."""
    import zipfile
    net_setup_pkgs(d, ("comics",))
    sd = d.parent.parent
    c = sd / "comics"
    if c.exists():
        shutil.rmtree(c)
    (c / "Pics").mkdir(parents=True)
    def pic(out, src, size):
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", f"{src}=size={size}", "-frames:v", "1", str(out)], check=True)
    tmp = c / "tmp"
    tmp.mkdir()
    pic(tmp / "page1.jpg", "testsrc", "800x1200")
    pic(tmp / "page2.png", "smptebars", "800x1200")
    pic(tmp / "page10.jpg", "testsrc2", "600x2000")
    with zipfile.ZipFile(c / "Test Comic.cbz", "w") as z:
        for n in ("page10.jpg", "page2.png", "page1.jpg"):   # stored out of order: the reader sorts
            z.write(tmp / n, "Test/" + n)
        z.writestr("__MACOSX/Test/._page1.jpg", b"junk")
        z.writestr("Test/info.txt", "not a page")
    (c / "Broken.cbz").write_bytes(b"this is not a zip " * 100)
    pic(c / "Pics" / "a photo.jpg", "testsrc", "1600x1200")
    pic(c / "Pics" / "b drawing.png", "rgbtestsrc", "320x240")
    shutil.rmtree(tmp)


def music_setup(d):
    """The music package, songs made by ffmpeg in sdmc:/music, and a stand-in DSP firmware (Azahar's DSP is HLE)."""
    net_setup_pkgs(d, ("music",))
    sd = d.parent.parent
    m = sd / "music"
    if m.exists():
        shutil.rmtree(m)
    (m / "More").mkdir(parents=True)
    def tone(out, hz, secs, args):
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", f"sine=frequency={hz}:duration={secs}"] + args + [str(out)], check=True)
    tone(m / "01 one.mp3", 440, 4, ["-ac", "2", "-ar", "44100", "-b:a", "128k"])
    tone(m / "02 two.ogg", 660, 3, ["-ac", "1", "-ar", "22050", "-c:a", "libvorbis"])
    (m / "03 broken.mp3").write_text("this is not music " * 200)
    tone(m / "04 three.mp3", 550, 2, ["-ac", "1", "-ar", "32000", "-b:a", "64k"])
    shutil.copy(m / "04 three.mp3", m / "More" / "deep.mp3")
    (m / "notes.txt").write_text("not a song\n")
    long = sd / "podcasts" / "long.mp3"   # over the old 32 MB limit; made once (it takes a while)
    if not long.exists():
        long.parent.mkdir(exist_ok=True)
        tone(long, 330, 3000, ["-ac", "1", "-ar", "44100", "-b:a", "128k", "-write_xing", "0"])
    fw = sd / "3ds" / "dspfirm.cdc"
    if not fw.exists():
        fw.write_bytes(b"\0" * 1024)


def deadzone_setup(d):
    """The deadzone package, sdmc:/dz with a feeds.txt and a show folder holding a copied episode and a stray file,
    a saved place, and tools/fake_podcast.py serving the feed. Returns the server and its request log."""
    import tempfile
    net_setup_pkgs(d, ("deadzone",))
    sd = d.parent.parent
    dz = sd / "dz"
    if dz.exists():
        shutil.rmtree(dz)
    show = dz / "My Test Copy"   # no feed's name: it's the feed's because its audio is the feed's episodes
    show.mkdir(parents=True)
    (dz / "feeds.txt").write_text("# my feeds\nhttp://127.0.0.1:8398/rss/TestShow?auth=secret\n")
    def tone(out, secs):
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "lavfi", "-i", f"sine=frequency=440:duration={secs}",
                        "-ac", "1", "-ar", "44100", "-b:a", "128k", str(out)], check=True)
    ep1 = "sdmc:/dz/My Test Copy/0001 - Episode 1 - The Start (3 12 16).mp3"
    tone(show / ep1.rsplit("/", 1)[1], 40)
    tone(show / "bonus.mp3", 3)
    host = Path(tempfile.mkdtemp(prefix="bento-pod-"))
    tone(host / "ep3.mp3", 128)
    (d / "data" / "deadzone").mkdir(parents=True, exist_ok=True)
    (d / "data" / "deadzone" / "places").write_text(f"{ep1}\t20\t0\n")
    fw = sd / "3ds" / "dspfirm.cdc"
    if not fw.exists():
        fw.write_bytes(b"\0" * 1024)
    log = host / "requests.log"
    return subprocess.Popen([sys.executable, str(HERE / "tools" / "fake_podcast.py"), str(host), str(log)]), log, host


def octoquill_setup(d):
    """The octoquill package, sdmc:/oq with a token, repos.txt and an api file pointing at tools/fake_github.py."""
    import tempfile
    net_setup_pkgs(d, ("octoquill",))
    oq = d.parent.parent / "oq"
    if oq.exists():
        shutil.rmtree(oq)
    oq.mkdir()
    (oq / "token").write_text("testtoken\n")
    (oq / "api").write_text("http://127.0.0.1:8397\n")
    (oq / "repos.txt").write_text("me/novel\n")
    log = Path(tempfile.mkdtemp(prefix="bento-gh-")) / "requests.log"
    return subprocess.Popen([sys.executable, str(HERE / "tools" / "fake_github.py"), str(log)]), log


def net_setup_pkgs(d, names):
    for name in names:
        dst = d / "apps" / name
        shutil.copytree(HERE / "pkgs" / name, dst, ignore=shutil.ignore_patterns("PKG"))
        (dst / "VERSION").write_text("test\n")
        about = re.search(r"(?m)^about=(.*)$", (HERE / "pkgs" / name / "PKG").read_text(encoding="utf-8"))
        (dst / "ABOUT").write_text(about.group(1) + "\n")   # its tile's line


def pkg_setup(d):
    """A share in a temp folder with the real packages plus a hostile one, served on 127.0.0.1:8399; PULLDOWN's
    config in the emulator points at it. An old todo (0.9) with data is installed, life and evil are not."""
    import tempfile
    share = Path(tempfile.mkdtemp(prefix="bento-share-"))
    subprocess.run([sys.executable, str(HERE / "tools" / "pkg_publish.py"), "--share", str(share)], check=True)
    evil = share / ".bento-pkgs" / "evil" / "1.0"
    evil.mkdir(parents=True)
    (evil / "main.lua").write_text("print('evil')\n")
    (evil / "MANIFEST").write_text("main.lua\n../../evil.txt\n")
    with open(share / ".bento-pkgs" / "index.txt", "a", newline="\n") as f:
        f.write("evil\t1.0\twrites outside its folder\n")
    (d.parent / "pulldown").mkdir(exist_ok=True)
    (d.parent / "pulldown" / "config.ini").write_text("server=http://127.0.0.1:8399\n")
    (d / "pkg.cfg").unlink(missing_ok=True)
    apps = d / "apps"
    if apps.exists():
        shutil.rmtree(apps)
    (apps / "todo").mkdir(parents=True)
    (apps / "todo" / "main.lua").write_text("print('old todo')\n")
    (apps / "todo" / "VERSION").write_text("0.9\n")
    (d / "data" / "todo").mkdir(parents=True, exist_ok=True)
    (d / "data" / "todo" / "todo.txt").write_text("keep me\n")
    for bad in (d.parent.parent / "evil.txt", d.parent / "evil.txt"):
        bad.unlink(missing_ok=True)
    return subprocess.Popen([sys.executable, "-m", "http.server", "8399", "-b", "127.0.0.1", "-d", str(share)],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def shot(pid, path):
    h = subprocess.run(["powershell", "-NoProfile", "-c", f"(Get-Process -Id {pid}).MainWindowHandle"],
                       capture_output=True, text=True).stdout.strip()
    r = subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-f", "gdigrab", "-draw_mouse", "0", "-i", f"hwnd={int(h):#x}",
                        "-frames:v", "1", str(path)], capture_output=True, text=True)
    return r.returncode == 0


def from_bmp(bmp, png):
    """The app's own framebuffer dump (main.c dump_shot), as a PNG."""
    for _ in range(20):
        if bmp.exists() and bmp.stat().st_size >= 54 + 400 * 3 * 480:
            break
        time.sleep(0.1)
    else:
        return False
    from PIL import Image
    Image.open(bmp).convert("RGB").save(png, optimize=True)
    bmp.unlink()
    return True


# Scenarios that share a port or a server stay in one lane; the rest are spread to end at about the same time.
LANES = [["net", "gemini", "vnc", "boot", "clip", "chime"], ["music", "session", "pkg", "tour"], ["deadzone", "octoquill", "shell"], ["comics", "files", "books", "tasks"]]


def run_all():
    """Each lane has its own Azahar (bento-0 to bento-3) and goes through its scenarios in turn."""
    from concurrent.futures import ThreadPoolExecutor
    out = HERE / "build" / "tests"
    out.mkdir(parents=True, exist_ok=True)

    def lane(i):
        results = []
        for mode in LANES[i]:
            t = time.time()
            with open(out / f"{mode}.log", "w", encoding="utf-8") as f:
                rc = subprocess.run([sys.executable, __file__, mode], stdout=f, stderr=subprocess.STDOUT,
                                    env={**os.environ, "AZAHAR_USER": str(INST.parent / f"bento-{i}"), "PYTHONIOENCODING": "utf-8"}).returncode
            missing = [l for l in (out / f"{mode}.log").read_text(encoding="utf-8", errors="replace").splitlines() if l.startswith("MISSING")]
            print(f"{'PASS' if rc == 0 else 'FAIL'} {mode} ({time.time() - t:.0f} s)" + "".join("\n    " + m for m in missing), flush=True)
            results.append(rc)
        return any(results)

    with ThreadPoolExecutor(len(LANES)) as ex:
        return int(any(ex.map(lane, range(len(LANES)))))


def drive(d, a, script):
    """One start of BENTO: the autopilot's script (None: just the window), its screenshots, and its log."""
    auto, log = d / "auto.txt", d / "log.txt"
    if script is None:
        auto.unlink(missing_ok=True)
    else:
        auto.write_text(script)
    log.unlink(missing_ok=True)
    shots = HERE / "docs" / "screenshots"
    shots.mkdir(parents=True, exist_ok=True)
    p = subprocess.Popen([str(INST / "azahar.exe"), a.build], cwd=str(INST))
    t0, pos, seen = time.time(), 0, set()   # a.secs is for the emulator to start as well
    try:
        while time.time() - t0 < a.secs and p.poll() is None:
            time.sleep(0.05)
            if not log.exists():
                continue
            if a.mode == "title" and time.time() - t0 > 8:
                print("shot title", "ok" if shot(p.pid, shots / "title.png") else "FAILED")
                break
            text = log.read_text(encoding="utf-8", errors="replace")
            new, pos = text[pos:], len(text)
            for line in new.splitlines():
                m = re.search(r"\bshot (\S+) \(", line)
                if m and m.group(1) not in seen:
                    seen.add(m.group(1))
                    ok = from_bmp(d / "shots" / f"{m.group(1)}.bmp", shots / f"{m.group(1)}.png")
                    print("shot", m.group(1), "ok" if ok else "FAILED", flush=True)
                if re.search(r"\d quit$", line):
                    raise StopIteration
    except StopIteration:
        pass
    time.sleep(0.5)
    p.kill()
    p.wait()
    return log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""


def main():
    sys.stdout.reconfigure(errors="replace")   # the console's codepage can't show every character a book has
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["tour", "shell", "pkg", "net", "gemini", "vnc", "music", "comics", "books", "deadzone", "octoquill", "files", "session", "boot", "clip", "tasks", "chime", "all", "title", "script"])
    ap.add_argument("--script", help="script mode: an autopilot file to run (no checks)")
    ap.add_argument("--secs", type=int, default=120)
    ap.add_argument("--pkgs", default="", help="script mode: packages from pkgs/ to install first, comma-separated")
    ap.add_argument("--build", default=str(HERE / "bento.3dsx"))
    a = ap.parse_args()
    if a.mode == "all":
        return run_all()
    d = instance()
    script = None if a.mode == "title" else Path(a.script).read_text() if a.mode == "script" else {"tour": TOUR, "shell": SHELL, "pkg": PKG, "net": NET, "gemini": GEMINI, "vnc": VNC, "music": MUSIC, "comics": COMICS, "books": BOOKS, "deadzone": DEADZONE, "octoquill": OCTOQUILL, "files": FILES, "session": SESSION, "boot": BOOT, "clip": CLIP, "tasks": TASKS, "chime": CHIME}[a.mode]
    server = None
    missing = []
    irc_log = None
    if a.mode == "pkg":
        server = pkg_setup(d)
    if a.mode == "net":
        server, irc_log = net_setup(d)
    if a.mode == "music":
        music_setup(d)
    if a.mode == "comics":
        comics_setup(d)
    if a.mode in ("books", "files", "session", "boot", "clip", "tasks", "chime"):
        {"books": books_setup, "files": files_setup, "session": session_setup, "boot": boot_setup, "clip": clip_setup, "tasks": tasks_setup, "chime": chime_setup}[a.mode](d)
    if a.mode == "deadzone":
        server, irc_log, host = deadzone_setup(d)
    if a.mode == "octoquill":
        server, irc_log = octoquill_setup(d)
    if a.pkgs:
        net_setup_pkgs(d, a.pkgs.split(","))
    if a.mode == "vnc":
        server, irc_log = net_setup(d, ("vnc",))
    if a.mode == "gemini":
        server, irc_log = net_setup(d, ("gemini",))
        kh = d / "data" / "gemini"
        kh.mkdir(parents=True, exist_ok=True)
        (kh / "known_hosts").write_text("127.0.0.1:1966 " + "ab" * 32 + chr(10))   # CRLF on Windows, on purpose
    if isinstance(script, list):   # several starts, with a look at the card after each
        text, kept = "", {}
        for i, s in enumerate(script, 1):
            kept["log"] = drive(d, a, s)
            text += f"=== start {i} ===\n{kept['log']}"
            missing += {"session": session_between, "boot": boot_between, "tasks": tasks_between, "chime": chime_between}[a.mode](d, i, kept)
    else:
        text = drive(d, a, script)
    if server:
        server.kill()
    full = HERE / "build" / "tests" / f"{a.mode}.bento.txt"   # BENTO's whole log
    full.parent.mkdir(parents=True, exist_ok=True)
    full.write_text(text, encoding="utf-8")
    print(text[-4000:])
    if a.mode in ("title", "script"):
        return 0
    for junk in ("hello.txt", "t/r2.txt"):
        (d / junk).unlink(missing_ok=True)
    if (d / "t").is_dir():
        (d / "t").rmdir()
    missing += [e for e in {"chime": CHIME_EXPECT, "clip": CLIP_EXPECT, "tasks": TASKS_EXPECT, "files": FILES_EXPECT, "session": SESSION_EXPECT, "boot": BOOT_EXPECT, "tour": EXPECT, "shell": SHELL_EXPECT, "pkg": PKG_EXPECT, "net": NET_EXPECT, "gemini": GEMINI_EXPECT, "vnc": VNC_EXPECT, "music": MUSIC_EXPECT, "comics": COMICS_EXPECT, "books": BOOKS_EXPECT, "deadzone": DEADZONE_EXPECT, "octoquill": OCTOQUILL_EXPECT}[a.mode]
               if not re.search(e.replace(r"(.*\n)*?.*", ".*?"), text, re.M | re.S)]   # the same, minus the exponential backtracking
    if a.mode == "gemini":   # what BENTO remembered must be the servers' real certificates
        real = dict(l.split() for l in Path(str(irc_log) + ".fingerprints").read_text().splitlines())
        kh = (d / "data" / "gemini" / "known_hosts").read_text() if (d / "data" / "gemini" / "known_hosts").exists() else ""
        for host, port in (("127.0.0.1", "1965"), ("127.0.0.1:1966", "1966")):
            if f"{host} {real[port]}" not in kh:
                missing.append(f"known_hosts lacks the real fingerprint for {host}")
    if a.mode == "vnc":
        got = Path(str(irc_log) + ".vnc").read_text(errors="replace") if Path(str(irc_log) + ".vnc").exists() else ""
        missing += [f"vnc server never got {e}" for e in VNC_SERVER_EXPECT if not re.search(e, got, re.M)]
        ses = (d / "session").read_text(errors="replace")   # BENTO exited with the login still open: kept, minus its password
        if not re.search(r'app bento\.app\("vnc","127\.0\.0\.1:41"\)$', ses, re.M) or re.search(r"\[\[bento\]\]|\"bento\"", ses):
            missing.append("the session lacks the VNC window, or has its password: " + ses.strip())
        if re.search(r"^\d+ run .*(41|wrong)", text, re.M):
            missing.append("the log has the words after a command")
    if irc_log and a.mode == "net":
        got = irc_log.read_text(encoding="utf-8", errors="replace") if irc_log.exists() else ""
        missing += [f"irc server never got {e}" for e in NET_SERVER_EXPECT if not re.search(e, got, re.M)]
        (d / "fake.3dsx").unlink(missing_ok=True)
    if a.mode == "deadzone":   # resumed, whole, and what was kept
        got = irc_log.read_text() if irc_log.exists() else ""
        if not re.search(r"GET /files/ep3\.mp3 range=bytes=\d+-", got):
            missing.append("the download never resumed with a Range request")
        show = d.parent.parent / "dz" / "My Test Copy"
        ep3 = show / "2026-12-03 Episode 3 Long one.mp3"
        if not ep3.exists() or ep3.read_bytes() != (host / "ep3.mp3").read_bytes():
            missing.append("ep3 is not the host's file, byte for byte")
        if (show / "bonus.mp3").exists():
            missing.append("d d left bonus.mp3")
        places = (d / "data" / "deadzone" / "places").read_text() if (d / "data" / "deadzone" / "places").exists() else ""
        if not re.search(r"The Start \(3 12 16\)\.mp3	\d+	1$", places, re.M):
            missing.append("episode 1 is not kept as played: " + places)
    if a.mode == "octoquill":   # what GitHub ended up with, and what the card kept
        repo, local = Path(str(irc_log) + ".repo"), d.parent.parent / "oq" / "me" / "novel"
        def text(p):
            return p.read_bytes().decode() if p.exists() else "(missing)"
        want = {"chapters/01 start.md": "Rain.\nIt was a dark night.\n",
                "chapters/02 next.md": "More.\nThen morning came.\n",   # yours over the laptop's
                "README.md": "# Novel\n\nA test repo.\nEdited on a laptop.\n"}   # theirs
        for p, body in want.items():
            if text(repo / p) != body:
                missing.append(f"GitHub's {p} is {text(repo / p)!r}")
            if text(local / p) != body:
                missing.append(f"the card's {p} is {text(local / p)!r}")
        if text(local / "README.md.mine") != "Mine.\n# Novel\n\nA test repo.\n":
            missing.append("README.md.mine is " + repr(text(local / "README.md.mine")))
        if (local / "cover.png").exists() or (local / ".github").exists():
            missing.append("synced a picture or a dot folder")
        if "commit chapters/02 next.md: Second pass" not in (irc_log.read_text() if irc_log.exists() else ""):
            missing.append("the typed commit message never reached GitHub")
    if a.mode == "files":
        missing += files_check(d)
    if a.mode == "clip":
        missing += clip_check(d)
    if a.mode == "pkg":
        sd = d.parent.parent
        for bad in (sd / "evil.txt", sd / "3ds" / "evil.txt", d / "apps" / "evil.new", d / "apps" / "evil"):
            if bad.exists():
                missing.append(f"the hostile package wrote {bad}")
    for e in missing:
        print("MISSING:", e)
    print("PASS" if not missing else "FAIL")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
