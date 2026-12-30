# Raspberry DOOM: roadmap to v2.0.0

Planned with the user after v1.1.0. Each minor release is one vetted
feature group; patches fix bugs and small things; v2.0.0 is LAN
multiplayer. Every release follows the same finish (see "Every release"
at the end).

Versioning: **x.y.Z** bug fixes and small changes, **x.Y.0** a feature
group, **X.0.0** a milestone.

| Version | Theme |
|---|---|
| v1.2.0 | Stats overlay |
| v1.3.0 | Smooth motion at 60 Hz (+ multi-core scaler) |
| v1.4.0 | Hi-res rendering |
| v1.5.0 | Launcher upgrades (menu revamp) |
| v1.6.0 | Add-ons: Sigil II, UMAPINFO, DEHACKED, limit-removing maps, mod folders (released; first Pi 5 image) |
| v1.7.0 | Boom compatibility (in progress) |
| v1.8.0 | Hardening: optimisations, loose ends |
| **v2.0.0** | **LAN multiplayer** |

After v2.0.0: gamepad support; two keys per action; multiplayer
improvements (see v2.0.0). Every release ships two images, Pi 4 and
Pi 5 (the Pi 5's verified by the user with v1.6.0). Back burner: the
Touch Display 2 on the Pi 5. Patches
whenever convenient: see "v1.x.y" below.

---

## v1.2.0: Stats overlay

*Built on `claude/v1.2-stats-*`: the panel in the user's own 5x5 font
(+ a degree sign, a rebuilt %), 3x square screen pixels, top right of the
image, 62.5% black backdrop, grey labels / white values / yellow and red
warnings; GAME (DOOM's thread's exact CPU share) and CORES; "simple" is
FPS / FRAME / GAME / TEMP in DOOM's HUD font. The launcher runs DOOM with
the "performance" CPU governor. Throttle flags via /dev/vcio; core load
from measured idle time (tick-sampled busy time aliased with vsync).*

*Measured on the Pi 4 at 1080p, SIGIL E5M1's first big room (user):
RENDER 1.4 ms; SCALE 7.9 ms in 4:3 (filtered 1440x1080), 4.7 ms in square
(integer 1600x1000); GAME 56% / 37%. So writing ~1.5 M pixels into the
(uncached, write-combined) scanout buffer costs ~4.5 ms and the area
filter ~3.3 ms; rendering is cheap. The verbose panel's blend cost ~1.8 ms
(divisions per pixel): replaced by a 3/8 SWAR fast path (~4-5x faster).*

**Goal**: see how the game and the Pi are doing while playing, at three
levels. It also gives the hard numbers that hi-res (now v1.4.0) depends on.

**Work**
1. *Timing inside the engine*: frame time (average, worst of the last
   second), split into game logic, rendering, scaling and waiting for
   vsync (monotonic clock around each stage; no cost when off).
2. *System readings* (Linux files, read about once a second, never per
   frame):
   - CPU temperature: `/sys/class/thermal/thermal_zone0/temp`
   - throttling and under-voltage, now and since boot: the firmware's
     `get_throttled` (sysfs on the Pi kernel: path to verify on the Pi;
     fallback: the firmware mailbox via `/dev/vcio`)
   - CPU clock: `/sys/devices/system/cpu/cpu*/cpufreq/scaling_cur_freq`
   - CPU load per core: `/proc/stat` deltas
   - RAM: `/proc/meminfo` (MemTotal, MemAvailable)
3. *Audio*: FluidSynth's load as the audio thread's CPU time per second
   of audio (`CLOCK_THREAD_CPUTIME_ID` around the synth call), the
   mixer's underrun count.
4. *Drawing*: a small panel in the HUD font, top right (where the FPS
   counter is), drawn after the game frame so it never affects the
   game; colour cues (yellow/red) for warm CPU, throttling, dropped
   frames.
5. *Settings*: Options > Video "FPS counter: on/off" becomes "Stats:
   off / simple / verbose" (`RDOOM_STATS`; the old `RDOOM_SHOW_FPS=1`
   maps to simple).
6. *Logging (verbose only)*: one summary line every 10 s to
   `/tmp/rdoom.log`, for comparing builds over SSH on development images.

**Proposed levels** (to confirm):
- *Simple*, one line: `60 FPS  16.7 ms  52°C` plus a warning sign when
  throttled or under-voltage.
- *Verbose*, a small panel: FPS and frame time (avg / worst), time per
  stage (logic / render / scale / vsync wait), CPU clock, load per core,
  temperature, throttle flags, RAM used, music synth load, audio
  underruns.

**Decided**: top right, where the FPS counter is (in-game messages use
the top left: the two balance each other).
In-game only: the boot menu doesn't show stats (the numbers matter when
the engine is pushed, not in the menu).

**Risks**: very small. Reading sysfs once a second is cheap; the panel
is a few hundred pixels.

**Tests**: unit tests for the parsers (`/proc/stat`, `meminfo`,
throttle bits) on captured samples; host-regress renders a frame with
each level (PPM) and checks the demos still sync. On the Pi: readings
make sense under load (warm it up with SIGIL).

**Done when**: all three levels work on the Pi, numbers check out
against `vcgencmd`/`top` on a development image, the docs list what
each number means.

---

## v1.3.0: Smooth motion at 60 Hz

