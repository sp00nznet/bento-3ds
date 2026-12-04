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
   Left: **Gemini** (needs TLS: mbedtls, as GIBSON POCKET has), **VNC** (needs a pixel API in windows and RFB),
   and trying launch on hardware (Azahar has no Luma, so only the refusal is tested).

Later, when it should sit on the HOME Menu: a CIA build (makerom, as bone did) with a banner.

Ideas after step 4: a MENU tile listing installed packages (today they start from a shell, which waits while they
run); TLS for Gemini and IRC on 6697; a pixel API for images and VNC; a CIA build.

Known gaps in 0.4.0: an app started from a shell holds that shell until it ends (open another shell meanwhile);
Ctrl+C reaches an app through its shell, not its window. From 0.3.0: package versions are compared as "different", not "newer" (republishing an older version
downgrades); no dependencies between packages; each NFS file is its own mount (about 0.8 s a file).
Earlier ones: redraws every frame (fine for now; draw only on change if battery life suffers); Files has no
delete/rename/copy of its own (the shell does them); the shell has no Tab completion and command arguments can't hold
spaces (use the Lua form, `cp("a b.txt", "c")`); the Editor has no search, undo or Save As; a busy script gets 8 ms a
frame, so the desktop runs at about half speed while one works; the circle pad's move speed is a guess until it's
tried on hardware.
