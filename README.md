# Waymark

An Android app that plays Super Nintendo games you import yourself. For the USA versions of Secret of Mana and Lufia II it adds
story markers (yellow), side-quest and chest markers (blue), cheats, IPS/BPS mods and a CRT filter.

No game data is included. Snes9x is used as the emulator core; its license allows non-commercial use only, so do not
sell this app or put ads in it (see `app/src/main/assets/snes9x-license.txt`).

The APK is signed with the key in the `WAYMARK_KEY` repository secret (base64 of a PKCS12 file). Without it, each build
uses a throwaway key and cannot install over an earlier one.

Memory addresses and data formats come from public research: verdite-project/secret-of-mana-decomp and lufia-2-disasm, cidwel/som-decomp,
Moppu/SecretOfManaRandomizer and wiki.superfamicom.org. The code here was written from those descriptions.
