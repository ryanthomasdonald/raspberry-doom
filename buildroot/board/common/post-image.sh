#!/bin/bash
# Raspberry DOOM post-image: assembles the boot partition and sdcard.img.
#
# Boot (FAT32, 512 MiB): firmware config, kernel, device trees, overlays,
#   rdoom.env, a WADs/ folder for game data and a SoundFonts/ folder for
#   the music synthesiser. Sized to leave room for the user's own WADs and
#   soundfonts.
# Root (ext4): the Buildroot root filesystem.
set -euo pipefail

BOARD_DIR="$(dirname "$0")"
GENIMAGE_CFG="${BINARIES_DIR}/genimage.cfg"
GENIMAGE_TMP="${BUILD_DIR}/genimage.tmp"

# Game data goes on the FAT partition so it can be managed from any PC:
# every WAD in the repository's WADs/ folder (the shareware doom1.wad, plus
# any local, uncommitted ones).
WAD_SRC="$(cd "${BOARD_DIR}/../../../WADs" && pwd)"
rm -rf "${BINARIES_DIR}/WADs"
mkdir -p "${BINARIES_DIR}/WADs"
find "${WAD_SRC}" -maxdepth 1 -type f -iname '*.wad' \
	-exec cp {} "${BINARIES_DIR}/WADs/" \;
# Likewise the soundfonts: the bundled TimGM6mb.sf2 plus any local ones.
SF_SRC="$(cd "${BOARD_DIR}/../../../SoundFonts" && pwd)"
rm -rf "${BINARIES_DIR}/SoundFonts"
mkdir -p "${BINARIES_DIR}/SoundFonts"
find "${SF_SRC}" -maxdepth 1 -type f \( -iname '*.sf2' -o -name 'README.md' \
	-o -name 'COPYING.*' \) -exec cp {} "${BINARIES_DIR}/SoundFonts/" \;
cp "${BOARD_DIR}/bootfs/rdoom.env" "${BINARIES_DIR}/rdoom.env"

FILES=()
for f in "${BINARIES_DIR}"/*.dtb "${BINARIES_DIR}"/rpi-firmware/*; do
	FILES+=( "${f#${BINARIES_DIR}/}" )
done
FILES+=( Image rdoom.env WADs SoundFonts )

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
	echo '	size = 512M'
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
