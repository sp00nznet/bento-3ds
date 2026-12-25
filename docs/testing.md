# Testing

`tools/azahar_run.py` drives BENTO in a portable [Azahar](https://azahar-emu.org) through the autopilot, saves
`docs/screenshots/*.png`, and checks the log and the card.

```
python tools/azahar_run.py all             every scenario, four Azahars side by side (about 3 minutes)
python tools/azahar_run.py files           one of them
python tools/azahar_run.py script --script FILE      any autopilot file, without checks
```

Each prints PASS or FAIL. `all` keeps the logs in `build/tests/`. Set `AZAHAR=` to Azahar's folder and `AZAHAR_USER=` to a
user folder for the test.

| Scenario | What it checks |
|---|---|
| `tour` | The desktop: windows, panels, dragging, the menu |
| `shell` | Shell and Editor |
| `files` | Every button, awkward names, a stopped copy, the Trash, and the card compared byte for byte |
| `clip` | The clipboard from Files to a Shell to the Editor; selecting, cutting and undo, checked in the saved file; a notice when a copy ends behind another window |
| `tasks` | Four starts: an app that ends when asked, one that never does and must be dropped; a theme, a wallpaper and an app that starts with BENTO, once |
| `chime` | Three starts: the splash and the startup chime, the chimes turned off and on in Settings, no chime when a program comes back to BENTO, and the exit chime played to its end |
| `session` | Three starts: windows opened, brought back the same, and left closed after a bad start |
| `boot` | `boot on`, an update and `boot off`, checked on the card |
| `pkg` | Packages from a local HTTP server standing in for the share, with a hostile one that must be refused |
| `net` | gopher, irc and the Apps tile against `tools/fake_servers.py`, and launching, which Azahar can't do and BENTO must refuse cleanly |
| `gemini` | TLS, trust on first use and a changed certificate. The kept fingerprints must be the real ones |
| `vnc` | Pixels, a click at a known spot, panning, keys, a password login and a wrong one, and no password in the log or the session |
| `music` | Songs made by ffmpeg: MP3 and Ogg, stereo and mono, a broken file skipped, pause, skip, seek, stop, playing on after the window closes |
| `comics` | A CBZ of ffmpeg's test patterns: page order, scrolling, both fits, book mode both ways, a broken file, pictures in a folder |
| `books` | An EPUB built by the test: entities, a heading, odd links, pages, fonts, book mode, chapters, the place kept, a plain .txt |
| `deadzone` | `tools/fake_podcast.py`: a feed behind a token, a redirect, a download that stalls and must resume byte for byte, a copied file matched to its episode |
| `octoquill` | `tools/fake_github.py`: sync, edits, commits and two conflicts, checked against what "GitHub" ends up with |

The autopilot reads `sdmc:/3ds/bento/auto.txt`. Its commands are listed in `source/main.c`. While it's on, what a shell
prints is copied to the log as `| ` lines.
