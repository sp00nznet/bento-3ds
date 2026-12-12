"""Publish BENTO packages to the share, where the shell's `pkg` finds them.

    python tools/pkg_publish.py               every package in pkgs/, to .bento-pkgs/ in this repo
    python tools/pkg_publish.py todo          just one
    python tools/pkg_publish.py --share DIR   to another share root (the Azahar test uses a temp folder)

A package is pkgs/<name>/ with a PKG file (version=, about=, any bundle=<path> lines) and its files (main.lua runs when you type the name).
On the share it becomes <share>/.bento-pkgs/<name>/<version>/ (the files, PKG, and a MANIFEST of what to install),
and <share>/.bento-pkgs/index.txt lists the newest version of each: name<TAB>version<TAB>about.
The dot keeps the folder out of PULLDOWN's game list (it skips hidden names over NFS, and build.sh's index.json skips them).
"""
import argparse
import re
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
NAME = re.compile(r"^[A-Za-z0-9_-]+$")


def read_pkg(d):
    kv = dict(l.split("=", 1) for l in (d / "PKG").read_text(encoding="utf-8").splitlines() if "=" in l)
    if "version" not in kv:
        sys.exit(f"{d}/PKG: no version=")
    return kv["version"].strip(), kv.get("about", "").strip()


def ver_key(v):
    return [int(x) for x in re.findall(r"\d+", v)]


def publish(src, root):
    name = src.name
    if not NAME.match(name):
        sys.exit(f"bad package name {name!r}: letters, digits, _ and - only")
    ver, _ = read_pkg(src)
    if not NAME.match(ver.replace(".", "")):
        sys.exit(f"{name}: bad version {ver!r}")
    files = sorted(p.relative_to(src).as_posix() for p in src.rglob("*") if p.is_file() and p.name != "PKG")
    if "main.lua" not in files:
        sys.exit(f"{name}: no main.lua")
    dst = root / name / ver
    if dst.exists():
        shutil.rmtree(dst)   # a republished version replaces the old copy whole
    shutil.copytree(src, dst)
    # bundle=<path>: a file built elsewhere (another repo's .3dsx), relative to the package folder, copied in by name
    for l in (src / "PKG").read_text(encoding="utf-8").splitlines():
        if l.startswith("bundle="):
            f = (src / l[7:].strip()).resolve()
            if not f.is_file():
                sys.exit(f"{name}: bundle {f} is not built")
            shutil.copy2(f, dst / f.name)
            files.append(f.name)
    (dst / "MANIFEST").write_text("".join(f + "\n" for f in files), encoding="utf-8", newline="\n")
    print(f"{name} {ver}: {len(files)} files -> {dst}")


def write_index(root):
    lines = []
    for d in sorted(p for p in root.iterdir() if p.is_dir() and NAME.match(p.name)):
        vers = [v for v in d.iterdir() if (v / "MANIFEST").exists()]
        if not vers:
            continue
        newest = max(vers, key=lambda v: ver_key(v.name))
        _, about = read_pkg(newest)
        lines.append(f"{d.name}\t{newest.name}\t{about}\n")
    (root / "index.txt").write_text("".join(lines), encoding="utf-8", newline="\n")
    print(f"index.txt: {len(lines)} packages")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("names", nargs="*")
    ap.add_argument("--share", default=str(HERE))   # this repo: .bento-pkgs/ is served from GitHub
    a = ap.parse_args()
    root = Path(a.share) / ".bento-pkgs"
    root.mkdir(parents=True, exist_ok=True)
    srcs = [HERE / "pkgs" / n for n in a.names] if a.names else sorted(p for p in (HERE / "pkgs").iterdir() if p.is_dir())
    for s in srcs:
        publish(s, root)
    write_index(root)


if __name__ == "__main__":
    main()
