#!/usr/bin/env bash
# Host regression checks for Raspberry DOOM; no Raspberry Pi needed.
#
#   scripts/host-regress.sh          quick checks (~1 minute)
#   scripts/host-regress.sh --full   also: sanitizers, real-time demo
#                                    state with interpolation on vs off,
#                                    savegame round trip (needs gdb)
#
# Uses the shareware WADs/doom1.wad. Expected values come from the
# original game: the three shareware demos must take exactly these
# numbers of tics, or the simulation has changed (a desync).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ENGINE="${ROOT}/DOOM/linuxdoom-1.10"
WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT
# Music uses the repo's soundfonts (the device looks in /boot/SoundFonts)
export RDOOM_SOUNDFONT_DIR="${ROOT}/SoundFonts"
FULL=0
[ "${1:-}" = "--full" ] && FULL=1

pass=0; fail=0
ok()  { echo "  PASS  $*"; pass=$((pass + 1)); }
bad() { echo "  FAIL  $*"; fail=$((fail + 1)); }

run_doom() {	# run_doom <binary> <args...>; env vars pass through
	local bin="$1"; shift
	HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" RDOOM_FAKE_FRAME="${RDOOM_FAKE_FRAME:-999999}" \
		"${bin}" "$@" 2>&1
}

echo ">>> Building (host, fake PPM panel)"
make -s -C "${ROOT}/src" clean >/dev/null
make -s -C "${ROOT}/src" test >/dev/null 2>&1 && ok "unit tests (scaler, mixer, MUS sequencer, menu lettering, add-on base game, mod folders, sound card choice)" || bad "unit tests (scaler, mixer, MUS sequencer, menu lettering, add-on base game, mod folders, sound card choice)"
# Music alone at full volume: audible, below clipping, through the bundled
# soundfont. (D_E1M2 is the loudest shareware song.) Dry, because reverb
# levels differ between FluidSynth versions (host vs device).
make -s -C "${ROOT}/src" musrender >/dev/null 2>&1
if out=$( cd "${ROOT}" && RDOOM_MUSIC_REVERB=0 src/musrender WADs/doom1.wad D_E1M2 60 "${WORK}/e1m2.wav" 2>&1 ) &&
   echo "$out" | grep -q "soundfont .*TimGM6mb.sf2" &&
   echo "$out" | python3 -I -c '
import re, sys
m = re.search(r"peak (\d+) .* (\d+) clipped", sys.stdin.read())
sys.exit(0 if m and 8000 < int(m.group(1)) < 32767 and m.group(2) == "0" else 1)'; then
	ok "music: D_E1M2 rendered ($(echo "$out" | sed -n 's/.*\(peak [^,]*\).*/\1/p'))"
else
	bad "music render: ${out}"
