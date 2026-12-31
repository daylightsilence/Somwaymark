# Waymark

An Android app that plays Super Nintendo games you import yourself, with story markers, cheats and mods.

**[Download the newest version](https://github.com/daylightsilence/somwaymark/releases/latest)** and open `waymark.apk` on your phone (Android 8 or later).

## Supported games

These need the **USA version** of the game. You supply your own ROM.

| Game | Story marker (yellow) | Side marker (blue) | Cheats | 3D world |
|---|---|---|---|---|
| Secret of Mana | Yes | Yes | Money, experience, attacks always at 100% | No |
| Chrono Trigger | Yes | Chests | Money, experience, battle gauge always full | Test version |
| Lufia II: Rise of the Sinistrals | Yes | Yes | Money, experience, IP gauge always full, no random battles on the world map | Test version |
| The Legend of Zelda: A Link to the Past | Yes | Yes | Rupees, hearts always full, magic, arrows and bombs always full | No |
| Super Metroid | Yes | Yes | Energy always full, missiles and Power Bombs always full | No |

Other Super Nintendo games can be played too, without markers, cheats or 3D.

For every game: IPS and BPS mods, save states, fast forward, rewind, a CRT filter, buttons you can change, and save import and export.

## The 3D world

In the menu under **Mods**. The places you walk through are rebuilt in 3D, each time you play, from the map, wall and sprite data the game
itself keeps in memory. There are two styles: HD-2D keeps the pixels, polygon (an experiment) turns everything into plain lit shapes
with solid figures. World maps, menus and places with a background that moves by itself stay in 2D, and so do the battles of Lufia II.
`core/patch.sh` adds a read-only look at the video chip to the Snes9x core for it.

## Good to know

No game data is included. Snes9x is used as the emulator core; its license allows non-commercial use only, so do not
sell this app or put ads in it (see `app/src/main/assets/snes9x-license.txt`).

Builds are signed with a key kept in the repository secret `WAYMARK_KEY`, never in the code, so updates install over each other.

Memory addresses and data formats come from public research: BelthasarProject, ct_disassembly, CTViewer and the notes of Triggered Chrono (Chrono Trigger), snesrev/zelda3, snesrev/sm and theonlydude/RandomMetroidSolver, verdite-project/secret-of-mana-decomp and lufia-2-disasm (Lufia II), cidwel/som-decomp,
Moppu/SecretOfManaRandomizer and wiki.superfamicom.org. The code here was written from those descriptions.
