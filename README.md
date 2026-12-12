<!-- SPDX-License-Identifier: AGPL-3.0-or-later -->
# DemBoids

**Birds as a synth on the M-VAVE FM-1.** 128 real calls from 22 species, crushed to 4-bit ADPCM and playable from the keys, with a built-in
16-bar bird beat, an echo and a reverb. It runs on a real FM-1. Free, made to share, not for sale. Controls, testing and building:
`DEMBOIDS.md`.

Its sister firmware, PhonemeTaylor (a scat and rap synth), grew here and moved out to its own repository.

## Credits

Everything here stands on other people's work. Thank you.

- **The bird recordings** (35 of them, from Wikimedia Commons, many first shared on xeno-canto): **Jonathon Jongsma** (22), **Bushman** (2),
  **Benjamin Mayer**, **Eric B**, **Darwin Long**, **Darwin Long and Peter Otto**, **Matthias Sirch**, **Alexander Kurthy**, **Kuco**,
  **James Ray**, **Sander Pieterse**, and two whose author Commons doesn't give. Each one, with its link and licence:
  `firmware/src/KIT_CREDITS.md`.
- **Dinghy**, the FM-1 firmware platform this is built on ([zvenson/dinghy](https://github.com/zvenson/dinghy); its README is kept as
  `DINGHY.md`): Leo Kuroshita (@kurogedelic), Hügelton Instruments ([Felucca](https://github.com/hugelton/Felucca)); the changes of
  [SLOOP](https://github.com/isod89/sloop-fm1) (isod89); the SMK-37 layer by M. Geisler (genkigenki/makkuro,
  [sloop-fm1](https://github.com/genkigenki/sloop-fm1)); the TRS MIDI ring from Felucca [Salt] by ChanceTheMaker (found by keremimo); the
  update loader's screen after [Skiff](https://github.com/illuminus5/skiff) by illuminus5; storage, wiring, tests and the CI from OberVave by
  zvenson. Who made what, file by file: `LICENSING.md`.
- **The screen font** is Terminus by Dimitar Zhekov (SIL OFL 1.1, `assets/fonts/Terminus-LICENSE.txt`).
- **The echo** follows PocketDynamo's TapeEcho, by the same author as this firmware.

"M-VAVE" and "FM-1" belong to their owners; this isn't made or endorsed by them.

## Licences

- DemBoids' own code (`firmware/src/demboids.c`, `firmware/voice/`) is **AGPL-3.0-or-later**: `LICENSE.AGPL`.
- Dinghy's platform files are **GPL-3.0-only** (`LICENSE`), and changes made to them here stay under it. The two licences allow combining
  (section 13 of each). File by file: `LICENSING.md`.
- **The bird sounds** in `firmware/src/demboids_kit.h` are adapted from the recordings above (cut, crushed to 4-bit ADPCM) and stay under
  each recording's own licence, listed in `KIT_CREDITS.md`: mostly CC BY-SA (2.5, 3.0 and 4.0, so adaptations are shared alike), some
  CC BY 4.0, one public domain.

## If something here is yours

If you hold rights in anything in this repository and want it credited differently, changed or taken down, open an issue and it will be
done.