fi
# Recorded music (v1.9.0: MP3, Ogg Vorbis, Ogg Opus): a 1 kHz tone at 48
# kHz, encoded by ffmpeg and wrapped as D_E1M1, through the same code:
# decoded, played for its length, and still 1 kHz after resampling to
# 44.1 kHz (Opus when musrender has libopusfile, as the Pi's DOOM does)
if command -v ffmpeg >/dev/null; then
	kinds="mp3 ogg"
	pkg-config --exists opusfile 2>/dev/null && kinds="$kinds opus"
	for k in $kinds; do
		case $k in mp3) codec="libmp3lame -b:a 192k" ;; ogg) codec="libvorbis -q:a 5" ;;
			opus) codec="libopus -b:a 128k" ;; esac
		ffmpeg -hide_banner -loglevel error -y -f lavfi \
			-i "sine=frequency=1000:sample_rate=48000:duration=2" -ac 2 -c:a $codec \
			"${WORK}/tone.$k" 2>/dev/null
		python3 -I "${ROOT}/tools/music/lumpwad.py" "${WORK}/tone-$k.wad" D_E1M1 "${WORK}/tone.$k"
		out=$( RDOOM_SOUNDFONT_DIR="${ROOT}/SoundFonts" "${ROOT}/src/musrender" \
			"${WORK}/tone-$k.wad" D_E1M1 0 "${WORK}/tone-$k.wav" 120 2>&1 || true )
		hz=$(python3 -I -c '
import sys, wave, struct
w = wave.open(sys.argv[1]); n = w.getnframes()
s = struct.unpack("<%dh" % (2 * n), w.readframes(n))[0::2][4410:-4410]
z = sum(1 for a, b in zip(s, s[1:]) if a < 0 <= b)
print("%.0f %.2f" % (z / (len(s) / 44100.0), n / 44100.0))' "${WORK}/tone-$k.wav" 2>/dev/null || echo "0 0")
		set -- $hz
		if echo "$out" | grep -q "music: \(MP3\|Ogg Vorbis\|Ogg Opus\), 48000 Hz" &&
		   [ "${1:-0}" -ge 995 ] && [ "${1:-0}" -le 1005 ] &&
		   awk "BEGIN{exit !(${2:-0} > 1.9 && ${2:-0} < 2.2)}"; then
			ok "music: $k decoded and resampled (${1} Hz, ${2} s)"
		else
			bad "music: $k: '$(echo "$out" | head -2 | tr '\n' ' ')' ${1} Hz ${2} s"
		fi
	done
else
	echo "  SKIP  music: MP3/OGG (no ffmpeg on this machine)"
fi
make -s -C "${ENGINE}" VIDEO=ppm -j"$(nproc)" >/dev/null
DOOM="${ENGINE}/build-ppm/rdoom"

echo ">>> Loader (boot menu): scripted session picks the shareware WAD"
loader_session() {	# loader_session <binary>: WADs -> Enter on the first entry
	rm -f "${WORK}/choice"
	DOOMWADDIR="${ROOT}/WADs" RDOOM_LOADER_CHOICE="${WORK}/choice" \
		RDOOM_FAKE_PANEL=320x200 RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_FRAME=999999 \
		RDOOM_LOADER_SCRIPT="wait,enter,enter" timeout 60 "$1" > "${WORK}/loader.txt" 2>&1
	local st=$?
	[ $st -eq 0 ] && [ "$(sed -n 1p "${WORK}/choice" 2>/dev/null)" = "${ROOT}/WADs/doom1.wad" ] \
		&& [ "$(sed -n 2p "${WORK}/choice")" = IWAD ]
}
make -s -C "${ROOT}/src" tests/loader-ppm >/dev/null 2>&1
if loader_session "${ROOT}/src/tests/loader-ppm"; then
	ok "loader: menus, WAD list, choice written (doom1.wad, IWAD)"
else
	bad "loader session: $(tail -3 "${WORK}/loader.txt")"
fi

echo ">>> Launcher: Options changes apply to the very next game"
seen=$("${ROOT}/scripts/launcher-check.sh" "${ROOT}/buildroot/board/common/rootfs-overlay/usr/bin/rdoom-launch" "${WORK}/launch")
# (the WADs as the launcher lists them: RDOOMBOOT's built-in doom1.wad, in
# <workdir>/run/WADs, the Pi's /run/rdoom/WADs)
if [ "$seen" = "0/simple/-iwad ${WORK}/launch/run/WADs/doom1.wad" ]; then
	ok "launcher: the first game after the menu gets its settings (classic, stats simple)"
	[ "$(cat "${WORK}/launch/governor" 2>/dev/null)" = performance ] \
		&& ok "launcher: DOOM runs with the performance CPU governor" \
		|| bad "launcher: governor while DOOM ran: '$(cat "${WORK}/launch/governor" 2>/dev/null)'"
else
	bad "launcher: the first game got '$seen' (UNCAPPED/STATS/args), want 0/simple/-iwad .../doom1.wad"
fi

echo ">>> Launcher: an add-on starts on the IWAD it needs"
# stand-ins: an Ultimate DOOM (episode 4) and a Sigil-style add-on that
# replaces episode 3; the shareware doom1.wad must not be used for it
AW="${WORK}/addon-wads"
mkdir -p "$AW"
cp "${ROOT}/WADs/doom1.wad" "$AW/"
python3 -I - "$AW" <<'PY'
import struct, sys
def wad(path, kind, names):
    d = b''.join(struct.pack('<II8s', 12, 0, n.encode()) for n in names)
    open(path, 'wb').write(kind + struct.pack('<II', len(names), 12) + d)
wad(sys.argv[1] + '/DOOM.WAD', b'IWAD', ['PLAYPAL', 'E1M1', 'E2M1', 'E3M1', 'E4M1'])
wad(sys.argv[1] + '/SIGIL_COMPAT.wad', b'PWAD', ['E3M1', 'THINGS', 'E3M9'])
PY
seen=$(LC_WADS="$AW" LC_SCRIPT=wait,enter,end,enter "${ROOT}/scripts/launcher-check.sh" \
	"${ROOT}/buildroot/board/common/rootfs-overlay/usr/bin/rdoom-launch" "${WORK}/launch-addon")
AR="${WORK}/launch-addon/run/WADs"	# (RDOOMDATA's WADs, as listed)
if [ "${seen#*/*/}" = "-iwad $AR/DOOM.WAD -file $AR/SIGIL_COMPAT.wad" ]; then
	ok "launcher: SIGIL_COMPAT.wad started as -iwad DOOM.WAD -file SIGIL_COMPAT.wad"
else
	bad "launcher: add-on started with '${seen#*/*/}'"
fi

echo ">>> Launcher: an add-on folder starts with its map fix and patch"
# a folder as downloaded: main WAD (two maps), a WAD fixing MAP02, a .deh,
# a DOS program; on a DOOM II stand-in
MW="${WORK}/mod-wads"
mkdir -p "$MW/pack"
cp "${ROOT}/WADs/doom1.wad" "$MW/"
python3 -I - "$MW" <<'PY'
import struct, sys
def wad(path, kind, names):
    d = b''.join(struct.pack('<II8s', 12, 0, n.encode()) for n in names)
    open(path, 'wb').write(kind + struct.pack('<II', len(names), 12) + d)
wad(sys.argv[1] + '/DOOM2.WAD', b'IWAD', ['PLAYPAL', 'MAP01', 'THINGS'])
wad(sys.argv[1] + '/pack/PACK.WAD', b'PWAD', ['MAP01', 'THINGS', 'MAP02', 'THINGS', 'TITLEPIC'])
wad(sys.argv[1] + '/pack/FIX.WAD', b'PWAD', ['MAP02', 'THINGS'])
open(sys.argv[1] + '/pack/PACK.DEH', 'w').write('Patch File for DeHackEd v3.0\n')
open(sys.argv[1] + '/pack/SETUP.EXE', 'w').write('MZ')
PY
seen=$(LC_WADS="$MW" LC_SCRIPT=wait,enter,end,enter "${ROOT}/scripts/launcher-check.sh" \
	"${ROOT}/buildroot/board/common/rootfs-overlay/usr/bin/rdoom-launch" "${WORK}/launch-mod")
MR="${WORK}/launch-mod/run/WADs"
if [ "${seen#*/*/}" = "-iwad $MR/DOOM2.WAD -file $MR/pack/PACK.WAD $MR/pack/FIX.WAD -deh $MR/pack/PACK.DEH" ] &&
   [ "$(cat "${WORK}/launch-mod/data/rdoom/last-wad" 2>/dev/null)" = "$MR/pack/PACK.WAD" ]; then
	ok "launcher: a folder add-on started with its fix WAD and .deh (remembered)"
else
	bad "launcher: folder add-on started with '${seen#*/*/}'"
fi

echo ">>> Launcher: a broken settings file is skipped, not fatal"
# an unclosed quote: sourcing it would stop the launcher's shell
seen=$(LC_SETTINGS="RDOOM_UNCAPPED='oops" "${ROOT}/scripts/launcher-check.sh" \
	"${ROOT}/buildroot/board/common/rootfs-overlay/usr/bin/rdoom-launch" "${WORK}/launch-broken")
if [ "$seen" = "0/simple/-iwad ${WORK}/launch-broken/run/WADs/doom1.wad" ]; then
	ok "launcher: survives a settings file with a syntax error"
else
	bad "launcher: with a broken settings file, DOOM got '$seen'"
fi

echo ">>> Launcher: no IWAD at all shows the 'no game' screen"
mkdir -p "${WORK}/no-wads"
seen=$(LC_WADS="${WORK}/no-wads" "${ROOT}/scripts/launcher-check.sh" \
	"${ROOT}/buildroot/board/common/rootfs-overlay/usr/bin/rdoom-launch" "${WORK}/launch-nogame")
if [ "$seen" = "NO_GAME" ]; then
	ok "launcher: no IWAD -> 'no game found' message (not DOOM's error loop)"
else
	bad "launcher: with no IWAD, got '$seen'"
fi

echo ">>> Loader Options pages: changes are saved for the launcher"
# Options > Video: frame rate to classic; Audio: reverb amount 50 -> 60 (second row from the bottom);
# Controls: always run off; back out (saves), the launcher's sh reads it.
rm -f "${WORK}/settings.env"
RDOOM_UNCAPPED=1 RDOOM_ALWAYS_RUN=1 RDOOM_SHOW_FPS=1 DOOMWADDIR="${ROOT}/WADs" \
	RDOOM_SOUNDFONT_DIR="${ROOT}/SoundFonts" RDOOM_LOADER_SETTINGS="${WORK}/settings.env" \
	RDOOM_FAKE_PANEL=320x200 RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_FRAME=999999 \
	RDOOM_LOADER_SCRIPT="wait,down,down,enter,enter,right,back,down,enter,up,up,right,back,down,enter,left,back,back,quit" \
	timeout 60 "${ROOT}/src/tests/loader-ppm" > "${WORK}/options.txt" 2>&1 || true
# Only the options changed in the menu are saved (scaling was not touched,
# so it stays with rdoom.env: unset here); an FPS counter switched on
# before v1.2.0 (RDOOM_SHOW_FPS=1) is kept, as STATS=simple.
got=$(sh -c ". '${WORK}/settings.env' 2>/dev/null; echo \$RDOOM_UNCAPPED/\$RDOOM_MUSIC_REVERB_LEVEL/\$RDOOM_ALWAYS_RUN/\${RDOOM_FIT-unset}/\${RDOOM_STATS-unset}")
if [ "$got" = "0/60/0/unset/simple" ]; then
	ok "loader options: changed options saved, untouched ones left to rdoom.env ($got)"
else
	bad "loader options: got '$got', want 0/60/0/unset/simple"
fi

echo ">>> Controls page: rebinding reaches DOOM's .doomrc and survives DOOM"
# Controls: FIRE (row 9) -> E, which takes it from USE (unbound); the
# left mouse button -> USE. Back out (saves .doomrc). DOOM then reads the
# keys, and rewrites .doomrc at quit: the menu's changes must survive.
ctl="${WORK}/ctl"; rm -rf "$ctl"; mkdir -p "$ctl"
run_menu() {	# run_menu <home> <script>
	HOME="$1" DOOMWADDIR="${ROOT}/WADs" RDOOM_LOADER_SETTINGS="$1/settings.env" \
	RDOOM_SOUNDFONT_DIR="${2%%|*}" RDOOM_FAKE_PANEL=320x200 RDOOM_FAKE_VSYNC_HZ=60 \
	RDOOM_FAKE_FRAME=999999 RDOOM_LOADER_SCRIPT="${2#*|},quit" \
		timeout 60 "${ROOT}/src/tests/loader-ppm" > "$1/menu.txt" 2>&1 || true
}
run_menu "$ctl" "${ROOT}/SoundFonts|wait,down,down,enter,down,down,enter,down,down,down,down,down,down,down,down,down,enter,raw:18,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,down,right,right,right,back,back"
before=$(grep -E "^(key_fire|key_use|mouseb_use|mouseb_fire)[[:space:]]" "$ctl/.doomrc" 2>/dev/null | tr -s '\t' ' ' | sort | tr '\n' ',')
HOME="$ctl" DOOMWADDIR="${ROOT}/WADs" RDOOM_FAKE_FRAME=60 timeout 30 "${DOOM}" -warp 1 1 > /dev/null 2>&1 || true
after=$(grep -E "^(key_fire|key_use|mouseb_use|mouseb_fire)[[:space:]]" "$ctl/.doomrc" 2>/dev/null | tr -s '\t' ' ' | sort | tr '\n' ',')
want="key_fire 101,key_use 0,mouseb_fire -1,mouseb_use 0,"
[ "$before" = "$want" ] && [ "$after" = "$want" ] \
	&& ok "controls: FIRE -> E (USE unbound), left button -> USE; kept through a DOOM run" \
	|| bad "controls: menu wrote '$before', after DOOM '$after' (want '$want')"

echo ">>> Controls page: its defaults are DOOM's"
# a fresh DOOM writes its defaults; the menu's "reset to defaults" (the
# page's last row: up from the top wraps to it) must write the same
dflt="${WORK}/dflt"; rm -rf "$dflt"; mkdir -p "$dflt/doom" "$dflt/menu"
HOME="$dflt/doom" DOOMWADDIR="${ROOT}/WADs" RDOOM_FAKE_FRAME=30 timeout 30 "${DOOM}" -warp 1 1 > /dev/null 2>&1 || true
run_menu "$dflt/menu" "${ROOT}/SoundFonts|wait,down,down,enter,down,down,enter,up,enter,back,back,back"
keys() { grep -E "^(key_|mouseb_)" "$1" | tr -s '\t' ' ' | sort; }
if [ -s "$dflt/menu/.doomrc" ] && [ "$(keys "$dflt/doom/.doomrc")" = "$(keys "$dflt/menu/.doomrc")" ]; then
	ok "controls: the menu's defaults match DOOM's ($(keys "$dflt/menu/.doomrc" | wc -l) keys and buttons)"
else
	bad "controls: defaults differ: $(diff <(keys "$dflt/doom/.doomrc") <(keys "$dflt/menu/.doomrc") | tr '\n' ' ')"
fi

echo ">>> Menu sounds: one a key press, however many greyed rows it passes"
# the multiplayer setup page (co-op greys the frag and time limits, no
# monsters greys fast and respawning) all the way round both ways, then
# the WADs list and every Options page (v2.0.0: skipped rows' sounds piled up)
snd="${WORK}/snd"; rm -rf "$snd"; mkdir -p "$snd/a" "$snd/b"
keys_n() { local i o=""; for ((i = 0; i < $2; i++)); do o="$o,$1"; done; echo "$o"; }
export RDOOM_LOADER_SOUNDLOG=1
run_menu "$snd/a" "${ROOT}/SoundFonts|wait,down,enter,down,up,enter,down,enter$(keys_n down 9),down,down,down,right$(keys_n down 9)$(keys_n up 9),back,back,back" &
run_menu "$snd/b" "${ROOT}/SoundFonts|wait,enter,down,up,back,down,down,enter,enter$(keys_n down 9),back,down,enter$(keys_n down 9),back,down,enter$(keys_n down 35),back,back" &
wait
unset RDOOM_LOADER_SOUNDLOG
snds=$(cat "$snd"/*/menu.txt | awk '/^KEY /{k++; n=0; key=$0} /^SOUND /{t++; if (++n == 2) {bad++; print key}}
	END {print "=" k+0 "/" t+0 "/" bad+0}' | tr '\n' ' ')
sn=${snds##*=}
if [ "${sn%%/*}" -gt 100 ] && [ "${sn##*/}" = "0 " ]; then
	ok "menu sounds: ${sn%%/*} keys, never two at once"
else
	bad "menu sounds: $snds"
fi

echo ">>> Audio page: the music level is remembered per soundfont"
# soundfonts a and b (AUTO plays a): a's level +2; then b: 0 dB (new);
# a second session switches back to a: +2 again
sfl="${WORK}/sfl"; rm -rf "$sfl"; mkdir -p "$sfl/sf"
: > "$sfl/sf/a.sf2"; : > "$sfl/sf/b.sf2"
run_menu "$sfl" "$sfl/sf|wait,down,down,enter,down,enter,down,down,right,right,up,right,right,back,back"
s1=$(sh -c ". '$sfl/settings.env'; echo \$RDOOM_SOUNDFONT/\$RDOOM_MUSIC_GAIN")
RDOOM_SOUNDFONT=b.sf2 RDOOM_MUSIC_GAIN=0 run_menu "$sfl" "$sfl/sf|wait,down,down,enter,down,enter,down,left,back,back"
s2=$(sh -c ". '$sfl/settings.env'; echo \$RDOOM_SOUNDFONT/\$RDOOM_MUSIC_GAIN")
lv=$(grep -v '^#' "$sfl/soundfont-levels.txt" | sort | tr '\n' ',')
[ "$s1" = "b.sf2/0" ] && [ "$s2" = "a.sf2/2" ] && [ "$lv" = "0 b.sf2,2 a.sf2," ] \
	&& ok "audio: a +2 dB, b 0 dB (new), back to a: +2 dB ($lv)" \
	|| bad "audio: per-soundfont levels: '$s1' then '$s2', file '$lv'"

# a soundfont's level before any is chosen: its default (sflevel.h):
# the bundled TimGM6mb alone -> -4 dB; a level already in the settings
# file (an upgrade, no levels file yet) is kept; with the user's own
# soundfont beside it (AUTO plays that) -> 0 dB
sfd="${WORK}/sfd"; rm -rf "$sfd"; mkdir -p "$sfd/a/sf" "$sfd/b/sf" "$sfd/c/sf"
: > "$sfd/a/sf/TimGM6mb.sf2"; : > "$sfd/b/sf/TimGM6mb.sf2"
: > "$sfd/c/sf/TimGM6mb.sf2"; : > "$sfd/c/sf/SC-55.sf2"
echo "RDOOM_MUSIC_GAIN=2" > "$sfd/b/settings.env"
for d in a b c; do
	run_menu "$sfd/$d" "$sfd/$d/sf|wait,down,down,enter,down,enter,back,back"
done
# an upgraded card (v2.0.0): the old default, 0 dB, was written down as if
# chosen: -4 dB now, once; 0 dB chosen since then stays, and any other
for d in e f g h i; do mkdir -p "$sfd/$d/sf"; : > "$sfd/$d/sf/TimGM6mb.sf2"; done
echo "0 TimGM6mb.sf2" > "$sfd/e/soundfont-levels.txt"; echo "RDOOM_MUSIC_GAIN=0" > "$sfd/e/settings.env"
echo "RDOOM_MUSIC_GAIN=0" > "$sfd/f/settings.env"
printf '# 2.0\n0 TimGM6mb.sf2\n' > "$sfd/g/soundfont-levels.txt"; echo "RDOOM_MUSIC_GAIN=0" > "$sfd/g/settings.env"
echo "3 TimGM6mb.sf2" > "$sfd/h/soundfont-levels.txt"; echo "RDOOM_MUSIC_GAIN=3" > "$sfd/h/settings.env"
: > "$sfd/i/sf/SC-55.sf2"	# (in use; then TimGM6mb is picked)
printf '0 SC-55.sf2\n0 TimGM6mb.sf2\n' > "$sfd/i/soundfont-levels.txt"; echo "RDOOM_MUSIC_GAIN=0" > "$sfd/i/settings.env"
up=""
for d in e f g h i; do
	pick=""; [ $d = i ] && pick="down,right,right,"
	( set -a; . "$sfd/$d/settings.env"; set +a	# (as the launcher does)
	  run_menu "$sfd/$d" "$sfd/$d/sf|wait,down,down,enter,down,enter,${pick}back,back" )
	up="$up $(sh -c ". '$sfd/$d/settings.env'; echo \$RDOOM_MUSIC_GAIN")"
done
[ "$up" = " -4 -4 0 3 -4" ] \
	&& ok "audio: an upgraded card's old 0 dB for TimGM6mb becomes -4 dB, once; chosen levels stay" \
	|| bad "audio: upgraded cards:$up (want -4 -4 0 3 -4)"
d1=$(sh -c ". '$sfd/a/settings.env'; echo \$RDOOM_MUSIC_GAIN")
d2=$(sh -c ". '$sfd/b/settings.env'; echo \$RDOOM_MUSIC_GAIN")
d3=$(sh -c "[ -f '$sfd/c/settings.env' ] && . '$sfd/c/settings.env'; echo \${RDOOM_MUSIC_GAIN:-0}")
[ "$d1" = "-4" ] && [ "$d2" = "2" ] && [ "$d3" = "0" ] \
	&& ok "audio: TimGM6mb starts at -4 dB, a saved level is kept, the user's soundfont 0 dB" \
	|| bad "audio: default levels: TimGM6mb '$d1' (want -4), saved '$d2' (want 2), SC-55 '$d3' (want 0)"

# the MP3/OGG level (the page's last row: up wraps to it) stops at -12 dB
mus="${WORK}/mus"; rm -rf "$mus"; mkdir -p "$mus"
run_menu "$mus" "${ROOT}/SoundFonts|wait,down,down,enter,down,enter,up,left,left,left,left,left,left,left,left,left,left,left,left,left,left,back,back"
g1=$(sh -c ". '$mus/settings.env'; echo \$RDOOM_STREAM_GAIN")
[ "$g1" = "-12" ] && ok "audio: MP3/OGG level saved, stops at -12 dB" \
	|| bad "audio: MP3/OGG level wrote '$g1' (want -12)"

echo ">>> Demo sync (-timedemo): tic counts must match the original"
declare -A expect=([demo1]=5026 [demo2]=3836 [demo3]=2134)
for d in demo1 demo2 demo3; do
	# (-timedemo always ends through I_Error, so its exit status is 255)
	got=$( { run_doom "${DOOM}" -timedemo "$d" || true; } | sed -n 's/.*timed \([0-9]*\) gametics.*/\1/p')
	[ "${got}" = "${expect[$d]}" ] && ok "$d: ${got} tics" \
		|| bad "$d: got '${got}', expected ${expect[$d]}"
done

echo ">>> Maps without nodes (v1.9.0): built at load, the demos still in sync"
# the shareware IWAD with every map's NODES, SSECTORS and SEGS emptied:
# DOOM builds them (p_nanobsp.c); the game only asks the BSP which sector
# a point is in, so the demos must play exactly as before
mkdir -p "${WORK}/nonodes"
python3 -I - "${ROOT}/WADs/doom1.wad" "${WORK}/nonodes/doom1.wad" <<'PY'
import struct, sys
d = open(sys.argv[1], 'rb').read()
ident, n, off = struct.unpack('<4sii', d[:12])
body, dirs, pos = b'', b'', 12
for i in range(n):
    p, sz, name = struct.unpack('<ii8s', d[off + 16 * i: off + 16 * i + 16])
    data = b'' if name.rstrip(b'\0') in (b'NODES', b'SSECTORS', b'SEGS') else d[p:p + sz]
    dirs += struct.pack('<ii8s', pos, len(data), name)
    body += data
    pos += len(data)
open(sys.argv[2], 'wb').write(struct.pack('<4sii', ident, n, pos) + body + dirs)
PY
nn_ok=1; nn_got=""
for d in demo1 demo2 demo3; do
	out=$( { HOME="${WORK}" DOOMWADDIR="${WORK}/nonodes" RDOOM_FAKE_FRAME=999999 \
		"${DOOM}" -timedemo "$d" 2>&1 || true; } )
	got=$(echo "$out" | sed -n 's/.*timed \([0-9]*\) gametics.*/\1/p')
	nn_got="$nn_got $got"
	{ [ "$got" = "${expect[$d]}" ] && echo "$out" | grep -q "had no nodes: built"; } || nn_ok=0
done
[ $nn_ok = 1 ] && ok "no nodes: built at load; demos in sync (${nn_got# })" \
	|| bad "no nodes: tics${nn_got} (want 5026 3836 2134)"

echo ">>> Hi-res (Smooth only): demos in sync at 640x400; Classic ignores it"
hr_ok=1; hr_got=""
for d in demo1 demo2 demo3; do
	out=$( { RDOOM_HIRES=1 RDOOM_UNCAPPED=1 run_doom "${DOOM}" -timedemo "$d" || true; } )
	got=$(echo "$out" | sed -n 's/.*timed \([0-9]*\) gametics.*/\1/p'); hr_got="$hr_got $got"
	{ [ "$got" = "${expect[$d]}" ] && echo "$out" | grep -q "hi-res (640x400)"; } || hr_ok=0
done
{ RDOOM_HIRES=1 RDOOM_UNCAPPED=0 run_doom "${DOOM}" -timedemo demo1 || true; } | grep -q "hi-res" && hr_ok=0
[ $hr_ok = 1 ] && ok "hi-res: demos in sync at 640x400 (${hr_got# } tics); classic stays 320x200" \
	|| bad "hi-res: demo sync or the Smooth-only rule failed (${hr_got# })"

echo ">>> Buffered scaling (v1.8.0, hi-res only): presented on its own thread"
# each frame is scaled on a presenter thread while the next is drawn; the
# game must play exactly the same, and the option is ignored in classic
# detail (the presenter's own checks: src/tests/test_pq)
bf_ok=1; bf_got=""
for d in demo1 demo2 demo3; do
	out=$( { RDOOM_BUFFERED=1 RDOOM_HIRES=1 RDOOM_UNCAPPED=1 run_doom "${DOOM}" -timedemo "$d" || true; } )
	got=$(echo "$out" | sed -n 's/.*timed \([0-9]*\) gametics.*/\1/p'); bf_got="$bf_got $got"
	{ [ "$got" = "${expect[$d]}" ] && echo "$out" | grep -q "video_ppm: buffered"; } || bf_ok=0
done
{ RDOOM_BUFFERED=1 RDOOM_HIRES=0 RDOOM_UNCAPPED=1 run_doom "${DOOM}" -timedemo demo1 || true; } | grep -q "buffered" && bf_ok=0
[ $bf_ok = 1 ] && ok "buffered: demos in sync (${bf_got# } tics); off in classic detail" \
	|| bad "buffered: demo sync or the hi-res-only rule failed (${bf_got# })"

echo ">>> Boom (v1.7.0): a test map through Boom's specials, rules and drawing"
# tools/boom/boomtest.py: eight rooms (generalized floor, lift and door,
# conveyor, translucent wall, sky transfer, ice, wind, silent teleport,
# fake floor, light transfer, exit) and a Boom 2.02 demo running through
# them, on a stand-in IWAD made from the shareware. Its world state once
# a second and two frames are pinned: a change to Boom's rules or
# drawing changes them (as the demo tic counts above guard vanilla's).
python3 -I "${ROOT}/tools/episode5/standin.py" "${ROOT}/WADs/doom1.wad" \
	"${WORK}/ult.wad" "${WORK}/sig.wad" >/dev/null
python3 -I "${ROOT}/tools/boom/boomtest.py" "${WORK}/boomtest.wad" "${WORK}/boomtest.lmp"
boom_run() {	# boom_run <frames> <frame file> <args...>: classic, 320x200
	local f="$1" o="$2"; shift 2
	( cd "${WORK}" && HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_FRAME="$f" RDOOM_FAKE_OUT="$o" RDOOM_STATEHASH=1 \
		timeout 120 "${DOOM}" -iwad ult.wad "$@" 2>&1 )
}
boom_want="STATEHASH map 1.1 tic 35 things 2 hash a44350c09519f3cb
STATEHASH map 1.1 tic 70 things 2 hash 51db37c2fee39ae1"
out=$(boom_run 999999 /dev/null -file boomtest.wad -timedemo boomtest || true)
if echo "$out" | grep -q "P_DetectBoom: Boom rules" &&
   [ "$(echo "$out" | grep -a '^STATEHASH')" = "${boom_want}" ]; then
	ok "boom: Boom rules; the demo plays through to the exit as pinned"
else
	bad "boom: $(echo "$out" | grep -a '^STATEHASH' | tr '\n' ' ') $(echo "$out" | grep -a 'Error' | grep -v timed | head -1)"
fi
boom_run 45 "${WORK}/b45.ppm" -file boomtest.wad -playdemo boomtest >/dev/null || true
boom_run 75 "${WORK}/b75.ppm" -file boomtest.wad -playdemo boomtest >/dev/null || true
got="$(md5sum < "${WORK}/b45.ppm" | cut -c1-32) $(md5sum < "${WORK}/b75.ppm" | cut -c1-32)"
[ "$got" = "26ee616d5d546677a2e11d23d7fc3090 1bf414398a0d31af4cd1ebd4804058cb" ] \
	&& ok "boom: drawn as pinned (translucent wall, sky transfer, lowered floors)" \
	|| bad "boom: frames changed ($got)"
# the same map with DeePBSP nodes (32-bit indices) draws the same frame
python3 -I "${ROOT}/tools/boom/nodeconv.py" "${WORK}/boomtest.wad" E1M1 "${WORK}/boomdeep.wad" deepbsp
boom_run 45 "${WORK}/d45.ppm" -file boomdeep.wad -playdemo boomtest >/dev/null || true
cmp -s "${WORK}/b45.ppm" "${WORK}/d45.ppm" \
	&& ok "extended nodes: DeePBSP draws the same frame" \
	|| bad "extended nodes: DeePBSP frame differs"

echo ">>> Flats larger than 64x64 (v1.9.0): drawn whole, not wrapped at 64"
# E1M1's start floor as a 128x128 checkerboard with a green diagonal only
# outside its top-left 64x64: drawn wrapped at 64, no green would show
python3 -I - "${WORK}/flat128.wad" <<'PY'
import struct, sys
n = 128; f = bytearray(n * n)
for y in range(n):
    for x in range(n):
        f[y * n + x] = 176 if (x // 16 + y // 16) % 2 else 4
        if abs(x - y) < 2 and (x >= 64 or y >= 64):
            f[y * n + x] = 112
lumps = [(b'FF_START', b''), (b'FLOOR4_8', bytes(f)), (b'FF_END', b'')]
body = b''.join(d for _, d in lumps); dirs = b''; pos = 12
for name, d in lumps:
    dirs += struct.pack('<ii8s', pos, len(d), name); pos += len(d)
open(sys.argv[1], 'wb').write(b'PWAD' + struct.pack('<ii', len(lumps), 12 + len(body)) + body + dirs)
PY
rm -f "${WORK}/flat.ppm"
boom_run 70 "${WORK}/flat.ppm" -file flat128.wad -warp 1 1 >/dev/null || true
green=$(python3 -I - "${WORK}/flat.ppm" <<'PY' 2>/dev/null || echo 0
import sys
d = open(sys.argv[1], 'rb').read()
parts = d.split(b'\n', 3); px = parts[3]
print(sum(1 for i in range(0, len(px) - 2, 3) if px[i + 1] > 120 and px[i] < 90 and px[i + 2] < 90))
PY
)
[ "${green:-0}" -gt 20 ] && ok "flats: a 128x128 flat drawn whole (${green} pixels of its diagonal)" \
	|| bad "flats: 128x128 flat: ${green} diagonal pixels"

echo ">>> MBF and MBF21 (v1.9.0): rules, patches, code pointers, friends"
# tools/mbf/mbftest.py: one room, a friendly imp and a zombieman, two
# spawners (MBF21's A_SpawnObject, MBF's A_Spawn) and a DEHACKED patch with
# DEHEXTRA and DSDHacked entries and MBF21 fields; tools/mbf/mbftest.gdb
# prints what the engine made of it at tic 70.
python3 -I "${ROOT}/tools/mbf/mbftest.py" "${WORK}/mbftest.wad"
mbf_want='MBF rules mbf 1 mbf21 1 complevel 18
MBF tables states 1 things 1 sprites 1 sounds 1
MBF names sprite500 BAL1 sound600 PISTOL fre000 fre000
MBF imp flags2 129 infight 2 proj -1 fast 15 zombie drops -1
MBF args 5 0 1 3 5 flags 1 spawnobject 153
MBF pistol flags 6 per shot 2 enabled 1
MBF markers 2 sprite 500 friend 1 targets 1 (zombieman 1)
MBF kills total 1'
if command -v gdb > /dev/null; then
	( cd "${WORK}" && HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_FRAME=100000 timeout 300 gdb -q -batch -x "${ROOT}/tools/mbf/mbftest.gdb" \
		--args "${DOOM}" -iwad ult.wad -file mbftest.wad -warp 1 1 > "${WORK}/mbf.txt" 2>&1 ) || true
	if [ "$(grep '^MBF' "${WORK}/mbf.txt")" = "${mbf_want}" ]; then
		ok "MBF21: COMPLVL rules; DEHEXTRA/DSDHacked tables; MBF21 fields and arguments; spawners; a friend fights"
	else
		bad "MBF21: $(diff <(grep '^MBF' "${WORK}/mbf.txt") <(echo "${mbf_want}") | head -3 | tr '\n' ' ')"
	fi
else
	echo "  SKIP  MBF21: gdb not installed"
fi
# without a COMPLVL lump the rules come from what the patch uses; a game
# with none of it stays vanilla (the demos above)
python3 -I "${ROOT}/tools/mbf/mbftest.py" "${WORK}/mbfdeh.wad" none
python3 - "${WORK}/mbfdeh.wad" "${WORK}/mbfonly.wad" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
# the same add-on with only MBF's pointer left (MBF21's renamed away)
d = d.replace(b'FRAME 1100 = A_SpawnObject', b'FRAME 1100 = A_Spawn      ')
for f in (b'MBF21 Bits', b'Infighting group', b'Projectile group', b'Fast speed',
	  b'Ammo per shot', b'Args1', b'A_MonsterBulletAttack'):
    d = d.replace(f, b'#' + f[1:])
open(sys.argv[2], 'wb').write(d)
PY
r1=$(cd "${WORK}" && HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_FAKE_FRAME=5 timeout 60 "${DOOM}" -iwad ult.wad -file mbfdeh.wad -warp 1 1 2>&1 | grep -a "P_DetectBoom:.*rules" || true)
r2=$(cd "${WORK}" && HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_FAKE_FRAME=5 timeout 60 "${DOOM}" -iwad ult.wad -file mbfonly.wad -warp 1 1 2>&1 | grep -a "P_DetectBoom:.*rules" || true)
[ "$r1" = "P_DetectBoom: MBF21 rules (its DEHACKED patch)" ] && [ "$r2" = "P_DetectBoom: MBF rules (its DEHACKED patch)" ] \
	&& ok "MBF: rules from the patch: MBF21's fields -> MBF21, MBF's pointers -> MBF" \
	|| bad "MBF: rules from the patch: '$r1' / '$r2'"

echo ">>> Sight tables (v1.8.0): built from the boot menu, once per WAD"
# DOOM's headless build (-buildreject): the Boom test map ships without a
# table (built, then found on the card), E1M9 of the stand-in has its own
st="${WORK}/st"; rm -rf "$st"; mkdir -p "$st/WADs" "$st/saves"
br() { HOME="$st" RDOOM_REJECTCACHE="$st/cache" "${DOOM}" -iwad "${WORK}/ult.wad" \
	-file "${WORK}/boomtest.wad" -buildreject E1M1 E1M9 2>/dev/null | grep -a "^REJECT done" | tr '\n' '|' || true; }
b1=$(br); b2=$(br)
[ "$b1" = "REJECT done E1M1: built|REJECT done E1M9: has its own|" ] \
	&& [ "$b2" = "REJECT done E1M1: already built|REJECT done E1M9: has its own|" ] \
	&& ok "build mode: E1M1 built, then found on the card; E1M9 keeps its own" \
	|| bad "build mode: '$b1' then '$b2'"
# a table where v1.8 development builds kept them (all in one folder) is
# found and moved into its game's folder
mv "$st/cache/ult + boomtest"/reject-*.bin "$st/cache/"
b3=$(br)
[ "$b3" = "REJECT done E1M1: already built|REJECT done E1M9: has its own|" ] \
	&& ls "$st/cache/ult + boomtest"/reject-*.bin > /dev/null 2>&1 \
	&& ! ls "$st/cache"/reject-*.bin > /dev/null 2>&1 \
	&& ok "build mode: a table from the old flat folder is moved into its game's folder" \
	|| bad "build mode: old flat-folder table: '$b3'"
# the menu: Enter on the add-on asks; "not now" starts the game and is
# remembered (no question the next time); "build now" builds, then starts it
cp "${WORK}/ult.wad" "${WORK}/boomtest.wad" "$st/WADs/"
st_menu() {	# st_menu <script>: prints "<exit>/<chosen WAD>/<asked>/<built>"
	rm -f "$st/choice"
	RDOOM_SAVEDIR="$st/saves" RDOOM_DOOM_BIN="${DOOM}" DOOMWADDIR="$st/WADs" \
	RDOOM_LOADER_SETTINGS="$st/settings.env" RDOOM_LOADER_CHOICE="$st/choice" \
	RDOOM_FAKE_PANEL=320x200 RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_FRAME=999999 \
	RDOOM_LOADER_SCRIPT="$1" timeout 120 "${ROOT}/src/tests/loader-ppm" > "$st/menu.txt" 2>&1 || true
	echo "$?/$(head -1 "$st/choice" 2>/dev/null | xargs -r basename)/$(grep -c 'without a sight table' "$st/menu.txt" || true)/$(grep -c 'sight tables done' "$st/menu.txt" || true)"
}
m1=$(st_menu "wait,enter,enter,back"); m2=$(st_menu "wait,enter,enter")
rm -rf "$st/cache"
m3=$(st_menu "wait,enter,enter,enter")
# the answer and the tables share the game's folder (as its savegames
# are named): cache/sight/ult + boomtest/
gd="$st/cache/sight/ult + boomtest"
built=$(head -1 "$gd/menu.txt" 2>/dev/null || true)
ls "$gd"/reject-*.bin > /dev/null 2>&1 || built="no tables in '$gd'"
[ "$m1" = "0/boomtest.wad/1/0" ] && [ "$m2" = "0/boomtest.wad/0/0" ] \
	&& [ "$m3" = "0/boomtest.wad/1/1" ] && [ "$built" = built ] \
	&& ok "menu: asks once; not now starts the game; build now builds, then starts it" \
	|| bad "menu: not now '$m1', next time '$m2', build '$m3' ($built)"
# rdoom-sight (tools/rdoom-sight): the same tables built on a computer,
# straight onto a card: the same bytes, in the same folder, and the Pi's
# DOOM and menu take them as built
make -s -C "${ROOT}/tools/rdoom-sight" O="${WORK}/sight" >/dev/null 2>&1 || true
cd_="${WORK}/card"; rm -rf "$cd_"; mkdir -p "$cd_/WADs"; touch "$cd_/rdoom.env"
cp "${WORK}/ult.wad" "${WORK}/boomtest.wad" "$cd_/WADs/"
so=$(env -u RDOOM_REJECTCACHE "${WORK}/sight/rdoom-sight" "$cd_" all 2>&1 || true)
cg="$cd_/rdoom/cache/sight/ult + boomtest"
sb=$(HOME="$cd_/rdoom" RDOOM_SAVEDIR="$cd_/rdoom/saves" "${DOOM}" -iwad "$cd_/WADs/ult.wad" \
	-file "$cd_/WADs/boomtest.wad" -buildreject E1M1 2>/dev/null | grep -a "^REJECT done" || true)
st="$cd_/rdoom"; cp -r "$cd_/WADs" "$st/"
sm=$(st_menu "wait,enter,enter")
echo "$so" | grep -q "E1M1 *built" && [ "$(head -1 "$cg/menu.txt" 2>/dev/null)" = built ] \
	&& cmp -s "$cg"/reject-*.bin "$gd"/reject-*.bin \
	&& [ "$sb" = "REJECT done E1M1: already built" ] && [ "$sm" = "0/boomtest.wad/0/0" ] \
	&& ok "rdoom-sight: builds a card's tables; the Pi's DOOM and menu take them as built" \
	|| bad "rdoom-sight: '$(echo "$so" | tail -3 | tr '\n' ' ')' DOOM '$sb' menu '$sm'"

echo ">>> Add-on episodes keep to themselves: E1M1 plays and looks as without them"
# tools/episode6/leaktest.py's add-on asks for Boom's rules (see-through
# fireballs) and redefines every wall texture, for its episode 6 only; a
# busy player fights through E1M1 with and without it (v2.0.0: SIGIL II)
lk="${WORK}/leak"; rm -rf "$lk"; mkdir -p "$lk"
python3 -I "${ROOT}/tools/episode5/standin.py" "${ROOT}/WADs/doom1.wad" "$lk/ult.wad" "$lk/sig.wad" >/dev/null
python3 -I "${ROOT}/tools/episode6/leaktest.py" "${ROOT}/WADs/doom1.wad" "$lk/loud.wad"
python3 -I "${ROOT}/tools/episode6/leaktest.py" "${ROOT}/WADs/doom1.wad" "$lk/quiet.wad" quiet
leak() {	# leak <name> <port> <args...>
	local n="$1" p="$2"; shift 2; mkdir -p "$lk/$n"
	HOME="$lk/$n" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 RDOOM_FAKE_FRAME=560 \
		RDOOM_FAKE_OUT="$lk/$n.ppm" RDOOM_RANDINPUT=7 RDOOM_STATEHASH=1 timeout 60 \
		"${DOOM}" -iwad "$lk/ult.wad" -skill 4 -lanhost 1 -lanport "$p" "$@" > "$lk/$n.txt" 2>&1 || true
}
lp=$((21000 + $$ % 20000))
leak plain $lp -warp 1 1 & leak loud $((lp + 1)) -file "$lk/loud.wad" -warp 1 1 &
leak boom $((lp + 2)) -boom -warp 1 1 & leak six $((lp + 3)) -file "$lk/loud.wad" -warp 6 1 &
wait
leak quiet $((lp + 4)) -file "$lk/quiet.wad" -warp 1 1
sig() { grep '^STATEHASH' "$lk/$1.txt" | md5sum; md5sum < "$lk/$1.ppm"; }
if [ "$(grep -c '^STATEHASH' "$lk/plain.txt")" -gt 10 ] && [ "$(sig plain)" = "$(sig loud)" ] \
	&& [ "$(sig plain)" = "$(sig quiet)" ] && [ "$(sig plain)" != "$(sig boom)" ] \
	&& [ "$(sig plain)" != "$(sig six)" ] \
	&& grep -q "R_SetEpisodeTextures: .* as episode 1 has them" "$lk/loud.txt" \
	&& ! grep -q "R_SetEpisodeTextures" "$lk/six.txt" \
	&& grep -q "P_DetectBoom: original rules" "$lk/loud.txt" \
	&& grep -q "P_DetectBoom: MBF rules in episode 6" "$lk/six.txt" \
	&& ! grep -q "P_DetectBoom:.*in episode" "$lk/quiet.txt"; then
	ok "add-on episodes: E1M1 the same with one loaded (rules, textures); its own episode as it asks"
else
	bad "add-on episodes: $(cd "$lk" && md5sum ./*.ppm | tr '\n' ' ') $(grep -h P_Detect "$lk/loud.txt" "$lk/quiet.txt" | tr '\n' ' ')"
fi

echo ">>> Network games (v2.0.0): the same world on every machine, every tic"
# several DOOMs over loopback (scripts/lan-test.py); every case with --full
lan() {
	local out
	out=$(LAN_SECS="$1" "${ROOT}/scripts/lan-test.py" "${@:2}" || true)
	while IFS= read -r l; do
		case "$l" in
		*PASS*) ok "${l#*PASS  }" ;;
		*) bad "${l#*FAIL  }" ;;
		esac
	done <<< "$out"
}
lan 10 coop2 leave broken chat nextmap
if [ "${FULL}" = 1 ]; then
	lan 14 dm4 classic
	lan 14 mixed loss hostgone
	lan 14 cable late differ giveup
