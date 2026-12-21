#!/bin/bash
# Raspberry DOOM post-image: assembles the boot partition and sdcard.img.
#
# Boot (FAT32, 512 MiB, RDOOMBOOT): firmware config, kernel, device trees,
#   overlays, rdoom.env (the default settings), and what the very first
#   game needs: the shareware doom1.wad and the small free soundfont, in
#   its root. Nothing the user makes lives here (v1.9.0): writing a newer
#   image rewrites this partition.
# Root (ext4): the Buildroot root filesystem.
# (The rest of the card becomes RDOOMDATA on the first start: the user's
# WADs, soundfonts, settings, saves and sight tables. Not in the image, so
# a newer image written onto the card leaves it be; /usr/sbin/rdoom-data.)
set -euo pipefail

BOARD_DIR="$(dirname "$0")"
GENIMAGE_CFG="${BINARIES_DIR}/genimage.cfg"
GENIMAGE_TMP="${BUILD_DIR}/genimage.tmp"

# The built-in games and soundfonts, in the partition's root: every WAD in
# the repository's WADs/ folder (the shareware doom1.wad, plus any local,
# uncommitted ones) and every soundfont in SoundFonts/ (the bundled
# TimGM6mb.sf2, with its licence). The launcher lists them with
# RDOOMDATA's.
WAD_SRC="$(cd "${BOARD_DIR}/../../../WADs" && pwd)"
SF_SRC="$(cd "${BOARD_DIR}/../../../SoundFonts" && pwd)"
rm -rf "${BINARIES_DIR}/WADs" "${BINARIES_DIR}/SoundFonts" "${BINARIES_DIR}/builtin"
mkdir -p "${BINARIES_DIR}/builtin"
find "${WAD_SRC}" -maxdepth 1 -type f -iname '*.wad' -exec cp {} "${BINARIES_DIR}/builtin/" \;
find "${SF_SRC}" -maxdepth 1 -type f \( -iname '*.sf2' -o -name 'COPYING.*' \) \
	-exec cp {} "${BINARIES_DIR}/builtin/" \;
cp "${BOARD_DIR}/bootfs/rdoom.env" "${BINARIES_DIR}/rdoom.env"
# Per-board defaults: board/<board>/rdoom.env (the board being the folder
# of the defconfig's config.txt), if there is one, replaces the matching
# KEY=value lines (the Pi 5, which has no jack, picks its sound card
# automatically).
FW_CONFIG="$(sed -n 's/^BR2_PACKAGE_RPI_FIRMWARE_CONFIG_FILE="\(.*\)"$/\1/p' "${BR2_CONFIG}")"
BOARD_ENV="${BOARD_DIR}/../$(basename "$(dirname "${FW_CONFIG}")")/rdoom.env"
if [ -n "${FW_CONFIG}" ] && [ -f "${BOARD_ENV}" ]; then
	# (not a pipe into the loop: its exit must stop the build)
	while IFS= read -r line; do
		key="${line%%=*}"
		if ! grep -q "^${key}=" "${BINARIES_DIR}/rdoom.env"; then
			echo "post-image: ${key} (from ${BOARD_ENV}) is not in rdoom.env" >&2
			exit 1
		fi
		# (| as the delimiter; escape the replacement's \ & |)
		val="$(printf '%s' "${line}" | sed 's/[\\&|]/\\&/g')"
		sed -i "s|^${key}=.*|${val}|" "${BINARIES_DIR}/rdoom.env"
	done < <(grep -E '^[A-Z_][A-Z0-9_]*=' "${BOARD_ENV}")
fi

FILES=()
for f in "${BINARIES_DIR}"/*.dtb "${BINARIES_DIR}"/rpi-firmware/*; do
	FILES+=( "${f#${BINARIES_DIR}/}" )
done
FILES+=( Image rdoom.env )
for f in "${BINARIES_DIR}"/builtin/*; do
	FILES+=( "builtin/${f##*/}" )
done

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
