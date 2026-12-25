# BENTO plan

Path B of the "our own OS" idea (2026-12-03): an OS-style shell that runs as one app on the 3DS system software,
not a new kernel (path C) or a Linux distro (path A; linux-3ds still lacks a dependable SD card, touchscreen and Wi-Fi).

1. **Desktop**: window manager, taskbar, keyboard, Files. *Done in 0.1.0* (Viewer and About came along with it).
2. **Shell and Editor**: *Done in 0.2.0*: a Lua 5.4 shell (file commands as plain words, scripts as coroutines that
   can't freeze the desktop, Ctrl+C) and a text editor with an unsaved-changes guard; Ctrl on the keyboard.
3. **Packages**: *Done in 0.3.0*: `pkg` over PULLDOWN's share (NFS or HTTP) at `<share>/.bento-pkgs`, Lua apps
   that run by name, data kept apart from code, installs that can't half-finish or escape their folder;
   `tools/pkg_publish.py` on the PC. Packages are folders of files, not zips (no unzip needed on the 3DS).
4. **Net and Apps**: *Done in 0.4.0, mostly*: a Lua window API and TCP API, so apps are packages; Gopher and IRC
   packages; launching `.3dsx` (our ports, GIBSON POCKET for SSH, the Nedflix player) through Luma's hb:ldr.
   Then in 0.5.0: **Gemini** (bento.tls on mbedtls, trust on first use), **VNC** (canvas windows, RFB in Lua), and
   the **Apps** tile with background tasks. Left: trying launch on hardware (Azahar has no Luma, so only the refusal
   is tested).

5. **Media apps**: *started in 0.6.0*: **music** (bento.music, a C service: minimp3 and stb_vorbis decode on a
   thread above the UI and feed the DSP, so songs go on after the window closes; status bar line and a taskbar
   pause button); 0.6.1 streams songs of any length (podcasts). *0.7.0*: **comics** (cbz/cbr/zip/rar/7z through
   libarchive, JPEG via turbojpeg's scaled decode, PNG) and **books** (EPUB spine + XHTML to paragraphs, .txt, the
   6x10 font), both with **book mode** (w:book: the window is a 240x400 page drawn turned through citro2d's view
   transform, the D-pad turned too). *0.8.0*: the 3DS versions of our Android apps: **deadzone** (podcasts kept on
   the card: feeds parsed with plain finds, a download queue in C with resume, copied files matched to episodes by
   title, places kept) and **octoquill** (a GitHub repo mirrored on the card, edited in the Editor, committed through
   an outbox and the Contents API, conflicts resolved either way). http(s) moved from the system's HTTP service to
   libcurl (mbedtls): redirects, gzip and the TLS sites want now; bento.http for APIs, bento.download for big files.
   The Editor wraps long lines (Ctrl+W: sideways), for prose. *0.8.1*, after the first hardware run (New 2DS XL:
   launching a .3dsx works): the MUSIC panel (seek bar, buttons, volume with a limiter), fonts parsed without sscanf
   (1.3 s of a 1.6 s start in Azahar), and timings in log.txt (start steps, each command and fetch, slow frames and
   the script line a stall was on) to find the 30-70 s freezes the hardware showed while creating files (boot went
   from 70 s to 1-3 s on the hardware). *0.8.2*: the `nedflix` package (the Nedflix player's .3dsx, launched with
   BENTO's path as argv[1]; Nedflix starts BENTO again when you quit it).

6. **More like an OS**: *0.9.0* (2026-12-24): BENTO as boot.3dsx (`boot on`: power on into it, programs come back to
   it), Files opens each kind of file in its app and copies, moves, renames and deletes (a Trash; one worker thread,
   so a slow card can't freeze the desktop), installed apps as tiles with icons, and the session (windows come back;
   a start that goes down within 10 s isn't tried twice). *0.9.1*: `vnc host password` no longer leaves the password
   in the session file (`bento.keep`, vnc 1.3), and the logs name the command but not what follows it. *0.10.0*:
   notices any app can put up (`bento.notify`; Files, downloads, irc and the battery do), **Tasks** (what's running,
   its memory, Stop in three steps: its windows close, it's interrupted, it's dropped), one clipboard for the Editor,
   Shell, Files, prompts and apps (`bento.clip`), a selection and a one-step undo in the Editor, and **Settings**
   (four color themes, a wallpaper, brightness, the clock, what starts with BENTO). A script that catches the
   interrupt and goes on (`while true do pcall(f) end`) used to freeze the desktop for good at Ctrl+C; now it's
   dropped after 3 s. And Lua runs several times faster (a loop 3.5 to 23 times, in Azahar): each 8 ms slice used to
   go mostly on a chdir to the card. *0.11.0*: a splash (a bento box that fills on the startup chime's notes; the
   desktop opens on the last chord) and its reverse at Exit, with a chime each, off in Settings; quiet when a program
   comes back to BENTO. *Next*, the rest of the finish: a few UI sounds, a lock screen with a clock, a screenshot
   button.

Later, when it should sit on the HOME Menu: a CIA build (makerom, as bone did) with a banner.

Ideas next: IRC over TLS (6697) now that bento.tls exists; VNC's faster encodings (CopyRect, hextile) and the
stylus as its mouse; an image viewer on canvases; a CIA build.

Known gaps in 0.11.0: the chimes' loudness and the splash's timing are untried on a console; a console turned off inside a
program that would come back to BENTO starts it without the chime once.
Known gaps in 0.10.0: brightness is untried on a console (Azahar only says yes to it), and a console's own automatic
brightness may fight it; notices aren't kept once they've gone; Tasks doesn't list downloads or how busy an app is;
Stop waits for a transfer in the middle of `bento.get` as Ctrl+C does; pictures (canvas windows) can't be copied; the
Editor's undo is one step.
Known gaps in 0.9.0: autoboot, the return to BENTO and Exit from boot.3dsx are read from Luma3DS's and libctru's source
and not yet run on a console; what opens what is a table of our own packages in apps.c; one file or folder at a time
(no marking several); the Trash doesn't know where a thing came from; an erase can't be stopped partway; a reopened app
starts over (no scroll places); the Editor comes back with what was saved, not what wasn't; five menu tabs (36 apps).
Known gaps in 0.6.0: songs stream from the SD card and the share at any length (0.6.1), but an http:// song is
fetched whole first (32 MB at most); long MP3s seek by bytes (exact for constant bitrate, close for variable); no tags (the file name is the title); closing the lid sleeps, which pauses
the music; on an Old 3DS the MP3 decoder's speed is untested (log.txt says "underrun" if it can't keep up).
Known gaps in 0.7.0: an archive is opened again for each page (zip seeks straight there; a solid rar/7z
decompresses everything before the page); a PNG is decoded at full size first (a huge one can run out of memory);
EPUB images, tables and links aren't shown (text only), and a chapter is one file of the spine; the bottom screen
stays as it is in book mode (sideways to you); places are kept per path, so a moved file starts over.
Known gaps in 0.8.0: a 2 MB feed took ~9 s to read (before 0.10 made Lua faster; not timed since);
deadzone has no search, show notes, speed or sleep timer, and an episode's place is kept only while its window is
open; downloads go one at a time and stop when BENTO closes (the .part stays, A goes on); a copied file matches only
if its name starts with the episode's title (after a leading number), and only MP3/Ogg play. Octoquill: a token in a
file (no device-flow sign-in: it needs an OAuth app's client ID), one file per commit, no rename or delete, the
whole repo's text files are fetched, a commit sends the file as saved when it goes (not as it was when queued),. The Editor
wraps at the column, not between words. https certificates aren't checked (no CA list on the card).
From 0.5.0: TLS is 1.2 only (mbedtls 2.28) and checks no certificate authority (apps pin fingerprints); VNC is raw
pixels only, so a busy remote screen is slow over Wi-Fi; an app started from a shell holds that shell (use start or
the Apps tile).
From 0.3.0: package versions are compared as "different", not "newer" (republishing an older version
downgrades); no dependencies between packages; each NFS file is its own mount (about 0.8 s a file).
Earlier ones: redraws every frame (fine for now; draw only on change if battery life suffers); the shell has no Tab completion and command arguments can't hold
spaces (use the Lua form, `cp("a b.txt", "c")`); the Editor has no search or Save As; a busy script gets 8 ms a
frame, so the desktop runs at about half speed while one works; the circle pad's move speed is a guess until it's
tried on hardware.
