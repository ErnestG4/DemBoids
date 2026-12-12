<!-- SPDX-License-Identifier: AGPL-3.0-or-later -->
# DemBoids 0.0: weekend test build

Birds as a synth on a stock M-VAVE FM-1. 128 real calls from 22 species, crushed to 4-bit ADPCM, playable from the keys, with a
built-in 16-bar beat.

**The scat machine has moved out.** It grew here as the Autoscats and is now its own firmware, PhonemeTaylor, in
`../phonemetaylor-fw/` (see `PHONEMETAYLOR.md` there). Each one now has the flash and RAM to itself.

**It runs on a real FM-1.** First flashed on 2026-11-06, from a Mac, and it worked first time: spamming keys over the beat peaked at about 12% CPU on
the screen's meter.

The package is `build/demboids.fwsc`: 612,228 bytes, identity `FM-1_960`,
SHA-256 `8788864c2da078ea144f430a8ec77b93d21ca46cdad68b7edffc05c456e5b272`. **That's byte for byte the birds-and-effects build you already
flashed and ran** before the scat machine was added: taking the scat machine back out gives exactly the same package.

**Settings go back to defaults once** if a scat build was installed in between, because the saved settings shrink again.
Flash: 497,060 of 581,564 bytes used, about 84 KB free.

## Controls

| Control | What it does |
| --- | --- |
| Keys | Play the chosen bird. A held key sustains; let go and the call finishes |
| PRESETS | The recording |
| KNOB 1 | The call within that recording |
| KNOB 2 | How it plays: AUTO, STRETCH (keeps its length) or SPEED (costs least) |
| KNOB 3 | Tuning, in semitones |
| KNOB 4 | The beat's tempo, 60 to 200 BPM |
| PLAY | The beat, on and off |
| HOME | The call as recorded |
| FX | Toggles the effects page, below |
| OCT- / OCT+ | The octave |
| MASTER | The volume |
| MIDI in | Notes play the bird; START and STOP run the beat |

On the effects page, the keys and beat still play, and the knobs become:

| Control | What it does |
| --- | --- |
| KNOB 1 | Echo time, 1 to 16 sixteenths of the beat. The head glides there, so changes bend the repeats like tape |
| KNOB 2 | Echo feedback, 0 to 20 |
| KNOB 3 | Echo level, 0 to 20 |
| KNOB 4 | Reverb level, 0 to 20 |
| ALGORITHM | Reverb decay, 1 to 8 (about 0.8 s to 14 s as designed; not measured at each step) |

### Effects on the beat

In the beat, low hits stay dry, ticks send a little, and calls and chops send the most. Keys send a fair amount.

The bottom of the screen shows `CPU`, `PEAK` and `V`: this half-second's load, its peak, and the voices sounding. **Those are the numbers
to report back from a real unit.** Settings are saved about 2 seconds after a change, once nothing is sounding.

## Flashing from Windows

Your teardown notes' rule comes first: **no flashing without a fresh full-flash backup.** Do these in order.

### 1. Give the FM-1 back to Windows

It's currently shared with WSL. In an Administrator PowerShell:

```powershell
usbipd detach --busid 5-4     # only if it's attached; an error here is fine
usbipd unbind --busid 5-4
```

Replug it. The bus ID can change, so check `usbipd list` first. The FM-1 should show up as Windows audio and MIDI again.

### 2. Back up the whole flash

