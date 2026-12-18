# Mirror's Edge launcher

A small Switch homebrew app that sets up the game's files and then starts `mirrorsedge-nx.nro`. It reads the
player's own copy of the game: a disc image or an extracted disc. It updates itself, the game's NRO and its shader
library from this repository's releases.

Its pictures are in `romfs/`, built into the NRO:
- `background.jpg`: the right part of a screenshot of this port running (the city, no character).
- `Switch_A.png`, `Switch_B.png`, `Switch_Plus.png`: from Xelu's Free Controller & Key Prompts by Nicolae "Xelu"
  Berbece (thoseawesomeguys.com/prompts), public domain (CC0).
- `fonts/`: Fira Sans (regular, semibold) by the Mozilla Foundation, Telefonica and Carrois, under the SIL Open Font
  License 1.1 (`fonts/FiraSans-OFL.txt`); the game's own font is in its packages and can't ship here.
- `icon.jpg` (the NRO's icon) was made for this launcher from its background screenshot.

## Use

1. Put `mirrorsedge-launcher.nro` (from the releases) in `sdmc:/switch/mirrorsedge-launcher/` and the game's SD
   package in `sdmc:/switch/mirrorsedge-nx/` as usual.
2. Copy one of these to the SD card:
   - a disc image, `switch/mirrorsedge-nx/<name>.iso` or at the SD root. A FAT32 card can't hold a file over 4 GB, so
     split the image into numbered parts: `<name>.iso.1`, `<name>.iso.2` ... (`split -b 4000M -d --numeric-suffixes=1
     <name>.iso <name>.iso.` makes them, and 7-Zip's `.001` parts work too).
   - an extracted disc, a folder with `default.xex` and `TdGame/` in `switch/mirrorsedge-nx/` or at the SD root.
3. Start the launcher from a game (hold R as it opens), so the game gets the full memory, and choose Set up game
   files.

An image is extracted into `game_root.partial`, which is renamed to `game_root` once every file is written. If it is
stopped, the next run writes over the same folder. An extracted folder is moved (renamed), not copied. A `game_root`
that is already there is kept as `game_root.old`. The launcher deletes nothing, and the image stays on the card.
`$SystemUpdate` is left out because the game never reads it.

Autoplay (on the main menu, A switches it on and off) starts the game by itself on later starts, as long as its files
check out: the launcher shows only a short start screen; press B on it to get the menu. The choice is kept in
`switch/mirrorsedge-launcher/launcher.ini` (`autoplay = true`).

Language (on the main menu, A goes to the next one) sets the game's language: System (the console's), English,
French, German, Italian, Spanish or Russian, the languages on the disc. It is the `language` key of the game's
`mirrorsedge.toml`, read when the game starts.

Move to system memory copies `game_root` into the console's system memory (the user partition, as
`nand:/mirrorsedge-nx/game_root`) and then deletes it from the SD card; the game uses that copy whenever it is there.
It needs the game's size (about 6 GB) free there plus 2 GB left for the system, and says how much is free when there
isn't enough. Files are copied into `game_root.partial` and checked for size, and only then renamed, so a stopped
move leaves the SD card's copy in use and picks up where it stopped the next time. Move to SD card does the reverse.

The launcher looks for a newer version of itself when its menu opens, on the GitHub release this repository marks
latest (tag `launcher-v<version>`, asset `mirrorsedge-launcher.nro`). The launcher and the game update together: one
Update row on the menu downloads the game's build first (below), then the launcher's NRO next to itself (`.new`),
checks that it is an NRO, puts it in place of the running one and starts it.
On the Switch the connection is checked against the console's own certificate store. Without a network the check just
says so.

## Game updates

The same release carries the game's NRO, its shader library (`banjo_shaders.mesp` and its `.idx`, about 520 MB) and
`manifest.txt` (`version <build>`, then `file <size> <name>` lines, the shader library among them). When the
menu opens, the launcher reads the manifest of the latest release, and Check for updates becomes Update when
its build is not the one in `switch/mirrorsedge-nx/game_build.txt` (or the launcher is older). Each file is downloaded next to its old one
(`.new`), checked for size (and an NRO for being one), and only when all are in do they replace the old ones. The game
NRO runs only on your own game files. `mirrorsedge.toml` is merged, not replaced: the release's settings come in, but your
menu choices (language, resolution, buttons, `input_*`, `menu_*`), your Coalesced.ini checksum and keys the release
doesn't set stay as you had them.

## Build

- Switch: `make` (devkitPro with libnx, switch-sdl2, switch-sdl2_image, switch-sdl2_ttf and switch-curl). The
  version is `APP_VERSION` in the Makefile (`make clean` after changing it: make does not rebuild for it); a release is
  tagged `launcher-v<version>`. A console test build
  that sets up its own folder instead of the real one: `make DEFINES='-DLAUNCHER_GAME_DIR=\"switch/<folder>/\"'`.
- Linux, for testing: `make linux` gives `build-linux/mirrorsedge-launcher` (run it from this folder, it reads
  `romfs/`; it needs libcurl). `--sd DIR` stands in for the SD card, `--self FILE` is the NRO an update replaces
  (`make linux APP_VERSION=0.0.1` makes a build that finds the latest release newer);
  `--script a,down,a,wait --shot out.bmp` drives it and saves the last frame (with `SDL_VIDEODRIVER=offscreen`);
  `--extract IMAGE... OUT` only extracts.
- Check: `python3 tests/xdvdfs_test.py` packs a test disc (whole and in three parts), extracts it and compares every
  file. `--pack DIR OUT.iso` packs any folder as an XGD2 image.
