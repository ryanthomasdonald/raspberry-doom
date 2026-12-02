#!/bin/sh
# Raspberry DOOM post-build: runs after all packages are installed into
# ${TARGET_DIR}, before the root filesystem image is created.
set -eu

# Mount the FAT boot partition at /boot so WADs and rdoom.env are visible.
mkdir -p "${TARGET_DIR}/boot"
grep -q '^/dev/mmcblk0p1' "${TARGET_DIR}/etc/fstab" || \
	echo '/dev/mmcblk0p1	/boot	vfat	defaults,noatime,umask=022	0	2' \
		>> "${TARGET_DIR}/etc/fstab"

# The debug serial console differs per board (Pi 5: ttyAMA10 on the
# dedicated UART connector; Pi 4: ttyAMA0 on GPIO 14/15). Point the inittab
# getty at the port chosen in the defconfig.
PORT="$(sed -n 's/^BR2_TARGET_GENERIC_GETTY_PORT="\(.*\)"$/\1/p' "${BR2_CONFIG}")"
if [ -n "${PORT}" ]; then
	sed -i "s|^tty[A-Za-z]*[0-9]*::respawn:/sbin/getty -L tty[A-Za-z]*[0-9]* |${PORT}::respawn:/sbin/getty -L ${PORT} |" \
		"${TARGET_DIR}/etc/inittab"
fi

# A test tone for checking the sound output without DOOM:
#   aplay -D hw:Headphones /usr/share/rdoom/test-tone.wav
# 1 s of 440 Hz in the left channel, then 1 s of 660 Hz in the right, at
# -12 dBFS, 44.1 kHz 16-bit stereo (the format DOOM uses).
mkdir -p "${TARGET_DIR}/usr/share/rdoom"
"${HOST_DIR}/bin/python3" - "${TARGET_DIR}/usr/share/rdoom/test-tone.wav" <<'PY'
import math, struct, sys, wave
rate, amp = 44100, int(32767 * 10 ** (-12 / 20))
frames = bytearray()
for ch, freq in ((0, 440.0), (1, 660.0)):
    for i in range(rate):
        fade = min(1.0, i / 441, (rate - i) / 441)   # 10 ms fades: no clicks
        v = int(amp * fade * math.sin(2 * math.pi * freq * i / rate))
        frames += struct.pack('<hh', v if ch == 0 else 0, v if ch == 1 else 0)
with wave.open(sys.argv[1], 'wb') as w:
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(bytes(frames))
PY
