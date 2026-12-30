#!/usr/bin/env bash
# Build everything a GitHub release needs, into dist/:
#
#   scripts/release.sh v1.0.0                    the Pi 4 image
#   RDOOM_BOARD=pi5 scripts/release.sh v1.0.0    the Pi 5 image (run both
#                                                for a release: dist/ then
#                                                holds the files of each)
#
#   raspberry-doom-<board>-<version>.img.xz      the release image
#                                                (RDOOM_RELEASE=1: no login,
#                                                SSH, network or debug tools)
#   raspberry-doom-<board>-<version>-sources.tar the source code of every
#                                                package in the image, with
#                                                licences and a manifest
#                                                (Buildroot's legal-info), as
#                                                the GPL asks of anyone who
#                                                distributes the binaries
#   SHA256SUMS                                   checksums of every image
#                                                and sources archive of
#                                                this version in dist/
#
# Run it on a clean checkout of the tag being released (the image records
# the version it was built from in /etc/rdoom-version).
set -euo pipefail

VERSION="${1:?usage: scripts/release.sh <version, e.g. v1.0.0>}"
BOARD="${RDOOM_BOARD:-pi4}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${ROOT}/output-${BOARD}-release"
DIST="${ROOT}/dist"
NAME="raspberry-doom-${BOARD}-${VERSION}"

if [ -n "$(git -C "${ROOT}" status --porcelain --untracked-files=no)" ]; then
	echo "release: the checkout has uncommitted changes; commit or stash them first" >&2
	exit 1
fi

# Everything in WADs/ and SoundFonts/ goes into the image: a public image
# may only hold the freely distributable files the repository ships.
extra="$(cd "${ROOT}" && find WADs SoundFonts -type f \
	! -path WADs/doom1.wad ! -path WADs/README.md \
	! -path SoundFonts/TimGM6mb.sf2 ! -path SoundFonts/COPYING.TimGM6mb \
	! -path SoundFonts/README.md)"
if [ -n "${extra}" ]; then
	echo "release: these files would go into the public image; move them out first:" >&2
	echo "${extra}" >&2
	exit 1
fi

# Images with the same LAN_GAME_VERSION play together: has the game changed
# since that one?
plays="$(sed -n 's/^#define LAN_GAME_VERSION "\(.*\)"/\1/p' "${ROOT}/src/loader/lan.h")"
if [ "${plays}" != "${VERSION}" ]; then
	git -C "${ROOT}" rev-parse -q --verify "${plays}^{commit}" >/dev/null ||
		{ echo "release: LAN_GAME_VERSION is ${plays}, but there is no such tag here" >&2; exit 1; }
	changed="$(git -C "${ROOT}" diff --name-only "${plays}" HEAD -- DOOM/linuxdoom-1.10 \
		':!DOOM/linuxdoom-1.10/i_*')"
	if [ -n "${changed}" ] && [ "${RDOOM_PLAYS_THE_SAME:-0}" != 1 ]; then
		echo "release: the game has changed since ${plays}:" >&2
		echo "${changed}" >&2
		echo "Set LAN_GAME_VERSION (src/loader/lan.h) to ${VERSION}, or, if it still" >&2
		echo "plays the same tic for tic, run this with RDOOM_PLAYS_THE_SAME=1." >&2
		exit 1
	fi
fi

export RDOOM_RELEASE=1 RDOOM_BOARD="${BOARD}" RDOOM_VERSION="${VERSION}"
# Local packages are copied into the build once: start them afresh so the
# image holds exactly this checkout. config.txt/cmdline.txt are installed
# by rpi-firmware, and post-build stamps the version. dosfstools too: a
# build left from before a defconfig change keeps its old tool set (v1.9.0's
# first release build had fsck.fat but no mkfs.fat); so with busybox (zcip,
# since v2.0.0).
"${ROOT}/scripts/build.sh" rdoom-doom-dirclean rdoom-loader-dirclean \
	rdoom-display-test-dirclean rpi-firmware-dirclean dosfstools-dirclean \
	busybox-dirclean
"${ROOT}/scripts/build.sh"
"${ROOT}/scripts/build.sh" legal-info

got="$(cut -d" " -f1 "${OUT}/target/etc/rdoom-version")"
if [ "${got}" != "${VERSION}" ]; then
	echo "release: the image says version '${got}', not '${VERSION}'" >&2
	exit 1
fi

# What the card's first start needs to make RDOOMDATA, and the programs
# the image is for: an image without them must not ship.
missing=""
for f in sbin/mkfs.fat sbin/fsck.fat usr/sbin/rdoom-datapart \
	usr/sbin/rdoom-data usr/games/rdoom usr/sbin/rdoom-net sbin/zcip; do
	[ -x "${OUT}/target/${f}" ] || missing="${missing} /${f}"
done
if [ -n "${missing}" ]; then
	echo "release: the image lacks:${missing}" >&2
	exit 1
fi

mkdir -p "${DIST}"
echo ">>> Compressing the image"
xz -T0 -9 -c "${OUT}/images/sdcard.img" > "${DIST}/${NAME}.img.xz"
echo ">>> Packing the sources (legal-info)"
# Without host-only tools, and without the GPU firmware's binary blobs:
# they have no source to offer (BSD-licensed, shipped as binaries; their
# licence stays in licenses/), and they would take the archive past the
# 500 MB that some upload paths allow.
tar -C "${OUT}" --transform "s|^legal-info|${NAME}-sources|" \
	--exclude=legal-info/host-sources \
	--exclude='legal-info/sources/rpi-firmware-*' \
	--exclude='legal-info/sources/rdoom-pi4-firmware-*' \
	-cf "${DIST}/${NAME}-sources.tar" legal-info
# (both boards' files, when both have been built for this version)
( cd "${DIST}" && sha256sum raspberry-doom-*-"${VERSION}".img.xz \
	raspberry-doom-*-"${VERSION}"-sources.tar > SHA256SUMS )

echo
ls -l "${DIST}/${NAME}.img.xz" "${DIST}/${NAME}-sources.tar"
cat "${DIST}/SHA256SUMS"