fi
# the boot menu's lobby: menus and DOOMs together, twice through
lobby() {
	local out
	out=$("${ROOT}/scripts/lobby-test.py" "$@" || true)
	while IFS= read -r l; do
		case "$l" in
		*PASS*) ok "${l#*PASS  }" ;;
		*) bad "${l#*FAIL  }" ;;
		esac
	done <<< "$out"
}
if [ "${FULL}" = 1 ]; then
	lobby match2 match4
	lobby missing other version
else
	lobby match2 missing version
fi

echo ">>> Smooth framerate on a simulated 60 Hz panel"
for mode in 1 0; do
	RDOOM_UNCAPPED=$mode RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_STATS=1 \
		timeout -s INT 12 env HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" \
		RDOOM_FAKE_FRAME=999999 "${DOOM}" > "${WORK}/fps$mode.txt" 2>&1 || true
	line=$(grep "fps" "${WORK}/fps$mode.txt" | tail -1)
	fps=$(echo "${line}" | sed -n 's/.*: \([0-9.]*\) fps.*/\1/p')
	reps=$(echo "${line}" | sed -n 's/.*fps, \([0-9]*\) of.*/\1/p')
	if [ "$mode" = 1 ]; then
		awk "BEGIN{exit !(${fps:-0} >= 59 && ${reps:-99} == 0)}" \
			&& ok "uncapped: ${fps} fps, ${reps} repeated frames" \
			|| bad "uncapped: '${line}'"
	else
		awk "BEGIN{exit !(${fps:-0} > 33 && ${fps:-0} < 37)}" \
			&& ok "classic: ${fps} fps" || bad "classic: '${line}'"
	fi
