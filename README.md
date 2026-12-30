<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/title-dark.png">
    <img src="docs/images/title-light.png" alt="Raspberry DOOM" width="100%">
  </picture>
</h1>

A single-purpose firmware image that turns a **Raspberry Pi 4** or
**Raspberry Pi 5** into a DOOM machine. There is no desktop, no package manager and no general-purpose OS:
the Pi boots a minimal [Buildroot](https://buildroot.org) Linux system whose
only job is to run DOOM fullscreen on the attached display.

The engine is the original id Software `linuxdoom-1.10` release (in `DOOM/`),
ported to talk directly to the kernel: DRM/KMS for video, evdev for
keyboard and mouse, ALSA for sound, and FluidSynth with a General MIDI
soundfont for the music. No X11, Wayland or SDL.

## Screenshots

<table>
<tr>
<td align="center" width="50%"><img src="https://github.com/user-attachments/assets/a9799bd6-0384-45d8-8a6e-5a10850d0617" alt="A four-player deathmatch in E1M1: Indigo, Brown and Red against Green" width="100%"><br><sub>Four-player deathmatch over a network cable (v2.0.0)</sub></td>
<td align="center" width="50%"><img src="https://github.com/user-attachments/assets/e90aa8e7-6d79-41d0-ab2d-526b873c756a" alt="The multiplayer lobby with four players ready" width="100%"><br><sub>The lobby: everyone ready</sub></td>
</tr>
<tr>
<td align="center" width="50%"><img src="https://github.com/user-attachments/assets/f75e3870-373c-4e1a-ba6e-3bcaf4e8a17a" alt="Eviternity II" width="100%"><br><sub>Eviternity II (MBF21)</sub></td>
<td align="center" width="50%"><img src="https://github.com/user-attachments/assets/4923c341-c804-44f8-99d0-dae8885c144a" alt="Deus Vult MAP05's giant room in high detail" width="100%"><br><sub>Deus Vult MAP05's giant room, in high detail</sub></td>
</tr>
<tr>
<td align="center" width="50%"><img src="https://github.com/user-attachments/assets/807192f6-db92-4518-b622-b32ec441a1f1" alt="The boot menu's WADs list" width="100%"><br><sub>The boot menu: your whole game shelf</sub></td>
<td align="center" width="50%"><img src="https://github.com/user-attachments/assets/d53e976f-3972-4018-92bf-ae5b1896367c" alt="The episode menu with six episodes: The Ultimate DOOM, SIGIL and SIGIL II" width="100%"><br><sub>The Ultimate DOOM with both SIGILs: six episodes</sub></td>
</tr>
</table>

## Highlights

* **Power on, play.** The Pi boots straight into a DOOM-styled menu in a
  few seconds; pull the plug when you're done, nothing is lost.
* **Smooth.** 60 FPS by default, drawn between DOOM's 35 game tics (the
  classic 35 FPS is one setting away), and a high-detail mode at 640x400.
* **Sharp on any screen.** Always 4:3 at full height, with exact 5x6
  pixels on 1920x1200 and no shimmer anywhere else.
* **Music as it should sound.** Any General MIDI soundfont (an SC-55 one
  sounds like the original), MP3 and OGG soundtracks, reverb and chorus.
* **Your whole game shelf.** The Ultimate DOOM, DOOM II, Final DOOM,
  SIGIL and SIGIL II as episodes 5 and 6, and community add-ons dropped in
  as folders: Boom, MBF and MBF21 maps, UMAPINFO, DEHACKED, huge maps.
