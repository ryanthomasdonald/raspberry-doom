#!/bin/sh
# launcher-check.sh <rdoom-launch> <workdir>
#
# Runs rdoom-launch on a PC with stand-ins: the boot menu is the host build
# (src/tests/loader-ppm) driven by a script that sets Video > classic 35 FPS
# and stats simple, backs out and starts doom1.wad; "DOOM" records the
# settings and arguments it was started with, then stops the launcher.
# Prints what DOOM saw: "<RDOOM_UNCAPPED>/<RDOOM_STATS>/<args>".
# The card: <workdir>/boot (RDOOMBOOT: rdoom.env, and the built-in
# doom1.wad and soundfont in its root) and, with LC_WADS, <workdir>/data
# (RDOOMDATA: LC_WADS as its WADs folder; no built-ins then); the launcher
# lists the WADs in <workdir>/run/WADs (the Pi's /run/rdoom/WADs).
# LC_SCRIPT replaces the menu script (e.g. to start an add-on);
# LC_SETTINGS is written to the user's rdoom/settings.env first (e.g. a
# broken one). With no IWAD, the "no game" screen prints NO_GAME.
# Used by host-regress.sh: changes made in the menu must reach the very
# next game (they once only applied from the second launch on).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAUNCH="$1"
L="$2"
rm -rf "$L"
mkdir -p "$L/boot" "$L/policy0"
cp "$ROOT/buildroot/board/common/bootfs/rdoom.env" "$L/boot/"
if [ -n "${LC_WADS:-}" ]; then
	mkdir -p "$L/data"
	ln -s "$LC_WADS" "$L/data/WADs"
	U="$L/data"
else
	ln -s "$ROOT/WADs/doom1.wad" "$ROOT/SoundFonts/TimGM6mb.sf2" "$L/boot/"
	U="$L/boot"
fi
mkdir -p "$U/rdoom"
echo ondemand > "$L/policy0/scaling_governor"
[ -n "${LC_SETTINGS:-}" ] && printf '%s\n' "$LC_SETTINGS" > "$U/rdoom/settings.env"

cat > "$L/doom" <<DOOM
#!/bin/sh
echo "\$RDOOM_UNCAPPED/\$RDOOM_STATS/\$*" > "$L/seen"
cat "$L/policy0/scaling_governor" > "$L/governor"
kill \$PPID
DOOM

cat > "$L/loader" <<LOADER
#!/bin/sh
RDOOM_FAKE_PANEL=320x200 RDOOM_FAKE_VSYNC_HZ=60 RDOOM_FAKE_FRAME=999999 RDOOM_TABLES_OFFER=0 \\
RDOOM_LOADER_SCRIPT="${LC_SCRIPT:-wait,down,down,enter,enter,right,down,down,down,down,right,back,back,up,up,enter,enter}" \\
exec "$ROOT/src/tests/loader-ppm"
LOADER
chmod +x "$L/doom" "$L/loader"

sed -e "s#^BOOT=/boot#BOOT=$L/boot#" \
    -e "s#^DATA=/data#DATA=$L/data#" \
    -e "s#/run/rdoom#$L/run#g" \
    -e "s#/usr/bin/rdoom-loader#$L/loader#" \
    -e "s#/usr/games/rdoom#$L/doom#" \
    -e "s#/dev/tty1#/dev/null#g" \
    -e "s#while ! ls /dev/dri/card\*#while false#" \
    -e "s#/sys/devices/system/cpu/cpufreq/policy\*/scaling_governor#$L/policy*/scaling_governor#" \
    -e "s#^\tsleep 60\$#\techo NO_GAME > $L/seen; kill \$\$#" \
    "$LAUNCH" > "$L/launch.sh"
timeout 60 sh "$L/launch.sh" >/dev/null 2>&1
cat "$L/seen" 2>/dev/null
