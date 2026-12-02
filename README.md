# raspberry-doom

A single-purpose firmware image that turns a **Raspberry Pi 5** into a DOOM
machine. There is no desktop, no package manager and no general-purpose OS:
the Pi boots a minimal [Buildroot](https://buildroot.org) Linux system whose
only job is to run DOOM fullscreen on the attached display.

The engine is the original id Software `linuxdoom-1.10` release (in `DOOM/`),
ported to talk directly to the kernel: DRM/KMS for video, evdev for
keyboard and mouse, and (later) ALSA for sound. No X11, Wayland or SDL.

## Target hardware

| Part    | Choice |
|---------|--------|
| Board   | Raspberry Pi 5 (8 GB) |
| Display | Raspberry Pi Touch Display 2, 10.1" (Ilitek ILI79600, 1200x1920, 4-lane DSI) |
| Input   | USB keyboard + USB mouse |
| Sound   | TBD (an audio HAT); not part of the first milestones |

### Pixel-perfect scaling

DOOM renders at 320x200 and was designed for a 4:3 CRT, which means its pixels
were 20% taller than wide. On a 1920x1200 panel that works out to exact
integer factors: **5x horizontally and 6x vertically = 1600x1200**, a true 4:3
image with 160-pixel pillarbox bars and no interpolation of any kind. Every
game pixel is an identical 5x6 block of panel pixels.

The Touch Display 2 is natively *portrait* (1200x1920), so the scaler also
rotates the image by 90 degrees. Both happen in one pass at no extra cost (see
`src/platform/scale.c`). A "square pixels" mode (6x6 = 1920x1200) is also
available.

## Repository layout

```
DOOM/                     original id Software source release (GPL-2.0)
src/platform/             hardware layer shared by all our programs
  scale.c                 integer scaler + rotation (pure C, unit tested)
  video_drm.c             DRM/KMS output: dumb buffers, vsync page flips
  input_evdev.c           USB keyboard/mouse via evdev, hotplug via inotify
  video_ppm.c             host-only fake panel that writes PPM images
src/display-test/         phase-1 bring-up app (test pattern + input echo)
src/tests/                host tests for the scaler
buildroot/                Buildroot external tree (BR2_EXTERNAL)
  configs/raspberry_doom_pi5_defconfig
  board/pi5/              config.txt, cmdline.txt, inittab, launcher, scripts
  package/                our Buildroot packages
scripts/build.sh          one-command image build
```

## Building the SD card image

You need a Linux machine (or WSL2/VM) with the usual
[Buildroot prerequisites](https://buildroot.org/downloads/manual/manual.html#requirement-mandatory)
(`build-essential`, `rsync`, `cpio`, `unzip`, `bc`, `file`, `wget`, `libssl-dev`, ...).

```bash
scripts/build.sh
```

The first build downloads Buildroot (pinned and hash-checked), a prebuilt
cross toolchain, the Raspberry Pi kernel and the shareware `doom1.wad`, then
builds everything. It takes a while; later builds are incremental. The result is
`output/images/sdcard.img`. Write it to a microSD card with Raspberry Pi
Imager ("Use custom") or `dd`.

Other Buildroot targets go through the same script, for example
`scripts/build.sh menuconfig`, `scripts/build.sh linux-menuconfig` or
`scripts/build.sh rdoom-display-test-rebuild all`.

### SD card layout

* **Partition 1 (FAT32, `RDOOMBOOT`)**: firmware config, kernel, device trees,
  `rdoom.env` (settings) and `WADs/`. It's readable from any PC, so you can
  drop WADs in or edit settings without Linux.
* **Partition 2 (ext4)**: the root filesystem.

## Current status: phase 1 (platform bring-up)

The image boots straight into **`rdoom-display-test`**, a 320x200 test pattern
drawn through the same scaler, DRM and input code DOOM will use. On the panel
you should see:

* an arrow labelled TOP pointing up. If it points down, set `RDOOM_ROTATE=270`
  in `rdoom.env` on the boot partition.
* red/green/blue/yellow corner blocks (top-left, top-right, bottom-left,
  bottom-right)
* a pin-sharp 1-pixel checkerboard and stripes, which means no filtering
* a round cyan circle, which means the 4:3 aspect is correct
* the panel mode and chosen scale printed on screen
* a cursor that follows the mouse and arrow keys, plus the last key pressed

ESC exits to a login prompt on the panel (user `root`, password `doom`, a
**development-only** setting). Logging out restarts the test. The same login
is available on the Pi 5's debug UART (115200 baud) and over SSH (Ethernet,
DHCP).

### Testing without hardware

```bash
make -C src test
```

This runs the scaler tests (every rotation checked pixel by pixel against a
reference) and renders the display test onto a simulated 1200x1920 panel at
`src/tests/out/display-test-portrait.ppm`.

## Roadmap

1. **Platform bring-up** (this milestone): Buildroot image, DSI panel, KMS
   output with integer scaling and rotation, USB keyboard/mouse.
2. **Engine port**: make `linuxdoom-1.10` 64-bit clean, replace X11 video and
   input with `src/platform`, run it from the launcher.
3. **WAD menu**: a boot menu that lists everything in `WADs/` on the SD card
   and starts the chosen game.
4. **Sound**: in-process mixing (replacing the old `sndserv` process) to the
   chosen audio HAT.
5. **Polish**: fast boot, read-only root, clean power-off, release image
   without the debug login.

## Licence

The DOOM source code is distributed by id Software under the GNU GPL v2 (see
`DOOM/LICENSE.TXT`). Code in `src/` and `buildroot/` is GPL-2.0-or-later. No
game data is stored in this repository.