* **Huge maps at speed.** Sight tables built from the menu, or on your Mac,
  PC or Linux box with
  [`rdoom-sight`](#sight-tables-on-a-computer-rdoom-sight).
* **Your files stay yours.** Games, saves and settings live on their own
  drive on the card, `RDOOMDATA`, kept when you write a newer image.
* **Multiplayer.** Up to four Pis on a network cable: host or join a
  deathmatch or co-op game from the boot menu, nothing to set up. See
  [Multiplayer](#multiplayer).

## Quick start

You need a Raspberry Pi 4 or 5, a microSD card (1 GB or more), an HDMI
monitor, a USB keyboard and mouse, and for sound: on a Pi 4, headphones or
speakers for the 3.5 mm jack; on a Pi 5 (which has no jack), a monitor or
TV with speakers, or a USB sound card.

1. **Download** the image for your board from the
   [Releases page](https://github.com/ryanthomasdonald/raspberry-doom/releases):
   `raspberry-doom-pi4-<version>.img.xz` for a Pi 4,
   `raspberry-doom-pi5-<version>.img.xz` for a Pi 5. They are not
   interchangeable.
2. **Flash it** with [Raspberry Pi Imager](https://www.raspberrypi.com/software/):
   *Choose OS* → *Use custom* → the downloaded file → your card → *Write*.
   (Skip Imager's "OS customisation": this image doesn't use it.)
3. **First start** (since v1.9.0): put the card in the Pi and power it on
   once. On its first start, the rest of the card (all but the first GiB)
   becomes a drive of its own, `RDOOMDATA`, as large as the card allows,
   with empty `WADs` and `SoundFonts` folders. It's where everything of
   yours goes: your games and soundfonts, and (in its `rdoom` folder) the
   menu's settings, your saved games and the sight tables built for your
   WADs. The shareware episode and a small soundfont are built in (on the
   other drive, `RDOOMBOOT`, the system's): the menu shows them from the
   start.
4. **Add your games** (optional): put the card back in your PC, open the
   `RDOOMDATA` drive and copy your WADs into its `WADs` folder: `DOOM.WAD`
   (The Ultimate Doom or registered DOOM), `DOOM2.WAD`, `TNT.WAD`,
   `PLUTONIA.WAD`, and add-ons such as `SIGIL.WAD` and `SIGIL_II_V1_0.WAD`.
   A community add-on downloaded as a `.zip` (from doomworld.com, say):
   unzip it on your computer and copy the whole folder into `WADs`, as
   it is; see [Add-ons](#add-ons) (community add-ons are experimental:
   results vary).
5. **Better music** (optional): copy a General MIDI soundfont (`.sf2`)
   into `RDOOMDATA`'s `SoundFonts` folder; a Roland SC-55 soundfont sounds
   like the original. A small free one is built in.
6. **Play**: put the card in the Pi, connect everything, power on. The
   menu appears in a few seconds: **WADs** lists your games,
   **Multiplayer** plays with other Pis, **Options** has video, audio and
   control settings.

When you're done, just pull the plug: nothing is lost (see
"SD card layout"). Each game keeps its own six save slots. Controls are a
modern WASD layout with the mouse; see [Controls](#controls).
## Playing

### The boot menu

The image boots into the **loader**, a boot menu drawn with DOOM's own title
picture (dimmed, in true colour), menu lettering, fonts, skull cursor and
sounds, all read from the IWAD on the card at run time. The title's
bottom line credits this project and shows the version (`VERSION 1.0.0`;
development builds show `BUILD <commit>`), and a pixel-art raspberry
badge takes the place of id's logo; both are drawn by the menu itself:

* **Multiplayer** (since v2.0.0): host or find a game on the local
  network; see [Multiplayer](#multiplayer).
* **WADs** lists every `.wad` in `RDOOMDATA`'s `WADs` folder (and the
  built-in shareware), and every add-on folder in it (see [Add-ons](#add-ons)); Enter starts DOOM with
  it and every current setting. Quitting DOOM returns to the menu, with
  the cursor on the last game played.
  The first time you start a WAD whose maps ship without a sight table
  (an empty REJECT lump, common in big community maps), the menu offers
  to build the tables first. The table tells DOOM at once which monsters
  can't possibly see you; without one, every monster's sight check traces
  through the map, and huge maps slow down (Deus Vult's MAP05: 30 FPS
  without, 60 with). The build uses all four cores, with a progress bar
  per map and for the whole WAD. A big map can take many minutes and a
  whole megawad hours (Ancient Aliens: well over an hour on a computer,
  several times that on a Pi 4), which is why
  [rdoom-sight](#sight-tables-on-a-computer-rdoom-sight) can build them
  on a Mac or PC instead. Either way it only happens once: the tables are kept on the card, a folder per game
  named like its savegame folder (`rdoom/cache/sight/doom2 +
  aaliens_v1_2/`): copy those folders off before reflashing and back
  afterwards to keep them. Backspace stops it (the tables built so far
  are kept). "Not now" is remembered too, and each map then builds its own
  table in the background the first time it's played.
* **Options**: three pages of settings, changed with Left/Right (or Enter)
  and saved when you leave the page:
  * **Video**: frame rate (smooth 60 / classic 35) first, as it decides
    what else applies; detail (normal / high, i.e. 640x400; greyed, marked
    "SMOOTH ONLY", in Classic: the word "classic" is kept for the 35 FPS
    mode); buffered scaling (on / off, high detail
    only: each frame is scaled on the other cores while the next is drawn,
    so busy scenes hold 60 FPS more often, for one frame more latency);
    scaling (4:3 / square pixels); stats (off / simple / verbose, see
    below). Under the options, a box explains the one the cursor is on
  * **Audio**: music on/off, soundfont (Auto or any `.sf2` in
    `SoundFonts/`), music level (remembered for each soundfont, as they
    differ a lot in loudness: a new one starts at 0 dB, the built-in
    TimGM6mb at -4 dB, as loud as the SC-55 the balance was tuned with),
    reverb on/off,
    reverb amount
  * **Controls**: always run, mouse novert, mouse speed (x1 / x2 / x4),
    then every action's key: select it, press Enter, then the new key
    (`Esc` cancels, `Backspace` leaves it unbound). A key already used for
    something else is taken from it, with a notice; `Esc`, the F-keys and
    `Pause` keep their own jobs and can't be bound. Then the three mouse
    buttons (each fires, strafes, walks forward, uses, runs or does
    nothing; Left/Right) and **Reset to defaults**
  They are saved to `rdoom/settings.env` on `RDOOMDATA`, which is
  read after `rdoom.env` (delete it to go back to `rdoom.env`'s values).
* Keys: Up/Down (Page Up/Down, Home/End in the list), Enter, Left/Right,
  Backspace = back.
* `doom1.wad` is marked **(SHAREWARE)** in the list: it's the free first
  episode, not "the first DOOM".

`RDOOM_APP=doom` in `rdoom.env` skips the menu and starts the first IWAD, as
before; quitting then gives a maintenance login on the panel (user `root`,
password `doom`, a **development-only** setting; a release image just
restarts the launcher). On a development image the same login is
available on the serial console (Pi 5: debug UART connector; Pi 4: GPIO
14/15; 115200 baud) and over SSH (Ethernet, DHCP). Logs: `/tmp/rdoom.log`
(DOOM) and `/tmp/rdoom-loader.log`.

### Multiplayer

Two to four Raspberry Pis (4 or 5, in any mix), each with its own screen,
keyboard and mouse, all on the **same version** of Raspberry DOOM
(v2.0.1 and v2.0.2 play together too).

**Connect them** with network cables: two Pis with one ordinary cable from
one to the other, or two to four through a router or switch. There's
nothing to configure. (Ethernet only, no Wi-Fi. The network is on only
while you're in Multiplayer.)

**On one Pi, the host:** Multiplayer > **Host Game**, pick a game, choose
the settings (co-op, deathmatch or deathmatch 2.0; skill, start map,
monsters, frag and time limits), then **Open the lobby**.

**On the others:** Multiplayer > **Find Game**, choose the host's game,
and press Enter when you're ready. Once everyone is, the host picks
**Start the game**. When it's over, everyone returns to the lobby for
another round.

* **Everyone needs the same games.** The lobby compares the WADs
  themselves, not their names. If yours is missing or different it names
  the file: copy the host's into your `WADs` folder. The shareware episode
  is on every card, so it always works, and all nine of its maps play
  deathmatch too.
* **Frame rate**: each player can use their own (Smooth or Classic, the
  play is identical), or the host sets one for everyone.
* **Chat**: T opens it, Enter sends. With three or four players, G, I, B or
  R instead writes to Green, Indigo, Brown or Red only, unless you've given
  that key another job. The chat key is on the Controls page.
* **Leaving**: a player who quits, or whose cable is pulled, drops out and
  the others play on. If the **host** leaves, the game ends for everyone.
* **Saving** is off in network games.
* Verbose stats show `PING` and `RESENT` (packets sent again a second);
  a cable gives well under 1 ms, and 0.

### Add-ons

Add-ons (PWADs) start on the game they were made for, picked from their
maps: `E1M1`-style maps need the full DOOM (`DOOM.WAD`, registered or The
Ultimate Doom; episodes 4 and up need The Ultimate Doom), `MAP01`-style
maps need DOOM II (`DOOM2.WAD`). The base game must be in `WADs/` too; the
shareware `doom1.wad` can't run add-ons (id's own rule). If it's missing,
the menu says what to add.

**Drop them in as downloaded.** Unzip an add-on on your computer and copy
its folder into `WADs/` as it is (`WADs/av/`, with everything that came in
the zip). The menu shows the folder by its name and works out the rest:

* its main WAD (the one with the most maps);
* WADs that only fix some of its maps (Alien Vendetta's `AVMOVFIX.WAD`),
  loaded after it;
* its DeHackEd patch (`.deh` or `.bex`, named like the WAD, or the only
  one in the folder), plus any `DEHACKED` lump inside the WADs;
* other WADs in the folder (Eternal Doom's `CREDITS.WAD`) as entries of
  their own;
* everything else (DOS programs, `.bat` files, readmes, demos) is ignored.
  Nothing on the card is ever run.

**SIGIL and SIGIL II** need The Ultimate Doom. `SIGIL.WAD` adds a fifth
episode, `SIGIL_II_V1_0.WAD` a sixth, each with its own menu entry, level
names, music, sky, intermission screens, par times, story and ending (from
their UMAPINFO). With both on the card, **DOOM + SIGIL + SIGIL II** plays
them as one game with six episodes. SIGIL II's tougher Spider Mastermind
is its own: the base game's episodes play as they always have. (Since
v2.0.0 the rules and wall textures an episode add-on brings are too.)
`SIGIL_COMPAT.WAD` (which replaces episode 3) works too.

**What plays**: add-ons made for DOOM, DOOM II, "limit-removing" ports
and, since v1.7.0, **Boom** ("complevel 9", what most community maps from
the 2000s on are made for): maps far past the original limits,
DeHackEd/BEX patches, UMAPINFO, MUSINFO, their own textures, flats,
sprites, colormaps, translucency tables, music (MUS and MIDI, and since
v1.9.0 recordings in MP3, Ogg Vorbis or Ogg Opus) and sounds; Boom's
generalized doors, lifts, floors, ceilings, stairs and crushers, conveyors,
ice and mud, wind and currents, deep water and fake ceilings, translucent
walls, skies from walls, silent teleporters; ZDoom's and DeePBSP's
extended nodes. Since v1.9.0, **MBF** and **MBF21** too ("complevel 11"
and "21", what many of today's community megawads are made for): MBF's
friendly monsters and helper dog, its new code pointers, bouncing and
touchy things, and its game options (an `OPTIONS` lump); MBF21's new
monster and weapon abilities (parameterized attacks, spawns, jumps and
flags), its thing, frame and weapon fields, line flags and death sectors;
and DEHACKED patches past DOOM's tables (DEHEXTRA, DSDHacked). Each game
is played by the rules its add-ons need: the ones their `COMPLVL` lump
names, else the most they use (MBF21's or MBF's patch features, Boom's
map features); any other game by the original rules, exactly as before.
Never: add-ons made for ZDoom or GZDoom (Hexen-format or UDMF maps,
DECORATE/ZScript monsters). Entries that can't run are dimmed, with the
reason after the name:

| Tag | Meaning |
|---|---|
| `ZDOOM ONLY` | made for ZDoom/GZDoom (or has only GL nodes): not supported. (Maps that come without nodes, for the port to build, play: DOOM builds them since v1.9.0) |
| `UNZIP FIRST` | still a `.zip`: unzip it on a computer |
| `UNPACK FIRST` | packed in a program (`.exe`) or `.rar`: unpack it on a computer (7-Zip opens both) |

**Community add-ons are experimental.** id's own games and SIGIL are
what this project is built and tested around; add-ons made by the
community are supported on a best-effort basis, and that will stay true
for a while: your results may vary. An add-on can push the engine into
things the original games never did, or ask more of a Raspberry Pi than
it has: a map with thousands of monsters awake at once (NUTS, for one)
slows to a crawl, and big, detailed maps can dip below 60 fps where
DOOM's own never do. Add-ons are only read, never changed, so the worst
an add-on can do is play badly or stop with an error message; back at
the boot menu, everything else plays as before. Each release is tried on
a set of well-known add-ons (Ancient Aliens, Speed of Doom, Community
Chest 2, Alien Vendetta, Eternal Doom, Deus Vult and others); if one
misbehaves, an issue on GitHub naming it helps.
### Sight tables on a computer: `rdoom-sight`

Building a big add-on's sight tables (see **WADs** above) takes a Pi
hours. `rdoom-sight` builds the very same tables on a Mac (macOS 12 or
later, Apple Silicon or Intel), a Linux PC or (since v1.9.0) a Windows PC
(Windows 10 or later, 64-bit), many times faster, straight onto the SD
card.

**Download** (always the newest release):
[Windows](https://github.com/ryanthomasdonald/raspberry-doom/releases/latest/download/rdoom-sight-windows.zip) ·
[macOS](https://github.com/ryanthomasdonald/raspberry-doom/releases/latest/download/rdoom-sight-macos.zip) ·
[Linux](https://github.com/ryanthomasdonald/raspberry-doom/releases/latest/download/rdoom-sight-linux-x86_64.tar.gz)

Unpack it, then:

1. Put the SD card in the computer.
2. Run `rdoom-sight` (on a Mac, double-click it; the first time, macOS
   can't check the developer: right-click it and choose Open, twice; on
   Windows, double-click `rdoom-sight.exe`; the first time SmartScreen
   may warn about an unknown program: More info, then Run anyway). It
   finds the card, lists the games on it that need tables, and asks which
   to build (`all` for every one). Ctrl-C stops; what's built is kept.
3. Eject the card and put it back in the Pi: the boot menu sees the
   tables and starts the game straight away.

It needs nothing else: it reads the WADs (and IWADs) on the card, and is
the Pi's own code (the boot menu's game list, and DOOM's map loading and
table builder, built without display or sound), so the tables are the
Pi's to the byte, wherever they're built (checked on every change, on
Linux, on both kinds of Mac and on Windows). From the source: `make -C
tools/rdoom-sight` (`make universal` on a Mac; Apple's Command Line Tools,
`xcode-select --install`, are all it needs; `make windows` cross-compiles
the Windows program with mingw-w64).
### Controls

The default bindings follow a modern FPS layout. Mouse turning is
horizontal only ("novert"; see `RDOOM_NOVERT`).

| Action | Keys / mouse |
|--------|--------------|
| Walk forward / back | `W` / `S` (middle mouse button also walks forward) |
| Strafe left / right | `A` / `D` |
| Turn | mouse, or `←` / `→` |
| Fire | left mouse button, or `Ctrl` |
| Use (doors, switches) | `E` |
| Run | always on; hold `Shift` to walk (see `RDOOM_ALWAYS_RUN`) |
| Strafe with mouse/arrows | `Alt` (held), or right mouse button |
| Weapons | `1`–`7` (`8`: chainsaw) |
| View size | `-` / `=` (starts full width above the status bar) |
| Automap | `Tab`; in it `-` / `=` zoom, `0` whole level, `F` follow, `G` grid, `M` / `C` marks, arrows pan |
| Chat (network games) | `T` |
| Menu | `Esc` |

Every one of these can be changed on the boot menu's **Controls** page
(Options > Controls). They live in DOOM's own `rdoom/.doomrc` on the boot
partition, which the menu edits and DOOM rewrites when you quit.
### Settings: `rdoom.env`

`rdoom.env` on `RDOOMBOOT` is read at every start, then an `rdoom.env`
of your own on `RDOOMDATA`, if you make one (its lines win, and it
survives re-writing the image):

| Setting | Meaning |
|---------|---------|
| `RDOOM_APP` | `loader` (default: the boot menu), `doom` (straight into the first IWAD) or `test` (display/input test pattern) |
| `RDOOM_LOADER_DIM` | boot menu background brightness in percent (default `30`) |
| `RDOOM_ARGS` | extra DOOM arguments, e.g. `-skill 4`, `-warp 1 1`, `-file /data/WADs/mod.wad`. Not `-iwad` with the boot menu: it would override the menu's choice (with `RDOOM_APP=doom`, `-iwad /data/WADs/doom2.wad` picks the game) |
| `RDOOM_ROTATE` | `0`/`90`/`180`/`270`; empty = automatic (portrait panel gets 90). Set `270` if the picture is upside down |
| `RDOOM_FIT` | `aspect` (4:3 at the screen's full height: 1600x1200 on 1920x1200, 1440x1080 on 1080p) or `square` (whole-number square pixels: 6x6 = 1920x1200) |
| `RDOOM_MODE` | display mode, e.g. `1920x1080`; empty = automatic: the screen's own, except on 4K screens, which run at 1080p (3840x2400 ones at 1920x1200), and modes below 50 Hz, instead of which the largest mode up to 2560x1600 at 60 Hz is used |
| `RDOOM_VSYNC` | `1` = page-flip on vblank (no tearing) |
| `RDOOM_HW_SCALE` | who enlarges the picture: `2` (default) = the Pi's display chip where the scale is a whole number each way (4:3 at 320x200 on 1920x1200: 5x6; square pixels on any screen), the CPU where it isn't; `0` = always the CPU; `1` = always the chip (softer where the scale isn't a whole number) |
| `RDOOM_UNCAPPED` | `1` (default) = smooth framerate: one frame per display refresh (60 FPS at 60 Hz), interpolated between DOOM's 35 Hz game tics; `0` = classic 35 FPS |
| `RDOOM_HIRES` | `0` (default) = DOOM's 320x200; `1` = high detail: the 3D view and the automap at 640x400, status bar, menus and text as they were (Smooth only: ignored in Classic) |
| `RDOOM_BUFFERED` | `0` (default); `1` = buffered scaling, high detail only: each frame is scaled to the screen on a presenter thread (and the scaler's helpers) while DOOM draws the next, so a frame costs the longer of drawing and scaling rather than both; one frame (~17 ms at 60 Hz) more latency. Not used when the display chip does the scaling, as there is nothing to gain then |
| `RDOOM_SCALE_BANDS` | how many CPU cores scale each frame to the screen at once, `1`-`4` (default: all four; `1` = only DOOM's own core) |
| `RDOOM_CPU_GOVERNOR` | the CPU clock policy while DOOM runs: `performance` (default: full clock, steadier frame times) or `ondemand` (drops the clock between frames; the menu always uses it) |
| `RDOOM_STATS` | `off` (default); `simple` = FPS, frame time, GAME and temperature in DOOM's own font, top right; `verbose` = the stats panel (below). The older `RDOOM_SHOW_FPS=1` means `simple` |
| `RDOOM_AUDIO` | `1` (default) = sound on; `0` = off |
| `RDOOM_AUDIO_CARD` | output: `Headphones` (Pi 4 jack, the Pi 4 default), `hdmi`, `usb`, `auto` (USB if plugged in, else HDMI, else the jack; the Pi 5 default) or a card such as `vc4hdmi1` |
| `RDOOM_AUDIO_HW_DB` | jack hardware level in dB: `0` (default) is the loudest clean setting; lower it if needed |
| `RDOOM_AUDIO_LATENCY_MS` | sound output buffering (default 60 ms) |
| `RDOOM_AUDIO_DEVICE` | any ALSA device name, overriding `RDOOM_AUDIO_CARD` |
| `RDOOM_MUSIC` | `1` (default) = music on; `0` = off (effects stay on) |
| `RDOOM_SOUNDFONT` | empty (default) = the first `.sf2` in `SoundFonts/` other than the bundled `TimGM6mb.sf2`, else `TimGM6mb.sf2`; or a file name such as `SC-55.sf2` |
| `RDOOM_MUSIC_GAIN` | music level in dB relative to normal (default `0`), for louder or quieter soundfonts (the menu's Audio page keeps one per soundfont, in `rdoom/soundfont-levels.txt`) |
| `RDOOM_STREAM_GAIN` | the level of recorded music (MP3, Ogg Vorbis and Ogg Opus song lumps, such as SIGIL II's MP3 edition) in dB relative to normal, -12 to 6 (default `0`; the Audio page's MP3/OGG LEVEL) |
| `RDOOM_MUSIC_REVERB` | `1` (default) = synthesiser reverb and chorus; `0` = dry |
| `RDOOM_MUSIC_REVERB_LEVEL` | reverb amount in percent, `0`-`100` (default `50`) |
| `RDOOM_DISPLAY_WAIT` | seconds to wait for the display driver at startup (default 10) |
| `RDOOM_ALWAYS_RUN` | `1` (default) = always run, `Shift` walks; `0` = original (`Shift` runs) |
| `RDOOM_NOVERT` | `1` (default) = mouse only turns and never walks; `0` = original behaviour |
| `RDOOM_MOUSE_SHIFT` | mouse speed as a power of two (default 1 = x2; `0` halves it, `2` doubles it) |
| `RDOOM_MOUSE_POLL_MS` | how often the mouse is asked for news, in ms: `1` (default); `0` = as often as the mouse says; `16` = the Raspberry Pi kernel's own rate (the view jumps now and then when turning) |
| `RDOOM_KEYBOARD_POLL_MS` | the same for the keyboard: `1` (default) or `0` |
| `RDOOM_MOUSE_SMOOTH` | `1` (default) = each frame gets an even share of the mouse's movement; `0` = its reports as they come |

DOOM's own settings (`.doomrc`) and savegames are kept in `rdoom/` on
`RDOOMDATA`. Every game has its own savegame folder, named after its
WADs: `rdoom/saves/doom`, `rdoom/saves/doom2`, `rdoom/saves/doom + sigil_v1_23`
and so on, each with DOOM's six slots. (Saves from before this change are
left in `rdoom/saves/`; to keep one, move it into its game's folder from a
PC.)
### The stats panel (`RDOOM_STATS=verbose`)

A panel in the top-right corner of the game image, drawn in square screen
pixels (3x3 per font pixel, whatever the screen or video mode) over a
translucent backdrop, updated once a second. Labels are grey, values white,
turning yellow or red when something needs attention:

| Line | Meaning |
|---|---|
| FPS | frames shown in the last second (yellow/red below the refresh rate) |
| FRAME / WORST | average and longest time between frames, in ms |
| RENDER / SCALE / VSYNC | per frame: drawing the game, scaling it to the screen, waiting for the screen |
| CPU | current / maximum clock in MHz (yellow only when the firmware caps or throttles it) |
| TEMP | CPU temperature (yellow from 70°C, red from 80°C) |
| FAN | the Pi 5's fan (the Active Cooler's): its speed, or `OFF` while the Pi is cool; it starts at 50°C and speeds up at 60, 67.5 and 75. `NONE`: none was found when the Pi was switched on. Red: it should be running and isn't. (No line on a Pi 4, which has no fan connector) |
| GAME | DOOM's own thread's share of one core (exact): the game's headroom. DOOM runs on one core at a time, so near 100% frames start dropping (yellow from 80%, red from 95%) |
| HELPERS | the helper threads that scale part of each frame on the other cores: how many, and their CPU use (as a share of one core) |
| CORES | busy % of each of the four cores (the last `%` applies to all four); DOOM's core shows its load plus the system's, and can move between cores |
| RAM | used / total |
| MUSIC | the music synth's load, as a share of one core |
| AUDIO | `OK`, or underruns (red: in the last second; yellow: earlier) |
| THROTTLE | the Pi firmware's flags: under-voltage, throttled, capped (now: red; earlier: yellow) |

Below those, in a smaller font (2x2 screen pixels per font pixel), the
video lines: everything about the display and how the game is put on it,
so a photo of the panel says what a screen is doing:

| Line | Meaning |
|---|---|
| MONITOR | the display's own name, from its EDID (`UNKNOWN` if it gives none) |
| MOUSE | how often the mouse reports, measured (once it has moved) |
| OUTPUT | the connector (`HDMI-A-1`, `DSI-1`...) |
| MODE / NATIVE | the video mode and its exact refresh rate; whether it is the display's preferred mode, and how many it offers (yellow when not: a 4K screen driven at 1080p, or `RDOOM_MODE`) |
| CLOCK | the mode's pixel clock |
| ROTATE | the rotation, when not 0 |
| GAME / RATE | the game's resolution and detail; smooth or classic, and the frame rate aimed for |
| FIT / SCALE / IMAGE | 4:3 or square pixels; the scale across x down (`INTEGER`, or `BLENDED` for a fractional one); the image's size and position on the screen |
| PRESENT | who scales: `HARDWARE` (the Pi's display chip), or the CPU, `DIRECT` or `BUFFERED`; vsync on or off |

The frame that carries a level start (or the intermission's start) is left
out of FPS and WORST: it does about 10 ms of one-off loading on a Pi 4 while
the picture stands still, so it isn't stutter you can see. Every 10 seconds the same numbers go to `/tmp/rdoom.log` as one line (the video lines once, at the start, as a `video:` line). The
panel's font is the project author's own 5x5 design.
### The display test (`RDOOM_APP=test`)

This is a 320x200 test pattern drawn through the same scaler, DRM and input
code DOOM uses. It's useful the first time the panel is connected:

* an arrow labelled TOP should point up (if not, see `RDOOM_ROTATE`)
* red/green/blue/yellow corner blocks (top-left, top-right, bottom-left,
  bottom-right)
* a pin-sharp 1-pixel checkerboard and stripes, which means no filtering
* a round cyan circle, which means the 4:3 aspect is correct
* the panel mode and chosen scale printed on screen
* a cursor that follows the mouse and arrow keys, plus the last key pressed
## Hardware

The goal is hardware anyone can put together cheaply from standard parts:

| Part    | Main target | Deluxe option |
|---------|-------------|---------------|
| Board   | **Raspberry Pi 4 Model B** (any RAM size) | Raspberry Pi 5 (its own image) |
| Display | **Any 1920x1200 HDMI monitor** | same; or the Raspberry Pi Touch Display 2, 10.1" (1200x1920 DSI) |
| Sound   | **The Pi 4's built-in 3.5 mm jack**; no extra hardware | Pi 5: HDMI audio, or a USB sound card (it has no jack) |
| Input   | USB keyboard + USB mouse | same |

Any other HDMI screen works too, always in 4:3 at its full height (see
below): a 1080p TV or monitor gets 1440x1080. The Pi 5 image has the
same features and settings as the Pi 4's. Its sound goes to the screen's
speakers over HDMI, or to a USB sound card when one is plugged in
(`RDOOM_AUDIO_CARD=auto`); verified on hardware with v1.6.0. For the
Touch Display 2, uncomment its two lines in the boot partition's
`config.txt`.

### 4:3 on every screen

DOOM renders at 320x200 and was designed for a 4:3 CRT, which means its pixels
were 20% taller than wide. So the picture is always 4:3 and always fills the
screen's height (or its width, on the rare screen narrower than 4:3):

* **1920x1200**: exact integer factors, **5x horizontally and 6x
  vertically = 1600x1200**, with 160-pixel pillarbox bars and no
  interpolation of any kind. Every game pixel is an identical 5x6 block.
* **Everything else** (1080p: 4.5x5.4 = 1440x1080; 1440p: 1920x1440; 720p:
  960x720...): each game pixel is still a solid block of exact copies, and
  only the one screen pixel where two game pixels meet is blended, weighted
  by how much of each it covers and mixed in linear light. That keeps the
  picture as sharp as the screen allows, without the "shimmer" of plain
  stretching, whose blocks alternate between two widths (a thin line's
  brightness varies 20% with plain stretching at 1080p, under 0.2% here).
  It costs well under 2 ms a frame; the Pi 4 holds 60 FPS at 1080p.

The Touch Display 2 (deluxe option) is natively *portrait* (1200x1920), so the
scaler also rotates the image by 90 degrees. Both happen in one pass at no extra cost (see
`src/platform/scale.c`). A "square pixels" mode (whole-number factors with
square pixels: 6x6 = 1920x1200, 5x5 = 1600x1000 on 1080p) is also
available.

Development notes (status, design decisions, traps already found, test plan): [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md).
## Under the hood

### Status

**DOOM runs on a Raspberry Pi 4 with an HDMI monitor.** It boots straight
into the game, has run stably through overnight demo loops and repeated power
cycles, renders at a smooth 60 FPS, and plays sound effects through the
headphone jack with music through FluidSynth and a General MIDI soundfont
(verified on hardware, including a user-supplied SC-55 soundfont). The Pi 5
image (HDMI monitor, sound over HDMI or USB) is verified on hardware too
(v1.6.0).

### What the engine port changed

`linuxdoom-1.10` was written for 32-bit x86. Every change is marked `RDOOM`
in the source. In short:

* **64-bit fixes**: pointers stored in `int`s (config file, savegames),
  pointer arrays sized as `count*4`, an on-disk texture struct containing a
  pointer, a savegame buffer carved out of a screen buffer, and so on
* **Latent bugs** found with AddressSanitizer/UBSan: an unterminated sprite
  name table, an undersized WAD path buffer, button resets clearing the wrong
  number of bytes
* **Compatibility**: plays the v1.9 attract demos in the released IWADs;
  `-iwad <file>` with the game type detected from the WAD's contents
* **Add-ons** (v1.6.0, `deh.c`, `umapinfo.c`): DeHackEd/BEX patches
  (`-deh`, `DEHACKED` lumps), UMAPINFO, add-on flats and sprites merged
  with the game's, map indices read unsigned and big blockmaps rebuilt
  (limit-removing maps), missing textures and music as warnings
* **Boom** (v1.7.0): the special-effects code (`p_spec.c`, `p_floor.c`,
  `p_ceilng.c`, `p_doors.c`, `p_plats.c`, `p_lights.c`, `p_switch.c`,
  `p_telept.c`, `p_genlin.c`) is PrBoom+'s (GPL), which keeps the original
  rules and Boom's behind a compatibility switch (`p_boom.h`); Boom's
  rendering (fake floors, colormaps, translucency, sky transfers, scrolling
  flats) and extended nodes from PrBoom+ too. Vanilla games play exactly as
  before: the shareware demos and Freedoom's eight demos stay in sync tic
  for tic.
* **Modern toolchains**: builds with GCC 14/15; `-fsigned-char` (ARM's
  `char` is unsigned) and `-fwrapv` (the game logic relies on integer
  wraparound)
* **Platform**: X11 video and input replaced by `src/platform` (DRM/KMS +
  evdev); the external sound server is replaced by an in-process mixer
  (ALSA) and the never-released DMX music code by a MUS sequencer driving
  FluidSynth
* **Network games** (v2.0.0, `d_lan.c`): DOOM's lockstep on a new
  transport (UDP 5029) in place of id's `-net`: the host puts complete
  tics together from everyone's input and sends them out; clocks are kept
  in step, lost packets sent again, and a checksum with every tic (the
  players, the random numbers) catches games that drift apart. The lobby (`src/loader/lan.c`,
  `lobby.c`) finds games by broadcast (UDP 5030); `rdoom-net` gives each
  Pi a link-local address
### Repository layout

```
DOOM/                     id Software source release (GPL-2.0)
  linuxdoom-1.10/         the engine, ported (changes marked RDOOM)
    i_video_rdoom.c       DOOM <-> src/platform glue (video + input)
    i_sound_rdoom.c       DOOM <-> src/platform glue (sound)
src/platform/             hardware layer shared by all our programs
  scale.c                 4:3 scaler (exact or area-filtered) + rotation (unit tested)
  video_drm.c             DRM/KMS output: dumb buffers, vsync page flips
  input_evdev.c           USB keyboard/mouse via evdev, hotplug via inotify
  mixer.c                 sound effect mixer (16 voices, 44.1 kHz stereo)
  audio_alsa.c            sound output via alsa-lib (Pi 4 jack, HDMI, USB)
  cardpick.h              which sound card to use (unit tested)
  audio_wav.c             host-only stand-in that records the mix to a WAV
  mus.c                   DOOM MUS music sequencer (pure C, unit tested)
  music.c                 music through FluidSynth + a soundfont, mixed in
  video_ppm.c             host-only fake panel that writes PPM images
src/loader/               rdoom-loader, the boot menu (WAD list, options)
src/display-test/         bring-up app (test pattern + input echo)
src/tests/                host tests for the scaler, mixer and MUS sequencer
src/tools/musrender.c     host tool: render a WAD's music to WAV (try soundfonts)
buildroot/                Buildroot external tree (BR2_EXTERNAL)
  configs/                raspberry_doom_pi5_defconfig, raspberry_doom_pi4_defconfig
  board/common/           inittab, launcher, rdoom.env, image scripts, kernel bits
  board/pi5/, board/pi4/  per-board config.txt and cmdline.txt (and Pi 5
                          rdoom.env defaults)
  package/                our Buildroot packages
SoundFonts/                soundfonts for the music (bundled: TimGM6mb.sf2, GPL-2)
scripts/build.sh          one-command image build
scripts/host-regress.sh   regression checks without hardware (--full: ~3 min)
scripts/sight-check.sh    rdoom-sight builds the Pi's tables, to the byte (CI)
tools/rdoom-sight/        sight tables built on a Mac or PC, onto the card
tools/gdb/                world-state fingerprint used by the checks
docs/DEVELOPMENT.md       development notes
```
### Building the SD card image

You need a Linux machine (or WSL2/VM) with the usual
[Buildroot prerequisites](https://buildroot.org/downloads/manual/manual.html#requirement-mandatory)
(`build-essential`, `rsync`, `cpio`, `unzip`, `bc`, `file`, `wget`, `libssl-dev`, ...).

```bash
scripts/build.sh
```

The first build downloads Buildroot (pinned and hash-checked), a prebuilt
cross toolchain and the Raspberry Pi kernel, then builds everything. Every
WAD in the repository's `WADs/` folder goes onto the SD card (see
`WADs/README.md`). It takes a while; later builds are incremental. The result is
`output-pi4/images/sdcard.img`. Write it to a microSD card with Raspberry Pi
Imager ("Use custom") or `dd`.

For the Raspberry Pi 5:

```bash
RDOOM_BOARD=pi5 scripts/build.sh
```

That one lands in `output-pi5/images/sdcard.img`. Both boards share the
download cache.

These are **development images**: they have a root login (password
`doom`) on the serial console, over SSH and on the panel after DOOM exits,
plus debugging tools. For an image to give to other people:

```bash
RDOOM_RELEASE=1 scripts/build.sh
```

The release image (`output-pi4-release/images/sdcard.img`; with
`RDOOM_BOARD=pi5`, `output-pi5-release/`) adds
`buildroot/configs/release.fragment`: no login anywhere, no SSH, no
network outside Multiplayer, no debugging tools. It runs DOOM and nothing else.

`scripts/release.sh v1.0.0` (on a clean checkout of the tag) builds what a
GitHub release publishes, in `dist/`, and `RDOOM_BOARD=pi5
scripts/release.sh v1.0.0` the same for the Pi 5: for each board the
compressed release image, a sources archive (Buildroot's `legal-info`: the source code, licences and
a manifest of every package in the image), and one `SHA256SUMS` for
both boards' files. The image
records its version in `/etc/rdoom-version`.

Other Buildroot targets go through the same script, for example
`scripts/build.sh menuconfig`, `scripts/build.sh linux-menuconfig` or
`scripts/build.sh rdoom-display-test-rebuild all`.

#### SD card layout

* **Partition 1 (FAT32, `RDOOMBOOT`, 512 MB)**: the system's: firmware
  config, kernel, device trees, `rdoom.env` (the default settings), and
  what the very first game needs, in its root: the shareware `doom1.wad`
  and the small `TimGM6mb.sf2` (with its licence). Nothing of the user's:
  writing a newer image rewrites it. (Any other `.wad` or `.sf2` put in its
  root is listed too.)
* **Partition 2 (ext4)**: the root filesystem, mounted **read-only**: the
  power can be pulled at any time without harming it.
* **Partition 3 (FAT32, `RDOOMDATA`, the rest of the card; v1.9.0)**:
  everything of the user's: `WADs/`, `SoundFonts/`, an optional
  `rdoom.env` of their own (its lines override partition 1's), and
  `rdoom/` (the menu's settings, savegames, sight tables, the last game
  played). Not in the image: made on the card's first start by
  `/usr/sbin/rdoom-data` (`rdoom-datapart` adds it to the partition table,
  from 1 GiB to 16 MiB before the card's end, up to the MBR's 2 TiB; then
  it's formatted, only if new and not already FAT or exFAT, or blank). As
  it always starts at 1 GiB, writing a newer image onto the card makes the
  same partition again, as large as the filesystem found there, and all
  of it is kept. Mounted read-only at `/data`; the launcher lists its
  `WADs/` and `SoundFonts/` together with partition 1's built-in ones
  (links in `/run/rdoom`, partition 3's first where both have a name).
  Checked (`fsck.fat`) when marked dirty. (A card too small for it, under
  about 1.1 GB: the user's folder is on partition 1.)

**Upgrading**: write the newer image onto the same card, as the first
time. Only `RDOOMBOOT` (and the system) are rewritten; on the next start
`RDOOMDATA` is found again, with all of the above. (Raspberry Pi Imager
on Windows and macOS leaves it be. On Linux, with a card reader that
supports it, Imager erases the whole card first: copy `RDOOMDATA` off
before, to be safe.)

Only the user's partition is ever written (settings, savegames, the last
WAD played), always to a temporary file that is flushed to the card and
then renamed over the old one; it's checked and repaired (`fsck.fat`)
when the power went while it was being written. Partition 1 is checked
and repaired at every start.
The boot is quiet: the screen stays black until the menu appears (boot
messages go to the serial console only).
### Testing without hardware

```bash
make -C src test                                 # unit tests + display test on a fake panel
make -C src musrender && src/musrender WADs/doom1.wad D_E1M1 60 e1m1.wav   # music to WAV
make -C DOOM/linuxdoom-1.10 VIDEO=ppm            # DOOM rendering to PPM files
HOME=/tmp DOOMWADDIR=WADs RDOOM_FAKE_FRAME=300 RDOOM_FAKE_OUT=frame.ppm \
    DOOM/linuxdoom-1.10/build-ppm/rdoom           # writes frame 300, then quits
```

The `VIDEO=ppm` build pretends to be the 1200x1920 panel and writes frames as
images (see `src/platform/video_ppm.c` for the `RDOOM_FAKE_*` variables). The
shareware demos (`-timedemo demo1`, `demo2` and `demo3`) run to completion
under AddressSanitizer. The aarch64 build, run under `qemu-aarch64`, renders
frames bit-identical to the x86-64 build.
### Known limitations

* **Music sounds like the soundfont.** DOOM's music is note data, composed
  on a Roland SC-55 (Sound Canvas). The bundled `TimGM6mb.sf2` is a small
  free General MIDI set: it plays everything, but for the sound of the
  original PC release put an SC-55 soundfont in `SoundFonts/` (it is picked
  automatically). MUS music is sequenced at DOOM's 140 Hz on the audio
  thread, so it keeps perfect time while levels load; standard MIDI music
  (some PWADs) also plays.
* **Sound effects**: effects play through a software
  mixer on its own thread: 16 voices, resampled from DOOM's 11,025 Hz to
  44,100 Hz with linear interpolation, using linuxdoom's stereo panning.
  The Pi 4 jack is a PWM output that hard-clips above 0 dB of hardware gain,
  so the hardware level is pinned at 0 dB and all mixing headroom is digital
  (one full-volume sound peaks at -9 dBFS, leaving room for the music). Both
  volume sliders default to the top, which is clean. The original DOS volume scaling
  is restored: linuxdoom had dropped it, which made effects quiet and stopped
  them getting quieter with distance.
* **No static limits.** The original engine's fixed limits (128 visplanes,
  "no more plats", 64 scrolling walls...) crash or corrupt memory on many
  add-on maps; here those lists grow as needed. Maps within the old limits
  look and play exactly as before (demos stay in sync).
* **Episodes 5 and 6** (SIGIL, SIGIL II) come from the add-ons' UMAPINFO;
  an episode-5 add-on without one needs all of `E5M1`-`E5M9`, their music,
  level-name pictures and `M_EPI5` (SIGIL's data is built in for it).
  SIGIL's tall skies use the add-on's 128-pixel `_ZD` versions; since
  v1.7.0 other tall skies and textures are drawn at their full height.
* **DeHackEd**: DOOM's, MBF's and MBF21's code pointers, DEHEXTRA and
  DSDHacked tables; `Sound`, `Sprite` and `Cheat` blocks are skipped. A
  patch inside an add-on that only adds episodes (SIGIL II) changes only
  those episodes.
* **Boom**: Boom 2.02's map features and rules are in, and Boom-format
  demos (versions 2.00-2.02) play in sync, on the title screen too.
* **MBF and MBF21** (v1.9.0): what their add-ons use is in. Not in:
  their demos (MBF and MBF21 games aren't recorded, and their demos
  don't play in sync), MBF's corpses sliding off ledges, the `-dogs`
  helpers and the beta emulation, MBF21's finer compatibility switches
  (ledges blocking pushed monsters, voodoo dolls on scrollers).
* **UMAPINFO**: per the spec, minus what needs engine features DOOM lacks
  (a `bossaction` runs DOOM's own line types).
* **Savegames are not compatible with DOS DOOM.** Like linuxdoom, saves are
  raw memory structures, and those are laid out differently on 64-bit. Within
  Raspberry DOOM they work: a save reloaded in a fresh process reproduces the
  level exactly (every object's position, health and state, and since
  v1.7.0 the random numbers' state: the game then goes on exactly as it
  would have), and keeps running cleanly under AddressSanitizer. Saves
  from v1.1.0 to v1.6.0 still load.
* **Power-off**: there is no shutdown step: just pull the plug. The system
  partition is read-only, and so are `RDOOMBOOT` and `RDOOMDATA` except
  for the moment a save or a setting is written (on `RDOOMDATA`): then it is made writable,
  the file is written to a temporary file, flushed and renamed over the
  old one, and the partition goes read-only again (which also clears
  FAT's "in use" mark). So a cut mid-save keeps the previous save, and a
  cut at any other time leaves a card any computer reads without
  complaint. (Until v1.4.0 the partition stayed writable, and a card
  unplugged that way could make macOS refuse to read a recent save.)
* **Smooth framerate**: DOOM's game logic always runs at 35 tics per
  second. By default (`RDOOM_UNCAPPED=1`) a frame is drawn on every display
  refresh, showing things, floors, the view and the weapon part of the way
  between the last two tics. That gives a steady 60 FPS on a 60 Hz panel,
  where classic 35 FPS judders (frames alternate between one and two
  refreshes). The interpolation is drawing-only, so gameplay, demos and
  savegames are identical to classic mode. It costs up to one tic (~28 ms)
  of extra display latency, except for turning with the mouse: the input
  is read every frame and the view turns with it at once, by exactly what
  the next tic will turn the player. The screen melt, scrolling walls and
  the automap's scrolling are smooth too. Classic (`RDOOM_UNCAPPED=0`) is
  vanilla throughout: 35 FPS, nothing smoothed.
* **Slime trails**: the points where the map's node builder split lines
  are stored rounded to whole units, a unit or two off their lines; the
  renderer then misjudged some wall pieces, drawing thin streaks ("slime
  trails") and, standing right next to a line, full-height one-pixel
  lines (SIGIL's first room shows one). As in PrBoom+ and Crispy Doom,
  those points are moved back onto their lines when a level loads, in
  every mode. Only points no line uses are moved, so gameplay and demos
  are unchanged.
* **Moving floors** (stairs, lifts, crushers) grind one at a time, as in
  id's own Linux release: a long staircase no longer starts loud and fades
  step by step as the steps stop (the nearest step still moving plays).
* **Mouse**: movement adds up until the next tic, as with DOS DOOM's mouse
  driver. (Until v1.3.0 only the last report before each tic counted, which
  lost much of a fast mouse's movement.) The defaults were retuned to
  match, on a Pi 4: `RDOOM_MOUSE_SHIFT=1` (x2) with Mouse Sensitivity 7.
* After changing `DOOM/` or `src/`, rebuild those packages with
  `scripts/build.sh rdoom-doom-rebuild rdoom-display-test-rebuild all`.
  Buildroot copies local sources only once.
## Roadmap

1. **Platform bring-up** (done; verified on a Pi 4 over HDMI, the Pi 5 DSI
   panel awaits hardware): Buildroot image, KMS output with integer scaling
   and rotation, USB keyboard/mouse.
2. **Engine port** (done; verified on a Pi 4): `linuxdoom-1.10` 64-bit
   clean on `src/platform`, started by the launcher, with modern controls
   (WASD + E, mouse turning, always run).
3. **Smooth 60 FPS** (done; verified on a Pi 4).
4. **Sound** (done; verified on a Pi 4): sound effects and music on the
   headphone jack, with any General MIDI soundfont.
5. **WAD menu** (done; verified on a Pi 4): the boot menu (`src/loader`)
   lists `WADs/`, starts the chosen game (add-ons on the base game they
   need, SIGIL as episode 5), and has Video/Audio/Controls settings pages.
6. **v1.0.0** (released; verified on a Pi 4): save folders per game, safe
   power-off (read-only root), a release image without the debug login,
   quiet boot, first-timer docs, and a published download with its
   sources.
7. **v1.1.0** (released): 4:3 at full height on every screen, with
   area-filtered scaling (no shimmer) where whole numbers don't fit
   (verified on a Pi 4 at 1080p: a steady 60 FPS, Sigil included).
8. **v1.2.0**: a stats overlay (off / simple / verbose): frame time, CPU
   temperature, clock, load and throttling, RAM, the music synth's load.
9. **v1.3.0**: smooth motion at 60 Hz: mouse turning every frame, the
   screen melt and scrolling walls.
10. **v1.4.0**: high detail: the 3D view and the automap at 640x400
    (Smooth only); slime trails removed; the SD card's boot partition kept
    read-only except while saving (done; verified on a Pi 4).
11. **v1.5.0**: menu upgrades: key rebinding, music volume per soundfont,
    options arranged by mode.
12. **v1.6.0**: add-ons: SIGIL II as episode 6, community WADs dropped
    in as folders (UMAPINFO, DEHACKED, limit-removing maps).
13. **v1.7.0** (released; Pi 4 and Pi 5): Boom compatibility (most of
    today's community maps; experimental, as all community add-ons).
14. **v1.8.0** (released; Pi 4 and Pi 5): hardening: Deus Vult MAP05's
    giant room at a steady 60 FPS in High detail on a Pi 4 (sight tables
    for maps that ship without them, buffered scaling, faster sprites and
    scaling), sight tables built from the menu or on a computer
    (rdoom-sight), the video lines on the stats panel, and the deep-pit
    crash fixed.
15. **v1.9.0**: MBF and MBF21 support; MP3 and OGG music; the whole SD
    card (`RDOOMDATA`, kept when the image is re-written); rdoom-sight for
    Windows; far-off scenery in huge maps drawn right.
16. **v2.0.0**: LAN multiplayer: two to four Pis over a cable or switch,
    co-op and deathmatch, with a lobby in the boot menu. (v2.0.1: the view
    no longer jumps when turning steadily with the mouse. v2.0.2: the
    Pi's display chip does the scaling where it can do so exactly; 4K
    screens at 1080p from power-on.)

Alongside: a build for web browsers (WebAssembly). Later: gamepad
support; two keys per action; the Touch Display 2 on the Pi 5; DOOM: The
Gallery Experience as an add-on. Every release ships a Pi 4 and a Pi 5
image. The detailed plan is in [`docs/ROADMAP.md`](docs/ROADMAP.md).

## Licence

The DOOM source code is distributed by id Software under the GNU GPL v2 (see
`DOOM/LICENSE.TXT`). Code in `src/` and `buildroot/` is GPL-2.0-or-later.
The Boom support (v1.7.0) comes from PrBoom+ (GPL-2.0-or-later; BOOM by
TeamTNT, PrBoom by Colin Phipps, Florian Schulze et al., PrBoom+ by Andrey
Budko et al.); its files keep their copyright notices. The
only game data in the repository is the freely distributable shareware
`WADs/doom1.wad` (v1.9). `SoundFonts/TimGM6mb.sf2` is GPL-2 (Tim Brechbill,
David Bolton; see `SoundFonts/README.md`). FluidSynth is LGPL-2.1+.
Each release also offers a sources archive with the source code and
licences of every package in its image.
