# mirrorsedge-nx

Mirror's Edge (Xbox 360, 2008) recompiled to run natively on a Nintendo Switch as homebrew.

I recommend 1683/998/2333 for maximum smoothness (YES OC RAM IT'S IMPORTANT)

MOVING TO SYSTEM NAND IS **HIGHLY RECOMMENDED**

PAL region

<img width="1280" height="720" alt="2026113015522400-A6B5C464EA1419F6369E48D9CFA23E77" src="https://github.com/user-attachments/assets/14e8a8f5-88b9-46f3-bafe-d477eef936a4" />


It's built on renut_nx_ultimate_base (katamari-nx with reNut's renderer). The Mirror's Edge code lives in `app/src/me`,
and `docs/mirrorsedge-notes.md` logs every fix and measurement.

This repository holds no game files and no code generated from them. The one exception is the launcher's background, a
screenshot of the port running (`launcher/romfs/background.jpg`). The releases hold the launcher
(`mirrorsedge-launcher.nro`), the game's NRO (`mirrorsedge-nx.nro`) and its shader library (`banjo_shaders.mesp` and
its `.idx`: the game's shaders translated for the Switch's GPU). They run only on your own copy of the game: they don't
carry the game's files (`default.xex`, `TdGame/`).

## Running it

You need a Switch running Atmosphere and the Xbox 360 game's files (an extracted disc with `default.xex` and `TdGame/`).

1. Put the NRO, `mirrorsedge.toml` and the shader library (`banjo_shaders.mesp` and its `.idx`) in
   `switch/mirrorsedge-nx/` on the SD card. All of them are in the latest release, and the launcher's Update game
   downloads them there; the SD package (extracted to the root of the SD card) has them too.
2. Copy the game's files into `switch/mirrorsedge-nx/game_root/`, so `game_root/default.xex` and `game_root/TdGame/`
   exist. Or let the launcher do it from your disc image or extracted disc, and start the game from it: get
   `mirrorsedge-launcher.nro` from the releases and see `launcher/README.md`.
3. Start `mirrorsedge-nx.nro` with full RAM: open the homebrew menu through a game (hold R) or use a forwarder. The
   album applet doesn't have enough memory.

The first start takes longer while the game indexes its files and fills the pipeline cache. Settings are in
`mirrorsedge.toml`.

The game's text says Nintendo Switch where it said Xbox 360, and its button prompts show the Switch's buttons (Xelu's
CC0 glyphs). Both are applied as the game runs; the game files are not changed. The Controls screen shows a Switch
instead of the Xbox 360 pad when `switch_pad.dds` is next to the NRO: `tools/me_switch_pad.py` makes it from a photo
of a Switch, and the releases carry one.

The game's own render thread sets the frame rate in most scenes (about 11 us of CPU per draw call), so the CPU clock
matters more than the GPU clock. The SD package runs the disc's unedited Coalesced.ini, which costs a few fps where the
GPU is the limit.

## Building

`docs/building.md` covers the toolchain and the steps. Point `app/assets` at the folder with `default.xex`. The Switch
build used for the numbers above is `ninja -C app/out/switch-pgo-use` (PGO and LTO, profile in `pgo-inplace/`).

## License

GPL-3.0, see `LICENSE`. Third-party code and its licenses are listed in `THIRD_PARTY_NOTICES.md`. Mirror's Edge is a
trademark of Electronic Arts. This project isn't affiliated with EA or DICE.
