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
