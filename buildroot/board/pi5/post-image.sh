#!/bin/bash
# Raspberry DOOM post-image: assembles the boot partition and sdcard.img.
#
# Boot (FAT32, 256 MiB): firmware config, kernel, device trees, overlays,
#   rdoom.env and a WADs/ folder for game data.
# Root (ext4): the Buildroot root filesystem.
set -euo pipefail

BOARD_DIR="$(dirname "$0")"
GENIMAGE_CFG="${BINARIES_DIR}/genimage.cfg"
GENIMAGE_TMP="${BUILD_DIR}/genimage.tmp"

# Game data goes on the FAT partition so it can be managed from any PC.
# For now that is only the shareware IWAD that Buildroot's doom-wad package
# downloads at build time; it is never stored in git.
rm -rf "${BINARIES_DIR}/WADs"
mkdir -p "${BINARIES_DIR}/WADs"
if [ -f "${TARGET_DIR}/usr/share/games/doom/doom1.wad" ]; then
	cp "${TARGET_DIR}/usr/share/games/doom/doom1.wad" "${BINARIES_DIR}/WADs/"
fi
cp "${BOARD_DIR}/bootfs/rdoom.env" "${BINARIES_DIR}/rdoom.env"

FILES=()
for f in "${BINARIES_DIR}"/*.dtb "${BINARIES_DIR}"/rpi-firmware/*; do
	FILES+=( "${f#${BINARIES_DIR}/}" )
done
FILES+=( Image rdoom.env WADs )

{
	echo 'image boot.vfat {'
	echo '	vfat {'
	echo '		label = "RDOOMBOOT"'
	echo '		files = {'
	for f in "${FILES[@]}"; do
		echo "			\"${f}\","
	done
	echo '		}'
	echo '	}'
	echo '	size = 256M'
	echo '}'
	echo
	echo 'image sdcard.img {'
	echo '	hdimage {'
	echo '	}'
	echo '	partition boot {'
	echo '		partition-type = 0xC'
	echo '		bootable = "true"'
	echo '		image = "boot.vfat"'
	echo '	}'
	echo '	partition rootfs {'
	echo '		partition-type = 0x83'
	echo '		image = "rootfs.ext4"'
	echo '	}'
	echo '}'
} > "${GENIMAGE_CFG}"

trap 'rm -rf "${ROOTPATH_TMP}"' EXIT
ROOTPATH_TMP="$(mktemp -d)"
rm -rf "${GENIMAGE_TMP}"

genimage \
	--rootpath "${ROOTPATH_TMP}" \
	--tmppath "${GENIMAGE_TMP}" \
	--inputpath "${BINARIES_DIR}" \
	--outputpath "${BINARIES_DIR}" \
	--config "${GENIMAGE_CFG}"