This uses [MvaveFM1Unbricker](https://github.com/Quixotic7/MvaveFM1Unbricker), a third-party tool, MIT licensed and unofficial. Read its
safety rules and `UNBRICK-GUIDE.md` first. It needs Python 3.9 or newer, an Administrator PowerShell, and a data cable plugged straight into
the PC with no hub.

```powershell
git clone https://github.com/Quixotic7/MvaveFM1Unbricker
cd MvaveFM1Unbricker
py fm1_unbrick.py setup
py fm1_unbrick.py softkey            # for stock or Felucca-family firmware; type UBOOT when asked
py fm1_unbrick.py backup C:\FM1-backup
```

- `softkey` puts the FM-1 in ROM boot, where it appears as a USB disk called `WL82 UBOOT1.00`. **If Windows offers to format that disk, click
  Cancel.** If `softkey` doesn't work, its README lists other ways in, such as holding OCT-, OCT+ and HOME for 5 s, then power on while holding OCT-.
- `backup` reads all 1 MiB twice. Keep the result somewhere safe, and not only on the PC you're flashing from.
- Power-cycle the FM-1 afterwards to return to normal.

Also download the official `FM-1.fwsc` (V15) from <https://www.m-vave.com/product?id=fm-1>. It's your way back to stock.

**A limit worth knowing first:** the Unbricker's README documents restoring firmware from a `.fwsc`, not writing a full `.bin` dump back. So the
backup protects your data, but getting songs and settings back from it may take manual work. If there's anything on the unit you care about,
read that guide before going further.

### 3. Install DemBoids

The build is inside WSL, and Windows can reach it at
`\\wsl.localhost\<your distro>\home\combust\mvave\fm1\firmware\demboids-fw`. From a PowerShell in that folder, or a copy of it:

```powershell
py -m pip install mido python-rtmidi
py tools\fm1_install.py --info
py tools\fm1_install.py build\demboids.fwsc
```

`--info` is only a read: it reports what the FM-1 is running. The install then asks you to confirm, and at the end it checks that the FM-1 reports
`FM-1_960`. If it refuses because of a different update loader, stop and tell me rather than reaching for `--force`.

### 4. If something goes wrong

| What you see | What to do |
| --- | --- |
| A red `DEMBOIDS CRASH` screen | Photograph the three numbers: they say exactly where. It reboots after 8 s |
| It won't start, or crashes at boot | Hold **OCT-** while switching on: `DEMBOIDS USB RESCUE`, audio off. Install again, or install `FM-1.fwsc` |
| The install was cut off | Replug and run the install again: it finishes the write |
| Rescue won't come up | ROM boot, as in step 2, then `py fm1_unbrick.py restore FM-1.fwsc` (it backs up first and writes only the firmware region) |
| Back to stock | `py tools\fm1_install.py FM-1.fwsc`, or the Unbricker's `restore` |

The mask-ROM boot mode can't be erased, which is your recovery floor. A settings sector may still differ after going back to stock; I haven't tested
how stock firmware treats what DemBoids leaves at `0xFC000`.

## What's been tested, in the emulator

All of this ran with `FM1_STRICT=1` at 360 MHz, except the host tests.

| Test | Result |
| --- | --- |
| Every one of the 128 calls in turn | No crash, no silent stretches |
| The beat past its 32 s loop | No crash, no clipped samples, bars exactly 2000 ms |
| The beat against the prototype you loved | Envelope correlation 0.977 |
| Worst block, the beat with effects | 1,703 us, 29.3% of the 5.8 ms deadline |
| Worst block, the beat, 12 held keys and every effect at maximum | 1,597 us, 27.5%. **It clips hard:** 31,388 samples at full scale in 6 s (the emulator's own check, rerun on 2026-11-07) |
| Effects at maximum, one note, then nothing | No runaway: falls to a steady -74 dB within about 20 s |
| Echo repeats at 3/16, 120 BPM | About 380 ms measured in 10 ms steps, against 375 expected |
| Reverb tail at default level | Fades to about -97 dB within about 3 s, and left and right differ |
| Effect levels at zero | No wet signal at all: left equals right exactly, and silence after the note |
| Tuning, the owl | 358.5 Hz against about 359 expected; tune and octave move it exactly |
| Modes, tune, tempo, octave, HOME | Work, and the screen follows |
| Settings across a restart | Kept |
| USB rescue | Comes up, audio off |
| Dinghy's host tests against this package | All pass, including simulated install and resume, and refusing wrong packages |
| The default beat with effects, 35 s | Peaks at 92% of full scale, never reaches it |
| After the scat machine moved out (2026-11-08) | The package is byte-identical to the birds-and-effects build, `8788864c…`; Dinghy's tests pass; the beat with two keys and the FX page runs, 17.3% worst block |

Listen to these captures from the emulator in `docs/birds/firmware/`: `beat_120_on_firmware.wav`, `keys_six_birds_on_firmware.wav` and
`every_call_in_turn.wav`, and `beat_120_with_fx.wav` with the effects at their defaults.

## Not tested, or not done

- **Clipping checks before 2026-11-07 were wrong.** The emulator writes full scale as 0.5, and the old check looked for 0.99. Rerun with the right
  threshold, the defaults are clean, but 12 bird keys with every effect at maximum clip hard. Even two held keys over the beat touch full scale
  (75 samples in 6 s, the same before and after the split).
- **Long-term use on hardware.** The first flash worked, but controls, settings across a restart and USB rescue have only been tested in the emulator so far.
- **The FM-1 host app test** still runs Dinghy's own `dinghy.c`, not `demboids.c`. DemBoids itself was tested in the emulator.
- **Voice stealing can click.** Past 12 voices the oldest stops dead. Decoded audio has 224 KB; if a call is pushed out, voices playing it stop.
- **No sequencer editing or MIDI clock sync.** The beat is fixed. About 84 KB of flash and 23 KB of pool RAM are free.
- **How the effects sound** is unjudged: these tests only show they behave. The reverb may ring metallically on some sounds.
- **Pitch and vowels** can't be moved separately except on birds with marked cycles.
- **Some sounds may still be duds.** Hum pruning can't catch everything, as the airplane showed.

## Rebuilding

```sh
JIELI_TOOLCHAIN=~/.jieli/toolchain AC79_SDK=~/fw-AC79_AIoT_SDK PYTHON=<a Python with Pillow and fontTools> ./build.sh
```

The kit is generated by `tools/demboids.py --firmware firmware/src/demboids_kit.h`, from the main project.

## Licences

Shared freely, with every credit given (see `README.md`). If you hold rights in anything here and want it changed or taken down, open an issue.

- **DemBoids' own code** (`firmware/src/demboids.c`, `firmware/voice/`) is AGPL-3.0-or-later (`LICENSE.AGPL`). The echo follows the design of
  PocketDynamo's `TapeEcho`, by the same author.
- **The platform underneath** is Dinghy's, GPL-3.0-only (`LICENSE`), and keeps its notices; changes made to its files here stay under it.
  The two are combined under section 13 of each licence.
- **JieLi SDK files** go into the package at build time and are Apache-2.0, kept with their notice.
- **The kit** is adapted from recordings, nearly all CC BY-SA, some CC BY, one public domain. Each is credited with its link and licence in
  `firmware/src/KIT_CREDITS.md` (two sources have no author listed on Commons), and the adapted sounds stay under those licences, shared
  alike.
