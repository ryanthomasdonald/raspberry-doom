# WADs

Everything in this folder is copied to the `WADs/` folder on the SD card's
boot partition when the image is built.

* `doom1.wad` is the DOOM shareware IWAD, v1.9 (id Software, 1995), which id
  allows to be freely distributed unmodified.
  MD5 `f0cefca49926d00903cf57551d901abe`,
  SHA-256 `1d7d43be501e67d927e415e0b8f3e29c3bf33075e859721816f652a526cac771`.
* Any other WAD you drop in here (`doom.wad`, `doom2.wad`, PWADs, ...) gets
  baked into *your* builds, but `.gitignore` keeps it out of the repository.
  Registered/commercial WADs must not be committed.

You can also copy WADs straight onto the SD card's `RDOOMBOOT` partition
after flashing, with no rebuild needed.
