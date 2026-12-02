# SoundFonts

DOOM's music is MIDI-style note data (MUS lumps in the WAD). Raspberry DOOM
plays it through [FluidSynth](https://www.fluidsynth.org/) with a General
MIDI SoundFont (`.sf2`), so the soundfont decides what the music sounds like.

Everything in this folder is copied to the `SoundFonts/` folder on the SD
card's boot partition when the image is built. You can also copy `.sf2`
files straight onto the `RDOOMBOOT` partition after flashing, with no
rebuild needed.

## Which soundfont is used

1. `RDOOM_SOUNDFONT` in `rdoom.env`, if set (a file name in `SoundFonts/`
   or a full path).
2. Otherwise the first `.sf2` in `SoundFonts/` (alphabetical) that is **not**
   the bundled `TimGM6mb.sf2`, so a soundfont you add wins automatically.
3. Otherwise `TimGM6mb.sf2`.

For the sound of the original PC release, use a Roland SC-55 (Sound Canvas)
soundfont: Bobby Prince composed DOOM's music on one.

## Bundled: TimGM6mb.sf2

A small (6 MB) General MIDI soundfont, so the image plays music out of the
box.

* Copyright 2004 Tim Brechbill, 2010 David Bolton. Licence: GNU GPL v2
  (the same licence as the DOOM source code); see `COPYING.TimGM6mb`.
* Source: MuseScore (`share/sound/TimGM6mb.sf2`, commit
  `90c33ef9d87b3f5ff92efd3b07d89eb455fb1fef` of musescore-old), as packaged
  by Debian (`timgm6mb-soundfont` 1.3-5).
* SHA-256 `c5378b62028c920cb11e4803327983fee2f2cdff5dc89c708e39da417e51c854`.

## Your own soundfonts

Any other `.sf2` you drop in here gets baked into *your* builds, but
`.gitignore` keeps it out of the repository. Only commit soundfonts whose
licence allows redistribution; SC-55 sample sets generally do not.
