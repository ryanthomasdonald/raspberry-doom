rdoom-sight - build Raspberry DOOM's sight tables on your computer
==================================================================

Some big add-on WADs ship maps without a "sight table" (REJECT), which
DOOM uses to know at once which monsters can't possibly see you. Raspberry
DOOM builds the missing ones itself, but on a Pi a big megawad can take
hours. rdoom-sight builds exactly the same tables on a Mac, a Linux PC or
a Windows PC, many times faster, straight onto the SD card.

1. Put the Raspberry DOOM SD card in your computer.
2. Run rdoom-sight:
     Mac: double-click rdoom-sight (the first time, macOS says it can't
          check the developer: right-click it, choose Open, then Open
          again; or in Terminal: xattr -d com.apple.quarantine rdoom-sight).
          Or in Terminal: ./rdoom-sight
     Linux: ./rdoom-sight
     Windows: double-click rdoom-sight.exe (the first time, SmartScreen
          may say it doesn't know the program: More info, Run anyway).
          Or in a Command Prompt: rdoom-sight
   It finds the card, lists the games that need tables, and asks which to
   build ("all" for every one). Ctrl-C stops; what's built is kept, and
   the next run goes on from there.
3. Eject the card safely and put it back in the Pi. The boot menu sees the
   tables are there and starts the game straight away.

The card isn't where rdoom-sight looks (/Volumes on a Mac, /media or
/run/media on Linux, the drives on Windows)? Give its folder:
./rdoom-sight /Volumes/NAME (on Windows: rdoom-sight E:)

(Double-clicked on Windows, its window waits for Enter at the end.)

The card shows as two drives: RDOOMBOOT (the system's; give that one, or
let rdoom-sight find it) and RDOOMDATA (yours: your WADs, found by
itself). The tables go in rdoom/cache/sight/<game>/ on RDOOMDATA (on
RDOOMBOOT for a card without it). They are identical, to the byte, to
the ones the Pi would build.
