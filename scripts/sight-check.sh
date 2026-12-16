#!/bin/sh
# sight-check.sh <rdoom-sight> - does this rdoom-sight build the Pi's tables?
#
# Its tables must be the Pi's, to the byte (the Pi's DOOM, built for ARM,
# gives the same), whatever the computer: checked against tables pinned
# from the Pi's build. Run by CI (.github/workflows/rdoom-sight.yml) on
# Linux, on both halves of the Mac program and on Windows (Git Bash);
# needs Python 3 and the shareware doom1.wad in WADs/.
set -eu
BIN="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
# (the same lines everywhere: Git Bash's sha256sum marks files binary,
# "hash *name", where others write "hash  name")
sum() { { if command -v sha256sum >/dev/null; then sha256sum "$@"; else shasum -a 256 "$@"; fi; } \
	| sed 's/ [*]/  /'; }
fail=0
PY=$(command -v python3 || command -v python)

# 1. every shareware map, built over its own table (force: the builder's
#    test mode), on every core
( cd "$W" && HOME="$W" RDOOM_REJECT=force RDOOM_REJECTCACHE="$W/force" "$BIN" \
	-iwad "$ROOT/WADs/doom1.wad" -buildreject E1M1 E1M2 E1M3 E1M4 E1M5 E1M6 \
	E1M7 E1M8 E1M9 > "$W/force.txt" 2>&1 ) || true
got=$(cd "$W/force/doom1" 2>/dev/null && sum *.bin | sort | sum | cut -c1-64 || echo none)
if [ "$got" = 3bbdf3c8b16c4d2084e41e19874288165dd299c76eeb84e54bc84d2a56ea25f4 ]; then
	echo "PASS  shareware E1M1-E1M9: the Pi's tables, to the byte"
else
	echo "FAIL  shareware tables: $got"; tail -5 "$W/force.txt"; fail=1
fi

# 2. a card: the Boom test map on a stand-in Ultimate DOOM, as a user would
mkdir -p "$W/card/WADs"
touch "$W/card/rdoom.env"
"$PY" -I "$ROOT/tools/episode5/standin.py" "$ROOT/WADs/doom1.wad" \
	"$W/card/WADs/ult.wad" "$W/sig.wad" > /dev/null
"$PY" -I "$ROOT/tools/boom/boomtest.py" "$W/card/WADs/boomtest.wad" "$W/b.lmp" > /dev/null
out=$(env -u RDOOM_REJECTCACHE "$BIN" "$W/card" all 2>&1 || true)
gd="$W/card/rdoom/cache/sight/ult + boomtest"
got=$(sum "$gd"/reject-*.bin 2>/dev/null | cut -c1-64 || echo none)
if [ "$got" = 1f657a9aee4a01f735b418b600f691a678e5a0ee1b59821dccf9a26cf459244d ] &&
   [ "$(head -1 "$gd/menu.txt" 2>/dev/null)" = built ]; then
	echo "PASS  card: ult + boomtest built into its folder, marked built"
else
	echo "FAIL  card: $got"; echo "$out" | tail -8; fail=1
fi

# 3. (v1.9.0) the card's two drives: the add-on on RDOOMDATA (the rest of
# the card), its IWAD on RDOOMBOOT; the same tables, in the same folder
rm -rf "$W/card/rdoom"
mkdir -p "$W/data/WADs"
printf 'Raspberry DOOM: your games\n' > "$W/data/README.txt"
mv "$W/card/WADs/boomtest.wad" "$W/data/WADs/"
out=$(env -u RDOOM_REJECTCACHE RDOOM_SIGHT_DATA="$W/data" "$BIN" "$W/card" all 2>&1 || true)
got=$(sum "$gd"/reject-*.bin 2>/dev/null | cut -c1-64 || echo none)
if [ "$got" = 1f657a9aee4a01f735b418b600f691a678e5a0ee1b59821dccf9a26cf459244d ] &&
   [ "$(head -1 "$gd/menu.txt" 2>/dev/null)" = built ] && echo "$out" | grep -q "games' drive"; then
	echo "PASS  two drives: the add-on on RDOOMDATA, the same tables"
else
	echo "FAIL  two drives: $got"; echo "$out" | tail -8; fail=1
fi
exit $fail
