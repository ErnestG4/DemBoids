// SPDX-License-Identifier: AGPL-3.0-or-later
// DemBoids effects: a tape echo and a small reverb, in integers. All of the wet path runs below the output rate, to save RAM and CPU.
#ifndef DEM_FX_H
#define DEM_FX_H
#include <stdint.h>

#ifndef DEM_HOT
#define DEM_HOT
#endif

#define DEM_DECAYS 8u
#define DEM_ECHO_MAX_FRAMES (22000u * 3u)    // the longest echo, in output frames

// Settings: amounts are Q15. Echo time is in output frames, and glides there, so a change bends the repeats like tape.
void dem_fx_clear(void);
void dem_fx_echo(uint32_t frames, int32_t feedback, int32_t mix);
void dem_fx_reverb(uint32_t decay, int32_t mix);
// send: n mono frames going into the effects. out: n stereo frames to add the wet sound to.
DEM_HOT void dem_fx_process(const int32_t *send, int32_t *out, uint32_t n);
#endif
