# Raspberry DOOM: development notes

This is the working memory of the project: where things stand, why they are
the way they are, and the traps already found. Read it before changing
anything. The user-facing overview is in `README.md`.

## Where things stand

| Branch | Contents | State |
|--------|----------|-------|
| `main` | Proof of concept: Buildroot image, 64-bit linuxdoom on DRM/evdev, WASD/E, novert, always run, Pi 4 + Pi 5 configs | Verified on a Pi 4 + 1080p HDMI (stable, repeated power cycles) |
| `claude/laughing-brahmagupta-u5jf6q` | Smooth 60 FPS (interpolated rendering), level-start and post-melt fixes, full-width view default, regression harness, these notes | Verified on a Pi 4; the user's report: "every single outstanding bug fixed". **Kept open for a renderer stress test before merging** |

Hardware: the Pi 5 (8 GB) and the Raspberry Pi Touch Display 2 10.1" have
been ordered but haven't arrived. The Pi 5 image builds and is checked on
the build machine, but has never booted. Audio HAT: still being chosen.

## Building and testing

```bash
scripts/build.sh                    # Pi 5 image  -> output/images/sdcard.img
RDOOM_BOARD=pi4 scripts/build.sh    # Pi 4 image  -> output-pi4/images/sdcard.img
scripts/build.sh rdoom-doom-rebuild all   # after changing DOOM/ or src/
scripts/host-regress.sh             # ~1 min: unit tests, demo sync, 60 fps check
scripts/host-regress.sh --full      # ~3 min: + sanitizers, interpolation vs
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

Hardware-free development: `make -C DOOM/linuxdoom-1.10 VIDEO=ppm` builds
DOOM against `src/platform/video_ppm.c`, a fake 1200x1920 panel that writes
PPM frames. It's driven by these environment variables:
* `RDOOM_FAKE_PANEL`, `RDOOM_FAKE_FRAME`, `RDOOM_FAKE_EVERY`, `RDOOM_FAKE_COUNT`, `RDOOM_FAKE_OUT`: panel size and which frames to write where
* `RDOOM_FAKE_VSYNC_HZ`: simulated vsync
* `RDOOM_FAKE_STATS`: fps and repeated-frame counts

The ARM build can run here under `qemu-aarch64 -L output/host/aarch64-buildroot-linux-gnu/sysroot`.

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
8. **The 10.1" Touch Display 2 overlay** (`vc4-kms-dsi-ili79600-10-1inch`)
   isn't in Buildroot's pinned Pi kernel. We pin a newer `rpi-6.12.y`
   commit and build the overlays from the kernel source
   (`board/common/linux-overlays.mk`).
9. **Cloud build environment**: GitHub *archive* downloads are blocked, so
   the kernel is fetched by `git` (shallow, pinned commit; hash in
   `board/common/patches/linux/linux.hash`). The `raspberry-doom` cloud
   environment allows the needed hosts and installs the host tools in its
   setup script. A first build takes about an hour.
10. **Known harmless UBSan reports** (vanilla behaviour, filtered in the
    harness): signed wraparound, and visplane `top[]/bottom[]` accessed at
    `[-1]` and `[320]` (these land on deliberate pad bytes).

## Renderer stress test (before merging the 60 FPS branch)

Turn on `RDOOM_SHOW_FPS=1`, and look for judder, smearing or stray frames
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

## Roadmap

1. **Merge the 60 FPS branch** after the stress test.
2. **WAD boot menu**: list `/boot/WADs`, start the choice with `-iwad`
   (game mode is detected from the lumps, `d_main.c: IdentifyIWADContents`).
3. **Sound** for the chosen audio HAT: in-process mixing in
   `i_sound_rdoom.c` (the old mixer in `i_sound.c` is kept for reference).
4. **Pi 5 + Touch Display 2 bring-up** when it arrives. Rebuild the image
   first (the old one predates the xz fix), then check rotation with
   `RDOOM_APP=test`.
5. **Polish**:
   - read-only root and safe power-off (FAT writes can be corrupted by
     pulling the power mid-write)
   - fast boot
   - a release image without the debug root login and SSH
6. **Possible renderer extras**:
   - mouse turning applied every frame (snappier aim)
   - the screen melt at 60 Hz
   - interpolated wall-texture scrolling