done

echo ">>> A tap shorter than a tic still counts"
# (v2.0.1) fire pressed and let go between two ticcmds: one shot, so the
# world isn't what it is when nothing is pressed
for t in idle tap; do
	keys=""; [ $t = tap ] && keys=$(printf '60,\x9d')	# (right Ctrl)
	HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" RDOOM_AUDIO=0 RDOOM_UNCAPPED=1 RDOOM_FAKE_VSYNC_HZ=60 \
		RDOOM_FAKE_PANEL=320x200 RDOOM_FAKE_FRAME=330 RDOOM_FAKE_OUT="${WORK}/$t.ppm" \
		RDOOM_STATEHASH=1 RDOOM_TYPE="$keys" timeout 30 "${DOOM}" -warp 1 1 -nomonsters \
		2>/dev/null | grep '^STATEHASH' > "${WORK}/$t.txt" || true
done
if [ "$(wc -l < "${WORK}/idle.txt")" -ge 3 ] && ! cmp -s "${WORK}/idle.txt" "${WORK}/tap.txt" \
	&& [ "$(head -1 "${WORK}/idle.txt")" = "$(head -1 "${WORK}/tap.txt")" ]; then
	ok "input: a tap shorter than a tic fires"
else
	bad "input: a tap shorter than a tic did nothing ($(wc -l < "${WORK}/idle.txt") seconds)"
