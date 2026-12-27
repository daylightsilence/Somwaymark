# Waymark

An Android app that plays Super Nintendo games you import yourself. For the USA versions of Secret of Mana, Chrono Trigger, Lufia II, A Link to the Past and Super Metroid it adds
story markers (yellow), side-quest and chest markers (blue), cheats, IPS/BPS mods and a CRT filter.

No game data is included. Snes9x is used as the emulator core; its license allows non-commercial use only, so do not
sell this app or put ads in it (see `app/src/main/assets/snes9x-license.txt`).

Builds are signed with a key kept in the repository secret `WAYMARK_KEY`, never in the code, so updates install over each other.

Memory addresses and data formats come from public research: BelthasarProject and ct_disassembly (Chrono Trigger), snesrev/zelda3, snesrev/sm and theonlydude/RandomMetroidSolver, verdite-project/secret-of-mana-decomp and lufia-2-disasm, cidwel/som-decomp,
Moppu/SecretOfManaRandomizer and wiki.superfamicom.org. The code here was written from those descriptions.
