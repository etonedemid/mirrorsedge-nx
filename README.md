# mirrorsedge-nx

Mirror's Edge (Xbox 360, 2008) recompiled to run natively on a Nintendo Switch as homebrew.

I recommend 1683/998/2333 for maximum smoothness (YES OC RAM IT'S IMPORTANT)

MOVING TO SYSTEM NAND IS **HIGHLY RECOMMENDED**

PAL region

<img width="1280" height="720" alt="2026113015522400-A6B5C464EA1419F6369E48D9CFA23E77" src="https://github.com/user-attachments/assets/14e8a8f5-88b9-46f3-bafe-d477eef936a4" />


It's built on renut_nx_ultimate_base (katamari-nx with reNut's renderer). The Mirror's Edge code lives in `app/src/me`,
and `docs/mirrorsedge-notes.md` logs every fix and measurement.


## Running it

You need a Switch running Atmosphere and the game's extracted files 

1. Install the launcher
2. Copy the game's files into `switch/mirrorsedge-nx/game_root/`
3. Start the launcher
4. 
The first start takes longer while the game indexes its files and fills the pipeline cache.



GPL-3.0, see `LICENSE`. Third-party code and its licenses are listed in `THIRD_PARTY_NOTICES.md`. Mirror's Edge is a
trademark of Electronic Arts. This project isn't affiliated with EA or DICE.
Thank you Xelu for the gamepad glyphs