*Released 2026-12-07 (tag on `49b724b`, #12). Built on `claude/v1.3-smooth`: scaling in up to 4 bands (game thread +
persistent helpers, output identical for any count, `RDOOM_SCALE_BANDS`,
HELPERS line in the stats); input read every frame and the view turned
by the mouse turning not yet run (last tic's mouse part shown whole,
pending ticcmds and the mouse still being collected added; off in demos
and while recording); mouse motion accumulated per ticcmd (it kept only
the last report); the melt drawn per frame with each column's drop
interpolated (classic: sleeps while waiting); scrolling walls drawn part
of the way through their texel; the automap follows the drawn player.
Host: 1080p 4:3 scaling 0.80 -> 0.41 ms with 4 bands. Pi 4 (user, 1080p
4:3, SIGIL E5M1's big room): SCALE 6.6 -> 3.2 ms, GAME 49% -> 28%,
HELPERS 3x 51% (of one core, spread over three), FRAME 16.7 / WORST
17.0 ms. Mouse tuned on the Pi: RDOOM_MOUSE_SHIFT 2 -> 1, sensitivity
default 6 -> 7. Also: sfx_stnmov one at a time (the loudest of a tic's
starts), as id's Linux i_sound.c did: stairs no longer start loud and
fade step by step. Stays stepped on purpose: light flicker, the automap's zoom
(per-tic multiply), the menu skull, the status bar face.*

**Goal**: everything that still moves at DOOM's 35 steps per second
moves at the display's 60.

**Work**
1. *Mouse turning every frame*. Today mouse movement is folded into
   the next tic's command (`G_BuildTiccmd`), so turning updates 35
   times a second. New: the view angle the renderer uses includes the
   mouse movement collected since the last tic, so the picture turns at
   60 Hz; the tic still gets exactly the same total turn as before.
   *Netplay-safe by design*: the game state (and lockstep in v2.0.0)
   only ever sees the per-tic command; the extra turning is drawing
   only, like the existing interpolation. Demos: unchanged.
2. *The screen melt at 60 FPS* (the stats show FPS dipping to 35 during
   every melt today). `wipe_ScreenWipe` advances once per tic
   (d_main.c); run it per frame with the column offsets interpolated
   between tic steps, keeping its timing (the same melt, just smooth).
3. *Scrolling walls* (line special 48: +1 texel per tic in
   `P_UpdateSpecials`). Draw them at the interpolated offset between
   the last two tics, like moving floors and things today.
4. *Multi-core scaler* (moved here from v1.2.0, the user's call: it's
   "60 Hz compliance" work, and it clears the way for hi-res). SCALE is
   7.9 ms a frame at 1080p on the Pi, on the game's core, while three
   cores sit near idle. Split each frame's scaling into horizontal bands
   done at once by the game thread and persistent helper threads (woken
   per frame, no thread start-up); measure 2/3/4 bands (the filter maths
   splits perfectly, the uncached memory writes may be bus-limited); the
   stats keep counting helper time honestly. Target: SCALE ~2.5-4 ms,
   GAME ~25-30% in SIGIL E5M1's big room.
5. While there: check every other per-tic visual for judder at 60 Hz
   (light flickers stay stepped on purpose: they're meant to flicker;
   the automap's movement and zoom; weapon bob; menu skull).

**Decided**: no new option. The existing frame-rate setting stays the
one switch: "Classic" is vanilla through and through (35 FPS, nothing
smoothed); "Smooth" turns on every 60 Hz improvement together (frame
interpolation, mouse turning, the melt, scrolling walls), keeping the
menu first-timer friendly.

**Risks**: mouse turning must never leak into game state (desync).
Covered by demo sync and the world-state fingerprint tests, plus a new
test that plays a recorded input sequence with smoothing on and off and
compares the game state.

**Tests**: demos sync; world state identical with and without
smoothing; frame captures of the melt (60 distinct frames per second);
a scrolling-wall test map frame by frame.

**Done when**: on the Pi, turning with the mouse, the melt and E1M1's
scrolling walls are visibly smooth; classic 35 FPS mode is unchanged; the
stats show the scaler spread over the cores (SCALE and GAME down).

---

## v1.4.0: Hi-res rendering

*Released 2026-12-08 (tag on `8eb200c`, #13). Moved ahead of the launcher upgrades (the user's call, 2026-12-08): all
the functionality goes in first, so the menu revamp (now v1.5.0) can
arrange every option at once, knowing which ones apply in which mode.*

*Built on `claude/v1.4-hires`: SCREENWIDTH/SCREENHEIGHT are run-time
(320x200, or 640x400 with RDOOM_HIRES in Smooth only); 2D keeps 320x200
coordinates and v_video.c draws it at 2x; visplanes 16-bit; light shift
+1 in hi-res; the weapon scales from 320; the melt runs on the 320x200
grid. 320x200 frames bit-identical to v1.3.0 (408 frames, 3 demos x 4
view sizes). Video > DETAIL: CLASSIC / HIGH 640X400 (greyed in Classic).
Pi 4, 1080p 4:3, SIGIL E5M1's big room (user): RENDER 1.5 -> 2.8 ms,
SCALE 3.4 -> 6.0 ms, GAME 29% -> 52%, HELPERS 3x 49% -> 94%, 60 FPS.
Found and fixed on the way: low detail crashed (R_DrawColumnLow doubled
dc_x per post), two table reads out of bounds (angles past 180 degrees,
the view's edge column); a level start's ~10 ms (one refresh, every
mode) left out of FPS/WORST; WADs read into the page cache at startup;
slime trails (split points projected onto their lines, every mode, the
user's call: the full-height lines in SIGIL); RDOOMBOOT read-only except
while a file is written (a pulled plug had left macOS unable to read a
fresh save). Hi-res scaling cost: left for v1.8.0 (hardening).*

**Goal**: the 3D view at 640x400 (twice the detail each way), with the
status bar, menus and text at 320x200 as now, like Crispy Doom's hi-res
mode; an Options toggle (classic / high).

**Work**
1. *Measure first* (with v1.2.0): render time per frame at 320x200 on
   the Pi in busy maps (SIGIL E5M1). Drawing scales with pixels: expect
   ~2.5-4x the render time at 640x400. Go / no-go and how far to go
   (e.g. 640x400 only, or also a 640x200 "horizontal only" middle step)
   decided on those numbers.
2. *Engine*: a separate view buffer size from the 320x200 screen:
   `SCREENWIDTH`/`SCREENHEIGHT` appear ~130 times, many of them meaning
   "the view" and others "the 320x200 screen"; split them. Renderer
   tables sized by the view (`viewangletox`, `xtoviewangle`,
   `screenheightarray`, `negonearray`, clipping arrays, `ylookup`,
   `columnofs`), the column and span drawers, sprite scaling and
   clipping, the sky, fuzz (spectre) effect, the player's weapon.
3. *Composition*: the 3D view drawn at 640x400, the status bar/HUD/
   menus at 320x200 scaled 2x into the same frame (or the scaler taking
   two layers). The scaler already takes any source size (640x400 on
   1920x1200 is 2.5x3, area-filtered; 1080p: 2.25x2.7).
4. *Interpolation and smoothing* (v1.3.0) keep working at the new size.
5. Option: Video > Detail: classic / high (`RDOOM_HIRES`), default
   decided from the measurements. Added to today's Options page as a
   plain entry; where it finally lives, and in which modes it's offered
   (e.g. not in Classic), is settled by the v1.5.0 menu revamp.

**Decided**: off by default ("classic" detail), the user's choice in
Options. The automap in hi-res: looked at while building this step, done
if it isn't much extra effort. (The boot menu's art stays 320x200: it's
id's 320x200 artwork.)

**Risks**: the biggest engine change on the roadmap. Demo sync must
hold (rendering only); every visual mode needs checking (automap,
intermission, finale, low detail mode, screen size steps).

**Tests**: demo sync at both resolutions; world fingerprint; frame
captures compared at 320x200 (bit-identical to v1.3.0 in classic
detail); ASan runs at 640x400; the limits stress map at 640x400.

**Done when**: hi-res holds 60 FPS on the Pi 4 in busy maps (or the
toggle's default and docs say honestly where it doesn't).

---

## v1.5.0: Launcher upgrades

*Released 2026-12-09 (tag on `9bf0145`, #14). Built on `claude/v1.5-launcher` (decided with the user, 2026-12-09):
Smooth-only options stay listed, greyed, with "(SMOOTH ONLY)"; a Controls
page (was Bindings) with always run, mouse novert (moved from Video) and
mouse speed (RDOOM_MOUSE_SHIFT x1/x2/x4) above every action's key and the
three mouse buttons (fire / strafe / forward / use / run / nothing) and a
reset; keys and buttons both bindable; a new soundfont's level starts at
0 dB. The engine's hard-wired keys (weapons 1-8, automap, screen size)
became .doomrc settings; doomkeys.c (shared) holds the key map, names and
actions; conflicts are per context (playing / automap). Also: doom1.wad
marked (SHAREWARE) in the WADs list (the user's addition).*
**Goal**: the boot menu does the last things that still need a text
editor.

**Work**
1. *Key rebinding* on the Bindings page:
   - each action shows its key(s); Enter, then press the new key;
     Backspace cancels; Delete clears; a "Reset to defaults" entry.
   - conflicts: a key already used elsewhere is moved (the other action
     shows "unbound") with a notice.
   - mouse buttons bindable too (fire, strafe, forward).
   - written to DOOM's own `rdoom/.doomrc` (only the key lines,
     atomically; DOOM rewrites the file on quit, so the loader and the
     game must agree: the loader reads it fresh each time).
   - keys DOOM can't use (Escape, F-keys it reserves) are refused.
2. *Music volume per soundfont*:
   - the Audio page's Music level is remembered for each soundfont;
     choosing a soundfont brings back its level.
   - stored apart from `settings.env` (file names aren't shell
     variable names): `rdoom/soundfont-levels.txt`, one
     `<file name> <dB>` per line, written atomically. The launcher
     passes the level for the chosen soundfont as `RDOOM_MUSIC_GAIN`.
   - "Auto" (the first user soundfont) uses that soundfont's level.
3. *Arrange the menu by mode*: with every feature in place (hi-res
   included), decide which options each mode offers and where they
   live. Example to settle: hi-res not offered in Classic (vanilla
   throughout). Options that don't apply are hidden or greyed with a
   reason, never silently ignored.
4. Small polish found on the way (to be listed when we get there).

**Decided**: one key per action, as DOOM has it (two keys per action:
after v2.0.0).
Scope: every gameplay input is rebindable, so unconventional layouts
and non-standard keyboards are fully supported. Vanilla's `.doomrc` only
covers movement, turning, strafing, fire, use, run, the strafe modifier
and mouse buttons; the engine also hard-codes some gameplay keys, which
v1.5.0 turns into `.doomrc` settings (today's key as the default):
the weapon keys 1-7, the automap key (Tab) and the automap's own keys
(follow, zoom in/out, full map, marks, grid), the screen-size keys
(- / =). Menu navigation keys
(the boot menu's and DOOM's own menu keys: arrows, Enter, Backspace,
Escape) and the F-key shortcuts (help, save, load, quit...) stay fixed,
so nobody can lock themselves out of the menus.

**Risks**: `.doomrc` ownership (game vs. loader) — must not lose a
binding when DOOM rewrites the file at quit. Tests cover the round trip.

**Tests**: scripted loader sessions (rebind, conflict, reset); the
`.doomrc` round trip through a real DOOM run (launcher-check style); a
per-soundfont level survives a soundfont switch and a reboot.

**Done when**: on the Pi, a rebind takes effect in the next game and
survives reboots; switching soundfonts brings back each one's level.

---

## v1.6.0: Add-ons (Sigil II, UMAPINFO, DEHACKED, limit-removing, mod folders)

**Goal**: community add-ons go on the card as downloaded (unzipped, one
folder each) and play; SIGIL II becomes episode 6 of The Ultimate Doom.

*Released (#15, #16, tag on `f3802e4`), with the first Pi 5 image.
Built on `claude/v1.6-addons`: all six work items done and checked on the
host against the user's set (kept in the scratchpad) on Freedoom 1/2
(free, BSD) as base games: Deus Vult MAP05 (blockmap rebuilt), Eternal
Doom (its own sprites and status bar), AV MAP20 with its fix and patch
(40 Text blocks), NUTS's 10,000 monsters, SIGIL II's full episode walk
(names, SKY6_ZD, music, secret exit, pars, pictures, story, CREDIT; the
Spider at 9000 HP in E6, 3000 in E3M8). Freedoom's IWADs carry a
DEHACKED lump of their own (their level names), now applied. SIGIL's
own UMAPINFO now drives episode 5 too: same data as the built-in table,
except that E5M8 shows its stats before the story text, as modern ports
do. Stand-in tests: tools/episode6 (under ASan), test_mods, a launcher
check for a folder add-on. On the Pi (user): SIGIL II E6M1 60 FPS at
both details (RENDER 2.9/4.3 ms, SCALE 3.5/5.7 ms); the user's mod
folders as uploaded; Deus Vult MAP05 30-48 FPS, logic-bound (empty
REJECT, for v1.8.0). Found in testing and fixed: IDCLEV in DOOM II
(linuxdoom's episode 0), saves losing targets/tracers (crash loading a
save mid-attack), far sprites past their picture, SIGIL II's menu entry
in SIGIL's lettering with rows as tall as their pictures; in review:
SIGIL II alone stopped at startup.*

**Planning pass** (the user's "top-10 smattering" of Doomworld
favourites, plus SIGIL II, analysed before coding; kept in the
scratchpad only): no total conversions; every `.exe` was a DOS
installer, launcher or patcher for the DOS game. What they need:

| Add-on | Needs |
|---|---|
| SIGIL II | episode 6, UMAPINFO, DEHACKED lump, add-on flats |
| Alien Vendetta (+ AV.DEH, AVMOVFIX.WAD) | limit-removing, .deh |
| Eternal Doom | limit-removing |
| Deus Vult | limit-removing (MAP05: 41,467 sidedefs, 188 KB blockmap) |
| UAC Dead (E1M8), NUTS | vanilla / limit-removing |
| Sky May Be | ships as a RAR self-extractor: unpack on a computer |
| Speed of Doom, Community Chest 2, Ancient Aliens | Boom (v1.7.0) |
| The Void | ZDoom only (Hexen-format map, DECORATE): not planned |

**Decided** (user):
1. Split: v1.6.0 is everything short of Boom; Boom compatibility is
   v1.7.0. v1.6.0's release notes say which kinds of community WADs
   won't work until then (Boom, MBF/MBF21) and which never will here
   (ZDoom/GZDoom-only, Hexen/UDMF maps).
2. No `.zip` reading: the user unzips on a computer, so they know what
   they are putting on the card. RAR and self-extracting `.exe`
   archives likewise.
3. The base game plays exactly as before: an add-on that only adds
   episodes (SIGIL II) has its DEHACKED changes apply in its own
   episodes only (SIGIL II's 9000-HP Spider Mastermind is E6M8's, not
   E3M8's).
4. Both Sigils at once: "DOOM + SIGIL + SIGIL II" (episodes 5 and 6).

**Work**
1. *Limit-removing maps*: map indices read unsigned (vertices,
   sidedefs, sectors, segs; 0xFFFF = no sidedef); blockmap offsets
   unsigned, and the blockmap rebuilt when it is missing or too big for
   16-bit offsets.
2. *Add-on flats and sprites*: every WAD's F_START..F_END and
   S_START..S_END (and FF_/SS_ variants) merged into one range, as
   limit-removing ports do (vanilla saw only the last WAD's: DeuSF.EXE
   existed for this); a replaced sprite wins over the original.
3. *DEHACKED / BEX*: the add-on's DEHACKED lump and a `.deh`/`.bex` next
   to it: Thing, Frame, Weapon, Ammo, Pointer, Sound, Sprite, Text, Misc,
   Cheat; BEX [STRINGS], [PARS], [CODEPTR] (vanilla code pointers only).
4. *UMAPINFO*: per map levelname, label, author, music, skytexture,
   next, nextsecret, partime, levelpic, enterpic, exitpic, intertext,
   intertextsecret, interbackdrop, intermusic, endpic, endgame,
   endbunny, endcast, nointermission, episode, bossaction (vanilla
   specials). Unknown keys ignored.
5. *Episode 6*: up to 6 episodes in the menu; SIGIL II's data (names,
   pars, secret exit, sky, music, intermission, ending) from its
   UMAPINFO; SIGIL (E5) keeps its built-in data.
6. *Loader, mod folders*: a folder under WADS is one add-on: its main
   WAD (most maps), small map-fix WADs (only maps, all replacing the
   main WAD's) loaded after it, a matching `.deh`/`.bex`; `.exe`,
   `.bat`, `.txt`, demos ignored; other WADs in the folder listed as
   their own entries. Entries that can't run are greyed with the
   reason: NEEDS BOOM (V1.7.0), ZDOOM ONLY, UNPACK ON A COMPUTER.

**Tests**: DEHACKED and UMAPINFO parser tests (malformed input, ASan);
every analysed add-on loads its first map and a few tics headless;
SIGIL II's E6M1 through the episode menu; base-game demos unchanged
with SIGIL II loaded; Deus Vult MAP05 loads.

**Done when**: SIGIL and SIGIL II play start to finish on the Pi with
their own names, music, skies, intermissions and endings; AV, Eternal
and Deus Vult play from folders dropped in as downloaded.

---

## v1.7.0: Boom compatibility

**Goal**: the Boom-format add-ons most of today's community maps use
(Speed of Doom, Community Chest 2, Ancient Aliens in the user's set).

*Released as v1.7.0 (#17, `f6bbba1`), for the Pi 4 and the Pi 5;
verified on a Pi 4 by the user.* The approach: PrBoom+'s special-effects code (`p_spec.c`,
`p_floor.c`, `p_ceilng.c`, `p_doors.c`, `p_plats.c`, `p_lights.c`,
`p_switch.c`, `p_telept.c`, `p_genlin.c`), ported whole: it keeps the
original rules and Boom's behind a compatibility level, and its original
rules play vanilla demos in sync. Two levels here (`p_boom.h`): a game
whose add-ons hold Boom maps (line types past 141, Boom sector bits or
thing flags; `P_DetectBoom`) gets Boom 2.02's rules, any other game the
original's. Vanilla demos always play by the original rules.

Done:
1. Extended nodes: DeePBSP, ZDoom's XNOD and ZNOD (zlib); GL-only nodes
   refused with a message (the loader marks them ZDOOM ONLY).
2. Generalized and numbered Boom line types, Boom's separate floor /
   ceiling / lighting movers, sector flag bits (damage, secret, friction,
   push), scrollers (all of them, vanilla's 48 included: interpolated in
   Smooth), Boom 2.02's friction, pushers and MT_PUSH/MT_PULL, silent
   and line teleporters, elevators; sector touch lists (Boom rules only).
3. Drawing: fake floors and ceilings (242) with C_START/C_END colormaps,
   sprites clipped at them; light from other sectors (213, 261); scrolling
   flats; sky transfers (271, 272); translucent middle textures (260,
   TRANMAP or one made from the palette) and TRANSLUCENT things; tall
   textures and skies at their own height; multi-patch see-through
   textures; patches checked before use.
4. ANIMATED and SWITCHES lumps (the original tables built in); Boom's
   thing flags; MUSINFO; UMAPINFO music for DOOM II maps too.
5. Savegames version 5 (4 in the development images): Boom's thinkers
   and fields, the random state, the Revenant tracer's phase, MUSINFO's
   track;
   version 3 saves (v1.1-v1.6) still load (the same game as in v1.6).
6. Loader: Boom maps and extended nodes play (no tag); NEEDS MBF21 for a
   COMPLVL lump asking for it.
7. Boom-format demos (2.00-2.02) play, on the title screen too (header,
   Boom's seeded random numbers, 4-bit weapons, the out-of-ammo switch
   carried in the demo; the header's options: monsters remembering,
   friction, pushers, recoil, bobbing; 2.00/2.01's own rules). Not:
   Boom's "demo insurance" (a random stream per kind of roll: a warning),
   and recording a Boom game (-record says so and doesn't record).

Checked (host): the shareware demos as before; all 8 Freedoom demos and
the 6 Boom demos in Ancient Aliens and Speed of Doom identical tic for
tic to dsda-doom 0.27.5 (world state once a second, `RDOOM_STATEHASH`;
per-tic dumps and random-number callers to find a first difference).
Fixes found that way: Boom's Lost Soul spawn checks, Arch-Vile corpse
size, the out-of-ammo switch, monsters remembering their last enemy, and
one older than Boom: DOOM/DOOM II v1.9 Lost Souls don't bounce off floors
(the 1.10 source made them; Ultimate/Final DOOM do). Every
map of the three WADs (97) runs 700 tics under ASan/UBSan (fixes found
that way: textures read past a patch, flats taken for patches, a line
without a front side, the viewer exactly on a vertex, MAP33's name, zone
48MB for Ancient Aliens MAP29); saves on five Boom maps reload exactly;
`tools/boom/boomtest.py` (a Boom test map and demo) in host-regress.

Not yet (later releases):
- MBF (code pointers, friends/dogs, MBF's DEHACKED extensions) and MBF21.
- ZDoom's MAPINFO (Speed of Doom and Ancient Aliens carry one: level
  names come from their DEHACKED instead; Speed of Doom's MAP33 isn't
  reachable).

---

---

## v2.0.0: LAN multiplayer

**Released 2026-12-26** (`2986ba4`, #20), Pi 4 and Pi 5.

**Goal**: two Pis connected by Ethernet (to each other or through a
switch/router) play DOOM together: deathmatch or co-op, chosen in the
menu, no typing.

**The lobby lives in the boot menu** (discussed with the user during
v1.5.0; v1.5.0 adds the main menu's Multiplayer item with a "coming in
v2.0.0" page, everything else is v2.0.0). DOOM has no lobby: vanilla
netplay is set up from the command line, so the launcher gets every Pi
to agree, then starts DOOM on each with matching arguments. Planned flow:
1. Main menu: WADs (perhaps renamed Single player then) / Multiplayer /
   Options. Entering Multiplayer brings Ethernet up (it stays off
   otherwise).
2. Host or Join. The host picks the game (IWAD + add-on), co-op or
   deathmatch, skill, starting map and the lobby style (Free / All
   Classic / All Smooth), and announces it on the LAN.
3. Join lists the games found; WADs are checked by checksum, not name,
   with a plain message when they differ.
4. The lobby: players, each one's mode, ready; the host starts.
5. Every launcher starts DOOM at once; after the game everyone returns
   to the lobby.

Note from v1.5.0's review: the Controls page lets any letter be bound,
including DOOM's netgame chat key (T) and cheat letters; in v2.0.0 make
the chat key a setting too (or reserve it) so a binding can't open chat.
(Done: see "In the game" below.)

**Work**
1. *Networking on the image*: the release image has no network today.
   Bring Ethernet up only for multiplayer (or at boot, quietly): a
   direct cable works (the Pi 4's Gigabit port auto-crosses); addresses
   by DHCP when a router is there, else link-local (`169.254.x.x`,
   BusyBox `zcip`). No other services, nothing listening except DOOM.
2. *The engine's network code* (`i_net.c`, id's UDP lockstep, 348
   lines from 1993): 64-bit and endian clean-up, modern sockets, bind
   to the Ethernet interface, timeouts instead of hangs, readable
   errors.
3. *Finding each other*: a small LAN "lobby": the host broadcasts a
   beacon (game, WADs, mode, skill, map); the menu lists hosts found;
   join with Enter. No IP addresses for the user to type.
4. *Agreeing on the game*: lockstep needs identical WADs and settings
   on both boards: compare WAD hashes (IWAD + add-on) before starting
   and say clearly what's missing ("the other Pi doesn't have
   SIGIL.WAD"); the host's options win (mode, skill, map, monsters,
   respawn, time/frag limit).
5. *Menu flow*: Multiplayer > Host (choose WAD, mode, skill, map) /
   Join (list of hosts); a waiting screen with the other player's
   name/board; cancel at any time.
6. *In the game*: what happens when a player quits or the cable is
   pulled (back to the menu with a message, not a hang); saving
   disabled or handled as vanilla does; chat keys; per-player colours.
7. *Interaction with earlier work*: interpolation and the v1.3.0 mouse
   smoothing are drawing-only (no desync by design); hi-res is per
   board (rendering isn't shared); stats overlay shows ping and
   retransmits.

**Done so far**

*The engine's network play* (work item 2, `d_lan.c`): id's driver
replaced, its rules kept. Lockstep as ever, but the host (player 1)
collects everyone's ticcmds for a tic and sends out the complete set;
all play exactly the sets, who's in the game included, so a player
leaves at the same tic everywhere (id's peers each decided for
themselves, and with 3 or 4 players the worlds could part). The host
leaving ends the game: everyone goes back to the lobby, with a message.
- `-lanhost <players>` / `-lanjoin <address> <player>`, `-lanport`,
  `-lansession`: what the lobby will start DOOM with. The host's skill,
  map, mode and options go to everyone (all episodes: id's start packet
  had two bits for it); different WADs or rules are refused.
- Packets checked (length, checksum, session) before use; everything not
  acknowledged goes in each, so a lost one costs milliseconds. Fuzzed
  under ASan: 225,000 bad packets, no complaint.
- A client's clock runs just far enough ahead of the host's for its
  ticcmds to arrive in time, and the wait for the screen keeps the
  network going (`rv_set_idle`): its view is drawn ~4 ms behind (32 ms
  before that).
- A word five times a second from a thread, so a big map loading isn't
  taken for a pulled cable: 5 s of silence and the player is out.
- 16 bits of the whole world with every ticcmd: out of step is noticed
  within 12 tics and the game ends, saying so.
- Found by the tests: respawning at a deathmatch start facing 180
  degrees or more read outside the sine tables (1993; a crash on 64-bit).
- Tests: `scripts/lan-test.py` (2 to 4 players, Smooth and Classic mixed,
  10% loss with delays, leaving, a dead cable, the host gone, a late
  start), the world compared every tic; soaks of a timed 4-player
  deathmatch and Eviternity II co-op; the Pi's ARM build (under qemu)
  and the PC's in one game: the same world.

*The lobby* (work items 3 to 5, `src/loader/lan.c` the talking,
`lobby.c` the screens): Multiplayer > Host Game (a WAD, its settings,
the lobby) or Find Game (the games heard; "Join" can't be written: DOOM's
menu lettering has no J).
- The host calls its game out once a second; a player says who and how it
  is, the host answers with the whole lobby, both several times a second.
  Nothing is said only once, so lost packets don't matter. UDP 5030 (the
  call) and one port of the system's choosing; DOOM's own is 5029.
- Everything is matched by what's in the file (size and a 64-bit
  signature; over 32 MB, samples of it), whatever its name: IWAD, add-on,
  its fix WADs, its DeHackEd patch. "YOU DON'T HAVE X" and "YOUR X ISN'T
  THE SAME AS THE HOST'S" say which. Another Raspberry DOOM version is
  refused.
- Maps offered are those with places for the players (two co-op starts,
  four deathmatch starts).
- After the game everyone is back in the same lobby, the reason on
  screen; the settings are kept, the host can change them or the WAD.
  Changing anything makes everyone unready.
- Each match has its own number, so nothing late from the last one can
  touch the next.

*The network* (work item 1, `/usr/sbin/rdoom-net`): up on entering
Multiplayer, down on leaving it; a link-local address always (BusyBox
`zcip`), the router's too when there is one; no route out, no DNS.

- Tests: `scripts/lobby-test.py` (menus with scripted keys and real
  DOOMs: agree, play, back, play again; 2 and 4 players; the refusals).
  The launcher, network script and BusyBox tried in network namespaces,
  on a virtual cable and on a switch with a DHCP server. The lobby fuzzed
  under ASan.

**Decided**: up to 4 players (DOOM's maximum). v2.0.0 does the simplest
safe network setup (Ethernet up only for multiplayer); player names and
network options come in a later "multiplayer improvements" minor release
after v2.0.0. So does the host handing the game over when it leaves
with others still playing (user, 2026-12-22): in v2.0.0 that ends it.

**Decided** (fairness): three lobby styles, the host's choice: *Free*
(each player picks Classic or Smooth), *All Classic*, *All Smooth*. The
lobby shows each player's mode; a locked style is part of the game's
setup, like skill. Input is already identical either way: lockstep runs
35 ticcmds a second for everyone, Smooth's extra frames are drawing only,
and the mouse adds up to the same turn per tic in both modes. What
differs is only feedback (Smooth shows your own turning sooner; it draws
the world ~half a tic behind).

**Risks**: lockstep desyncs (any non-deterministic code path: the
interpolation and smoothing must stay out of game state; tests compare
two instances' state every tic); packet loss on Wi-Fi isn't an issue
(Ethernet only).

**Tests**: two instances on one machine over loopback, scripted inputs,
game state compared every tic; packet loss and delay injected (`tc
netem` on the host); a full match on two Pis.

**Done when**: two Pis find each other, start a deathmatch and a co-op
game from the menu, play a full level without desync, and both get back
to the menu cleanly when one quits or the cable is pulled.

**In the game** (done 2026-12-22):
- "BROWN LEFT THE GAME" with chat's sound, whatever "messages" is set to;
  "WAITING FOR INDIGO" once a wait passes 0.7 s, on every machine; the
  same on a black screen while the others load, where Escape leaves (the
  others are told).
- CHAT on the Controls page (`key_chat`, T). With 3 or 4 players DOOM
  also opens chat to one player with their colour's letter (G, I, B, R):
  not when that key plays the game. An older .doomrc that already uses T
  keeps it, and CHAT starts unbound.
- Verbose stats: PING (there and back; the host's: its slowest player's)
  and RESENT, packets sent again a second.
- No saving in a network game: id's saved on every machine at once, over
  whatever each player had in that slot, and it can't be loaded back.
- id's chat bugs: `if (french)` was always true (a constant), so W typed
  Z and a comma a semicolon, and finishing a co-op level would have
  stopped DOOM (it asked for WIOBJ, artwork only the French WAD has);
  Escape in chat also opened the menu; a message given up half way stuck
  to the front of the next one on the other machines.

**First match on two Pis** (2026-12-25, the user's Pi 4 hosting, direct
cable): worked first time. Pi 4: High detail at 1920x1200 without the
buffer, 60 FPS, PING 0.2 MS, RESENT 0/S; the other Pi left with the host.
- A slowdown in the first second or two of a match: not in the stats, nor
  in host tests; left alone (the user's call).
- Second test (2026-12-25): the cable pulled (the other Pi left cleanly)
  and co-op level changes: both fine.
- The menus' tall F ("Find Game"): made from id's E and P (`make_f`).
- **Fixed**: moving past greyed-out rows on the setup page played the
  move sound for each one at once (louder). DOOM's own menu did the same
  at the spacers under its sliders (Options, Sound Volume).

**Review before the merge** (2026-12-26): the whole diff read; nothing to
fix. The engine's packets fuzzed again since the ping went in (161,000
bad but signed packets, both sides, ASan/UBSan: clean).

**Add-on episodes keep to themselves** (2026-12-25; the user saw it:
imps' fireballs in E1M1 looked different with SIGIL + SIGIL II loaded).
A WAD that only adds episodes (5 and up) now changes only those:
- Rules, worked out per episode (`P_DetectBoom`, `P_UseGameRules`).
  v1.9.0 took any OPTIONS lump as asking for MBF's rules, for the whole
  game; SIGIL II's says only `comp_dropoff 1` (tells MBF ports to keep to
  the original there). So with it loaded, every episode had MBF's
  see-through fireballs, puffs and fog, monster behaviour and physics.
  An OPTIONS lump alone now counts only if it changes one of MBF's own
  options. SIGIL II itself plays by the original rules too.
- Textures (`R_SetEpisodeTextures`). SIGIL II makes BIGDOOR1, BIGDOOR6,
  BIGDOOR7 and GRAYPOIS taller for its maps; about 80 walls in episodes 1
  to 4 were drawn shifted (UAC doors without their tops).
- DEHACKED already was (v1.6.0). Its ANIMATED and SWITCHES tables match
  the original's but for its own additions.
- Left alone: pictures and music an add-on replaces under the original's
  names (both SIGILs: title, credits, help, demos, D_INTRO, D_INTER).
- `tools/episode6/leaktest.py` and host-regress: E1M1 plays and looks the
  same, tic by tic, with an add-on that asks for all of it.

Loose ends tied up on the way (v2.0.0 is the major version: the user's
call to gather the deep technical fixes here):

- **Done** (from the web build, approved by ear there by the user): the
  bundled TimGM6mb balanced against the SC-55 v1.2b the game was tuned
  with (`src/platform/sflevel.h`). Its music level starts at -4 dB (the
  boot menu shows it; a level already chosen is kept; rdoom.env's
  RDOOM_MUSIC_GAIN ships empty): song by song the two differ either way
  (-7 to +10 LU over Ultimate DOOM's 32 songs, musrender), but its
  loudest passages ran 3.6 dB above the SC-55's. And its reverb: the
  SC-55 builds a 50% send into nearly every instrument, TimGM6mb ~9%, so
  for it the CC 91 reverb modulator reaches 150% (~56% at CC 40, as the
  SC-55). Loudest passages after both: -8.8 LUFS against -8.7. An
  upgraded card kept the old 0 dB (every version had written it down as if
  chosen; the user heard it): raised to the new default once, by a mark in
  soundfont-levels.txt.
- **Done**: rdoom-sight's release downloads. v1.9.0 got none: GitHub
  found no Apple Silicon runner for the macOS job ("not acquired",
  cancelled after 15 minutes), and the one step that attached all three
  needed every platform. Now each platform attaches its own as soon as
  it's built and checked; macOS builds on Apple Silicon and Intel
  runners at once (the same universal program; the first attaches it);
  "Run workflow" with a tag builds that release's code and attaches its
  downloads (v1.9.0's were added that way). Actions moved to their
  Node 24 versions (the "Node.js 20 is deprecated" warnings).
- **Done**: `scripts/release.sh` rebuilds dosfstools from scratch and
  refuses an image without mkfs.fat, fsck.fat, rdoom-datapart, rdoom-data
  or rdoom (v1.9.0's first release build lacked mkfs.fat: its build
  folder predated the defconfig change; caught before shipping).

---

## v1.8.0: Hardening

**Outcome** (released; Pi 4 and Pi 5). The benchmark is met: the user
ran through Deus Vult MAP05's giant room in High detail with buffered
scaling (god mode, Pi 4, 1920x1200) without a single dip below 60 FPS.
What did it, measured on the Pi from verbose-panel photos:
- **Sight tables** (1, below) for maps that ship without a REJECT: the
  giant room from 30 to 60 FPS in Classic; built from the boot menu
  ("build tables?", progress bars, resumable) or on a computer with
  **rdoom-sight** (tools/rdoom-sight: macOS universal and Linux, built
  and checked by CI; Ancient Aliens' 32 tables in 41:40 on a 2019
  MacBook Pro against about 8 hours on a Pi 4). The tables are the same
  bytes on every CPU (no fused multiply-adds in the builder), checked on
  the Pi's ARM build, x86, both halves of the Mac program, and a user's
  Intel Mac (93 tables, 8 games).
- **Buffered scaling** (Video page, High only): each frame scaled on the
  spare cores while the next is drawn. The heaviest spot measured (a
  save stuck in DV MAP05's fights) from 30 FPS to 58 at 1920x1200;
  what's left there is DOOM's own drawing (RENDER 14 ms, GAME 100%).
- **The scaler** in one pass (24% faster), **sprites** clipped against
  only the walls near them (stuck save RENDER 12.9 to 10.5 ms), and
  precaching of everything a map can show.
- **Found on the way**: P_DivlineSide's horizontal-partition slip (a
  built table isn't trusted for such lookers); Boom's fake floors block
  sight; and DOOM's tall-wall overflow (`R_DrawColumn: 31518 to 31553`,
  jumping into DV MAP05's deep pit in High detail): clip rows past 16
  bits wrapped; now capped, checked by RDOOM_VIEWSWEEP (444,936 views of
  MAP05, both details).
- **Also**: the Video page says NORMAL/HIGH and explains each option;
  the stats panel's video lines (monitor from its EDID, mode, scale,
  present); a new raspberry badge.

Moved on: items 4 (the ThreadSanitizer report: not seen again), 5 (slime
trails at shared points) and 6 (Boom demo insurance, Boom-format
recording) go to v1.9.0 or a patch; the builder could still be faster
for huge maps (see the 32-thread benchmark under v1.9.0).

**Goal**: before LAN play (after Boom, so it covers that code too), every optimisation and loose end tied up, so
both Pis have the best chance (the user's plan, during v1.4.0).

**Benchmark** (the user's, after v1.7.0): **Deus Vult MAP05's giant room
at a steady 60 FPS in High detail on a Pi 4.** Whether the hardware
allows it is to be seen; every change is built to get as close as it
can. Measured on the Pi by the user's photos with the verbose stats in
view (hard numbers, not feel), and on the host by the same scene before
and after each change. A second scene: Ancient Aliens' DEMO2 (MAP15, the
title screen), which dips into the 50s in its big fights at High detail
(v1.7.0). Not a target: NUTS.WAD (about 10,000 monsters in one arena).

**Work** (collected as we go)
1. **A REJECT table built for maps that ship without one, kept on the
   card** (the user's choice: build once, use many). Deus Vult MAP05
   (2,229 sectors, 7,711 things) and all of Ancient Aliens' maps ship an
   empty table, so every idle monster's sight check walks the BSP
   (P_CheckSight: 60% of MAP05's game logic; on the Pi, v1.6.0: 48 FPS in
   its big room at classic detail, 30 at high, GAME 64-72%).
   - The table only says "these two sectors can never see each other"
     (a sight check then answers no at once); it must be conservative:
     never reject a pair that a real line of sight joins. Then every
     sight check answers as today and demos stay exact (checked against
     dsda-doom as in v1.7.0).
   - Built from the map's geometry (sector-to-sector visibility through
     two-sided lines), on the first visit, in the background: until it is
     ready, sight checks work as now, so there's no hitch at the start.
   - Saved on RDOOMBOOT (`rdoom/cache/`, the same safe-write path as
     saves), keyed by a hash of the map's geometry lumps, so an edited or
     different map never uses a stale table. Later visits load it at once.
   - Only for maps whose REJECT is empty or too short; a map's own table
     is used as it is (some maps rely on theirs for effects).
   - **Measured** (user, Pi 4, first v1.8 dev image): Deus Vult MAP05's
     start area went from the 40s to a solid 60 FPS in High detail once
     the table was built; the giant room holds 60 in Classic (it was 30)
     and is just short in High (RENDER 9.2 + SCALE 6.7 ms: see 2). The
     build took about 15-20 minutes on 2 cores, starving the scaler's
     helpers meanwhile (30 FPS, SCALE 12.3 ms): run it at the lowest
     priority, or before play (below). The host builds MAP05 in about 2
     minutes on 4 cores; the builder itself still wants speeding up for
     add-ons with many big maps.
   - **Checked** (host, `RDOOM_REJECT=force` builds over a map's own
     table, `RDOOM_REJECTCHECK=1` traces every rejection): 222 of the 223
     sweep maps and all seven IWAD demos, no wrong rejection (void.wad is
     ZDoom-only). The sweep found one real case, fixed: DOOM's
     `P_DivlineSide` tests horizontal partitions with `x == node->y`, so a
     looker whose x equals a horizontal partition's y sees past walls on
     its side (Community Chest 2 MAP08 and MAP18). A built table is not
     consulted for such lookers. Second dev image: the build runs at idle
     priority (SCHED_IDLE) on 3 workers; precaching covers animation
     frames, switch partners and composite walls (nothing loads mid-play
     in MAP05's giant room).
   - Slowest host builds (4 threads, forced): Sunlust MAP28 1,150 s,
     Community Chest 2 MAP32 285 s, Deus Vult MAP05 183 s; most maps
     under 10 s.
   - **When to build** (the user's idea, to decide near the end): from the
     boot menu rather than during play. Pressing Enter on an add-on whose
     tables aren't built yet asks, in a dialog like the menu's others,
     whether to build them now: a one-time step per add-on, lengthy, but
     every map plays faster after it. The menu runs DOOM in a
     build-only mode (`rdoom -buildreject`: each map loaded, its table
     built on all four cores and saved, then quit) and shows progress
     (map 3 of 32). Nothing else runs meanwhile, so it's several times
     faster than building in the background during play.
2. Hi-res scaling cost (first step done: one pass, no 2.3 MB intermediate
   image, blends on packed linear colour, identical output, ~24% faster
   on the host; Pi numbers pending, at 1080p and on a 1920x1200 screen
   where Classic is whole-number 5x6 and High 2.5x3):
   SCALE 3.4 -> 6.0 ms in hi-res at 1080p (the
   640-wide source makes nearly every source pixel a filtered seam); 35%
   of the main thread in the DEMO2 profile. Candidates: precomputed seam
   mixes per weight, cheaper seams where the 2x source makes the filter's
   edges invisible, more of it on the other cores.
3. Busy scenes: R_DrawSprite 8% in the DEMO2 profile (hundreds of
   sprites, each clipped against every drawseg); then whatever the
   benchmark's profile shows next (rendering in High detail).
4. The intermittent ThreadSanitizer report (once in ~40 full runs,
   under load, during v1.4.0): stacks are printed now; chase it if seen.
5. E1M1-style slime trails at linedef-shared points (v1.4.0's fix moves
   only points no linedef uses; PrBoom+'s looser rule, with demo tests).
6. Boom loose ends left by v1.7.0's review (done: fake floors and
   ceilings block monster sight, killough 4/19/98, demos match dsda):
   Boom's "demo insurance"
   (needs a random stream per kind of roll, as PrBoom+'s classes), and
   recording Boom-format demos (-record refuses under Boom rules today).
7. Anything else the stats or testing turn up.

**Not in v1.8.0**: MBF and MBF21 support goes to v1.9.0 (the user has a
sketch of that release, the last before multiplayer; to be discussed as
v1.8.0 nears release).

## v1.9.0: MBF, MBF21, music and the whole card

**Goal** (the user's plan, after v1.8.0): the last release before LAN
play. MBF and MBF21 add-ons play; music in MP3 and OGG; DOOM: The Gallery
Experience as a native add-on; and polish.

1. **MBF and MBF21.** MBF's code pointers, friendly monsters and helper
   dogs, its DEHACKED extensions and thing flags; MBF21's thing and
   weapon flags, new code pointers and its DEHACKED fields (`COMPLVL`
   lump: today such WADs show NEEDS MBF21). Rules chosen per game as
   Boom's are (P_DetectBoom); demos checked against dsda-doom. Then a
   community WAD that uses them, to play-test (candidates: Eviternity
   and Valiant for MBF, Eviternity II for MBF21: confirmed by their
   `COMPLVL` lumps once the user has them).

   **Done** (engine, untested on the Pi): the tables grow (DEHEXTRA,
   DSDHacked); MBF's flags, code pointers, friends and helper dog (MBF's
   own AI, played under MBF's rules only), bouncers, touchy things,
   OPTIONS; MBF21's fields, arguments, 28 code pointers, flags as DOOM's
   per-type ways, groups, rippers, line flags, death sectors, weapon
   flags and ammo per shot. Rules: the `COMPLVL` lump, else what the
   add-on uses. Saves version 6. tools/mbf's test add-on in the suite.
   The loader's NEEDS MBF21 tag is gone. (Eviternity II, the user's first
   test: four fixes, v1.9 dev: a sprite's frames may have gaps (SP06: A,
   then E to S) as in today's ports; pictures wider than 320 (its 428-wide
   title, 1600-wide status bar) centred and cut, not refused; DeePBSP's
   subsectors are 6 bytes, not 8 (MAP24; the v1.7.0 test's converter had
   the same mistake); the zone sized from the RAM, 64 to 512 MB (MAP33's
   sight table alone is 50 MB). All 37 of its maps then load. Then a
   hall-of-mirrors on far-off scenery in MAP01: vanilla's SlopeDiv
   overflows past 8192 units, so R_CheckBBox and R_AddLine took parts of
   the map for off-screen; the renderer's angles now divide in 64 bits,
   the gameplay ones stay vanilla, so demos keep in sync. A double-render
   sweep of MAP01 (a view from every subsector, eight angles) then finds
   holes only from spots no player stands: Boom control sectors, closets,
   a hidden untextured trench, inside rock sculptures. Its vistas are
   slow on the Pi 4 (the user's MAP01 save: 30 fps, the drawing alone
   17.7 ms at 320x200): 4,300 wall pieces and 495 sprites in one view,
   all on one core, mostly the BSP walk (4.6 of 7 ms on a PC). The Pi 4
   now runs at 1.8 GHz where its chip allows (arm_boost=1, as Raspberry
   Pi OS does). The real cure, drawing on the idle cores, is a v1.10
   candidate.) Left out: MBF/MBF21 demos
   (not recorded, not checked against dsda-doom), MBF's torque (corpses
   sliding off ledges), `-dogs`, the beta emulation, MBF21's ledge-block
   and voodoo-scroller switches.
2. **rdoom-sight for Windows.** A native .exe: the tool's POSIX parts
   (the child DOOM it starts through fork/exec and a pipe, finding the
   card under drive letters instead of /Volumes) get Windows versions,
   built with mingw-w64 in the same CI workflow and checked by
   scripts/sight-check.sh for the same bytes as the Pi's. Then a true
   benchmark on the user's desktop (i9-14900K, 32 threads): Ancient
   Aliens' 32 tables against the 2019 MacBook Pro's 41:40 and the Pi
   4's ~8 hours.
   - **Done**: `make windows` (mingw-w64, static, posix threads); a
     small compatibility layer (src/platform/w32compat) for the engine's
     few POSIX calls; the child DOOM through CreateProcess and a pipe;
     cards found by drive letter; the PC kept awake while building. CI
     builds it on Linux and runs sight-check.sh on windows-latest (the
     same bytes as the Pi's); releases attach rdoom-sight-windows.zip.
     - **Benchmark** (the user, i9-14900K, Windows, v1.9 dev build, the
       card's two drives found by themselves): Ancient Aliens' 32 tables
       in **18:12** (2019 MacBook Pro: 41:40; the Pi 4: ~8 hours). The
       whole card (10 games, from both drives) in about 23 minutes. The
       longest single map 2:11 (MAP18).
     - The Pi used every table it built (no game offered to build them
       again): rdoom-sight on Windows done.
3. **Strafe turning** (the user, on a Pi 4, both details): moving and
   strafing while turning with the mouse shows small hiccups that
   keyboard-only movement doesn't.
   - **Done** (measured on the host with RDOOM_FAKEINPUT/RDOOM_VIEWLOG):
     the tic fraction is measured from the tic on screen (a frame could
     go back almost a tic); a height jump no longer stops a thing's
     movement across from being smoothed; the mouse is shared out between
     tics by time (a steady turn came as -472, -472, -232... per tic, now
     -400 +-8); the console player's path is drawn as a curve through the
     tics' positions. The path's bend from frame to frame: 1.11 -> 0.07
     degrees at ~100 deg/s of turning, 2.83 -> 0.15 at ~250.
   - **Still seen on the Pi** (the user, v1.8.0-3 test image: E1M3's toxic
     horseshoe, strafe-turning around the brown corner by the blue door):
     the whole frame jumps, only while the mouse turns, more with faster
     turns. On hold (not game-breaking). Most likely frame timing on the
     device (a frame shown a refresh late, or two in quick succession,
     which only turning makes visible): the host's simulated display is
     perfectly regular. To check when next playing: WORST in the verbose
     panel at the moment of a hiccup (about 33 ms = a missed refresh), and
     the same spot with buffered scaling off. Then measure presentation
     times on the device (the flip's timestamps, per frame).
   - **Found and fixed in v2.0.1**: not the display, the mouse (below).
4. **MP3 and OGG music** (minimp3, stb_vorbis: public domain), through
   the same mixer as MUS. SIGIL II's MP3 edition (Buckethead) then plays.
   - **Done** (the user: SIGIL II's MP3s play and sound right), at -7 dB
     by default (the user's call: 1 dB of headroom more than first
     tried). Ogg Opus too (libopusfile), for TGE's music.
5. **Parked (the user's call, after its geometry passes): for after
   v2.0.0.** The builder (tools/tge) and its engine support stay in the
   tree, unannounced; what's left is listed at the end of this item.
   **DOOM: The Gallery Experience** (SCUM DOG, GPL-3, a Construct 3
   game set in a remodelled E1M1), as a native add-on in the WADs list
   (not hidden: a fun thing on the side). Nothing of it is in this
   repository or the images: a **builder** (a desktop tool like
   rdoom-sight, macOS/Linux/Windows) fetches the game's repository at a
   pinned, checksummed version, takes DOOM's own graphics from the IWAD
   on the card, converts everything and writes the add-on to the card.
   Its features that Boom and MBF21 can't express are a "gallery mode"
   in our engine (our code), switched on by the WAD:
   - artwork cards (title, artist, date) when looking at a painting;
   - pickups with their messages (cash, wine, beer, hors d'oeuvres);
   - drinking and its effect, the gift shop, secrets, medals, the
     results screen, hand skins.
   The paintings keep their colours with the WAD's own palette.
   In stages, each tested before the next: geometry and music first;
   then the art (paintings, pickups, sprites at the right aspect); then
   the gallery mode. All of it in v1.9.0.
   - **Stage 1 done** (tools/tge, rdoom-tge in C): fetches TGE at a
     pinned commit with curl and checks each file it reads (SHA-256);
     the level (Construct 3 boxes) rasterized and traced into a DOOM map
     (343 sectors, 1940 lines, doors); its music re-wrapped from WebM to
     Ogg Opus (not re-encoded) with its header gain raised (TGE mixes
     quietly); `--iwad doom1.wad` makes a standalone IWAD with the
     shareware's basics. DOOM builds the nodes when a map has none
     (NanoBSP, MIT, since v1.9.0). CI fetches and builds it, and keeps
     nothing. Waiting on the user's first look on the Pi.
   - **Stage 2 mostly done**: a palette made for TGE's art (DOOM's
     graphics moved onto it); walls, floors, ceilings and sky from the
     faces TGE's level names; flats up to 1024x1024 (an engine change);
     the paintings, prints, maps and signs as see-through lines on the
     walls at their faces' sizes (35 of 36); the statues, merch and
     pickups as things with sprites (DEHEXTRA, a DEHACKED lump in the
     IWAD); the switch out as an exit; UMAPINFO names the level. After
     the user's first walk round (dev image): TGE's 41 mirrored boxes
     (a negative width or height) had covered no cells, so walls went
     missing and pictures hung in the air: now read as their unmirrored
     twins (all 36 pictures placed); one-to-eight-cell slivers (a third
     of the sectors, the wonky bits) joined to their neighbours; the art
     at its own shape: TGE (square pixels) stretched each picture to its
     face, DOOM shows its pixels 1.2 times as tall, so pictures are
     fitted inside their faces and sprites made as wide as their shapes
     want (rails and the switch still stretch). The artwork cards
     (stage 3) must show them 1.2 times as wide too. Then glass and
     doors: TGE's eight glass walls are blocking lines with its glass
     picture see-through (Boom's 260; the IWAD gets a COMPLVL lump,
     mbf21); every door was wallpaper (TGE's door pictures are sprites'
     images, which the wall lookup refused), now its picture stretched to
     its face; the wide doors have a window, so are a line of their own
     with the door as a masked middle texture, the glass pane in its
     window, and an engine special (8000, "see-through door": used from
     either side it stops blocking and slides up; its state is the
     line's flag and row offsets, which saves keep; drawn between tics,
     so it slides at 60 fps). Past the open-air edges, sky (border
     sectors of no height, E1M1's way) with TGE's mountains painted into
     it. The stepped edges, floors and walls alike: each chain's points
     are put back on the edges of TGE's boxes (the crossing of two near
     edges at a corner, else the near edge running their way) before
     straightening, so staircases and short chains come out straight
     (lines 2190 to 1145). Textures start where TGE's do: a square box's
     flat shifted to its corner (a copy per shift, patterned flats up to
     256 square only: the Egyptian room's ceiling lights), and each wall
     side's x offset carried on along its face. The user's saves (next
     pass): a sawtooth where two edges run side by side (points snap by
     their neighbours' vote now); heights at 2.1 DOOM units a TGE unit
     (across: 2), so DOOM's 24-unit step lets the player up what TGE does
     (nothing over 10: alcove counters and window sills no longer, drops
     still); TGE's collision boxes as invisible solid things (31: the
     statues', posts' and pots' footprints); each door one sector (its
     pieces, apart, kept it shut: DOOM opens a door to the lowest ceiling
     round it; the final door among them). Tried and taken out: open-air
     ceilings brought down to their neighbours' floors (to lose the tower
     over the courtyard's roofed doorway): DOOM cuts what's seen past a
     sky sector at its ceiling, so the views out of windows went flat.
     Then: a chain snaps only to the edges of boxes that shape what
     differs either side of it (a floor's edge was drawn to a ceiling
     box's crossing it: the graves' stage); windowed doors block until
     the player fits under them (8001 while rising). Left: the tower over
     the courtyard's doorway, rotated
     boxes' flats (DOOM's don't turn), walls' vertical alignment (TGE's
     z-tiling factor), TGE's title and menu art.
6. Moved to the v1.x patches (the user's call, to ship v1.9.0 and go on
   to v2.0.0): Boom loose ends (demo insurance, recording Boom-format
   demos); slime trails at linedef-shared points; the ThreadSanitizer
   report (v1.4.0), if seen again.
9. Small items: the credit band over other IWADs' title art; the two
   `-Wformat-truncation` warnings; the README restructure (practical and
   fun first, the v1.8.0 screenshots); the "build tables?" page's hint
   over the dimmed badge.
   - **Done**: the README: what it is, screenshots (the release notes'
     own, linked: none in the repository), highlights, quick start, then
     playing, hardware and, last, under the hood; and RDOOMDATA where
     the boot partition was still named for the user's files.
   - **Done**: the `-Wformat-truncation` warnings (five with today's
     GCC): paths that don't fit are skipped rather than cut short, and
     text cut on purpose says so. The credit band: cleared only on a
     title that has one (the shareware's: its first and last rows dark);
     on others the line goes over the art with a shadow. The "build
     tables?" hint: a long hint moves left, clear of the badge.
   - Also: maps without BSP nodes count as needing a sight table in the
     menu (DOOM builds their nodes, then their table, since v1.9.0).
10. **The whole card** (the user: a 32 GB card showed ~500 MB). The
    image's RDOOMBOOT is 512 MiB; the rest of the card was unused.
    - **Done**: on the first start, the rest of the card becomes a third
      partition, RDOOMDATA (FAT32, from 1 GiB to the card's end, any
      size up to the MBR's 2 TiB), with WADs/ and SoundFonts/ folders
      that the menu lists with RDOOMBOOT's. Re-writing the image onto the
      same card keeps it and its files. Tested on loop devices (first
      start, later starts, a re-written card keeping its files, both
      kinds of dirty flag) and cards of 2 GB to 4 TB (test_datapart).
      To try on the user's 32 GB (Pi 4) and 64 GB (Pi 5) cards.
    - The user: RDOOMDATA made as expected on the 32 GB card; its WADs,
      sight tables and saves found and used. A re-flash from Raspberry Pi
      Imager left it be (found again on the next start).
    - rdoom-sight finds the card's RDOOMDATA too, and writes there.
    - **All of the user's on RDOOMDATA** (the user's call): WADs,
      soundfonts, the menu's settings, saves, sight tables, the last game
      played, an rdoom.env of their own; RDOOMBOOT keeps only the system
      and the first game's needs (doom1.wad and the small soundfont, in its
      root; no WADs/ or SoundFonts/ folders). Upgrading = writing the newer
      image: RDOOMBOOT is rewritten, RDOOMDATA found again. New partitions
      stop 16 MiB before the card's end (Imager on a Mac zeroes its last
      MiB); one found again is made the size of its filesystem.
    - **Confirmed by the user** (v1.8.0-31, Pi 4, 32 GB card): a card
      wiped to nothing (macOS Disk Utility), the image written, RDOOMDATA
      made by the Pi; the user's data copied onto it and all found (saves,
      sight tables...); a sight table built on the Pi (TGE's); the image
      written again (Raspberry Pi Imager): all of it found again, the new
      table too. Not tried on hardware: a power cut while saving (the
      dirty check, tested on loop devices), a card under 1.1 GB.
    - **Confirmed on the Pi 5** (the user, v1.8.0-54, 64 GB card): the
      image written, RDOOMDATA made; the Pi 4 card's data (WADs, saves,
      sight tables) copied over and all found and used.

**The Pi 5, measured** (the user, v1.8.0-54, 1920x1200, High detail, 2.5x3
blended): Eviternity II's "FPS dip" save holds a locked 60 both direct
(render 7.4 ms, scale 4.9 ms, worst frame 17.9 ms, 43 °C) and buffered
(render 8.4 ms, scale 6.2 ms, worst 16.7 ms, 46 °C), the CPU at 2.4 GHz,
373 of 3,991 MB used. Ancient Aliens' demos, unbuffered: render at most
3.9 ms. Screen melts smooth in every video setting. Most of v1.3-v1.9's
speed work was for the Pi 4.

**Moved to v2.x.x**: a faster REJECT builder for huge maps (finer work
per map for many threads). Building the tables on a computer already
made it fast enough (the user's call, after v1.8.0).

---

## v2.0.1: input

**Released 2026-12-29**, Pi 4 and Pi 5; checked on both by the user, single
player and multiplayer.

The mouse's jumps, then (the user's call) a pass over all of the input.

"Strafe turning" (v1.9.0's list), on hold since v1.8.0: when turning
steadily the whole frame jumped now and then.
- **Cause**: the Raspberry Pi's kernel asks a mouse for news every 16 ms
  only (`usbhid.mousepoll`); a frame is 16.7 ms, so every 0.4 s one got
  two of its steps. Measured on that kernel under QEMU; Raspberry Quake
  and Raspberry Half-Life did the same.
- **Fix**: asked every 1 ms (the kernel's command line; other rates by
  `RDOOM_MOUSE_POLL_MS`), the keyboard too; and `src/platform/motion.c`
  gives each frame the part of the movement that fell in its own time.
  The panel has a MOUSE line; mouse speed no longer loses fractions.
- **And** (review): the kernel's queue for a device holds some 128
  events, 40 ms of such a mouse, and nobody reads during a level load or
  the melt. When it overflowed, a button let go then stayed held (DOOM
  kept firing). `input_evdev.c` now asks what is held and makes up the
  difference (`src/tests/test_input.c`).
- **Quick taps count**: a key or button pressed and let go between two
  ticcmds (29 ms) was never seen; now it's held for one tic (`KEYON`,
  g_game.c). Not what is tapped during the melt.
- **Nothing stays held**: a keyboard pulled out lets its keys go; our
  own queue leaves in the kernel what it has no room for; DOOM's event
  queue holds 256 (was 64) and, full, drops the oldest instead of all.
- **The keyboard's rate**: 1 ms, the least the Pi's USB controllers do
  (the kernel sets it in the controller itself: `xhci_fixup_endpoint`).
- **The web build**: no Raspberry Pi kernel there, but its mouse was as
  uneven (two or three reports a frame at 125 Hz): the same motion.c, on
  the browser's `getCoalescedEvents`.

## v2.0.2: the display

What the user's Pi 5 PC project (`ryanthomasdonald/pi-5-pc`, whose game
hub runs this DOOM) changed in how DOOM uses a screen, brought back here.

- **The Pi's display chip scales** where the scale is a whole number each
  way (`src/platform/video_chip.h`, `RDOOM_HW_SCALE`): the chip repeats
  pixels on its way to the screen, so only the game's own are written. On
  1920x1200 that is 320x200 in 4:3 (5x6); with square pixels, every
  screen and both details. Elsewhere (1080p in 4:3: 4.5x5.4) the chip
  would blur, and `scale.c` keeps its edges. PRESENT says HARDWARE.
- **The menu too**, as it draws through the same `video_drm.c`.
- **Buffered scaling gives way to it**: with the chip there is nothing to
  do beside the drawing, only a frame of latency to lose.
- **4K screens run at 1080p from power-on**: a kernel patch
  (`buildroot/board/common/patches/linux`) makes it their preferred mode,
  so the console, the menu and the game share one and the screen doesn't
  change modes on the way. (Before, a 4K monitor with a 2560x1440 mode
  got that.) The panel's NATIVE line still says NO, by the EDID.
- **The panel's font** is the hub's version of the user's "Bespoke 5x5",
  all of ASCII, drawn in `src/platform/font.txt` (`font.py` makes `font.h`).
- **The Pi 5's fan** (the user's question; the Active Cooler): the
  firmware enables the kernel's `cooling_fan` when it finds one, `S10mdev`
  loads `pwm-fan`, and the kernel runs it from 50 degrees on (faster at
  60, 67.5 and 75). All of it is in v2.0.1's image too, but nobody
  had looked: the panel now has a FAN line (`rst_fan`).
- **v2.0.1 and v2.0.2 play together**: the lobby compares the version of
  the game (`LAN_GAME_VERSION`, src/loader/lan.h: the last one in which
  the game or its network play changed), not the image's, so the hub
  (v2.0.1 inside) and this image can meet. Checked with the real v2.0.1
  build, hosting and joining. `release.sh` stops when DOOM's own files
  changed and that number didn't.
- **Tested without a Pi**: `src/tests/test_chip.c`, a pretend display
  (`fakedrm.c`) on which chip and `scale.c` must show the same picture,
  panel included.
- **To check on the Pis**: the exact 5x6 picture on a Pi 4 (the chip's
  older generation: the hub has only run on a Pi 5), SCALE in the stats,
  a 4K screen's start, and
  the FAN line on a Pi 5 with a cooler.
- Left in the hub: its Quit, its power button and its case's front screen.
  When its `games/doom` moves to this version, its patches
  `doom/0004-the-display-chip`, `linux/0001` and, for DOOM,
  `all/0001-the-hubs-font` have to go: this has them.

## v1.x.y patches (whenever convenient)

- Boom loose ends: demo insurance, recording Boom-format demos.
- Slime trails at linedef-shared points (PrBoom+'s rule, demos exact).
- The ThreadSanitizer report (v1.4.0), if seen again.

## The web build (a track of its own, alongside v2.0.0)

**Goal** (the user, for their portfolio site, ryanthomasdonald/
win95-portfolio-site, its ROADMAP's Phase 3): this engine in the browser
as a versioned web package (`game.mjs`, `game.wasm`, `manifest.json` and
the redistributable data files), built here, released per version; the
site only downloads and hosts it. It replaces the site's js-dos windows.
The six episodes (Ultimate DOOM and both Sigils): only the shareware's
can be in the package; a visitor's own doom.wad and Sigils are picked
from their computer, kept in the browser (IndexedDB), never uploaded.

**How**: Emscripten; a "web" backend for src/platform beside the
DRM/ALSA/evdev ones, the engine as it is; no SDL, no emulator, no
threads (SharedArrayBuffer needs headers the site's host can't give),
no Asyncify.
1. **The loop one frame a call. Done**: D_DoomLoopInit, then D_DoomStep
   from the browser's frame callback (emscripten_set_main_loop; the Pi
   calls it for ever in D_DoomLoop). The screen melt is a state the step
   draws a frame of, not a loop of its own; `d_nonblocking` (set by the
   web backend; RDOOM_NONBLOCKING=1 for tests here) makes TryRunTics and
   the melt return rather than wait in classic mode. Demos in sync both
   ways, classic and smooth.
2. **The web backend**: video as an 8-bit WebGL2 texture and the palette
   a 256x1 one, a shader looking up and scaling (the scaler's 4:3 stretch
   too); keys by KeyboardEvent.code turned into evdev codes (the key
   tables as they are), the mouse by Pointer Lock; data fetched into
   MEMFS, saves and settings in IndexedDB; the zone a fixed size (not
   from sysinfo); no present thread, sight tables built ahead (in the
   package), never in the browser. First milestone: the shareware,
   silent.
3. **Sound**: no SharedArrayBuffer, so an AudioWorklet can't call ra_mix
   itself: the frame mixes a little ahead and posts blocks to it (some
   50-80 ms of latency). Started by the first click. Music: OPL (an OPL
   emulator and the WAD's GENMIDI: tiny, the DOS game's sound) by
   default; soundfonts too (the user: get them working regardless): a
   glib-free FluidSynth or a lighter SF2 player, the soundfont an
   optional download (TimGM6mb ~6 MB). MP3/OGG as on the Pi.
4. **The site's contract**: exports for load (with download progress),
   pause/resume, resize (the site keeps the aspect; whole-pixel scales),
   stop (CPU, audio and memory freed); manifest.json (version, native
   resolution, aspect, files with sizes and checksums); the WAD picker;
   a CI job building the package (emsdk) and a profiling build with
   symbols. Flags to start from: -O3 -flto -sMODULARIZE -sEXPORT_ES6
   -sALLOW_MEMORY_GROWTH (a fixed INITIAL_MEMORY once sizes are known),
   -msimd128 to try.
5. Later: a Web Worker with an OffscreenCanvas; heavy add-ons in the
   browser against the Pi.

**To decide**: the music download budget (OPL only, or a soundfont
too); whether the package carries Freedoom (releases only, never
committed).

## After v2.0.0

- Gamepad support.
- Two keys per action (rebinding).
- Multiplayer improvements: player names, network options (always on,
  static addresses), and whatever v2.0.0's use shows.
- Updates from the card itself (the user liked it, v1.9.0): a newer
  image copied onto RDOOMDATA, and the Pi installs it, no computer
  needed. Safely only with two system slots and the Pi bootloader's
  tryboot (a tiny boot selector, system A, system B, RDOOMDATA: the
  MBR's four partitions), the new system tried once before it's kept. A
  new card layout (one last full re-flash). Since all of the user's is on
  RDOOMDATA (v1.9.0), writing the image from a computer already keeps it.

## Settled

- **The performance goal is the Pi 4** (the user's call, v1.9.0): a
  locked 60 FPS on a Pi 4 at 1.5 GHz (the user's board doesn't take
  `arm_boost`'s 1.8). What holds there holds on the Pi 5 with room to
  spare (see v1.9.0's measurements), so the Pi 5 gets a smoke test per
  release rather than deep testing.

- Boot time: fast enough, no further work.
- Reverb amount: checked on the Pi at several levels; 50% stays the
  default.
- The music synth's load: measured by v1.2.0's stats instead of a
  one-off test.
- 1920x1200 monitor (arriving): re-check the exact 5x6 path, no release
  needed.
- **RAM budget** (the user's call, during v1.4.0): spend RAM where it
  buys smoothness (WADs read into the page cache at startup, caches,
  precomputed tables), but keep the whole system under 1 GB, so every
  Pi 4 (1 GB models included) runs every build. The verbose stats' RAM
  line is the check: ~145 MB used in SIGIL with hi-res (v1.4.0 dev).

## Every release

1. Feature branch from `main`, named for the version and its goal
   (`v2.0.0-multiplayer`: the user's call, so the Branches page reads
   at a glance; the user deletes merged branches by hand); work; unit tests and
   `scripts/host-regress.sh --full` green; checked on the Pi by the
   user.
2. A fine-toothed review before merging (the user's preference).
3. Squash-merge; tag locally; `scripts/release.sh vX.Y.Z`.
4. Release notes: title art, fun first, technical deep dive, screenshots
   for visual changes (dragged in by the user; never committed),
   upgrade steps; the user publishes (cloud sessions can't create
   releases).
