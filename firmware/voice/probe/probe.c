// SPDX-License-Identifier: AGPL-3.0-or-later
// Times the DemBoids voice in 128-frame blocks, the FM-1's half buffer, with TIMER4 at 24 MHz. Results are left in RAM for FM1_DUMPRAM to read.
#include <stdint.h>
#include "../dem_voice.h"
#include "same_sound.h"

extern const dem_event EVENTS[];     // generated: 0 crow, 1 raven, 2 owl, 3 loon, 4 white-throat
#define T4 (*(volatile uint32_t *)0x10804u)
#define RESULTS ((volatile uint32_t *)0x01C70000u)
#define BLOCK 128
#define BLOCKS 400
#define ONE 65536u
#define TWO 131072u
#define POOL_SIZE 0x50000u

typedef struct { uint8_t event, mode; uint32_t pitch; uint8_t hold; } part;
typedef struct { const part *parts; uint8_t parts_n, voices; } test;

static const part CROW_STRETCH[] = {{0, DEM_STRETCHED, ONE, 0}}, CROW_STRETCH_UP[] = {{0, DEM_STRETCHED, TWO, 0}}, CROW_HELD[] = {{0, DEM_STRETCHED, ONE, 1}};
static const part CROW_SPEED[] = {{0, DEM_SPEED, ONE, 0}}, CROW_SPEED_UP[] = {{0, DEM_SPEED, TWO, 0}};
static const part OWL[] = {{2, DEM_CYCLES, ONE, 0}}, OWL_UP[] = {{2, DEM_CYCLES, TWO, 0}};
static const part LOON[] = {{3, DEM_CYCLES, ONE, 0}}, LOON_UP[] = {{3, DEM_CYCLES, TWO, 0}};
static const part WHITE[] = {{4, DEM_SPEED, ONE, 0}};
static const part MIX[] = {{0, DEM_STRETCHED, ONE, 0}, {1, DEM_STRETCHED, ONE, 0}, {2, DEM_CYCLES, ONE, 0}, {4, DEM_SPEED, ONE, 0}};
static const part STRETCHES[] = {{1, DEM_STRETCHED, ONE, 0}, {0, DEM_STRETCHED, ONE, 0}};
static const test TESTS[] = {
    {CROW_STRETCH, 1, 1}, {CROW_STRETCH_UP, 1, 1}, {CROW_HELD, 1, 1}, {CROW_SPEED, 1, 1}, {CROW_SPEED_UP, 1, 1},
    {OWL, 1, 1}, {OWL_UP, 1, 1}, {LOON, 1, 1}, {LOON_UP, 1, 1}, {WHITE, 1, 1},
    {MIX, 4, 4}, {MIX, 4, 8}, {MIX, 4, 12}, {MIX, 4, 16}, {STRETCHES, 2, 8}, {STRETCHES, 2, 16},
};

static dem_voice voices[16];
static int16_t *buffers[16];
static int16_t pool[POOL_SIZE / 2];
static int32_t out[BLOCK];

extern char __bss_start[], __bss_end[], __voice_start[], __voice_end[], __voice_load[];
void (*volatile start_fn)(dem_voice *, dem_stream *, uint32_t, int32_t, uint32_t, uint8_t);
static dem_stream streams[16];
void (*volatile release_fn)(dem_voice *);
int (*volatile render_fn)(dem_voice *, int32_t *, int);

void *memset(void *d, int c, unsigned n) { char *p = d; while (n--) *p++ = (char)c; return d; }
void *memcpy(void *d, const void *s, unsigned n) { char *p = d; const char *q = s; while (n--) *p++ = *q++; return d; }

int main(void)
{
    for (char *p = __bss_start; p < __bss_end; p++) *p = 0;
#ifdef PROBE_RAM
    for (char *d = __voice_start, *s = __voice_load; d < __voice_end; d++, s++) *d = *s;
#endif
    // TIMER4: free-running at 24 MHz, as Melodee sets it up
    *(volatile uint32_t *)0x10800u = 0;
    *(volatile uint32_t *)0x10808u = 0xFFFFFFFFu;
    *(volatile uint32_t *)0x10804u = 0;
    *(volatile uint32_t *)0x10800u = (2u << 2) | 1u | (1u << 14);
    start_fn = dem_start;
    release_fn = dem_release;
    render_fn = dem_render;
    uint32_t tests = sizeof TESTS / sizeof TESTS[0];
    RESULTS[1] = tests;
    uint32_t t_a = T4;
    for (volatile uint32_t i = 0; i < 1000; i++) {}
    RESULTS[2] = T4 - t_a;      // does the timer move at all
    for (uint32_t t = 0; t < tests; t++) {
        const test *c = &TESTS[t];
        uint32_t used = 0;
        for (int v = 0; v < c->voices; v++) {
            const part *p = &c->parts[v % c->parts_n];
            buffers[v] = pool + used;
            used += EVENTS[p->event].samples;
            dem_stream_start(&streams[v], &EVENTS[p->event], buffers[v]);
            start_fn(&voices[v], &streams[v], p->pitch, 32767 / c->voices, 44100, p->mode);
            if (!p->hold) release_fn(&voices[v]);
        }
        uint32_t total = 0, worst = 0;
        for (int b = 0; b < BLOCKS; b++) {
            for (int i = 0; i < BLOCK; i++) out[i] = 0;
            uint32_t t0 = T4;
            for (int v = 0; v < c->voices; v++) {
                if (!render_fn(&voices[v], out, BLOCK)) {
                    const part *p = &c->parts[v % c->parts_n];
                    dem_stream_start(&streams[v], &EVENTS[p->event], buffers[v]);
                    start_fn(&voices[v], &streams[v], p->pitch, 32767 / c->voices, 44100, p->mode);
                    if (!p->hold) release_fn(&voices[v]);
                }
            }
            uint32_t d = T4 - t0;
            total += d;
            if (d > worst) worst = d;
        }
        RESULTS[4 + t * 4] = total;
        RESULTS[5 + t * 4] = worst;
        RESULTS[6 + t * 4] = BLOCKS;
        RESULTS[7 + t * 4] = c->voices;
        RESULTS[3] = t + 1;
    }
    for (unsigned c = 0; c < SAME_N; c++)
        RESULTS[80 + c] = same_sound(&EVENTS[SAME_CASES[c].event], pool, SAME_CASES[c].mode, SAME_CASES[c].pitch, SAME_CASES[c].hold, 800);
    RESULTS[0] = 0x504D4544u;
    return 0;
}
