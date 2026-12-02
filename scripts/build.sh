#!/usr/bin/env bash
# Build the Raspberry DOOM SD card image.
#
#   scripts/build.sh                 configure (first run) and build
#   RDOOM_BOARD=pi4 scripts/build.sh build for the Raspberry Pi 4 instead
#                                    (default board: pi5)
#   scripts/build.sh menuconfig      any Buildroot make target
#   scripts/build.sh rdoom-doom-rebuild all
#                                    rebuild after changing DOOM/ or src/
#                                    (Buildroot copies local sources once)
#
# Buildroot itself is downloaded (pinned version, hash-checked) into
# .buildroot/ and builds into output/ (Pi 5) or output-<board>/ (others).
# The result is <output>/images/sdcard.img. Downloads are shared.
set -euo pipefail

BR_VERSION=2026.08.2
BR_SHA256=bc9497c8e3a734c277e541e2f7fcf9a6275dc92f75bd2f753b05981c54be8705
BOARD="${RDOOM_BOARD:-pi5}"
DEFCONFIG="raspberry_doom_${BOARD}_defconfig"

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BR_DIR="${ROOT}/.buildroot/buildroot-${BR_VERSION}"
if [ "${BOARD}" = pi5 ]; then
	OUT="${RDOOM_OUTPUT:-${ROOT}/output}"
else
	OUT="${RDOOM_OUTPUT:-${ROOT}/output-${BOARD}}"
fi
if [ ! -f "${ROOT}/buildroot/configs/${DEFCONFIG}" ]; then
	echo "Unknown board '${BOARD}': no buildroot/configs/${DEFCONFIG}" >&2
	exit 1
fi
DL="${BR2_DL_DIR:-${ROOT}/.buildroot/dl}"

if [ ! -d "${BR_DIR}" ]; then
	mkdir -p "${ROOT}/.buildroot"
	tarball="${ROOT}/.buildroot/buildroot-${BR_VERSION}.tar.xz"
	echo ">>> Downloading Buildroot ${BR_VERSION}"
	curl -fL -o "${tarball}" \
		"https://buildroot.org/downloads/buildroot-${BR_VERSION}.tar.xz"
	echo "${BR_SHA256}  ${tarball}" | sha256sum -c -
	tar -C "${ROOT}/.buildroot" -xf "${tarball}"
	rm -f "${tarball}"
fi

export BR2_DL_DIR="${DL}"
make_br() {
	make -C "${BR_DIR}" O="${OUT}" BR2_EXTERNAL="${ROOT}/buildroot" "$@"
}

# (Re)apply the defconfig on the first run and whenever the committed one
# changes. Note: this discards local 'menuconfig' edits; save those with
# 'scripts/build.sh savedefconfig' first.
DEFCONFIG_FILE="${ROOT}/buildroot/configs/${DEFCONFIG}"
if [ ! -f "${OUT}/.config" ] || [ "${DEFCONFIG_FILE}" -nt "${OUT}/.config" ]; then
	make_br "${DEFCONFIG}"
fi

if [ $# -gt 0 ]; then
	make_br "$@"
else
	make_br
	echo
	echo ">>> Done: ${OUT}/images/sdcard.img"
fi
