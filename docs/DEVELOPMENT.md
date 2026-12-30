# Raspberry DOOM: development notes

This is the working memory of the project: where things stand, why they are
the way they are, and the traps already found. Read it before changing
anything. The user-facing overview is in `README.md`.

## Where things stand

**Hardware direction (decided after the proof of concept):** the main target
is a **Raspberry Pi 4 Model B + any 1920x1200 HDMI monitor + the Pi 4's
built-in 3.5 mm jack**: cheap, standard parts with no audio HAT to buy. The
**Pi 5** has its own image (v1.6.0) with the same features, also on an
HDMI monitor: it has no jack, so its sound goes over HDMI, or to a USB
sound card when one is plugged in (`RDOOM_AUDIO_CARD=auto`, the Pi 5's
default; `src/platform/cardpick.h`). The Touch Display 2 is an option in
its `config.txt`. The Pi 5 image was verified on hardware by the user
(v1.6.0). Every release ships both images, Pi 4 and Pi 5.

| Branch | Contents | State |
|--------|----------|-------|
| `main` | Proof of concept (#2), smooth 60 FPS (#3), sound effects on the Pi 4 jack (#4), music through FluidSynth + soundfonts (#5), the boot menu `rdoom-loader` with WAD list and Video/Audio/Bindings settings pages (#6), add-ons on the right base game, no static limits, SIGIL as episode 5 (#7), v1.0.0 release candidate (#8), final review, credit line and raspberry badge (#9) = **v1.0.0**; 4:3 at full height on every screen (#10) = **v1.1.0** | Verified on a Pi 4 + HDMI: stable, overnight demo loops, power cycles, effects and music on the jack (SC-55 soundfont: loads in 0.28 s, 0 underruns), the boot menu and its settings, DOOM and DOOM II launched from it |

### Next session: start here

State: **v1.7.0 is released, for the Pi 4 and the Pi 5**
(https://github.com/ryanthomasdonald/raspberry-doom/releases/tag/v1.7.0,
tag on `f6bbba1`, #17): Boom compatibility (PrBoom+'s specials ported,
Boom's drawing, extended nodes, MUSINFO, Boom demos in sync with
dsda-doom, savegame version 5; community add-ons called experimental).
Verified on a Pi 4 by the user (Ancient Aliens and its title-screen
demos). The uploaded WADs were deleted from the scratchpad after the
release, as agreed; the originals stay in the session's uploads. v1.6.0
(`f3802e4`, #15 + #16): add-ons (SIGIL II as episode 6, UMAPINFO,
DEHACKED/BEX, limit-removing maps, mod folders) and the first Pi 5
image. Every release from now on ships both images: run
`scripts/release.sh vX` and then `RDOOM_BOARD=pi5 scripts/release.sh vX`
(one combined SHA256SUMS). v1.5.0 (`9bf0145`, #14): the boot menu revamp (Controls page: every key and
mouse button rebindable, kept in DOOM's .doomrc; music level per
soundfont; Video by mode; doom1.wad marked SHAREWARE; a Multiplayer
"coming in v2.0.0" page). v1.4.0 (`8eb200c`, #13): high detail, slime
trails, read-only RDOOMBOOT. v1.3.0 (`49b724b`, #12): Smooth motion.
v1.2.0 (`8667ff6`, #11): stats. v1.1.0 (`d191a8c`, #10): 4:3. v1.0.0
(`9f74a2f`): the MVP. All verified on a Pi 4 by the user. Next:
**v1.8.0, hardening**, on `claude/v1.8-hardening` (ROADMAP's v1.8.0;
its benchmark is Ancient Aliens' DEMO2 on a Pi 4 at High detail).
Vanilla games unchanged (`RDOOM_STATEHASH=1` prints a world checksum
once a second; compare two builds on a demo). Demo sync is checked
against dsda-doom 0.27.5 (Debian's source package, built locally with
the same three hooks added): `RDOOM_STATEHASH=1`,
`RDOOM_STATEDUMP=from,to` (every thing and sector, per tic) and
`RDOOM_RNGLOG=from,to` (each random number's caller: our return
address, for addr2line on a `setarch -R` run; dsda's class). The
random log's tic is one behind the dump's (it is taken before
`leveltime++`). Boom tests:
`tools/boom/boomtest.py` (in host-regress), `tools/boom/nodeconv.py`.
Then v1.8.0 (hardening), v2.0.0 (LAN). RAM budget: the whole system under 1 GB (every Pi 4).

**Roadmap to v2.0.0** (planned with the user after v1.1.0; the detailed
plan per release, with work items, open questions, risks and tests, is
in `docs/ROADMAP.md`). Versioning:
patch (x.y.Z) = bug fixes and small changes; minor (x.Y.0) = a vetted
feature group; major (X.0.0) = "wow" milestones.

1. **v1.2.0: Stats overlay.** Options > Video "FPS counter" becomes
   "Stats: off / simple / verbose", drawn in the HUD font. Candidates:
   FPS and frame time (worst of the last second); time split render /
   scale / waiting for vsync; CPU temperature
   (`/sys/class/thermal/thermal_zone0/temp`); throttling and
   under-voltage flags (firmware `get_throttled`); CPU clock
   (`cpufreq/scaling_cur_freq`); CPU load per core (`/proc/stat`); RAM
   (`/proc/meminfo`); FluidSynth's load (thread CPU time of the audio
   thread: replaces the old "measure music CPU" to-do); audio underruns.
   First, because hi-res (now v1.4.0) needs its numbers.
2. **v1.3.0: Smooth motion at 60 Hz.** Mouse turning every frame
   (cosmetic only: the real turn still lands on the tic, so lockstep
   netplay in v2.0.0 isn't affected); the screen melt at 60 FPS;
   interpolated wall-texture scrolling.
3. **v1.4.0: Hi-res rendering.** The game view at 640x400, HUD and
   menus at 320x200 (as Crispy Doom does), as an Options toggle. Cost
   ~2.5-4x the drawing time; decide using v1.2.0's measurements. (The
   scaler takes any source size: 640x400 is 2.5x3 on 1920x1200.)
4. **v1.5.0: Launcher upgrades (menu revamp).** Key rebinding in the
   menu (the Bindings page only shows keys today); music volume
   remembered per soundfont (soundfonts differ wildly in loudness: set
   each once); the options arranged by mode (e.g. hi-res not offered in
   Classic).
5. **v1.6.0: Sigil II + UMAPINFO.** Read UMAPINFO (episodes, names,
   music, skies, intermissions; Sigil's built-in episode 5 becomes
   bundled UMAPINFO); allow episode 6.
6. **v2.0.0: LAN multiplayer** between two Ethernet-connected Pis (see
   below).
- **v1.x.y patches, whenever convenient**: the fallback title band
  covering another IWAD's art when doom1.wad is gone; the two
  -Wformat-truncation warnings (d_main.c, art.c); restructure the repo
  README (practical and fun first, technical later).
- **After v2.0.0**: gamepad support. **Back burner**: Pi 5 + Touch
  Display 2.
- **Settled**: boot time is fast enough (no further work); the reverb
  amount was checked on hardware at several levels and stays 50% by
  default; the user's 1920x1200 monitor only needs a re-check of the
  exact 5x6 path when it arrives.

v2.0.0's multiplayer: the engine's side is `d_lan.c` (`-lanhost
<players>`, `-lanjoin <address> <player>`), the lobby `src/loader/lan.c`
(protocol) and `lobby.c` (screens), the network `/usr/sbin/rdoom-net`.
(v2.0.1, the mouse, and v2.0.2, the display chip: ROADMAP.) Tests without a Pi: `scripts/lan-test.py` (several DOOMs over loopback,
their worlds compared every tic; packet loss, leaving, a pulled cable) and
`scripts/lobby-test.py` (menus and DOOMs together); both in host-regress.
First played on two Pis on 2026-12-25 (Pi 4 hosting, direct cable).

**How releases work** (since v1.0.0): merge to `main`, check out the
merge commit with a local tag, `scripts/release.sh vX.Y.Z` (refuses a
dirty checkout and non-free WADs/soundfonts), hand the image, sources
archive and SHA256SUMS to the user with release notes; cloud sessions
can't create releases (HTTP 403), so the user publishes them. Notes:
title art from the repo (raw.githubusercontent, light/dark `<picture>`),
fun first then a technical deep dive, screenshots for visual changes
(dragged in by the user: they contain id's art, never committed),
upgrade steps (back up WADs, SoundFonts, rdoom, rdoom.env before
reflashing).

**Plan to v1.0.0** (agreed with the user):

1. ~~Merge the add-on / limits / episode 5 branch~~ (#7).
2. ~~"MVP" branch~~ (#8): save folders per game (`D_SetSaveDir`), safe
   writes (`M_WriteFile`), the savegame buffer sized per level
   (`P_ArchiveSize`), 8-byte save padding (save version 3), "GAME NOT
   SAVED" on failure; read-only root, `fsck.fat -a` before mounting the
   boot partition, `flush`; the release image
   (`RDOOM_RELEASE=1 scripts/build.sh`: `configs/release.fragment`);
   quiet boot; boot time in `/tmp/rdoom-boot.log`; the README quick start.
   Not measured yet: the boot time (the user is happy with it), music CPU
   use, the reverb listening test.
3. **Deep-dive branch** (#9): a review of everything since #6 plus
   first-timer scenarios. Fixed:
   - saves: an older-version or damaged save shows a message (vanilla
     did nothing from the menu, crashed with `-loadgame`, and read past a
     short file); every read and saved index is bounds-checked on load;
   - switch reset sounds played from an address inside `buttonlist`
     (vanilla bug; with the growable list it could be freed memory);
   - episode 5 needs all its maps, music and level-name pictures
     (`D_HasEpisode5`, and the loader's add-on check);
   - no IWAD at all: a "no game found" screen instead of DOOM's
     "Game mode indeterminate" every 10 s;
   - a settings file with a syntax error is skipped (`sh -n`) instead of
     stopping the launcher's shell (and init restarting it forever);
   - quitting can't fail over re-reading `.doomrc`; the loader fsyncs the
     folder after renaming `settings.env`; a relative `-config` stays put;
   - 4K screens: not driven at their native 30 Hz (`modepick.h`,
     `RDOOM_MODE`);
   - release tooling: `scripts/release.sh`, sources archive (legal-info),
     `/etc/rdoom-version`, `LICENSE`.
   Also in #9: the menu's own credit line in the title's bottom band
   (`strip.c`: id's letter shading, measured pixel by pixel; the version
   and year from `/etc/rdoom-version`) and the raspberry badge in place
   of id's logo (pixel art drawn for this project; egg-shaped so that
   DOOM's 5x6 scaling gives it the real fruit's proportions).
4. ~~Tag **v1.0.0**~~ (done): `scripts/release.sh v1.0.0` on a clean
   checkout of the tag, published as a GitHub release with
   `raspberry-doom-pi4-v1.0.0.img.xz`, the sources archive and
   `SHA256SUMS` (the README quick start links to the Releases page).

**Epic 2** became the roadmap to v2.0.0 above.

- The menu lettering has no B/J/digits in the shareware art (B is built
  from P + D); option pages use the small HUD font for everything except
  page titles (the user's decision), so this rarely matters.
- The user prefers: commands listed in order, one per block; long
  options over easily mistyped short ones; milestones merged to `main` via
  squash PRs when they ask (they delete merged branches themselves);
  polished, first-timer-friendly UX; a fine-toothed review before merging.
- Settled on hardware as "first-pass final": effects -3 dB, both volume
  sliders default to max, mouse sensitivity 6, music level 0 dB (bit-for-bit
  the tuned build; reverb default 50% = 0.5 vs the tuned 0.525).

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
  - output through alsa-lib (`hw:` device, no software mixing) to the ALSA card
    `Headphones`. The jack is PWM, measured at ~56 dB SINAD, and hard-clips
    just above full scale at 0 dB of hardware gain (its control goes to
    +4 dB, which distorts). So the hardware gain is pinned at 0 dB and all
    headroom is digital: one full-volume sound peaks at -9 dBFS (effects
    master level `RA_SFX_GAIN_Q8`, -3 dB, set by ear against SC-55 music) and the sum
    clamps at full scale.
  - Pi 5 (no jack): `RDOOM_AUDIO_CARD=auto` tries a USB sound card, then
    HDMI (`vc4hdmi0`, then `vc4hdmi1`: the first port whose screen takes
    sound), then the jack (`cardpick.h`, unit tested). vc4's HDMI only
    takes IEC958 subframes, not S16, so HDMI is opened through alsa-lib's
    `hdmi:CARD=n,DEV=0` (its `cards/vc4-hdmi.conf` does the conversion in
    software); USB through `plughw:` with resampling allowed, as many USB
    DACs offer only 48 kHz or 24-bit. A USB audio interface already in
    sysfs makes `ra_init` wait (up to 3 s) for its card, so a DAC that
    enumerates after HDMI still wins. An HDMI port refuses sound while
    its output is off, so a pass with no card opened is retried for ~3 s.
  - s_sound.c now keeps private 0..127 volumes and the menu passes 0..15 x 8,
    as DOS DOOM did. linuxdoom had dropped the x8, so effects were quiet and
    never attenuated with distance.
  - `snd_channels` defaults to 8 (DOS; linuxdoom had 3).
  - Effects and music volumes default to 15 (the top; vanilla 8): full
    volume is clean, so new users can only turn things down. Hardware test
    with both maxed and lots going on: loudest sample -1.2 dBFS before the
    -3 dB effects trim. Mouse sensitivity defaults to 6 (vanilla 5).
* **Music** (`src/platform/mus.c`, `music.c`):
  - DMX's music code was never released, so MUS is sequenced here (`mus.c`,
    pure C, unit tested on hand-made scores and every shareware song) and
    played on FluidSynth with a General MIDI soundfont: the Roland Sound
    Canvas style DOOM was composed for (OPL/FM emulation was the other
    option, not chosen).
  - FluidSynth has no audio driver here: `music.c` is a *source* of the
    effects mixer (`ra_set_source`), rendered on the audio thread. One
    stream, one clock: MUS ticks are exactly 315 samples (44100 / 140), so
    music timing is sample-accurate and unaffected by level loads.
  - MUS channel 15 -> MIDI 9 (percussion), 9..14 -> 10..15. A new song
    gets a GS-style channel reset (reverb send 40, chorus 0) without
    `fluid_synth_system_reset`, which would cut off the previous song's
    release tails.
  - Pause freezes the synth mid-note (no rendering); resume continues.
    After a song stops, rendering continues 3 s for tails, then idles.
  - Volume: slider 0..15 -> 0..120 -> squared (like a MIDI volume CC), times
    `MUSIC_SCALE` (calibrated on the device's FluidSynth 2.5.7, under qemu:
    the loudest shareware song, D_E1M2, peaks around -2 dBFS on TimGM6mb at
    full volume). FluidSynth 2.3 (e.g. an Ubuntu host) has a reverb ~8 dB
    louder, so host renders are wetter; the regression check renders dry. times `RDOOM_MUSIC_GAIN`.
  - Soundfont choice: `RDOOM_SOUNDFONT`, else the first `.sf2` in
    `/boot/SoundFonts` (alphabetical, skipping `._*` macOS companions)
    that isn't the bundled `TimGM6mb.sf2`, else that. The bundled one is
    GPL-2 (redistributable); SC-55 sets generally are not, so `.gitignore`
    keeps other `.sf2` files out of the repository.
  - FluidSynth 2.5.7 from Buildroot, single-precision floats, no ALSA
    backend. MIDI lumps (some PWADs) use FluidSynth's file player, clocked
    by rendered samples (`player.timing-source=sample`).
  - `src/musrender` renders any WAD music lump to WAV with the same code,
    for comparing soundfonts and checking levels on a PC.
* **Boot menu = a separate program** (`src/loader`, `rdoom-loader`), not
  part of DOOM: it runs first, writes the chosen WAD to `/tmp/rdoom-choice`
  (path, then `IWAD`/`PWAD`) and exits; `rdoom-launch` starts DOOM with it
  and loops back to the loader when DOOM quits. DOOM is untouched (demo
  sync can't be affected); settings DOOM only reads at start-up (the WAD,
  interpolation) are naturally in the loader's hands; if the loader fails,
  the launcher starts DOOM directly. The last game is kept in
  `/boot/rdoom/last-wad` for the cursor.
  - **True colour**: the loader draws 320x200 XRGB8888 frames
    (`rv_present32`, `rs_blit32`: same scaler, rotation and vsync as the
    game). The title picture is dimmed by scaling RGB (`RDOOM_LOADER_DIM`,
    default 30%), not with DOOM's COLORMAP, which shifts hues and bands
    (tried: level 20 turned the logo's orange garish).
  - **All art comes from an IWAD at run time** (doom1.wad preferred), never
    stored in the repository: TITLEPIC, PLAYPAL, the HUD font (STCFN*),
    M_SKULL1/2 and the menu sounds (DSPSTOP move, DSPISTOL select/start,
    DSSWTCHX back, DSNOWAY not available).
  - **Big lettering**: DOOM has no big font; menu items are pictures. They
    are cut into letters at columns holding only the shared outline
    (palette 191); touching letters split at their thinnest column. Some
    cuts go wrong where a split and a merge cancel out, so each letter is
    the medoid of its candidates (the shape closest to all the others).
    Upper-case characters use the tall capitals, lower-case the small
    letters, so "WADs" and "Options" render as written. The shareware menus
    have no B (assembled from the top of P and the bottom of D) or J, and no
    digits. `tools/loader-art/` holds the Python prototypes.
  - **Options pages** (`settings.c`): Video, Audio, Bindings. Titles in
    the big lettering, every option in the small HUD font (legible as the
    lists grow, and it has every character). Left/Right/Enter change a
    value (DSSTNMOV, the sound slider's sound); options that don't apply
    are dimmed (e.g. reverb amount with reverb off). Saved when leaving a
    page, atomically (write + fsync + rename) to
    `/boot/rdoom/settings.env` as sh assignments; `rdoom-launch` reads
    `rdoom.env`, then that file, before the menu and again before DOOM
    (trap 18). The values the pages show come from the environment the
    launcher exported. **Only options changed in the menu are saved**
    (and kept on later saves): everything else stays with `rdoom.env` as
    written, so values the menu can't show (a reverb amount of 52.5, a
    music level beyond +-12 dB) are never rounded off. A failed save
    (read-only card) gives the "no" grunt and an on-screen message.
  - **Add-ons** (`addon.c`): for a PWAD the loader reads the WAD
    directories only (`wad_read_dir`, cheap for big WADs), takes what the
    add-on needs from its map names (MAPxx = DOOM II; ExMy, highest
    episode 4 = Ultimate, else registered or Ultimate; E5+ = can't run;
    no maps = Ultimate/registered, else DOOM II) and picks an IWAD in
    `WADs/` by content (E4M1 Ultimate, E2/E3 registered, E1 only
    shareware, MAP01 DOOM II/Final DOOM; doom2.wad preferred over
    tnt/plutonia), never the shareware one (DOOM refuses `-file` with it).
    The choice file gets a third line, the base IWAD; the launcher runs
    `-iwad base -file addon`. When nothing fits, a notice on a darkened
    band says why (also used for "could not save the settings").
  - DOOM's "this version of DOOM has been modified... press enter to
    continue" waited on stdin (`getchar`) when loading an add-on; its text
    goes to the log, so the game would sit on a black screen. Removed.
  - The audio output is opened on a thread: `ra_init` waits up to 3 s for
    the card (still loading just after boot, or absent, e.g. a Pi 5's
    missing jack), and the menu must not sit on a black screen meanwhile.
  - Every key pressed since the last frame is handled, in order.
  - Reverb amount: `RDOOM_MUSIC_REVERB_LEVEL` percent of FluidSynth's
    `synth.reverb.level` (0..1), default 50 = 0.5 (the 0.525 approved by
    ear was 75% of the first 0.7). On the device's FluidSynth 2.5.7 the
    reverb signal is -11.6 dB under the music at 50%, -5.5 dB at 100%.
    Checked against `main` (the build tuned by ear with the SC-55
    soundfont) on the device's FluidSynth under qemu: with the amount at
    52.5% the music is bit-identical to `main`; the 50% default changes the
    overall level by -0.007 dB (E1M1) / -0.015 dB (E1M2). Music level
    0 dB (`RDOOM_MUSIC_GAIN=0`), `MUSIC_SCALE`, the slider curve and the
    effects trim are all unchanged.
  - Testing: `src/tests/loader-ppm` (fake panel, WAV audio) with
    `RDOOM_LOADER_SCRIPT="wait,enter,down,left,right,back,..."` drives the
    menus.
* **No static limits** (`m_grow.h`): DOOM's fixed-size lists, which
  add-on maps (made for "limit-removing" ports) overflow, now start at the
  old size and double when full: visplanes, openings, drawsegs, sprites in
  view, intercepts, special lines touched by a move, moving floors,
  ceilings, active switch buttons and scrolling walls. Vanilla either
  stopped with an error ("no more visplanes", "no more plats", "no button
  slots left") or silently wrote past the array (scrolling walls,
  intercepts, spechit, R_CheckPlane's visplanes, solidsegs). `solidsegs`
  has a hard bound instead (SCREENWIDTH/2 + 4).
  - Visplanes are allocated one by one and never move (walls keep
    pointers to their planes during a frame); they are zero-filled like
    the original static array, because R_DrawPlanes reads the pad bytes
    around `bottom[]` and relies on them being 0. A 128-bucket hash keeps
    R_FindPlane fast with thousands of planes, returning the same (oldest)
    match as the old linear scan.
  - Openings and drawsegs move when they grow: `R_OpeningRoom` rebases the
    drawsegs' pointers into the openings (which point up to SCREENWIDTH
    entries before their data).
  - Within the old limits nothing changes: frames are pixel-identical to
    the previous engine, demos stay in sync.
* **Savegames**: with `RDOOM_SAVEDIR` set (the launcher: `/boot/rdoom/saves`),
  `D_SetSaveDir` changes into `RDOOM_SAVEDIR/<game>`, named from the loaded
  WADs in lower case without `.wad`, joined with " + " (`doom2`,
  `doom + sigil_v1_23`), after the WADs are opened (their paths may be
  relative). Vanilla saved in the current directory: every game shared six
  slots. Unset (host tests), DOOM saves where it was started, as before.
  - `M_WriteFile` (savegames, screenshots, recorded demos) writes
    `name.tmp`, `fsync`s it, renames it over `name` and `fsync`s the
    folder; `.doomrc` goes through it too, and only when it changed.
  - The savegame buffer was a fixed 4 MB (vanilla: 180 KB) with the
    overrun check *after* writing; it is now `P_ArchiveSize()`, an upper
    bound for the level (each thinker at most once, as its largest
    structure). The limits stress map saves under ASan.
  - A failed write says "GAME NOT SAVED: CAN'T WRITE TO THE SD CARD"
    (vanilla said "game saved." regardless).
* **Episode 5 (Sigil)**: `gameepisodes` (doomstat) is 1, 3 or 4 by game
  mode, and 5 when The Ultimate Doom has `E5M1` and `M_EPI5` (from an
  add-on). Sigil's UMAPINFO is hard-coded rather than parsed (this engine
  reads no UMAPINFO): names in `hu_stuff.c` (the nine unused "NEWLEVEL"
  slots after E4M9), par times and the E5M6 -> E5M9 -> E5M7 secret
  route in `g_game.c`, music `mus_e5m1..9` appended to the music table,
  `SIGILINT` as the intermission picture, `E5TEXT` on `FLOOR7_2` and
  `CREDIT` as the ending in `f_finale.c`. The sky is `SKY5_ZD`, the
  128-pixel-tall version (vanilla's renderer wraps skies at 128), falling
  back to `SKY5`, `SKY4`, `SKY1`.
  - `G_SetSky` also fixes a vanilla bug: `G_DoLoadLevel` compared
    `gamemode` with the *mission* values `pack_tnt`/`pack_plut`, and
    `retail` == `pack_plut` == 3, so every Ultimate Doom level picked a
    DOOM II sky name ("SKY3 not found" outside episode 4 with no SKY3).
    The real IWAD has SKY1..4, which hid it.
  - Testing: `tools/episode5/standin.py` makes a stand-in Ultimate
    (shareware + an `E4M1` marker) and a stand-in Sigil (the shareware
    maps renamed E5M1..9); `episode5.gdb` walks the menu, music, secret
    route and ending (host-regress `--full`). Given a real `SIGIL.WAD`,
    standin.py takes its art instead, to look at the result locally.
  - Testing: `tools/limits/stressmap.py` builds a map past every limit
    (zdbsp for nodes) into a scratch copy of doom1.wad; `limits.gdb`
    triggers the gameplay limits and reports the counts (3352 visplanes,
    6310 drawsegs, 1600 sprites, 6400 scrollers, 788 plats and ceilings,
    24 buttons, 184 intercepts, 48 special lines). `-DRDOOM_SMALL_LIMITS`
    starts every list at one element: the demos still sync under ASan.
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
10. **Use alsa-lib, not tinyalsa, with snd-bcm2835.** With tinyalsa 2.0.0
    (DOOM and `tinyplay` alike), the Pi 4 jack's driver accepted audio ~70x
    faster than real time and played nothing. On the same boot, alsa-lib's
    `aplay` and `speaker-test` played correctly at 44.1 and 48 kHz. The exact
    tinyalsa quirk wasn't identified: larger buffers didn't help. The
    backend now uses alsa-lib (`snd_pcm_set_params`, RW interleaved, `hw:`).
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
    files. Bump it together with the kernel. (It did not fix the silent
    jack: that was tinyalsa, trap 10.)
15. **Bluetooth and Wi-Fi are disabled** on the Pi 4 (`disable-bt`,
    `disable-wifi`): unused, they put firmware errors in the boot log, and
    disabling Bluetooth gives the serial console the full PL011 UART.
16. **Known harmless UBSan reports** (vanilla behaviour, filtered in the
    harness): signed wraparound, and visplane `top[]/bottom[]` accessed at
    `[-1]` and `[320]` (these land on deliberate pad bytes).

17. **Quitting could abort with "buffer overflow detected"** (seen with
    DOOM II; ~1 quit in 10, either game). id's `dstrings.c` lost two
    commas, gluing quit messages into 47- and 51-character lines;
    `M_Drawer` copied each line into a 40-byte buffer unchecked, and the
    toolchain's FORTIFY_SOURCE turned the overflow into an abort (on DOS it
    silently corrupted the stack). Fixed: commas restored, each game picks
    from its own 7 messages as the released v1.9 executables did (never
    id's unreleased "FinalDOOM?" jokes), `M_Drawer` bounded. `--full`
    draws all 28 prompts under ASan.

18. **Menu settings applied only from the second game on.** The launcher
    read `rdoom.env` + `settings.env` at the top of its loop (for the
    menu to show), then started DOOM with those same values, read *before*
    the menu saved its changes. It now reads them again after the menu
    exits. `scripts/launcher-check.sh` runs the real launcher with a
    scripted menu and a stand-in DOOM (in host-regress).

19. **"No more visplanes" (Sigil) and its silent siblings.** DOOM's fixed
    lists are now unlimited (see "No static limits"). Lesson from the
    stress map: an overflow of a global array can crash far away from the
    cause (6400 scrolling walls overran a 64-entry list at level load and
    the game segfaulted later in R_PrecacheLevel), and ASan doesn't see
    it because `-fcommon` globals aren't instrumented.

20. **The root filesystem is read-only** (since the v1.0.0 work). To
    change something on a running development image:
    `mount -o remount,rw /` first. Anything that must survive a reboot
    belongs on `/boot` (FAT), written to a temporary file, flushed and
    renamed (see `M_WriteFile`, `settings.c`, `rdoom-launch`).

## Solved: silent headphone jack (Pi 4)

Symptom: the `Headphones` card opened (pop, then hiss), but nothing played,
and the driver accepted audio ~50-120x faster than real time.

Ruled out one by one on hardware:
- the driver not loading (traps 12 and 13)
- the controls, the route and the pin setup
- the GPU firmware (2025-12 and 2026-11)
- the kernel (6.12.119 and 6.18.65)
- the extra vchiq modules Pi OS loads
- buffer sizes
- the sample rate

Raspberry Pi OS on the same board worked, which proved the hardware fine.
The decisive A/B was alsa-utils on our image: `aplay` and `speaker-test`
played correctly, while DOOM (tinyalsa) still failed **in the same boot**.
**Root cause: tinyalsa.** The fix was moving the backend to alsa-lib (trap 10).

Changes made along the way that were kept because they're better practice,
although they weren't the fix:
- the matched kernel/firmware pair (trap 8)
- `enable_headphones=1` (trap 13)
- the end-of-run audio summary and the test tone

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

Music:

- [ ] The title screen plays its music; demos and levels change song
- [ ] Music keeps time through level loads and the melt (no stutter)
- [ ] The Music Volume slider works (0 = silent), and survives a restart
- [ ] Pause (Pause key) freezes the music, unpausing continues it
- [ ] Effects and music together don't distort at default volumes
- [ ] A soundfont added to `SoundFonts/` is picked up (boot log line
      `music: soundfont ...`, on screen after quitting DOOM)

Boot menu (loader):

- [x] Boots to the menu (fade-in), skull blinks, cursor sounds
- [x] WADs lists the card's WADs; Enter starts the game with the usual
      settings (60 FPS, music, controls); DOOM II verified too
- [x] Quitting DOOM returns to the menu
- [x] Options shows Video / Audio / Bindings; Enter there gives the "no" grunt
- [x] Backspace goes back up; no console text flashes between menu and game
- [x] No stray pixels in the menu words; quitting never aborts (trap 17)
- [ ] WAD list: "." "_" "-" sit on the line (HUD font patch offsets)
- [x] Options: Video/Audio/Bindings pages work
- [ ] A change is in effect in the very next game (trap 18), and survives
      a reboot
- [x] Reverb amount 50% by ear (the user's listening test); Enter no longer
      changes stepped values (music level, reverb amount), only Left/Right
- [ ] Sigil: `SIGIL_COMPAT.WAD` starts on `DOOM.WAD` and plays episode 3
- [ ] Without `DOOM.WAD`, choosing it shows the "needs the full DOOM" notice

## Roadmap

See "Next session: start here" for the plan to v1.0.0 and Epic 2.
