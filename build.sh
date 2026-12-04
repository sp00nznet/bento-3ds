#!/bin/sh
# Build BENTO in the devkitARM container, copy it to the builds folder, then put it on the NFS share
# where PULLDOWN finds it (the same publish as ashcombe-3ds/build.sh and shelf-3ds/build.sh):
#   F:/builds/bento-3ds/<VER>/bento.3dsx
#   <share>/bento/<VER>/bento.3dsx   (PULLDOWN reads <share>/<game>/<version>/<game>.3dsx + index.json)
#   ./build.sh            SHARE= ./build.sh   (skip the share)        NOPUB=1 ./build.sh (build only)
set -e
cd "$(dirname "$0")"
git submodule update --init third_party/libnfs-src
OUT=${OUT:-/f/builds/bento-3ds}
SHARE=${SHARE-/y/releases/3ds}   # Y: is beta on dpiprox; NFS clients see /beta/releases/3ds
VER=${VER:-$(date +%Y%m%d-%H%M)-$(git rev-parse --short HEAD 2>/dev/null || echo dev)}

MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W 2>/dev/null || pwd)":/w -w /w devkitpro/devkitarm \
	sh -c "make deps && make -j8"
[ -n "$NOPUB" ] && exit 0
mkdir -p "$OUT/$VER"
cp bento.3dsx "$OUT/$VER/"
cp bento.elf "$OUT/$VER/"   # for shelf-3ds/betaline/symbolize.py; not copied to the share
git log -1 --format=%s > "$OUT/$VER/release.txt" 2>/dev/null || echo "$VER" > "$OUT/$VER/release.txt"
echo "built -> $OUT/$VER/"

# ponytail: same index.json as shelf-3ds/build.sh, rebuilt from the share's own folders so other games' entries stay
index() (
	cd "$1"
	{ echo '{'; first=1
	for g in */; do g=${g%/}; [ $first = 1 ] || echo ','; first=0
		printf '"%s": [' "$g"; ls -r "$g" | sed 's/.*/"&"/' | paste -sd, | tr -d '\n'; printf ']'
	done; echo '}'; } > index.json
)
if [ -n "$SHARE" ]; then
	mkdir -p "$SHARE/bento/$VER"
	cp "$OUT/$VER/bento.3dsx" "$OUT/$VER/release.txt" "$SHARE/bento/$VER/"
	index "$SHARE"
	echo "on the share: $SHARE/bento/$VER"
fi
