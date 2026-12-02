#!/bin/sh
# Raspberry DOOM post-build: runs after all packages are installed into
# ${TARGET_DIR}, before the root filesystem image is created.
set -eu

# Mount the FAT boot partition at /boot so WADs and rdoom.env are visible.
mkdir -p "${TARGET_DIR}/boot"
grep -q '^/dev/mmcblk0p1' "${TARGET_DIR}/etc/fstab" || \
	echo '/dev/mmcblk0p1	/boot	vfat	defaults,noatime,umask=022	0	2' \
		>> "${TARGET_DIR}/etc/fstab"
