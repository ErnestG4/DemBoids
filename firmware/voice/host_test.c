// SPDX-License-Identifier: AGPL-3.0-or-later
// Runs the voice on a computer: reads an exported event, renders one note in blocks as the firmware would, and writes raw 16-bit samples.
//   host_test EVENT OUT.raw SEMITONES HOLD_SECONDS MODE [REPEATS]     MODE: 0 speed, 1 stretched, 2 cycles
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dem_voice.h"

#define BLOCK 128
#define OUTPUT_RATE 48000

int main(int argc, char **argv)
{
    if (argc < 6) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 3;
    uint32_t h[8];
    char magic[4];
    if (fread(magic, 4, 1, f) != 1 || memcmp(magic, "DEMB", 4) || fread(h, 4, 8, f) != 8) return 4;
    dem_event e = {0};
    e.rate = (uint16_t)h[0]; e.mode = (uint8_t)h[1]; e.samples = h[2]; e.loop_a = h[3]; e.loop_b = h[4]; e.marks = h[5]; e.mark_loop_a = h[6]; e.mark_loop_b = h[7];
    uint8_t *adpcm = malloc((e.samples + 1) / 2);
    uint16_t *gaps = malloc(2 * e.marks + 2);
    if (fread(adpcm, 1, (e.samples + 1) / 2, f) != (e.samples + 1) / 2) return 5;
    if (e.marks && fread(gaps, 2, e.marks, f) != e.marks) return 6;
    fclose(f);
    e.adpcm = adpcm;
    e.mark_gaps = gaps;
    int16_t *pcm = malloc(2 * e.samples);
    uint32_t pitch = (uint32_t)(65536.0 * pow(2.0, atof(argv[3]) / 12.0));
    long hold = (long)(atof(argv[4]) * OUTPUT_RATE);
    int mode = atoi(argv[5]);
    int repeats = argc > 6 ? atoi(argv[6]) : 1;
    FILE *o = repeats == 1 ? fopen(argv[2], "wb") : NULL;
    long total = 0;
    for (int r = 0; r < repeats; r++) {
        dem_voice v;
        dem_stream stream;
        dem_stream_start(&stream, &e, pcm);
        dem_start(&v, &stream, pitch, 32767, OUTPUT_RATE, (uint8_t)mode);
        long done = 0;
        for (;;) {
            int32_t out[BLOCK];
            memset(out, 0, sizeof out);
            if (done >= hold && v.held) dem_release(&v);
            int more = dem_render(&v, out, BLOCK);
            if (o) {
                int16_t raw[BLOCK];
                for (int i = 0; i < BLOCK; i++) raw[i] = (int16_t)(out[i] > 32767 ? 32767 : out[i] < -32768 ? -32768 : out[i]);
                fwrite(raw, 2, BLOCK, o);
            } else {
                volatile int32_t sink = out[0];
                (void)sink;
            }
            done += BLOCK;
            total += BLOCK;
            if (!more || done > 60 * OUTPUT_RATE) break;
        }
    }
    if (o) fclose(o);
    printf("%ld\n", total);
    return 0;
}