fi

echo ">>> Turning steadily with a mouse that reports every 16 ms"
# (the Raspberry Pi's kernel asked it no more often until v2.0.1: a frame with
# two reports instead of one, and the view jumped, every 0.4 s. As it came, it
# still does: that is what the test is for)
for smooth in 1 0; do
	RDOOM_MOUSE_SMOOTH=$smooth RDOOM_FAKEINPUT=0,0,400,16 RDOOM_VIEWLOG=1 \
		RDOOM_AUDIO=0 RDOOM_UNCAPPED=1 RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_FRAME=999999 HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" \
		timeout -s INT 9 stdbuf -oL "${DOOM}" -warp 1 1 > "${WORK}/turn$smooth.txt" 2>&1 || true
	# frames, and those that turned by more than 1.4 times the usual
	read -r frames jumps <<< "$(awk '$1 == "VIEW" && ++n > 150 { if (l != "") { d = $6 - l; if (d > 2^31) d -= 2^32; if (d < -2^31) d += 2^32; print d < 0 ? -d : d } l = $6 }' \
		"${WORK}/turn$smooth.txt" | sort -n | awk '{ a[NR] = $1 } END { for (i = 1; i <= NR; i++) j += a[i] > 1.4 * a[int(NR / 2)]; print NR + 0, j + 0 }')"
	if [ "$smooth" = 1 ]; then
		[ "$frames" -gt 200 ] && [ "$jumps" = 0 ] && ok "mouse in even shares: no jumps in $frames frames" \
			|| bad "mouse in even shares: $jumps jumps in $frames frames"
	else
		[ "$frames" -gt 200 ] && [ "$jumps" -gt 5 ] && ok "(as it came: $jumps jumps in $frames frames)" \
			|| bad "mouse as it came: $jumps jumps in $frames frames, expected more: does the test still see them?"
	fi
