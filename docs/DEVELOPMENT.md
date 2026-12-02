# Raspberry DOOM: development notes

This is the working memory of the project: where things stand, why they are
the way they are, and the traps already found. Read it before changing
anything. The user-facing overview is in `README.md`.

## Where things stand

**Hardware direction (decided after the proof of concept):** the main target
is a **Raspberry Pi 4 Model B + any 1920x1200 HDMI monitor + the Pi 4's
built-in 3.5 mm jack**: cheap, standard parts with no audio HAT to buy. The
**Pi 5 + Touch Display 2** is the deluxe option (the Pi 5 has no jack, so
its sound goes over HDMI). The Pi 5 image builds but has never booted.

| Branch | Contents | State |
|--------|----------|-------|
| `main` | Proof of concept (#2) and smooth 60 FPS rendering (#3) | Verified on a Pi 4 + HDMI: stable, overnight demo loops, power cycles |
| `claude/laughing-brahmagupta-u5jf6q` | Sound effects on the Pi 4 jack, the vanilla volume fix, the Pi 4 as the main target | Built and tested on the build machine; awaiting a hardware listen |

## Building and testing

```bash
scripts/build.sh                    # Pi 4 image  -> output-pi4/images/sdcard.img
RDOOM_BOARD=pi5 scripts/build.sh    # Pi 5 image  -> output-pi5/images/sdcard.img
scripts/build.sh rdoom-doom-rebuild all   # after changing DOOM/ or src/
scripts/host-regress.sh             # ~1 min: unit tests, demo sync, 60 fps check
scripts/host-regress.sh --full      # ~4 min: + sanitizers, ThreadSanitizer with sound,
                                    #   interpolation vs
                                    #   classic world state, savegame round trip
```

Run `--full` before merging anything that touches the engine. The checks
and what they prove:

* **Demo sync**: the shareware demos must take exactly 5026 / 3836 / 2134
  tics under `-timedemo`. A different number means the simulation changed
  (desync). `-timedemo` always ends through `I_Error`, exit status 255.
* **60 fps**: on a simulated 60 Hz panel, uncapped mode must present
  60 frames/s with no repeated frames; classic mode presents 35.
* **World fingerprint** (`tools/gdb/fingerprint.gdb`): a checksum over every
  thing's position, health, type and animation state. Demo 1 played in real
  time must give the identical line at tic 1500 with interpolation on and
  off. This proves the renderer never leaks into the simulation.
* **Savegame round trip**: save mid-level, load in a fresh process, and the
  fingerprints must match.
* **Sound under ThreadSanitizer**: 20 s of attract mode with the mixer
  thread running and recording; no data races, and the recording must be
  audible and unclipped.

Hardware-free development: `make -C DOOM/linuxdoom-1.10 VIDEO=ppm` builds
DOOM against `src/platform/video_ppm.c`, a fake 1200x1920 panel that writes
PPM frames. It's driven by these environment variables:
* `RDOOM_FAKE_PANEL`, `RDOOM_FAKE_FRAME`, `RDOOM_FAKE_EVERY`, `RDOOM_FAKE_COUNT`, `RDOOM_FAKE_OUT`: panel size and which frames to write where
* `RDOOM_FAKE_VSYNC_HZ`: simulated vsync
* `RDOOM_FAKE_STATS`: fps and repeated-frame counts

The ARM build can run here under `qemu-aarch64 -L output-pi4/host/aarch64-buildroot-linux-gnu/sysroot`.

Sound without hardware: the `VIDEO=ppm` build also uses `audio_wav.c`, so
`RDOOM_FAKE_AUDIO_OUT=out.wav` records exactly what would go to the jack
(the same mixer, paced in real time). `make -C src test` includes the
mixer unit tests.

## Key design decisions (and why)

* **Buildroot + Linux, not bare metal.** It gives us the hardware drivers
  (DSI panel, HDMI, USB) for free. DOOM runs as the only program, launched
  from busybox init on tty1 (`board/common/rootfs-overlay`).
* **The engine stays linuxdoom-1.10**, modified in place, with every change
  marked `RDOOM`. Git history has the pristine original (commit `656e356`).
* **Integer scaling with free rotation** (`src/platform/scale.c`). The panel
  is natively 1200x1920 portrait. We draw 320x200 at 5x6 = 1600x1200 (4:3,
  DOOM's CRT aspect) rotated 90°, in one pass. On 1080p the scaler falls
  back to 5x5 = 1600x1000. Rotation direction: `RDOOM_ROTATE`.
* **Smooth framerate = interpolation, not a faster tic rate.** The game logic
  stays at 35 tics/s, so gameplay, demos and saves are vanilla.
  `r_interp.c` snapshots positions at the start of each tic and, around each
  drawn frame, swaps in `old + (new-old)*frac`, then restores the real
  values. Invariants:
  - no game code may run between `R_InterpBegin` and `R_InterpEnd`
  - no interpolation while paused, in the single-player menu, in
    `-timedemo`, or on a level's first tic (that snapshot holds
    pre-spawn placeholders)
  - moves over 128 units in one tic snap instead of sliding
  - savegames carry the new struct fields; the version string is
    `rdoom save 2` (bump it whenever a saved struct changes)
  - latency: the loop waits for the previous page flip (`rv_wait_ready`
    in `I_StartFrame`) *before* drawing, so a frame is drawn just after a
    vblank and shown at the next one (one refresh of latency, not two).
    Interpolation adds up to one tic (~28 ms) on top; that cost is
    inherent. Input is still sampled once per tic, as in the original.
* **Sound** (`src/platform/mixer.c`, `audio_alsa.c`; `i_sound_rdoom.c`):
  - a software mixer on its own thread, so audio never stutters during
    level loads or the melt
  - 16 voices; linear interpolation from 11,025 to 44,100 Hz (exactly 4x)
  - linuxdoom's x^2 stereo panning law; no pitch variation (as in v1.9)
  - output through tinyalsa (small and direct; no alsa-lib) to the ALSA card
    `Headphones`. The jack is PWM, measured at ~56 dB SINAD, and hard-clips
    just above full scale at 0 dB of hardware gain (its control goes to
    +4 dB, which distorts). So the hardware gain is pinned at 0 dB and all
    headroom is digital: one full-volume sound peaks at -6 dBFS and the sum
    clamps at full scale.
  - s_sound.c now keeps private 0..127 volumes and the menu passes 0..15 x 8,
    as DOS DOOM did. linuxdoom had dropped the x8, so effects were quiet and
    never attenuated with distance.
  - `snd_channels` defaults to 8 (DOS; linuxdoom had 3).
* **Settings** live on the FAT boot partition (`rdoom.env`, read by
  `rdoom-launch`; DOOM's own `rdoom/.doomrc`), editable from any PC.
  `rdoom.env` values override `.doomrc`.

## Traps already hit (don't repeat them)

1. **Kernel modules are `.ko.xz`.** `kmod` only gets xz support with
   `BR2_PACKAGE_XZ=y`. Without it *no* module loads, there's no `vc4`, so
   no display ("no DRM device"). Buildroot's own Pi configs have it.
2. **Header dependencies.** The engine Makefile uses `-MMD`. Before that,
   changing a struct left stale objects with the old layout, which silently
   desynced demo 3. If a demo ever desyncs after a struct change, rebuild
   clean first.
3. **Uncapped can draw before the first tic** (gamestate is still its zero
   default, `GS_LEVEL`). `D_Display` returns until `gametic > 0`.
4. **Post-melt catch-up jump** (vanilla behaviour): after loading and the
   melt, the game jumped ~5 tics in one frame. `D_ResyncTicClock()` drops
   that time (single player only).
5. **Pi 4 boot race**: the render-only `v3d` node can appear as `card0`
   before `vc4` is ready. `video_drm.c` re-probes for up to
   `RDOOM_DISPLAY_WAIT` (10 s).
6. **`.doomrc` overrides new defaults.** A card that already has one keeps
   its old keys and view size. Reflash, or delete `rdoom/.doomrc`.
7. **Buildroot copies local package sources once.** Use
   `<pkg>-rebuild`. `build.sh` re-applies the defconfig when it changes.
8. **Kernel and firmware are pinned as a matched pair.** Kernel: rpi-6.18.y
   `0509e035` (6.18.65). Firmware: raspberrypi/firmware `46c2fa4`, whose
   `extra/git_hash` names that kernel commit. Bump both together: pick a
   firmware commit, read its `extra/git_hash`, and pin the kernel to it.
   (Originally rpi-6.12.y, chosen for the 10.1" Touch Display 2 overlay
   `vc4-kms-dsi-ili79600-10-1inch`, which 6.18 also has.) The overlays are
   built from the kernel source (`board/common/linux-overlays.mk`).
9. **Cloud build environment**: GitHub *archive* downloads are blocked, so
   the kernel is fetched by `git` (shallow, pinned commit; hash in
   `board/common/patches/linux/linux.hash`). The `raspberry-doom` cloud
   environment allows the needed hosts and installs the host tools in its
   setup script. A first build takes about an hour.
10. **tinyalsa 2.0.0 doesn't install `attributes.h`** with meson, so nothing
    compiles against it. Patched in `board/common/patches/tinyalsa/`.
11. **`config.txt`/`cmdline.txt` are installed by the `rpi-firmware`
    package.** After editing them, run `scripts/build.sh rpi-firmware-rebuild
    all`, or the image keeps the old file.
12. **The jack's driver is never auto-loaded.** `snd-bcm2835` binds to a
    device on the GPU's vchiq bus (`vchiq:bcm2835-audio`). That bus
    announces devices only with a hotplug event during early boot (vchiq
    is built in), before mdev runs, and has no sysfs `modalias` file for
    `S10mdev`'s scan, so nothing loads the driver and the `Headphones` card
    never appears (first hardware test: "no ALSA card"). `rdoom-launch`
    now runs `modprobe snd-bcm2835`; it also needs `dtparam=audio=on`.
    The audio code waits up to 3 s for the card and lists the cards present
    if it gives up.
13. **`dtparam=` lines bind to the preceding `dtoverlay=`.** With
    `dtparam=audio=on` *below* `dtoverlay=vc4-kms-v3d`, it set that
    overlay's own `audio` parameter. The board's audio stayed off, and the
    firmware put `snd_bcm2835.enable_headphones=0` on the kernel command
    line: the driver loaded, the vchiq device existed, but no `Headphones`
    card appeared (second hardware test). Board-level `dtparam`s go above all
    overlays; the launcher also passes `enable_headphones=1` as a safety net.
14. **GPU firmware must match the kernel's era.** Buildroot's rpi-firmware
    pin was built in December 2025; our kernel is a November 2026 snapshot.
    With that combination the Pi 4 jack stayed silent: snd-bcm2835 and the
    test tone "played" far faster than real time and nothing came out.
    `package/rdoom-pi4-firmware` installs `start4.elf`/`fixup4.dat` from
    raspberrypi/firmware 46c2fa4 (2026-11-25) instead, fetching only those
    files. Bump it together with the kernel. **It did not fix the jack**
    (fifth hardware test: tinyplay still finishes a 2 s file in 0.04 s; the
    firmware reports blocks as played almost instantly). That is still under
    investigation; see "Open issue: silent headphone jack" below.
15. **Bluetooth and Wi-Fi are disabled** on the Pi 4 (`disable-bt`,
    `disable-wifi`): unused, they put firmware errors in the boot log, and
    disabling Bluetooth gives the serial console the full PL011 UART.
16. **Known harmless UBSan reports** (vanilla behaviour, filtered in the
    harness): signed wraparound, and visplane `top[]/bottom[]` accessed at
    `[-1]` and `[320]` (these land on deliberate pad bytes).

## Open issue: silent headphone jack (Pi 4)

Facts so far:
- DOOM's mixer sends real audio to card `Headphones` (peak -8.3 dBFS, no
  write errors).
- `tinyplay` on the test tone is silent too, so the problem is below our
  code.
- The driver loads with `enable_headphones=1`. Route = headphones, volume
  0 dB, unmuted. GPIO 40/41 are in `alt0` (PWM). There are no driver errors
  in `dmesg`.
- The GPU firmware acknowledges audio blocks about 50-120x faster than real
  time (a 2 s file in 0.04 s; 3838 s "played" in about 30 s). Firmware from
  2025-12 and from 2026-11 behave the same.
- **Baseline: Raspberry Pi OS on the same Pi, jack and speakers works**
  (`speaker-test -D hw:Headphones`, real-time periods). The PWM clock reads
  0 there too, and the PLL rates are identical to ours, so clocks aren't the
  difference.
- Remaining difference: Pi OS runs **kernel 6.18.65** (firmware
  2026-09-14). We ran 6.12.119. Between the two, the vchiq transport that
  carries audio to the firmware was reworked (~1400 changed lines in
  `vchiq_core.c` and `vchiq_arm.c`). The audio driver's own changes are only
  API adaptations. Pi OS also loads the camera/codec/ISP vchiq modules, but
  snd-bcm2835 doesn't depend on any of them.
- **Change made:** both boards now use rpi-6.18.y at `0509e035` (6.18.65):
  the exact kernel Raspberry Pi built and released with the firmware we
  ship (raspberrypi/firmware 46c2fa4, `extra/git_hash`). Awaiting a hardware
  test.

## Hardware checklist

Used before merging #3 (all passed on a Pi 4); rerun after renderer
changes. Turn on `RDOOM_SHOW_FPS=1`, and look for judder, smearing or stray frames
in:

- [ ] Teleporters (the player and monsters should snap, not streak)
- [ ] Fast lifts, crushers, doors, raising stairs (smooth floor/ceiling motion)
- [ ] Strafing past walls and turning quickly with the mouse
- [ ] Death and respawn; saving and loading (saves from older builds are refused, by design)
- [ ] Every level transition and the intermission and finale screens
- [ ] The automap while moving (follow mode and panning)
- [ ] Pause key and the menu during play (the picture must freeze cleanly)
- [ ] Long sessions: the FPS counter should hold 60 throughout
- [ ] `RDOOM_UNCAPPED=0` still gives classic 35 FPS behaviour

Sound (headphone jack):

- [ ] Effects play without crackle, hum is acceptable, no distortion when many sounds overlap
- [ ] Panning: a monster on the left is heard on the left
- [ ] Distance: far-away sounds are quieter
- [ ] Sound continues smoothly through level loads and the screen melt
- [ ] The menu's Sound Volume slider works, and the setting survives a restart

## Roadmap

1. **Sound, part 2: music.** DOOM's MUS songs need a synthesiser. The
   choice is yours: OPL FM emulation, for the authentic Sound Blaster/AdLib
   sound using the IWAD's GENMIDI instrument bank, or a General MIDI
   soundfont, for the Roland Sound Canvas style.
2. **WAD boot menu**: list `/boot/WADs` and start the choice with `-iwad`
   (game mode is detected from the lumps, `d_main.c: IdentifyIWADContents`).
3. **Polish**:
   - read-only root and safe power-off (FAT writes can be corrupted by
     pulling the power mid-write)
   - fast boot
   - a release image without the debug root login and SSH
   - quieter boot
4. **Pi 5 + Touch Display 2** (deluxe option): rebuild the image, check
   rotation with `RDOOM_APP=test`, set `RDOOM_AUDIO_CARD` to the HDMI card.
5. **Possible renderer extras**:
   - mouse turning applied every frame
   - the screen melt at 60 Hz
   - interpolated wall-texture scrolling
