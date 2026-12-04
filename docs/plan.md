# BENTO plan

Path B of the "our own OS" idea (2026-12-03): an OS-style shell that runs as one app on the 3DS system software,
not a new kernel (path C) or a Linux distro (path A; linux-3ds still lacks a dependable SD card, touchscreen and Wi-Fi).

1. **Desktop**: window manager, taskbar, keyboard, Files. *Done in 0.1.0* (Viewer and About came along with it).
2. **Shell and Editor**: a Lua or BASIC REPL with `ls`/`cat`/`cp` over the SD card (also the scripting layer), and a
   small text editor. Needs: Ctrl on the keyboard, text input in a window.
3. **Packages**: PULLDOWN's share as the package source: list, fetch, install zips of apps and data.
4. **Net and Apps**: a Gemini/Gopher browser, IRC, SSH (GIBSON POCKET's libssh2 + libvterm), a VNC client;
   Nedflix for media; launch our ports (`.3dsx`) from Files via Luma's homebrew loader.

Later, when it should sit on the HOME Menu: a CIA build (makerom, as bone did) with a banner.

Known gaps in 0.1.0: redraws every frame (fine for now; draw only on change if battery life suffers); no
delete/rename/copy in Files yet; the circle pad's move speed is a guess until it's tried on hardware.
