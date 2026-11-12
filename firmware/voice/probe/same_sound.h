// SPDX-License-Identifier: AGPL-3.0-or-later
// A checksum of every sample a voice makes, so the FM-1 build and a computer's build can be shown to make the same sound.
#ifndef SAME_SOUND_H
#define SAME_SOUND_H
#include <stdint.h>
#include "../dem_voice.h"

static uint32_t same_sound(const dem_event *e, int16_t *pcm, uint8_t mode, uint32_t pitch, uint8_t hold, int blocks)
{
    static dem_voice v;
    static dem_stream stream;
    static int32_t block[128];
    uint32_t hash = 2166136261u;
    dem_stream_start(&stream, e, pcm);
    dem_start(&v, &stream, pitch, 32767, 44100, mode);
    if (!hold) dem_release(&v);
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < 128; i++) block[i] = 0;
        int more = dem_render(&v, block, 128);
        for (int i = 0; i < 128; i++) hash = (hash ^ (uint32_t)block[i]) * 16777619u;
        if (!more) {
            dem_stream_start(&stream, e, pcm);
            dem_start(&v, &stream, pitch, 32767, 44100, mode);
            if (!hold) dem_release(&v);
        }
    }
    return hash;
}
static const struct { uint8_t event, mode; uint32_t pitch; uint8_t hold; } SAME_CASES[] = {
    {0, DEM_STRETCHED, 65536u, 0}, {0, DEM_STRETCHED, 131072u, 0}, {0, DEM_STRETCHED, 46341u, 1}, {0, DEM_SPEED, 131072u, 0}, {1, DEM_STRETCHED, 87427u, 0},
    {2, DEM_CYCLES, 65536u, 0}, {2, DEM_CYCLES, 131072u, 0}, {2, DEM_CYCLES, 32768u, 1}, {3, DEM_CYCLES, 98304u, 0}, {4, DEM_SPEED, 43691u, 1},
};
#define SAME_N (sizeof SAME_CASES / sizeof SAME_CASES[0])
#endif
