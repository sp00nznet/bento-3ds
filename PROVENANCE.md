# Provenance

| File | Source | License | sha256 |
|---|---|---|---|
| `data/font5x8.bdf` | X11 misc-fixed `5x8.bdf`, [xorg/font/misc-misc](https://gitlab.freedesktop.org/xorg/font/misc-misc) @ c4e2af05 (Markus Kuhn's ucs-fonts), via gibson-pocket-3ds | public domain ("Public domain font. Share and enjoy.") | 72dbfa5359a1f327ce87b9db6371bdc98c057619605532c0010550ac76b08a35 |
| `data/font6x10.bdf` | X11 misc-fixed `6x10.bdf`, same repo and commit | public domain | 99abf27fa2ca5a5171cad3df13aed2d4c55e73698cb141981b3e2268c733f64c |
| `data/start.pcm` | "Startup Chime", made by sp00nznet with Suno (Pro plan), 2026-12-25; to mono, 22050 Hz, -1.2 dB, faded over its last 0.4 s | MIT | c2e3a22d2588beb34e3ebce2e98d8cd3f78f322fddaaf91d347f90ad85f5b438 |
| `data/exit.pcm` | "Startup Chime (1)", the same way; its first 2.3 s, -0.5 dB, faded over the last 0.6 s | MIT | dc8c0e7e957318ba5941fec1e5c93fa12c37f7d394168ca185d1e00e325eaca7 |
| `source/font.c`, `source/font.h` | gibson-pocket-3ds (ours), `font_textn` added | MIT | |
| `source/betaline.h` | shelf-3ds/betaline (ours) | MIT | |
| `third_party/lua/` | Lua 5.4.7, [lua.org/ftp/lua-5.4.7.tar.gz](https://www.lua.org/ftp/lua-5.4.7.tar.gz) (sha256 matches lua.org's list), `src/` without `lua.c` and `luac.c` | MIT (in `lua.h`) | tarball 9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30 |
| `third_party/libnfs-src` | [sahlberg/libnfs](https://github.com/sahlberg/libnfs) tag libnfs-8.0.1 (504caa8), a submodule | LGPL-2.1, linked statically as PULLDOWN does; the source and its 3DS build (`third_party/libnfs-3ds`) are in this repo, so it can be relinked | |
| `third_party/libnfs-3ds/` | shelf-3ds `third_party/libnfs-3ds` (ours): Makefile, config.h, compat3ds.c/h | MIT | |
| `third_party/minimp3/` | [lieff/minimp3](https://github.com/lieff/minimp3) @ 48e3a08: `minimp3.h`, `minimp3_ex.h`, `LICENSE` | CC0 1.0 (public domain) | minimp3.h eb4b44812cfe77a358aa1820462cc877473a8d97206009ebecd18b60a123875a, minimp3_ex.h ec1240ad4f29961ed83a9da160fcb190ce2253b618aaae36dfbd7bab4d5eedcf |
| `third_party/stb/stb_vorbis.c` | [nothings/stb](https://github.com/nothings/stb) @ 6b5799b, v1.25 | public domain or MIT, your choice (end of the file) | 97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764 |
| `docs/images/` | BENTO's own screens, showing *The Great Wave off Kanagawa* (Hokusai, about 1831) and a *Little Nemo in Slumberland* page (Winsor McCay, New York Herald, 1905), both from Wikimedia Commons, and the opening of *Alice's Adventures in Wonderland* (Lewis Carroll, 1865) | the works shown are public domain | |
| `common.mk` | devkitPro's 3DS application template, via gibson-pocket-3ds (SOURCES and INCLUDES made overridable) | devkitPro examples (public domain) | |

Linked from devkitPro's 3DS portlibs (the `devkitpro/devkitarm` image), not kept in this repo; their licences ask
that a binary release carries their notices:

| Library | Version | License | For |
|---|---|---|---|
| libarchive | 3.7.4 | BSD-2-Clause | reading zip/cbz/epub, rar/cbr, 7z (bento.archive, bento.unpack) |
| libjpeg-turbo (turbojpeg) | 3.1.3 | IJG + BSD-3-Clause + zlib | JPEG pages, decoded at 1/2..1/8 size when that's enough |
| libpng | 1.6.53 | libpng (PNG Reference Library License v2) | PNG pages |
| zlib, bzip2, xz (liblzma), lz4, zstd | 1.3.1, -, 5.8.2, 1.9.3, 1.5.5 | zlib, bzip2 (BSD-like), 0BSD, BSD-2-Clause, BSD-3-Clause | libarchive's decompressors |
| libcurl | 8.4.0 | curl (MIT-like) | http(s) for bento.get, bento.http and downloads (over mbedtls) |

Everything else is written for this repo.