done

if [ "${FULL}" = 1 ]; then
	echo ">>> AddressSanitizer + UBSan: three demos and 30 s of uncapped play"
	make -s -C "${ENGINE}" VIDEO=ppm O="${WORK}/asan" -j"$(nproc)" \
		CFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer" \
		LDFLAGS="-fsanitize=address,undefined" >/dev/null
	export ASAN_OPTIONS=detect_leaks=0
	# Known, harmless vanilla UB: signed wraparound the game relies on, and
	# visplane top[]/bottom[] accessed at [-1] and [640] (hi-res), which
	# land on the pads id put around those arrays (r_defs.h) for exactly
	# that.
	filter="left shift|signed integer overflow|index (-1|640) out of bounds for type 'short unsigned int \\[640\\]'"
	for d in demo1 demo2 demo3; do
		if { run_doom "${WORK}/asan/rdoom" -timedemo "$d" || true; } | grep -E "ERROR|runtime error" | grep -vE "${filter}" | grep -q .; then
			bad "sanitizers: $d"; else ok "sanitizers: $d"; fi
	done
	# hi-res, at full, bordered (screenblocks 8) and low-detail views
	for v in 10:0 8:0 9:1; do
		mkdir -p "${WORK}/hr$v"
		printf 'screenblocks\t%s\ndetaillevel\t%s\n' "${v%:*}" "${v#*:}" > "${WORK}/hr$v/.doomrc"
		for d in demo1 demo2 demo3; do
			if { RDOOM_HIRES=1 RDOOM_UNCAPPED=1 timeout 300 env HOME="${WORK}/hr$v" DOOMWADDIR="${ROOT}/WADs" \
				RDOOM_FAKE_FRAME=999999 "${WORK}/asan/rdoom" -timedemo "$d" 2>&1 || true; } \
				| grep -E "ERROR|runtime error" | grep -vE "${filter}" | grep -q .; then
				bad "sanitizers: hi-res $d (view $v)"; else ok "sanitizers: hi-res $d (view $v)"; fi
		done
	done
	RDOOM_UNCAPPED=1 RDOOM_FAKE_VSYNC_HZ=60 timeout -s INT 30 env HOME="${WORK}" \
		DOOMWADDIR="${ROOT}/WADs" RDOOM_FAKE_FRAME=999999 "${WORK}/asan/rdoom" \
		> "${WORK}/asan_rt.txt" 2>&1 || true
	grep -E "ERROR|runtime error" "${WORK}/asan_rt.txt" | grep -vE "${filter}" | grep -q . \
		&& bad "sanitizers: uncapped real time" || ok "sanitizers: uncapped real time"

	echo ">>> Stats overlay (verbose) under ASan/UBSan, and demos still in sync"
	# the panel at 1080p (filtered) and 1920x1200 (integer): drawn in the
	# image's top-right corner, sanitizer clean; and demo1 still times
	# 5026 tics with it on (it only draws)
	st_ok=1
	for p in 1920x1080:1680 1920x1200:1760; do
		res=${p%%:*}; x1=${p#*:}
		RDOOM_STATS=verbose RDOOM_UNCAPPED=1 RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_PANEL=$res \
		RDOOM_FAKE_OUT="${WORK}/stats-$res.ppm" RDOOM_FAKE_FRAME=200 \
			run_doom "${WORK}/asan/rdoom" -playdemo demo1 > "${WORK}/stats-$res.txt" 2>&1 || true
		if grep -E "ERROR|runtime error" "${WORK}/stats-$res.txt" | grep -qvE "${filter}" ||
		   ! python3 -I - "${WORK}/stats-$res.ppm" "$x1" <<'PY'
import sys
d = open(sys.argv[1], 'rb').read()
hdr = d.split(b'\n', 3); w, h = map(int, hdr[1].split()); px = hdr[3]
x1 = int(sys.argv[2])
# the panel's text (pure white/grey 3x3 squares) near the image's top-right corner
def rgb(x, y):
    i = (y * w + x) * 3
    return px[i], px[i + 1], px[i + 2]
grey = sum(1 for y in range(0, 60) for x in range(x1 - 260, x1) if rgb(x, y) in ((255, 255, 255), (170, 170, 170)))
sys.exit(0 if grey > 300 else 1)
PY
		then st_ok=0; fi
	done
	got=$( { RDOOM_STATS=verbose run_doom "${DOOM}" -timedemo demo1 || true; } | sed -n 's/.*timed \([0-9]*\) gametics.*/\1/p')
	[ "$got" = 5026 ] || st_ok=0
	[ $st_ok = 1 ] && ok "stats overlay: drawn at 1080p and 1920x1200, ASan clean, demo1 in sync ($got tics)" \
		|| bad "stats overlay: drawing, sanitizer or demo sync failed (demo1: $got tics)"

	echo ">>> Loader under AddressSanitizer + UBSan"
	gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
		-I"${ROOT}/src/platform" -o "${WORK}/loader-asan" "${ROOT}"/src/loader/*.c \
		"${ROOT}"/src/platform/{scale,present_queue,input_evdev,motion,mixer,video_ppm,audio_wav,doomkeys}.c -lm -lpthread
	if loader_session "${WORK}/loader-asan" && ! grep -qE "ERROR|runtime error" "${WORK}/loader.txt"; then
		ok "loader: clean under ASan/UBSan"
	else
		bad "loader under sanitizers: $(grep -m1 -E "ERROR|runtime error" "${WORK}/loader.txt")"
	fi

	echo ">>> Sound: 20 s of attract mode (effects + music) under ThreadSanitizer"
	make -s -C "${ENGINE}" VIDEO=ppm O="${WORK}/tsan" -j"$(nproc)" \
		CFLAGS="-O1 -g -fsanitize=thread" LDFLAGS="-fsanitize=thread" >/dev/null 2>&1
	# Music dry: the host's FluidSynth may be older, with a much louder
	# reverb than the device's 2.5.7 (dry output is the same on both).
	TSAN_OPTIONS="suppressions=${ROOT}/tools/tsan.supp" RDOOM_MUSIC_REVERB=0 \
	RDOOM_FAKE_AUDIO_OUT="${WORK}/snd.wav" RDOOM_FAKE_VSYNC_HZ=60 \
		timeout -s INT 20 env HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" \
		RDOOM_FAKE_FRAME=999999 "${WORK}/tsan/rdoom" > "${WORK}/tsan.txt" 2>&1 || true
	if grep -q "ThreadSanitizer" "${WORK}/tsan.txt"; then
		bad "ThreadSanitizer: $(grep -m1 'WARNING: ThreadSanitizer' "${WORK}/tsan.txt")"
		# the first report's stacks, so an intermittent race can be read
		grep -m1 -A40 'WARNING: ThreadSanitizer' "${WORK}/tsan.txt" | sed 's/^/        /'
	else
		ok "ThreadSanitizer: no data races in game + audio threads"
	fi
	grep -q "music: soundfont" "${WORK}/tsan.txt" && ok "music started" || bad "music did not start"
	# Title music, then demo 1's music and effects, without clipping, with
	# both volume sliders at their (top) defaults.
	if python3 -I - "${WORK}/snd.wav" <<'PY'
import sys, wave, array
w = wave.open(sys.argv[1]); a = array.array('h'); a.frombytes(w.readframes(w.getnframes()))
peak = max(max(a), -min(a)); clip = sum(1 for v in a if v in (32767, -32768))
print(f"  (recorded {w.getnframes()/w.getframerate():.1f} s, peak {peak}, {clip} clipped samples)")
sys.exit(0 if peak > 2000 and clip == 0 else 1)
PY
	then ok "sound recorded, audible and unclipped"; else bad "sound recording"; fi

	echo ">>> Static limits removed: a stress map past every old limit (under ASan)"
	# tools/limits: a map with thousands of visplanes, drawsegs, sprites,
	# scrolling walls, moving floors and crushers, 24 switches, a long
	# hitscan and a crowded spot; vanilla segfaults loading it.
	if command -v zdbsp >/dev/null 2>&1; then
		python3 -I "${ROOT}/tools/limits/stressmap.py" "${ROOT}/WADs/doom1.wad" \
			"${WORK}/stress.wad" "${WORK}/stress.json" >/dev/null
		HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
			RDOOM_FAKE_FRAME=200 RDOOM_FAKE_OUT="${WORK}/stress.ppm" RDOOM_SAVEDIR="${WORK}/saves-stress" \
			ASAN_OPTIONS=detect_leaks=0 timeout 900 gdb -q -batch \
			-x "${ROOT}/tools/limits/limits.gdb" --args "${WORK}/asan/rdoom" \
			-iwad "${WORK}/stress.wad" -warp 1 1 > "${WORK}/limits.txt" 2>&1 || true
		# every reported count must be past its vanilla limit
		over=$(python3 -I -c '
import re, sys
n = 0
for l in open(sys.argv[1]):
    m = re.match(r"LIMIT (\w+) (\d+) \(vanilla (\d+)\)", l)
    if m and m.group(1) != "openings" and int(m.group(2)) > int(m.group(3)):
        n += 1
print(n)' "${WORK}/limits.txt")
		if [ "$over" = 9 ] && grep -q "wrote frame 200" "${WORK}/limits.txt" &&
		   grep -q "^LIMIT saved [1-9]" "${WORK}/limits.txt" &&
		   ! grep -E "ERROR|runtime error" "${WORK}/limits.txt" | grep -qvE "${filter}"; then
			ok "limits: 9 of 9 old limits exceeded, 200 frames, saved, clean ($(grep -o 'visplanes [0-9]*' "${WORK}/limits.txt"), $(grep -o 'saved [0-9]* bytes' "${WORK}/limits.txt"))"
		else
			bad "limits: $over of 9 exceeded; $(grep -E 'ERROR|runtime error' "${WORK}/limits.txt" | grep -vE "${filter}" | head -1)"
		fi
	else
		echo "  SKIP  limits stress map (needs zdbsp: apt-get install zdbsp)"
	fi

	echo ">>> Static limits removed: lists starting at one element still play the demos"
	# -DRDOOM_SMALL_LIMITS: every list starts tiny and grows (and moves)
	# all the time; demo sync and ASan prove the rebasing is right
	make -s -C "${ENGINE}" VIDEO=ppm O="${WORK}/small" -j"$(nproc)" \
		CFLAGS="-O1 -g -DRDOOM_SMALL_LIMITS -fsanitize=address,undefined" \
		LDFLAGS="-fsanitize=address,undefined" >/dev/null 2>&1
	sm_ok=1
	for d in demo1:5026 demo2:3836 demo3:2134; do
		out=$( { run_doom "${WORK}/small/rdoom" -timedemo "${d%%:*}" || true; } )
		got=$(echo "$out" | sed -n 's/.*timed \([0-9]*\) gametics.*/\1/p')
		if [ "$got" != "${d#*:}" ] || echo "$out" | grep -E "ERROR|runtime error" | grep -qvE "${filter}"; then
			sm_ok=0
		fi
	done
	[ $sm_ok = 1 ] && ok "limits: growing lists keep all three demos in sync, ASan clean" \
		|| bad "limits: small-limits build desynced or tripped ASan"

	echo ">>> SIGIL as episode 5 of The Ultimate Doom (stand-ins, under ASan)"
	# tools/episode5: shareware maps renamed E5M1..E5M9 in a PWAD, on the
	# shareware IWAD dressed up as Ultimate; walks the menu, music, secret
	# exit to E5M9, its return to E5M7, and the ending after E5M8.
	python3 -I "${ROOT}/tools/episode5/standin.py" "${ROOT}/WADs/doom1.wad" \
		"${WORK}/ult.wad" "${WORK}/sig.wad" >/dev/null
	HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_FRAME=600 RDOOM_FAKE_OUT="${WORK}/ep5.ppm" RDOOM_SAVEDIR="${WORK}/saves5" \
		ASAN_OPTIONS=detect_leaks=0 timeout 900 gdb -q -batch \
		-x "${ROOT}/tools/episode5/episode5.gdb" --args "${WORK}/asan/rdoom" \
		-iwad "${WORK}/ult.wad" -file "${WORK}/sig.wad" -warp 5 1 > "${WORK}/ep5.txt" 2>&1 || true
	ep5_want='EP5 episodes 5 menu-items 5
EP5 level E5M1 name "E5M1: Baphomet'"'"'s Demesne"
EP5 sky SKY1 music d_e5m1
EP5 level E5M6 music d_e5m6
EP5 secret exit from E5M6 -> E5M9 (want 9), par 420 s
EP5 exit from E5M9 -> E5M7 (want 7)
EP5 after E5M8: gamestate 2 (2 = finale), text "STAND-IN SIGIL ENDING"'
	if [ "$(grep '^EP5' "${WORK}/ep5.txt")" = "${ep5_want}" ] &&
	   grep -q "wrote frame 600" "${WORK}/ep5.txt" &&
	   grep -q "savegames in ${WORK}/saves5/ult + sig$" "${WORK}/ep5.txt" &&
	   ! grep -E "ERROR|runtime error" "${WORK}/ep5.txt" | grep -qvE "${filter}"; then
		ok "episode 5: menu, names, music, secret exit, return, ending, save folder; ASan clean"
	else
		bad "episode 5: $(diff <(grep '^EP5' "${WORK}/ep5.txt") <(echo "${ep5_want}") | head -3 | tr '\n' ' ') $(grep -E 'ERROR|runtime error' "${WORK}/ep5.txt" | grep -vE "${filter}" | head -1)"
	fi

	echo ">>> Add-ons: episode 6 by UMAPINFO, DEHACKED, merged flats/sprites, limits (stand-ins, ASan)"
	# tools/episode6: a SIGIL II-like PWAD from the shareware maps (E6M1..
	# E6M9, UMAPINFO, an episode-only DEHACKED, its own flat and sprite,
	# E6M2 past 32767 vertices/sidedefs with no blockmap) and a -deh patch,
	# on the Ultimate stand-in with SIGIL's: menu, names, music, exits,
	# pars, pictures, ending, and the Spider's 9000 HP in episode 6 only.
	python3 -I "${ROOT}/tools/episode6/standin6.py" "${ROOT}/WADs/doom1.wad" \
		"${WORK}/ep6.wad" "${WORK}/patch.deh" >/dev/null
	HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_FRAME=100000 RDOOM_SAVEDIR="${WORK}/saves6" \
		ASAN_OPTIONS=detect_leaks=0 timeout 900 gdb -q -batch \
		-x "${ROOT}/tools/episode6/episode6.gdb" --args "${WORK}/asan/rdoom" \
		-iwad "${WORK}/ult.wad" -file "${WORK}/sig.wad" "${WORK}/ep6.wad" \
		-deh "${WORK}/patch.deh" -warp 6 1 > "${WORK}/ep6.txt" 2>&1 || true
	ep6_want='EP6 episodes 6 menu-items 6 sixth "STAND-IN SIX" picture ""
EP6 level E6M1 title "E6M1: Stand-in One" music D_E1M9
EP6 floor RDFLAT1 spider 9000 health 150
EP6 clip sprite from the add-on 1, flats from both 1
EP6 text "Grabbed a clip!"
EP6 E6M2 sidedefs>32767 1 vertices>32767 1 blockmap 42x31 title "E6M2: Past The Limits"
EP6 E6M3 title "S3: Secret Here"
EP6 secret exit E6M3 -> E6M9, par 240 s, pictures WILV02 WILV08
EP6 exit E6M9 -> E6M4
EP6 after E6M8: gamestate 1 nonext 1
EP6 finale: gamestate 2 text "STAND-IN SIGIL II ENDING
EP6 back in E1M1: spider 3000 title "E1M1: Patched Hangar"'
	if [ "$(grep '^EP6' "${WORK}/ep6.txt")" = "${ep6_want}" ] &&
	   grep -q "E6M2's blockmap rebuilt" "${WORK}/ep6.txt" &&
	   ! grep -E "ERROR|runtime error" "${WORK}/ep6.txt" | grep -qvE "${filter}"; then
		ok "add-ons: episode 6 (UMAPINFO), scoped DEHACKED + -deh, merged flat/sprite, past-limit map; ASan clean"
	else
		bad "add-ons: $(diff <(grep '^EP6' "${WORK}/ep6.txt") <(echo "${ep6_want}") | head -3 | tr '\n' ' ') $(grep -E 'ERROR|runtime error' "${WORK}/ep6.txt" | grep -vE "${filter}" | head -1)"
	fi

	# an episode-6 add-on without SIGIL: no episode 5 in the menu (it once
	# asked for SIGIL's menu picture and stopped)
	if HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_FRAME=40 RDOOM_FAKE_OUT="${WORK}/ep6solo.ppm" RDOOM_SAVEDIR="${WORK}/saves6s" \
		ASAN_OPTIONS=detect_leaks=0 timeout 300 "${WORK}/asan/rdoom" -iwad "${WORK}/ult.wad" \
		-file "${WORK}/ep6.wad" -warp 6 1 > "${WORK}/ep6solo.txt" 2>&1 &&
	   grep -q "UMAPINFO: episode 6 added" "${WORK}/ep6solo.txt" &&
	   grep -q "wrote frame 40" "${WORK}/ep6solo.txt"; then
		ok "add-ons: episode 6 without SIGIL's episode 5 starts"
	else
		bad "add-ons: episode 6 alone: $(grep -E 'Error|ERROR' "${WORK}/ep6solo.txt" | head -1)"
	fi

	echo ">>> Quit prompt: every quit message draws cleanly (DOOM and DOOM II modes)"
	# id's dstrings.c lost two commas, gluing messages into lines that
	# overflowed M_Drawer's line buffer ("buffer overflow detected" on quit).
	cat > "${WORK}/quit.gdb" <<'GDB'
set pagination off
set confirm off
break M_Ticker
run
delete
set $mode = 0
while $mode < 2
  if $mode == 1
    set var gamemode = commercial
  end
  set $t = 0
  while $t < 14
    set var gametic = $t
    call M_QuitDOOM(0)
    call M_Drawer()
    call M_StopMessage()
    set $t = $t + 1
  end
  set $mode = $mode + 1
end
printf "QUIT-OK\n"
kill
quit
GDB
	if HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" RDOOM_AUDIO=0 RDOOM_FAKE_FRAME=999999 \
		ASAN_OPTIONS=detect_leaks=0 timeout 200 gdb -q -batch -x "${WORK}/quit.gdb" \
		--args "${WORK}/asan/rdoom" 2>&1 | grep -q "QUIT-OK"; then
		ok "quit prompt: 28 messages drawn under ASan"
	else
		bad "quit prompt: a quit message overflowed"
	fi

	echo ">>> Boom (v1.7.0) under the sanitizers, and its savegames"
	if { HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=1 RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_FRAME=999999 timeout 300 "${WORK}/asan/rdoom" -iwad "${WORK}/ult.wad" \
		-file "${WORK}/boomtest.wad" -timedemo "${WORK}/boomtest" 2>&1 || true; } \
		| grep -E "ERROR|runtime error" | grep -vE "${filter}" | grep -q .; then
		bad "sanitizers: the Boom test demo"; else ok "sanitizers: the Boom test demo (smooth)"; fi
	# saved at tic 30 (doors, lift and scrollers moving), loaded: the next
	# second's world must equal an uninterrupted run's (Boom's thinkers,
	# fields and the random state are in the save)
	cat > "${WORK}/bsave.gdb" <<GDB
set pagination off
break P_Ticker if leveltime == 30
run
delete
call G_SaveGame(1, "BOOM")
continue
GDB
	( cd "${WORK}" && HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_OUT=/dev/null RDOOM_SAVEDIR="${WORK}/bsaves" RDOOM_STATEHASH=1 RDOOM_FAKE_FRAME=200 \
		gdb -q -batch -x bsave.gdb --args "${DOOM}" -iwad ult.wad -file boomtest.wad -warp 1 1 -skill 3 2>&1 \
		| grep -a STATEHASH > bsaved.txt || true
	  HOME="${WORK}" RDOOM_AUDIO=0 RDOOM_UNCAPPED=0 RDOOM_FAKE_PANEL=320x200 \
		RDOOM_FAKE_OUT=/dev/null RDOOM_SAVEDIR="${WORK}/bsaves" RDOOM_STATEHASH=1 RDOOM_FAKE_FRAME=100 \
		"${DOOM}" -iwad ult.wad -file boomtest.wad -loadgame 1 2>&1 | grep -a STATEHASH > bloaded.txt || true )
	if [ -s "${WORK}/bloaded.txt" ] && [ "$(head -2 "${WORK}/bloaded.txt")" = "$(grep -a 'tic \(35\|70\) ' "${WORK}/bsaved.txt")" ]; then
		ok "boom: save at tic 30, load: the same world after (tics 35, 70)"
	else
		bad "boom: save/load: saved='$(tr '\n' ' ' < "${WORK}/bsaved.txt")' loaded='$(tr '\n' ' ' < "${WORK}/bloaded.txt")'"
	fi

	echo ">>> Interpolation leaves the simulation untouched (demo1, tic 1500)"
	cat > "${WORK}/rt.gdb" <<GDB
set pagination off
source ${ROOT}/tools/gdb/fingerprint.gdb
break P_Ticker if leveltime == 1500
run
fingerprint
kill
GDB
	for mode in 0 1; do
		RDOOM_UNCAPPED=$mode RDOOM_FAKE_VSYNC_HZ=60 HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" \
			RDOOM_FAKE_FRAME=999999 timeout 200 gdb -q -batch -x "${WORK}/rt.gdb" \
			--args "${DOOM}" -playdemo demo1 2>&1 | grep "leveltime=" > "${WORK}/fp$mode.txt" || true
	done
	if [ -s "${WORK}/fp0.txt" ] && cmp -s "${WORK}/fp0.txt" "${WORK}/fp1.txt"; then
		ok "identical world state: $(cat "${WORK}/fp1.txt")"
	else
		bad "world state differs: classic='$(cat "${WORK}/fp0.txt")' uncapped='$(cat "${WORK}/fp1.txt")'"
	fi

	echo ">>> Savegame round trip"
	cat > "${WORK}/save.gdb" <<GDB
set pagination off
source ${ROOT}/tools/gdb/fingerprint.gdb
break I_FinishUpdate
ignore 1 150
run
delete
call G_SaveGame(1, "REGRESS")
break G_DoSaveGame
continue
fingerprint
finish
kill
GDB
	cat > "${WORK}/load.gdb" <<GDB
set pagination off
source ${ROOT}/tools/gdb/fingerprint.gdb
break G_DoLoadGame
run
finish
fingerprint
kill
GDB
	# in the game's own save folder (RDOOM_SAVEDIR/<wads>, as on the Pi)
	( cd "${WORK}" && HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" RDOOM_FAKE_FRAME=999999 \
		RDOOM_SAVEDIR="${WORK}/saves" \
		gdb -q -batch -x save.gdb --args "${DOOM}" -warp 1 1 -skill 3 2>&1 | grep "leveltime=" > saved.txt || true
	  HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" RDOOM_FAKE_FRAME=999999 \
		RDOOM_SAVEDIR="${WORK}/saves" \
		gdb -q -batch -x load.gdb --args "${DOOM}" -loadgame 1 2>&1 | grep "leveltime=" > loaded.txt || true )
	if [ -s "${WORK}/saved.txt" ] && cmp -s "${WORK}/saved.txt" "${WORK}/loaded.txt"; then
		ok "save/load restores the exact state: $(cat "${WORK}/loaded.txt")"
	else
		bad "save/load: saved='$(cat "${WORK}/saved.txt")' loaded='$(cat "${WORK}/loaded.txt")'"
	fi
	# a save from an older version (or damaged): a message and the title
	# screen (vanilla: started with -loadgame it crashed; from the menu it
	# did nothing at all)
	mkdir -p "${WORK}/oldsave/doom1"
	python3 -I -c 'import sys; open(sys.argv[1], "wb").write(b"OLD".ljust(24, b"\0") + b"rdoom save 2".ljust(16, b"\0") + bytes(64))' \
		"${WORK}/oldsave/doom1/doomsav1.dsg"
	if ( cd "${WORK}" && HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" RDOOM_AUDIO=0 \
		RDOOM_SAVEDIR="${WORK}/oldsave" RDOOM_FAKE_FRAME=60 RDOOM_FAKE_OUT="${WORK}/oldsave.ppm" \
		timeout 60 "${DOOM}" -loadgame 1 > oldsave.txt 2>&1 ) && grep -q "wrote frame 60" "${WORK}/oldsave.txt"; then
		ok "an older or damaged save: message on the title screen, no crash"
	else
		bad "older save: $(tail -n 2 "${WORK}/oldsave.txt" | tr '\n' ' ')"
	fi
	# a truncated save (cut after its header): stopped with a message, not
	# read past its end (vanilla trusted every byte and index in the file)
	mkdir -p "${WORK}/cutsave/doom1"
	head -c 3000 "${WORK}/saves/doom1/doomsav1.dsg" > "${WORK}/cutsave/doom1/doomsav1.dsg"
	( cd "${WORK}" && HOME="${WORK}" DOOMWADDIR="${ROOT}/WADs" RDOOM_AUDIO=0 \
		RDOOM_SAVEDIR="${WORK}/cutsave" RDOOM_FAKE_FRAME=60 \
		timeout 60 "${WORK}/asan/rdoom" -loadgame 1 > cutsave.txt 2>&1 ) || true
	if grep -q "This save is damaged" "${WORK}/cutsave.txt" &&
	   ! grep -E "ERROR|runtime error" "${WORK}/cutsave.txt" | grep -qvE "${filter}"; then
		ok "a truncated save: 'damaged' message, nothing read past the file (ASan)"
	else
		bad "truncated save: $(grep -m1 -E 'ERROR|runtime error|Error' "${WORK}/cutsave.txt")"
	fi
	if [ -s "${WORK}/saves/doom1/doomsav1.dsg" ] && [ -z "$(find "${WORK}/saves" -name '*.tmp')" ] &&
	   [ -z "$(find "${WORK}/saves" -maxdepth 1 -type f)" ]; then
		ok "savegame written to saves/doom1/, no temporary file left"
	else
		bad "save folder: $(cd "${WORK}/saves" 2>/dev/null && find . | tr '\n' ' ')"
	fi
fi

echo
echo ">>> ${pass} passed, ${fail} failed"
[ "${fail}" = 0 ]
