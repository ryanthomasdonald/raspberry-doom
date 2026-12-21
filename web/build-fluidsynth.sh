#!/usr/bin/env bash
# FluidSynth for the browser build: a static libfluidsynth.a (Emscripten)
# and its headers in one prefix, for the engine's
#
#   make -C DOOM/linuxdoom-1.10 VIDEO=web FLUIDSYNTH_WEB=<prefix>
#
#   web/build-fluidsynth.sh <prefix> [<folder with the tarballs>]
#
# The same release the Pi's image uses (Buildroot's fluidsynth package,
# with the same checksums), with no OS layer ("embedded"), no threads, no
# audio drivers and no file formats beyond SF2: music.c renders it
# straight into the mixer, as on the Pi. The tarballs are downloaded from
# GitHub, or taken from the folder given (Buildroot's .buildroot/dl/
# fluidsynth has both). Needs emcmake (Emscripten) and CMake.
set -euo pipefail

PREFIX="${1:?usage: web/build-fluidsynth.sh <prefix> [<tarball folder>]}"
DL="${2:-}"
FS_VERSION=2.5.7
FS_SHA256=ce27840221ab00dd59bf27e85ecbba480c6c2a7c9fbec4243658f68f59c07f4a
GCEM_VERSION=012ae73c6d0a2cb09ffe86475f5c6fba3926e200
GCEM_SHA256=34ab0ee87a9eb26d3087fa9b49c2572ea8ee03db0c9705b83648301a3a3fc172

mkdir -p "${PREFIX}"
PREFIX="$(cd "${PREFIX}" && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT

fetch() {       # <file> <url> <sha256>
	if [ -n "${DL}" ] && [ -f "${DL}/$1" ]; then
		cp "${DL}/$1" "${WORK}/$1"
	else
		curl -fsSL -o "${WORK}/$1" "$2"
	fi
	echo "$3  ${WORK}/$1" | sha256sum -c --quiet
}
fetch "fluidsynth-${FS_VERSION}.tar.gz" \
	"https://github.com/FluidSynth/fluidsynth/archive/v${FS_VERSION}/fluidsynth-${FS_VERSION}.tar.gz" \
	"${FS_SHA256}"
fetch "gcem-${GCEM_VERSION}.tar.gz" \
	"https://github.com/kthohr/gcem/archive/${GCEM_VERSION}/gcem-${GCEM_VERSION}.tar.gz" \
	"${GCEM_SHA256}"
tar -C "${WORK}" -xzf "${WORK}/fluidsynth-${FS_VERSION}.tar.gz"
tar -C "${WORK}" -xzf "${WORK}/gcem-${GCEM_VERSION}.tar.gz"

off=""
for o in alsa aufile dbus ipv6 jack ladspa libinstpatch libsndfile midishare \
	network oss dsound wasapi waveout winmidi sdl3 pulseaudio pipewire \
	readline native-dls unicode threads openmp; do
	off="${off} -Denable-${o}=OFF"
done
# shellcheck disable=SC2086
emcmake cmake -S "${WORK}/fluidsynth-${FS_VERSION}" -B "${WORK}/build" -G Ninja \
	-DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF \
	-Dosal=embedded -Denable-floats=ON ${off} \
	-DGCEM_INCLUDE_DIR="${WORK}/gcem-${GCEM_VERSION}/include" > "${WORK}/configure.log"
cmake --build "${WORK}/build" --target libfluidsynth > "${WORK}/build.log"

# (cmake --install wants the command-line player too: copy by hand)
mkdir -p "${PREFIX}/include/fluidsynth" "${PREFIX}/lib"
cp "${WORK}/build/include/fluidsynth.h" "${PREFIX}/include/"
cp "${WORK}/fluidsynth-${FS_VERSION}/include/fluidsynth/"*.h \
	"${WORK}/build/include/fluidsynth/"*.h "${PREFIX}/include/fluidsynth/"
cp "${WORK}/build/src/libfluidsynth.a" "${PREFIX}/lib/"
cp "${WORK}/fluidsynth-${FS_VERSION}/LICENSE" "${PREFIX}/LICENSE.fluidsynth"
echo "FluidSynth ${FS_VERSION} for the browser: ${PREFIX}"
